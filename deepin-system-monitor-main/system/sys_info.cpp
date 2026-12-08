// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sys_info.h"
#include "ddlog.h"

#include "common/time_period.h"
#include "common/sample.h"
#include "common/common.h"
#include "system/system_monitor.h"
#include "common/thread_manager.h"
#include "system/system_monitor_thread.h"
#include "packet.h"

#include <QString>
#include <QSysInfo>
#include <QVector>

#include <sys/time.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/processor_set.h>
#include "common/hash.h"

using namespace common::alloc;
using namespace common::core;
using namespace common::error;
using namespace core::system;
using namespace DDLog;

namespace {

// Task and thread counts for the whole system. Works without privileges,
// unlike walking every process with proc_pidinfo().
bool readProcessorSetLoad(quint32 &tasks, quint32 &threads)
{
    processor_set_name_t pset;
    if (processor_set_default(mach_host_self(), &pset) != KERN_SUCCESS)
        return false;

    processor_set_load_info_data_t info {};
    mach_msg_type_number_t count = PROCESSOR_SET_LOAD_INFO_COUNT;
    kern_return_t kr = processor_set_statistics(pset, PROCESSOR_SET_LOAD_INFO,
                                                reinterpret_cast<processor_set_info_t>(&info), &count);
    mach_port_deallocate(mach_task_self(), pset);
    if (kr != KERN_SUCCESS)
        return false;

    tasks = static_cast<quint32>(info.task_count);
    threads = static_cast<quint32>(info.thread_count);
    return true;
}

QVector<pid_t> listAllPids()
{
    int n = proc_listallpids(nullptr, 0);
    if (n <= 0)
        return {};
    // the process table can grow between the two calls
    QVector<pid_t> pids(n + 64);
    n = proc_listallpids(pids.data(), static_cast<int>(pids.size() * sizeof(pid_t)));
    if (n <= 0)
        return {};
    pids.resize(n);
    return pids;
}

QVector<proc_fdinfo> listFds(pid_t pid)
{
    int size = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nullptr, 0);
    if (size <= 0)
        return {};
    QVector<proc_fdinfo> fds(size / static_cast<int>(sizeof(proc_fdinfo)) + 16);
    size = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds.data(),
                        static_cast<int>(fds.size() * sizeof(proc_fdinfo)));
    if (size <= 0)
        return {};
    fds.resize(size / static_cast<int>(sizeof(proc_fdinfo)));
    return fds;
}

void insertPattern(SockStatMap &statMap, const QString &pattern, const SockStat &stat)
{
    uint64_t cchash[2] {};
    const QByteArray fmtbuf = pattern.toLocal8Bit();
    util::common::hash(fmtbuf.constData(), fmtbuf.length(), util::common::global_seed, cchash);
    statMap.insert(cchash[0], stat);
}

} // namespace

namespace core {
namespace system {

SysInfo::SysInfo()
    : d(new SysInfoPrivate())
{
    qCDebug(app) << "SysInfo created";
    d->loadAvg = std::make_shared<struct load_avg_t>();
}

SysInfo::SysInfo(const SysInfo &other)
    : d(other.d)
{
}

SysInfo &SysInfo::operator=(const SysInfo &rhs)
{
    if (this == &rhs)
        return *this;

    d = rhs.d;
    return *this;
}

SysInfo::~SysInfo()
{
}

SysInfo *SysInfo::instance()
{
    auto *monitor = ThreadManager::instance()->thread<SystemMonitorThread>(BaseThread::kSystemMonitorThread)->systemMonitorInstance();
    return monitor->sysInfo();
}

/**
 * macOS has no /proc/net/{tcp,udp}. Walk the socket descriptors of every process
 * we are allowed to inspect instead. The kernel socket handle (soi_so) stands in
 * for the Linux socket inode: Process collects the same handles for its own
 * sockets, which is how captured packets are attributed to processes.
 */
bool SysInfo::readSockStat(SockStatMap &statMap)
{
    statMap.clear();

    for (pid_t pid : listAllPids()) {
        for (const proc_fdinfo &fd : listFds(pid)) {
            if (fd.proc_fdtype != PROX_FDTYPE_SOCKET)
                continue;

            socket_fdinfo si {};
            int n = proc_pidfdinfo(pid, fd.proc_fd, PROC_PIDFDSOCKETINFO, &si, sizeof(si));
            if (n < static_cast<int>(sizeof(si)))
                continue;

            const auto &sock = si.psi;
            if (sock.soi_family != AF_INET && sock.soi_family != AF_INET6)
                continue;
            if (sock.soi_protocol != IPPROTO_TCP && sock.soi_protocol != IPPROTO_UDP)
                continue;

            const in_sockinfo &ini = (sock.soi_kind == SOCKINFO_TCP) ? sock.soi_proto.pri_tcp.tcpsi_ini
                                                                     : sock.soi_proto.pri_in;

            auto stat = QSharedPointer<struct sock_stat_t>::create();
            stat->ino = static_cast<ino_t>(sock.soi_so);
            stat->proto = sock.soi_protocol;
            stat->uid = sock.soi_stat.vst_uid;
            stat->s_port = ntohs(static_cast<uint16_t>(ini.insi_lport));
            stat->d_port = ntohs(static_cast<uint16_t>(ini.insi_fport));

            if (ini.insi_vflag & INI_IPV4) {
                stat->sa_family = AF_INET;
                stat->s_addr.in4 = ini.insi_laddr.ina_46.i46a_addr4;
                stat->d_addr.in4 = ini.insi_faddr.ina_46.i46a_addr4;
            } else {
                stat->sa_family = AF_INET6;
                stat->s_addr.in6 = ini.insi_laddr.ina_6;
                stat->d_addr.in6 = ini.insi_faddr.ina_6;
            }

            char saddr[INET6_ADDRSTRLEN + 1] {}, daddr[INET6_ADDRSTRLEN + 1] {};
            inet_ntop(stat->sa_family, &stat->s_addr, saddr, INET6_ADDRSTRLEN);
            inet_ntop(stat->sa_family, &stat->d_addr, daddr, INET6_ADDRSTRLEN);

            insertPattern(statMap, QString("%1:%2-%3:%4").arg(saddr).arg(stat->s_port).arg(daddr).arg(stat->d_port), stat);
            // TCP is bidirectional: add the reverse mapping so inbound packets resolve too
            if (stat->proto == IPPROTO_TCP)
                insertPattern(statMap, QString("%1:%2-%3:%4").arg(daddr).arg(stat->d_port).arg(saddr).arg(stat->s_port), stat);
        }
    }

    qCDebug(app) << "Finished reading socket statistics. Total entries:" << statMap.size();
    return true;
}

void SysInfo::readSysInfo()
{
    d->nfds = read_file_nr();
    d->nprocs = read_processes();
    d->nthrs = read_threads();

    read_uptime(d->uptime);
    read_btime(d->btime);
    read_loadavg(d->loadAvg);
    qCDebug(app) << "Dynamic system info read:" << "nfds=" << d->nfds << "nprocs=" << d->nprocs << "nthrs=" << d->nthrs;
}

void SysInfo::readSysInfoStatic()
{
    qCDebug(app) << "Reading static system info...";
    d->uid = getuid();
    d->euid = geteuid();
    d->gid = getgid();
    d->egid = getegid();

    d->user_name = userName(d->uid);
    d->effective_user_name = userName(d->euid);
    if (d->effective_user_name.isEmpty())
        d->effective_user_name = QByteArray(getenv("USER"));

    d->group_name = groupName(d->gid);
    d->effective_group_name = groupName(d->egid);
    if (d->effective_group_name.isEmpty())
        d->effective_group_name = QByteArray(getenv("GROUP"));
    d->hostname = read_hostname();
    d->arch = read_arch();
    d->version = read_version();
    qCDebug(app) << "Static system info read:" << "user=" << d->user_name << "host=" << d->hostname << "arch=" << d->arch;
}

quint32 SysInfo::read_file_nr()
{
    int nfiles = 0;
    size_t len = sizeof(nfiles);
    if (sysctlbyname("kern.num_files", &nfiles, &len, nullptr, 0) == 0)
        return static_cast<quint32>(nfiles);

    qCWarning(app) << "Failed to read kern.num_files:" << strerror(errno);
    return 0;
}

quint32 SysInfo::read_threads()
{
    quint32 tasks = 0, threads = 0;
    if (readProcessorSetLoad(tasks, threads))
        return threads;

    qCWarning(app) << "Failed to read the system thread count";
    return 0;
}

quint32 SysInfo::read_processes()
{
    // processor_set task_count includes the kernel task, like the process list does
    return static_cast<quint32>(listAllPids().size());
}

QString SysInfo::read_hostname()
{
    return QSysInfo::machineHostName();
}

QString SysInfo::read_arch()
{
    QString buffer {};

    struct utsname os {};
    auto rc = uname(&os);
    if (!rc) {
        buffer = os.machine;
    } else {
        qCWarning(app) << "Failed to get system architecture:" << strerror(errno);
    }

    return buffer;
}

QString SysInfo::read_version()
{
    // e.g. "macOS Tahoe (26.0)"
    return QSysInfo::prettyProductName();
}

void SysInfo::read_uptime(struct timeval &uptime)
{
    struct timeval btime {};
    read_btime(btime);
    if (btime.tv_sec == 0)
        return;

    struct timeval now {};
    gettimeofday(&now, nullptr);
    timersub(&now, &btime, &uptime);
}

void SysInfo::read_btime(struct timeval &btime)
{
    int mib[2] = {CTL_KERN, KERN_BOOTTIME};
    size_t len = sizeof(btime);
    if (sysctl(mib, 2, &btime, &len, nullptr, 0) != 0)
        qCWarning(app) << "Failed to read kern.boottime:" << strerror(errno);
}

void SysInfo::read_loadavg(LoadAvg &loadAvg)
{
    double avg[3] {};
    if (getloadavg(avg, 3) == 3) {
        loadAvg->lavg_1m = static_cast<float>(avg[0]);
        loadAvg->lavg_5m = static_cast<float>(avg[1]);
        loadAvg->lavg_15m = static_cast<float>(avg[2]);
        return;
    }

    qCWarning(app) << "Failed to read load average";
}

} // namespace system
} // namespace core
