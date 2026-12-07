// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ddlog.h"
#include "cpu_set.h"
#include "private/cpu_set_p.h"

#include "common/common.h"

#include <QMap>
#include <QByteArray>
#include <QObject>

#include <errno.h>
#include <string.h>
#include <sys/sysctl.h>
#include <mach/mach.h>
#include <mach/processor_info.h>

using namespace DDLog;

/*
 * macOS implementation. Linux reads /proc/stat, /proc/cpuinfo and links util-linux's
 * lscpu; here everything comes from sysctl(3) and host_processor_info().
 *
 * The overall information is kept in the same lscpu-shaped key/value map the
 * accessors already read ("Model name", "CPU(s)", "L1d cache", ...).
 *
 * CPU ticks from host_processor_info() are counted at CLK_TCK (100 Hz), the same
 * unit as Linux jiffies, so process CPU usage keeps its meaning.
 */

namespace {

QString sysctlString(const char *name)
{
    size_t len = 0;
    if (sysctlbyname(name, nullptr, &len, nullptr, 0) != 0 || len == 0)
        return {};
    QByteArray buf(static_cast<int>(len), '\0');
    if (sysctlbyname(name, buf.data(), &len, nullptr, 0) != 0)
        return {};
    return QString::fromUtf8(buf.constData()).trimmed();
}

bool sysctlInt64(const char *name, qint64 &value)
{
    // sysctl integers come as 32 or 64 bits depending on the key
    quint64 raw = 0;
    size_t len = sizeof(raw);
    if (sysctlbyname(name, &raw, &len, nullptr, 0) != 0)
        return false;
    value = (len == sizeof(quint32)) ? static_cast<qint64>(static_cast<quint32>(raw))
                                     : static_cast<qint64>(raw);
    return true;
}

QString cacheSizeText(qint64 bytes)
{
    if (bytes <= 0)
        return {};
    if (bytes >= 1024 * 1024 && bytes % (1024 * 1024) == 0)
        return QString("%1 MiB").arg(bytes / (1024 * 1024));
    return QString("%1 KiB").arg(bytes / 1024);
}

/**
 * Cache size for one level. Apple Silicon reports caches per performance level
 * (P-cores, E-cores): show both when they differ, e.g. "128 KiB (P) / 64 KiB (E)".
 */
QString cacheText(const char *key)
{
    qint64 nlevels = 0;
    if (sysctlInt64("hw.nperflevels", nlevels) && nlevels > 1) {
        QStringList parts;
        QString first;
        bool same = true;
        for (qint64 level = 0; level < nlevels; ++level) {
            qint64 size = 0;
            const QByteArray name = QString("hw.perflevel%1.%2").arg(level).arg(key).toLatin1();
            if (!sysctlInt64(name.constData(), size) || size <= 0)
                continue;
            const QString text = cacheSizeText(size);
            if (first.isEmpty())
                first = text;
            else if (text != first)
                same = false;
            const QString label = (level == 0) ? QStringLiteral("P") : QStringLiteral("E");
            parts << QString("%1 (%2)").arg(text, label);
        }
        if (parts.isEmpty())
            return {};
        return same ? first : parts.join(QStringLiteral(" / "));
    }

    qint64 size = 0;
    const QByteArray name = QByteArray("hw.") + key;
    if (sysctlInt64(name.constData(), size))
        return cacheSizeText(size);
    return {};
}

} // namespace

namespace core {
namespace system {

CPUSet::CPUSet()
    : d(new CPUSetPrivate())
{
    qCDebug(app) << "CPUSet constructor";
}

CPUSet::CPUSet(const CPUSet &other)
    : d(other.d)
    , mIsEmptyModelName(other.mIsEmptyModelName)
{
}

CPUSet &CPUSet::operator=(const CPUSet &rhs)
{
    if (this == &rhs)
        return *this;

    d = rhs.d;
    mIsEmptyModelName = rhs.mIsEmptyModelName;
    return *this;
}

CPUSet::~CPUSet()
{
}

QString CPUSet::modelName() const
{
    return d->m_info.value("Model name");
}

QString CPUSet::vendor() const
{
    return d->m_info.value("Vendor ID");
}

int CPUSet::cpuCount() const
{
    return d->m_info.value("CPU(s)").toInt();
}

int CPUSet::socketCount() const
{
    return d->m_info.value("Socket(s)").toInt();
}

QString CPUSet::virtualization() const
{
    return d->m_info.value("Virtualization").isEmpty() ? QObject::tr("Not support") : d->m_info.value("Virtualization");
}

static QString freqText(const QString &mhz)
{
    if (mhz.isEmpty() || mhz == "-")
        return "-";
    return common::format::formatHz(mhz.toDouble(), common::format::MHz);
}

QString CPUSet::curFreq() const
{
    return freqText(d->m_info.value("CPU MHz"));
}

QString CPUSet::minFreq() const
{
    return freqText(d->m_info.value("CPU min MHz"));
}

QString CPUSet::maxFreq() const
{
    return freqText(d->m_info.value("CPU max MHz"));
}

QString CPUSet::avgFreq() const
{
    return freqText(d->m_info.value("CPU avg MHz"));
}

QString CPUSet::l1dCache() const
{
    const QString value = d->m_info.value("L1d cache");
    return value.isEmpty() ? "-" : value;
}

QString CPUSet::l1iCache() const
{
    const QString value = d->m_info.value("L1i cache");
    return value.isEmpty() ? "-" : value;
}

QString CPUSet::l2Cache() const
{
    const QString value = d->m_info.value("L2 cache");
    return value.isEmpty() ? "-" : value;
}

QString CPUSet::l3Cache() const
{
    const QString value = d->m_info.value("L3 cache");
    return value.isEmpty() ? "-" : value;
}

QString CPUSet::coreId(int index) const
{
    return d->m_infos.value(index).coreID();
}

const CPUUsage CPUSet::usage() const
{
    return d->m_usage;
}

const CPUStat CPUSet::stat() const
{
    return d->m_stat;
}

QList<QByteArray> CPUSet::cpuLogicName() const
{
    return d->m_usageDB.keys();
}

const CPUStat CPUSet::statDB(const QByteArray &cpu) const
{
    return d->m_statDB[cpu];
}

const CPUUsage CPUSet::usageDB(const QByteArray &cpu) const
{
    return d->m_usageDB[cpu];
}

void CPUSet::update()
{
    read_stats();
    read_overall_info();

    d->cpusageTotal[kLastStat] = d->cpusageTotal[kCurrentStat];
    d->cpusageTotal[kCurrentStat] = d->m_usage->total;
}

void CPUSet::read_stats()
{
    natural_t ncpu = 0;
    processor_info_array_t info = nullptr;
    mach_msg_type_number_t infoCount = 0;

    if (host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO,
                            &ncpu, &info, &infoCount) != KERN_SUCCESS) {
        qCWarning(app) << "host_processor_info(PROCESSOR_CPU_LOAD_INFO) failed";
        return;
    }

    auto *load = reinterpret_cast<processor_cpu_load_info_t>(info);

    auto total = std::make_shared<struct cpu_stat_t>();
    total->cpu = "cpu";

    for (natural_t i = 0; i < ncpu; ++i) {
        auto stat = std::make_shared<struct cpu_stat_t>();
        stat->cpu = QByteArray("cpu") + QByteArray::number(i);
        stat->user = load[i].cpu_ticks[CPU_STATE_USER];
        stat->nice = load[i].cpu_ticks[CPU_STATE_NICE];
        stat->sys = load[i].cpu_ticks[CPU_STATE_SYSTEM];
        stat->idle = load[i].cpu_ticks[CPU_STATE_IDLE];

        total->user += stat->user;
        total->nice += stat->nice;
        total->sys += stat->sys;
        total->idle += stat->idle;

        auto usage = std::make_shared<struct cpu_usage_t>();
        usage->cpu = stat->cpu;
        usage->total = stat->user + stat->nice + stat->sys + stat->idle;
        usage->idle = stat->idle;

        d->m_statDB[stat->cpu] = stat;
        d->m_usageDB[usage->cpu] = usage;
    }

    vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(info),
                  infoCount * sizeof(integer_t));

    d->m_stat = total;
    if (!d->m_usage)
        d->m_usage = std::make_shared<struct cpu_usage_t>();
    d->m_usage->cpu = total->cpu;
    d->m_usage->total = total->user + total->nice + total->sys + total->idle;
    d->m_usage->idle = total->idle;
}

void CPUSet::read_overall_info()
{
    // The static part never changes: read it once.
    if (!d->m_info.isEmpty())
        return;

    QMap<QString, QString> &info = d->m_info;

    QString model = sysctlString("machdep.cpu.brand_string");
    info["Model name"] = model;

    QString vendor = sysctlString("machdep.cpu.vendor");
    if (vendor.isEmpty() && model.startsWith("Apple"))
        vendor = QStringLiteral("Apple");
    info["Vendor ID"] = vendor;

    qint64 logical = 0, physical = 0, packages = 0;
    sysctlInt64("hw.logicalcpu_max", logical);
    sysctlInt64("hw.physicalcpu_max", physical);
    sysctlInt64("hw.packages", packages);
    info["CPU(s)"] = QString::number(logical);
    info["Socket(s)"] = QString::number(packages > 0 ? packages : 1);

    // Intel Macs report frequencies; Apple Silicon does not expose them to userspace.
    qint64 hz = 0;
    if (sysctlInt64("hw.cpufrequency", hz) && hz > 0)
        info["CPU MHz"] = QString::number(hz / 1000000.0, 'f', 2);
    if (sysctlInt64("hw.cpufrequency_min", hz) && hz > 0)
        info["CPU min MHz"] = QString::number(hz / 1000000.0, 'f', 2);
    if (sysctlInt64("hw.cpufrequency_max", hz) && hz > 0)
        info["CPU max MHz"] = QString::number(hz / 1000000.0, 'f', 2);

    qint64 hv = 0;
    if (sysctlInt64("kern.hv_support", hv) && hv == 1)
        info["Virtualization"] = QStringLiteral("Hypervisor.framework");

    info["L1d cache"] = cacheText("l1dcachesize");
    info["L1i cache"] = cacheText("l1icachesize");
    info["L2 cache"] = cacheText("l2cachesize");
    info["L3 cache"] = cacheText("l3cachesize");

    // Apple Silicon has no SMT, so each logical CPU is its own core. Intel Macs
    // with Hyper-Threading number logical CPUs sibling by sibling.
    const qint64 threadsPerCore = (physical > 0 && logical > physical) ? logical / physical : 1;
    QList<CPUInfo> infos;
    for (int i = 0; i < logical; ++i) {
        CPUInfo cpu;
        cpu.setIndex(i);
        cpu.setCoreId(static_cast<int>(i / threadsPerCore));
        cpu.setModelName(model);
        cpu.setVendorId(vendor);
        cpu.setCpuFreq(info.value("CPU MHz"));
        infos << cpu;
    }
    d->m_infos = infos;

    qCDebug(app) << "CPU info:" << model << "logical" << logical << "physical" << physical;
}

qulonglong CPUSet::getUsageTotalDelta() const
{
    if (d->cpusageTotal[kCurrentStat] <= d->cpusageTotal[kLastStat])
        return 1;

    return d->cpusageTotal[kCurrentStat] - d->cpusageTotal[kLastStat];
}

}   // namespace system
}   // namespace core
