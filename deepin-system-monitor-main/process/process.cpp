// Copyright (C) 2019 ~ 2026 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process.h"
#include "ddlog.h"
#include "private/process_p.h"
#include "system/device_db.h"
#include "process/process_db.h"
#include "system/sys_info.h"
#include "system/cpu_set.h"
#include "system/netif_info_db.h"
#include "wm/wm_window_list.h"

#include <QMap>
#include <QList>
#include <QDebug>
#include <QApplication>
#include <QVariantMap>

#include <memory>

#include <unistd.h>
#include <string.h>
#include <sys/param.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <sys/resource.h>
#include <libproc.h>
#include <mach/mach_time.h>

using namespace common::alloc;
using namespace common::init;
using namespace common::core;
using namespace common::error;
using namespace core::system;
using namespace DDLog;

/*
 * macOS: process data comes from sysctl(KERN_PROC_PID / KERN_PROCARGS2), proc_pidinfo()
 * and proc_pid_rusage() instead of /proc/[pid]/*. The reader functions keep their Linux
 * names so callers are unchanged.
 *
 * Without root, macOS only exposes kinfo_proc (name, parent, owner, state, start time)
 * for processes of other users; CPU time, memory, arguments and sockets are available
 * for the current user's processes only.
 *
 * CPU times are stored in clock ticks (HZ, 100/s) like Linux jiffies, which is the unit
 * CPUSet uses for the system totals.
 */
namespace {

bool readKinfo(pid_t pid, struct kinfo_proc &kp)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
    size_t len = sizeof(kp);
    if (sysctl(mib, 4, &kp, &len, nullptr, 0) != 0 || len == 0)
        return false;
    return kp.kp_proc.p_pid == pid;
}

// Mach absolute time units (what proc_taskinfo reports on Apple Silicon) to clock ticks.
unsigned long long machToTicks(uint64_t machTime)
{
    static mach_timebase_info_data_t tb = [] {
        mach_timebase_info_data_t info {};
        mach_timebase_info(&info);
        return info;
    }();
    const long double ns = static_cast<long double>(machTime) * tb.numer / tb.denom;
    return static_cast<unsigned long long>(ns * HZ / 1000000000.0L);
}

char linuxState(char pstat)
{
    switch (pstat) {
    case SRUN: return 'R';
    case SSLEEP: return 'S';
    case SSTOP: return 'T';
    case SZOMB: return 'Z';
    case SIDL: return 'I';
    default: return '?';
    }
}

} // namespace

namespace core {
namespace process {

QString getPriorityName(int prio)
{
    qCDebug(app) << "Getting priority name for value:" << prio;
    const static QMap<ProcessPriority, QString> priorityMap = {
        {kVeryHighPriority, QApplication::translate("Process.Priority", "Very high")},
        {kHighPriority, QApplication::translate("Process.Priority", "High")},
        {kNormalPriority, QApplication::translate("Process.Priority", "Normal")},
        {kLowPriority, QApplication::translate("Process.Priority", "Low")},
        {kVeryLowPriority, QApplication::translate("Process.Priority", "Very low")},
        {kCustomPriority, QApplication::translate("Process.Priority", "Custom")},
        {kInvalidPriority, QApplication::translate("Process.Priority", "Invalid")}
    };

    ProcessPriority p = kInvalidPriority;
    if (prio == kVeryHighPriority || prio == kHighPriority || prio == kNormalPriority || prio == kLowPriority || prio == kVeryLowPriority) {
        p = ProcessPriority(prio);
    } else if (prio >= kVeryHighPriorityMax && prio <= kVeryLowPriorityMin) {
        p = kCustomPriority;
    }

    qCDebug(app) << "Priority maps to:" << priorityMap[p];
    return priorityMap[p];
}

ProcessPriority getProcessPriorityStub(int prio)
{
    qCDebug(app) << "Getting process priority stub for value:" << prio;
    if (prio == 0) {
        return kNormalPriority;
    } else if (prio == kVeryHighPriority || prio == kHighPriority || prio == kLowPriority || prio == kVeryLowPriority) {
        return ProcessPriority(prio);
    } else if (prio <= kVeryLowPriorityMin && prio >= kVeryHighPriorityMax) {
        return kCustomPriority;
    } else {
        return kInvalidPriority;
    }
}

Process::Process()
    : d(new ProcessPrivate())
{
    qCDebug(app) << "Process object created";
}
Process::Process(pid_t pid)
    : d(new ProcessPrivate())
{
    qCDebug(app) << "Process object created for pid" << pid;
    d->pid = pid;
}
Process::Process(const Process &other)
    : d(other.d)
{
    qCDebug(app) << "Process object copied from pid" << other.d->pid;
}
Process &Process::operator=(const Process &rhs)
{
    if (this == &rhs)
        return *this;
    // qCDebug(app) << "Process object assigned from pid" << rhs.d->pid;

    d = rhs.d;
    return *this;
}

Process::~Process()
{
    qCDebug(app) << "Process object destroyed for pid" << (d ? d->pid : -1);
}

time_t Process::startTime() const
{
    auto *monitor = ThreadManager::instance()->thread<SystemMonitorThread>(BaseThread::kSystemMonitorThread)->systemMonitorInstance();
    time_t st = monitor->sysInfo()->btime().tv_sec + time_t(d->start_time / HZ);
    qCDebug(app) << "Start time for pid" << d->pid << "is" << st;
    return st;
}

timeval Process::procuptime() const
{
    qCDebug(app) << "Process uptime for pid" << d->pid << "is" << d->uptime.tv_sec << "s";
    return d->uptime;
}

void Process::readProcessVariableInfo()
{
    qCDebug(app) << "Reading variable info for pid" << d->pid;
    d->valid = true;

    bool ok = true;
    ok = ok && readStat();
    readSchedStat();
    ok = ok && readStatm();

    readIO();
    readSockInodes();

    d->proc_name.refreashProcessName(this);
    d->uptime = SysInfo::instance()->uptime();

    calculateProcessMetrics();

    d->valid = d->valid && ok;
    qCDebug(app) << "Finished reading variable info for pid" << d->pid << "valid:" << d->valid;
}

void Process::readProcessSimpleInfo(bool skipStatReading)
{
    qCDebug(app) << "Reading simple info for pid" << d->pid;
    d->valid = true;
    bool ok = true;
    readEnviron();

    // 在DKapture模式下跳过stat读取，因为DKapture已提供这些数据
    if (!skipStatReading) {
        ok = ok && readStat();
        ok = ok && readStatus();  // status - 包含uid等信息，DKapture模式下由后端提供
    }

    ok = ok && readCmdline(); // cmdline - DKapture无法提供，两种模式都需要

    d->userName = SysInfo::userName(d->uid);
    d->proc_name.refreashProcessName(this);
    d->proc_icon.refreashProcessIcon(this);

    d->apptype = kNoFilter;
    const QVariant &euid = ProcessDB::instance()->processEuid();
    WMWindowList *wmwindowList = ProcessDB::instance()->windowList();

    if (euid == d->uid && (wmwindowList->isGuiApp(d->pid)
                           || wmwindowList->isTrayApp(d->pid)
                           || wmwindowList->isDesktopEntryApp(d->pid))) {
        qCDebug(app) << "Process" << d->pid << "is a GUI/Tray/Desktop app";
        d->apptype = kFilterApps;
    } else if (euid == d->uid) {
        qCDebug(app) << "Process" << d->pid << "is a current user app";
        d->apptype = kFilterCurrentUser;
    }

    d->valid = d->valid && ok;
    qCDebug(app) << "Finished reading simple info for pid" << d->pid << "valid:" << d->valid;
}

void Process::readProcessInfo()
{
    qCDebug(app) << "Reading full process info for pid" << d->pid;
    d->valid = true;

    bool ok = true;

    ok = ok && readStat();
    ok = ok && readCmdline();
    readEnviron();
    readSchedStat();
    ok = ok && readStatus();
    ok = ok && readStatm();
    readIO();
    readSockInodes();

    d->userName = SysInfo::userName(d->uid);
    d->proc_name.refreashProcessName(this);
    d->proc_icon.refreashProcessIcon(this);
    d->uptime = SysInfo::instance()->uptime();

    CPUSet *cpuset = DeviceDB::instance()->cpuSet();
    ProcessSet *procset =  ProcessDB::instance()->processSet();

    auto recentProcptr = procset->getRecentProcStage(d->pid);
    auto validrecentPtr = recentProcptr.lock();
    qreal timedelta = d->stime + d->utime;
    if (validrecentPtr) {
        qCDebug(app) << "Found recent process stage for pid" << d->pid;
        timedelta = timedelta - validrecentPtr->ptime;
        struct DiskIO io = {validrecentPtr->read_bytes, validrecentPtr->write_bytes, validrecentPtr->cancelled_write_bytes};
        d->diskIOSample->addSample(new DISKIOSampleFrame(validrecentPtr->uptime, io));

        d->networkIOSample->addSample(new IOSampleFrame(validrecentPtr->uptime, {0, 0}));
    }
    d->cpuUsageSample->addSample(new CPUUsageSampleFrame(qMax(0., timedelta) / cpuset->getUsageTotalDelta() * 100));

    struct DiskIO io = {d->read_bytes, d->write_bytes, d->cancelled_write_bytes};
    d->diskIOSample->addSample(new DISKIOSampleFrame(d->uptime, io));

    auto pair = d->diskIOSample->recentSamplePair();
    struct IOPS iops = DISKIOSampleFrame::diskiops(pair.first, pair.second);
    d->diskIOSpeedSample->addSample(new IOPSSampleFrame(iops));

    d->apptype = kNoFilter;
    const QVariant &euid = ProcessDB::instance()->processEuid();
    WMWindowList *wmwindowList = ProcessDB::instance()->windowList();

    if (euid == d->uid && (wmwindowList->isGuiApp(d->pid)
                           || wmwindowList->isTrayApp(d->pid)
                           || wmwindowList->isDesktopEntryApp(d->pid))) {
        qCDebug(app) << "Process" << d->pid << "is a GUI/Tray/Desktop app";
        d->apptype = kFilterApps;
    } else if (euid == d->uid) {
        qCDebug(app) << "Process" << d->pid << "is a current user app";
        d->apptype = kFilterCurrentUser;
    }

    qulonglong sum_recv = 0;
    qulonglong sum_send = 0;

    for (int i = 0; i < d->sockInodes.size(); ++i) {
        SockIOStat sockIOStat;
        bool result = NetifMonitor::instance()->getSockIOStatByInode(d->sockInodes[i], sockIOStat);
        if (result) {
            sum_recv += sockIOStat->rx_bytes;
            sum_send += sockIOStat->tx_bytes;
        }
    }
    d->networkIOSample->addSample(new IOSampleFrame(d->uptime, {sum_recv, sum_send}));

    auto netpair = d->networkIOSample->recentSamplePair();
    struct IOPS netiops = IOSampleFrame::iops(netpair.first, netpair.second);
    d->networkBandwidthSample->addSample(new IOPSSampleFrame(netiops));

    d->valid = d->valid && ok;
    qCDebug(app) << "Finished reading full info for pid" << d->pid << "valid:" << d->valid;
}

// name, state, parent, nice, start time; CPU times and threads when permitted
bool Process::readStat()
{
    struct kinfo_proc kp {};
    if (!readKinfo(d->pid, kp))
        return false;

    // p_comm is cut at 16 chars; proc_name() has the full name for our own processes
    char name[2 * MAXCOMLEN + 1] {};
    if (proc_name(d->pid, name, sizeof(name)) > 0)
        d->name = QString::fromUtf8(name);
    else
        d->name = QString::fromUtf8(kp.kp_proc.p_comm);

    d->state = linuxState(kp.kp_proc.p_stat);
    d->ppid = kp.kp_eproc.e_ppid;
    d->pgid = kp.kp_eproc.e_pgid;
    d->nice = kp.kp_proc.p_nice;
    d->priority = d->nice;

    // start time in clock ticks since boot, like field 22 of /proc/[pid]/stat
    const timeval btime = SysInfo::instance()->btime();
    const timeval &st = kp.kp_proc.p_starttime;
    const long double sinceBoot = (st.tv_sec - btime.tv_sec) + (st.tv_usec - btime.tv_usec) / 1e6L;
    d->start_time = sinceBoot > 0 ? static_cast<unsigned long long>(sinceBoot * HZ) : 0;

    struct proc_taskinfo ti {};
    if (proc_pidinfo(d->pid, PROC_PIDTASKINFO, 0, &ti, sizeof(ti)) == static_cast<int>(sizeof(ti))) {
        d->utime = machToTicks(ti.pti_total_user);
        d->stime = machToTicks(ti.pti_total_system);
        d->nthreads = static_cast<unsigned int>(ti.pti_threadnum);
    }

    return true;
}

// KERN_PROCARGS2 layout: argc, exec path, padding NULs, argv[0..argc-1], envp[...]
static bool readProcArgs(pid_t pid, QByteArrayList *argv, QHash<QString, QString> *env)
{
    int argmax = 0;
    size_t len = sizeof(argmax);
    int mibMax[2] = {CTL_KERN, KERN_ARGMAX};
    if (sysctl(mibMax, 2, &argmax, &len, nullptr, 0) != 0 || argmax <= 0)
        return false;

    QByteArray buf(argmax, '\0');
    len = static_cast<size_t>(argmax);
    int mib[3] = {CTL_KERN, KERN_PROCARGS2, pid};
    if (sysctl(mib, 3, buf.data(), &len, nullptr, 0) != 0 || len < sizeof(int))
        return false;

    int argc = 0;
    memcpy(&argc, buf.constData(), sizeof(argc));
    const char *cur = buf.constData() + sizeof(argc);
    const char *end = buf.constData() + len;

    // skip the executable path and the NUL padding after it
    while (cur < end && *cur)
        ++cur;
    while (cur < end && !*cur)
        ++cur;

    for (int i = 0; i < argc && cur < end; ++i) {
        const QByteArray arg(cur);
        if (argv)
            *argv << arg;
        cur += arg.size() + 1;
    }

    while (env && cur < end && *cur) {
        const QByteArray kv(cur);
        cur += kv.size() + 1;
        const int eq = kv.indexOf('=');
        if (eq > 0)
            (*env)[QString::fromLocal8Bit(kv.left(eq))] = QString::fromLocal8Bit(kv.mid(eq + 1));
    }
    return true;
}

bool Process::readCmdline()
{
    d->cmdline.clear();
    // other users' processes refuse KERN_PROCARGS2: leave the command line empty
    readProcArgs(d->pid, &d->cmdline, nullptr);
    return true;
}

void Process::readEnviron()
{
    readProcArgs(d->pid, nullptr, &d->environ);
}

void Process::readSchedStat()
{
    // macOS does not account run-queue wait time per process
    d->wtime = 0;
}

// owner and group ids
bool Process::readStatus()
{
    struct kinfo_proc kp {};
    if (!readKinfo(d->pid, kp))
        return false;

    d->state = linuxState(kp.kp_proc.p_stat);
    d->uid = kp.kp_eproc.e_pcred.p_ruid;
    d->euid = kp.kp_eproc.e_ucred.cr_uid;
    d->suid = kp.kp_eproc.e_pcred.p_svuid;
    d->fuid = d->euid;
    d->gid = kp.kp_eproc.e_pcred.p_rgid;
    d->egid = kp.kp_eproc.e_ucred.cr_groups[0];
    d->sgid = kp.kp_eproc.e_pcred.p_svgid;
    d->fgid = d->egid;
    return true;
}

// memory, in kB. "Memory" is the physical footprint, which is what Activity Monitor shows.
bool Process::readStatm()
{
    struct rusage_info_v4 ru {};
    if (proc_pid_rusage(d->pid, RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t *>(&ru)) == 0)
        d->rss = ru.ri_phys_footprint >> 10;

    struct proc_taskinfo ti {};
    if (proc_pidinfo(d->pid, PROC_PIDTASKINFO, 0, &ti, sizeof(ti)) == static_cast<int>(sizeof(ti)))
        d->vmsize = ti.pti_virtual_size >> 10;

    d->shm = 0;
    return true;
}

// disk I/O since the process started
void Process::readIO()
{
    struct rusage_info_v4 ru {};
    if (proc_pid_rusage(d->pid, RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t *>(&ru)) != 0)
        return;
    d->read_bytes = ru.ri_diskio_bytesread;
    d->write_bytes = ru.ri_diskio_byteswritten;
    d->cancelled_write_bytes = 0;
}

// socket handles (see SysInfo::readSockStat), used to attribute captured traffic
void Process::readSockInodes()
{
    int size = proc_pidinfo(d->pid, PROC_PIDLISTFDS, 0, nullptr, 0);
    if (size <= 0)
        return;

    QVector<proc_fdinfo> fds(size / static_cast<int>(sizeof(proc_fdinfo)) + 16);
    size = proc_pidinfo(d->pid, PROC_PIDLISTFDS, 0, fds.data(), static_cast<int>(fds.size() * sizeof(proc_fdinfo)));
    if (size <= 0)
        return;
    fds.resize(size / static_cast<int>(sizeof(proc_fdinfo)));

    for (const proc_fdinfo &fd : fds) {
        if (fd.proc_fdtype != PROX_FDTYPE_SOCKET)
            continue;
        socket_fdinfo si {};
        if (proc_pidfdinfo(d->pid, fd.proc_fd, PROC_PIDFDSOCKETINFO, &si, sizeof(si)) < static_cast<int>(sizeof(si)))
            continue;
        const auto ino = static_cast<ino_t>(si.psi.soi_so);
        if (!d->sockInodes.contains(ino))
            d->sockInodes << ino;
    }
}

bool Process::isValid() const
{
    return d && d->isValid();
}

pid_t Process::ppid() const
{
    return d->ppid;
}

pid_t Process::pid() const
{
    return d->pid;
}

qulonglong Process::utime() const
{
    return d->utime;
}

qulonglong Process::stime() const
{
    return d->stime;
}

QString Process::name() const
{
    return d->name;
}

void Process::setName(const QString &name)
{
    // qCDebug(app) << "Set name for pid" << d->pid << "to" << name;
    d->name = name;
}

QString Process::displayName() const
{
    return d->proc_name.displayName();
}

void Process::setDisplayName(const QString &name)
{
    d->proc_name.setDisplayName(name);
}

void Process::calculateProcessMetrics()
{
    CPUSet *cpuset = DeviceDB::instance()->cpuSet();
    ProcessSet *procset =  ProcessDB::instance()->processSet();

    auto recentProcptr = procset->getRecentProcStage(d->pid);
    auto validrecentPtr = recentProcptr.lock();
    qreal timedelta = d->stime + d->utime;
    if (validrecentPtr) {
        qCDebug(app) << "Found recent process stage for pid" << d->pid;
        qreal previousTime = validrecentPtr->ptime;
        timedelta = timedelta - previousTime;
        
        // Check for abnormal time delta that might indicate data corruption
        // If current time is much smaller than previous time, it suggests the current data was corrected
        if (timedelta < -1000) { // If delta is very negative (more than 1000 jiffies)
            qCInfo(app) << "Detected corrected CPU time for PID" << d->pid 
                       << "- current:" << (d->stime + d->utime) << "previous:" << previousTime
                       << "delta:" << timedelta << ". Using current time as baseline.";
            // Use current time as the baseline, effectively treating this as a new process
            timedelta = d->stime + d->utime;
        }
        
        struct DiskIO io = {validrecentPtr->read_bytes, validrecentPtr->write_bytes, validrecentPtr->cancelled_write_bytes};
        d->diskIOSample->addSample(new DISKIOSampleFrame(validrecentPtr->uptime, io));

        d->networkIOSample->addSample(new IOSampleFrame(validrecentPtr->uptime, {0, 0}));
    }
    d->cpuUsageSample->addSample(new CPUUsageSampleFrame(qMax(0., timedelta) / cpuset->getUsageTotalDelta() * 100));

    struct DiskIO io = {d->read_bytes, d->write_bytes, d->cancelled_write_bytes};
    d->diskIOSample->addSample(new DISKIOSampleFrame(d->uptime, io));

    auto pair = d->diskIOSample->recentSamplePair();
    struct IOPS iops = DISKIOSampleFrame::diskiops(pair.first, pair.second);
    d->diskIOSpeedSample->addSample(new IOPSSampleFrame(iops));

    qulonglong sum_recv = 0;
    qulonglong sum_send = 0;

    for (int i = 0; i < d->sockInodes.size(); ++i) {
        SockIOStat sockIOStat;
        bool result = NetifMonitor::instance()->getSockIOStatByInode(d->sockInodes[i], sockIOStat);
        if (result) {
            sum_recv += sockIOStat->rx_bytes;
            sum_send += sockIOStat->tx_bytes;
        }
    }
    d->networkIOSample->addSample(new IOSampleFrame(d->uptime, {sum_recv, sum_send}));

    auto netpair = d->networkIOSample->recentSamplePair();
    struct IOPS netiops = IOSampleFrame::iops(netpair.first, netpair.second);
    d->networkBandwidthSample->addSample(new IOPSSampleFrame(netiops));
}

QIcon Process::icon() const
{
    return d->proc_icon.icon();
}

qreal Process::cpu() const
{
    auto *sample = d->cpuUsageSample->recentSample();
    if (sample)
        return sample->data;
    else
        return {};
}

void Process::setCpu(qreal cpu)
{
    d->cpuUsageSample->addSample(new CPUUsageSampleFrame(cpu));
}

qulonglong Process::memory() const
{
    return d->rss - d->shm;
}

void Process::setMemory(qulonglong memory)
{
    // memory = rss - shm, so rss = memory + shm
    d->rss = memory + d->shm;
}

qulonglong Process::vtrmemory() const
{
    return d->vmsize;
}

qulonglong Process::sharememory() const
{
    return d->shm;
}

int Process::priority() const
{
    return d->priority;
}

void Process::setPriority(int prio)
{
    d->priority = prio;
}

char Process::state() const
{
    return d->state;
}

void Process::setState(char state)
{
    d->state = state;
}

QByteArrayList Process::cmdline() const
{
    return d->cmdline;
}

QString Process::cmdlineString() const
{
    return QUrl::fromPercentEncoding(d->cmdline.join(' '));
}

QHash<QString, QString> Process::environ() const
{
    return d->environ;
}

uid_t Process::uid() const
{
    return d->uid;
}

QString Process::userName() const
{
    return d->userName;
}

gid_t Process::gid() const
{
    return d->gid;
}

QString Process::groupName() const
{
    return SysInfo::groupName(d->gid);
}

qreal Process::readBps() const
{
    auto *sample = d->diskIOSpeedSample->recentSample();
    if (sample)
        return sample->data.inBps;
    else
        return {};
}

qreal Process::writeBps() const
{
    auto *sample = d->diskIOSpeedSample->recentSample();
    if (sample)
        return sample->data.outBps;
    else
        return {};
}

qulonglong Process::readBytes() const
{
    return d->read_bytes;
}

qulonglong Process::writeBytes() const
{
    return d->write_bytes;
}

qulonglong Process::cancelledWriteBytes() const
{
    return d->cancelled_write_bytes;
}

qreal Process::recvBps() const
{
    auto *sample = d->networkBandwidthSample->recentSample();
    if (sample)
        return sample->data.inBps;
    else
        return 0;
}

qreal Process::sentBps() const
{
    auto *sample = d->networkBandwidthSample->recentSample();
    if (sample)
        return sample->data.outBps;
    else
        return 0;
}

void Process::setNetIoBps(qreal recvBps, qreal sendBps)
{
    struct IOPS netIo = {recvBps, sendBps};
    d->networkBandwidthSample->addSample(new IOPSSampleFrame(netIo));
}

qulonglong Process::recvBytes() const
{
    auto *sample = d->networkIOSample->recentSample();
    if (sample)
        return sample->data.inBytes;
    else
        return 0;
}

qulonglong Process::sentBytes() const
{
    auto *sample = d->networkIOSample->recentSample();
    if (sample)
        return sample->data.outBytes;
    else
        return 0;
}

int Process::appType() const
{
    return d->apptype;
}

void Process::setAppType(int type)
{
    d->apptype = type;
}

QString Process::instancePath() const
{
    return d->m_instancePath;
}

void Process::setInstancePath(const QString &path)
{
    d->m_instancePath = path;
}

QString Process::appId() const
{
    return d->m_appId;
}

void Process::setAppId(const QString &appId)
{
    d->m_appId = appId;
}

// DKapture update methods removed - now handled by system service

void Process::setUptime(const timeval &uptime)
{
    d->uptime = uptime;
}

void Process::refreashProcessName()
{
    d->proc_name.refreashProcessName(this);
}

void Process::refreashProcessIcon()
{
    d->proc_icon.refreashProcessIcon(this);
}

void Process::setUserName(const QString &userName)
{
    d->userName = userName;
}

void Process::applyDKaptureData(const QVariantMap &data)
{
    // 设置基本状态信息
    if (data.contains("state")) {
        setState(data["state"].toString().at(0).toLatin1());
    }
    if (data.contains("priority")) {
        setPriority(data["priority"].toInt());
    }
    if (data.contains("comm")) {
        setName(data["comm"].toString());
    }

    // 设置 CPU 时间相关数据
    // 后端已经处理了DKapture累积数据的增量计算，这里接收的是增量值
    if (data.contains("utime")) {
        d->utime = data["utime"].toULongLong();
    }
    if (data.contains("stime")) {
        d->stime = data["stime"].toULongLong();
    }
    if (data.contains("cutime")) {
        d->cutime = data["cutime"].toULongLong();
    }
    if (data.contains("cstime")) {
        d->cstime = data["cstime"].toULongLong();
    }

    // 设置内存数据（DKapture返回的是原始格式，需要按照传统方式转换）
    // DKapture STAT中的rss和vsize是字节数（与/proc/[pid]/stat一致）
    if (data.contains("rss")) {
        d->rss = data["rss"].toULongLong() >> 10; // 字节转KB
    }
    if (data.contains("vsize")) {
        d->vmsize = data["vsize"].toULongLong() >> 10; // 字节转KB  
    }

    // DKapture STATM中的数据是页数（与/proc/[pid]/statm一致）
    if (data.contains("memory_resident")) {
        qulonglong residentPages = data["memory_resident"].toULongLong();
        d->rss = residentPages << kb_shift; // 页数转KB，与readStatm()一致
    }
    if (data.contains("memory_size")) {
        qulonglong memorySizePages = data["memory_size"].toULongLong();
        d->vmsize = memorySizePages << kb_shift; // 页数转KB，与readStatm()一致
    }
    if (data.contains("memory_shared")) {
        qulonglong sharedPages = data["memory_shared"].toULongLong();
        d->shm = sharedPages << kb_shift; // 页数转KB，与readStatm()一致
    }
    // 设置其他基本信息
    if (data.contains("ppid")) {
        d->ppid = data["ppid"].toInt();
    }
    if (data.contains("num_threads")) {
        d->nthreads = data["num_threads"].toInt();
    }
    if (data.contains("nice")) {
        d->nice = data["nice"].toInt();
    }
    if (data.contains("start_time")) {
        d->start_time = data["start_time"].toULongLong();
    }

    // 设置 I/O 相关数据
    if (data.contains("read_bytes")) {
        d->read_bytes = data["read_bytes"].toULongLong();
    }
    if (data.contains("write_bytes")) {
        d->write_bytes = data["write_bytes"].toULongLong();
    }
    if (data.contains("cancelled_write_bytes")) {
        d->cancelled_write_bytes = data["cancelled_write_bytes"].toULongLong();
    }

    // 设置 STATUS 相关数据 - DKapture提供的UID/GID等信息
    if (data.contains("uid")) {
        d->uid = data["uid"].toUInt();
    }
    if (data.contains("gid")) {
        d->gid = data["gid"].toUInt();
    }
    if (data.contains("euid")) {
        d->euid = data["euid"].toUInt();
    }
    if (data.contains("egid")) {
        d->egid = data["egid"].toUInt();
    }

    // 设置 SCHEDSTAT 相关数据 - DKapture提供的调度统计信息
    // 只处理wtime字段，保持与原有实现的兼容性
    if (data.contains("rq_wait_time")) {
        // DKapture提供纳秒单位数据，需要转换为时钟滴答数（与传统方式一致）
        qulonglong rq_wait_time_ns = data["rq_wait_time"].toULongLong();
        d->wtime = rq_wait_time_ns * HZ / 1000000000;  // 纳秒转时钟滴答数
        qCDebug(app) << "✅ Applied SCHEDSTAT data for PID" << d->pid 
                    << "- rq_wait_time_ns:" << rq_wait_time_ns << "-> wtime:" << d->wtime;
    }

    // 网络流量数据改为使用传统方式获取 - 避免DKapture系统级vs用户态数据差异
    // 后端已禁用网络数据发送，前端使用传统socket inode方式获取网络流量
    // if (data.contains("network_rx_bytes")) {
    //     network_rx = data["network_rx_bytes"].toULongLong();
    // }
    // if (data.contains("network_tx_bytes")) {
    //     network_tx = data["network_tx_bytes"].toULongLong();
    // }
    
    // 标记进程为有效，但需要检查关键数据读取是否成功
    d->valid = true;
    bool ok = true;

    // 读取关键信息并检查成功性
    ok = ok && readCmdline();    // cmdline是必需的，失败则进程无效
    readEnviron();             // environ失败可以容忍
    readSockInodes();          // sockInodes失败可以容忍

    // 只有关键操作都成功才保持进程有效
    d->valid = d->valid && ok;
    
    d->userName = SysInfo::userName(d->uid);
    d->proc_name.refreashProcessName(this);
    d->proc_icon.refreashProcessIcon(this);
    d->uptime = SysInfo::instance()->uptime();

    // 更新应用类型，供过滤使用
    d->apptype = kNoFilter;
    const QVariant &euid = ProcessDB::instance()->processEuid();
    WMWindowList *wmwindowList = ProcessDB::instance()->windowList();

    if (euid == d->uid && (wmwindowList->isGuiApp(d->pid)
                           || wmwindowList->isTrayApp(d->pid)
                           || wmwindowList->isDesktopEntryApp(d->pid))) {
        qCDebug(app) << "Process" << d->pid << "is a GUI/Tray/Desktop app";
        d->apptype = kFilterApps;
    } else if (euid == d->uid) {
        qCDebug(app) << "Process" << d->pid << "is a current user app";
        d->apptype = kFilterCurrentUser;
    }

    calculateProcessMetrics();

    // qCInfo(app) << "Applied DKapture data to process" << pid() 
    //             << "- rss:" << (d->rss / 1024) << "KB"
    //             << "- vmsize:" << (d->vmsize / 1024) << "KB"
    //             << "- cpu_time:" << (d->utime + d->stime);
}

} // namespace process
} // namespace core
