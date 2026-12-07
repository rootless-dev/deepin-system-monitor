// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "gpu_info.h"
#include "ddlog.h"

#include <QMutexLocker>

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

using namespace DDLog;

namespace {

// Owns a CoreFoundation object returned by a Create/Copy function.
class CFHolder
{
public:
    explicit CFHolder(CFTypeRef ref) : m_ref(ref) {}
    ~CFHolder() { if (m_ref) CFRelease(m_ref); }
    CFHolder(const CFHolder &) = delete;
    CFHolder &operator=(const CFHolder &) = delete;
    CFTypeRef get() const { return m_ref; }

private:
    CFTypeRef m_ref;
};

CFTypeRef copyProperty(io_registry_entry_t entry, CFStringRef key)
{
    return IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0);
}

qint64 numberValue(CFTypeRef value)
{
    if (!value || CFGetTypeID(value) != CFNumberGetTypeID())
        return 0;
    qint64 n = 0;
    CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt64Type, &n);
    return n;
}

QString stringValue(CFTypeRef value)
{
    if (!value || CFGetTypeID(value) != CFStringGetTypeID())
        return {};
    char buf[256] {};
    CFStringGetCString(static_cast<CFStringRef>(value), buf, sizeof(buf), kCFStringEncodingUTF8);
    return QString::fromUtf8(buf);
}

qint64 dictNumber(CFDictionaryRef dict, CFStringRef key)
{
    return dict ? numberValue(CFDictionaryGetValue(dict, key)) : 0;
}

} // namespace

namespace core {
namespace system {

void GpuInfo::update()
{
    io_iterator_t iter = 0;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &iter) != KERN_SUCCESS)
        return;

    // the first accelerator is the GPU on Apple Silicon and on single-GPU Intel Macs
    io_object_t accel = IOIteratorNext(iter);
    IOObjectRelease(iter);
    if (!accel) {
        QMutexLocker locker(&m_mutex);
        m_available = false;
        return;
    }

    CFHolder stats(copyProperty(accel, CFSTR("PerformanceStatistics")));
    auto dict = (stats.get() && CFGetTypeID(stats.get()) == CFDictionaryGetTypeID())
                    ? static_cast<CFDictionaryRef>(stats.get())
                    : nullptr;
    CFHolder model(copyProperty(accel, CFSTR("model")));
    CFHolder cores(copyProperty(accel, CFSTR("gpu-core-count")));

    {
        QMutexLocker locker(&m_mutex);
        m_available = dict != nullptr;
        if (m_model.isEmpty())
            m_model = stringValue(model.get());
        if (m_coreCount == 0)
            m_coreCount = static_cast<int>(numberValue(cores.get()));
        m_device = static_cast<int>(dictNumber(dict, CFSTR("Device Utilization %")));
        m_renderer = static_cast<int>(dictNumber(dict, CFSTR("Renderer Utilization %")));
        m_tiler = static_cast<int>(dictNumber(dict, CFSTR("Tiler Utilization %")));
        m_memInUse = static_cast<quint64>(dictNumber(dict, CFSTR("In use system memory")));
        m_memAllocated = static_cast<quint64>(dictNumber(dict, CFSTR("Alloc system memory")));
    }

    readProcessTimes(accel);
    IOObjectRelease(accel);
}

// Each process using the GPU opens user clients on the accelerator; their AppUsage
// entries carry its accumulated GPU time in nanoseconds.
void GpuInfo::readProcessTimes(unsigned int accelerator)
{
    QHash<pid_t, quint64> times;

    io_iterator_t kids = 0;
    if (IORegistryEntryGetChildIterator(accelerator, kIOServicePlane, &kids) != KERN_SUCCESS)
        return;
    io_object_t kid;
    while ((kid = IOIteratorNext(kids))) {
        CFHolder creator(copyProperty(kid, CFSTR("IOUserClientCreator")));
        CFHolder usage(copyProperty(kid, CFSTR("AppUsage")));
        IOObjectRelease(kid);

        // "pid 414, WindowServer"
        const QString who = stringValue(creator.get());
        if (!who.startsWith(QLatin1String("pid ")) || !usage.get() || CFGetTypeID(usage.get()) != CFArrayGetTypeID())
            continue;
        bool ok = false;
        const pid_t pid = static_cast<pid_t>(who.mid(4).section(',', 0, 0).toInt(&ok));
        if (!ok)
            continue;

        auto entries = static_cast<CFArrayRef>(usage.get());
        quint64 sum = 0;
        for (CFIndex i = 0; i < CFArrayGetCount(entries); ++i) {
            auto entry = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(entries, i));
            if (entry && CFGetTypeID(entry) == CFDictionaryGetTypeID())
                sum += static_cast<quint64>(dictNumber(entry, CFSTR("accumulatedGPUTime")));
        }
        times[pid] += sum;
    }
    IOObjectRelease(kids);

    const qint64 elapsedNs = m_clock.isValid() ? m_clock.nsecsElapsed() : 0;
    m_clock.restart();

    QHash<pid_t, qreal> usage;
    if (elapsedNs > 0) {
        for (auto it = times.constBegin(); it != times.constEnd(); ++it) {
            const quint64 prev = m_gpuTimeNs.value(it.key(), it.value());
            if (it.value() > prev)
                usage[it.key()] = qMin(100.0, (it.value() - prev) * 100.0 / elapsedNs);
        }
    }

    QMutexLocker locker(&m_mutex);
    m_gpuTimeNs.swap(times);
    m_usage.swap(usage);
}

bool GpuInfo::isAvailable() const
{
    QMutexLocker locker(&m_mutex);
    return m_available;
}

QString GpuInfo::model() const
{
    QMutexLocker locker(&m_mutex);
    return m_model;
}

int GpuInfo::coreCount() const
{
    QMutexLocker locker(&m_mutex);
    return m_coreCount;
}

int GpuInfo::deviceUtilization() const
{
    QMutexLocker locker(&m_mutex);
    return m_device;
}

int GpuInfo::rendererUtilization() const
{
    QMutexLocker locker(&m_mutex);
    return m_renderer;
}

int GpuInfo::tilerUtilization() const
{
    QMutexLocker locker(&m_mutex);
    return m_tiler;
}

quint64 GpuInfo::memoryInUse() const
{
    QMutexLocker locker(&m_mutex);
    return m_memInUse;
}

quint64 GpuInfo::memoryAllocated() const
{
    QMutexLocker locker(&m_mutex);
    return m_memAllocated;
}

qreal GpuInfo::processUsage(pid_t pid) const
{
    QMutexLocker locker(&m_mutex);
    return m_usage.value(pid, 0);
}

} // namespace system
} // namespace core
