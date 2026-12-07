// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "disk_stats.h"
#include "ddlog.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOBSD.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/storage/IOBlockStorageDriver.h>
#include <IOKit/storage/IOMedia.h>
#include <IOKit/storage/IOStorageDeviceCharacteristics.h>
#include <IOKit/storage/IOStorageProtocolCharacteristics.h>

using namespace DDLog;

namespace {

// RAII for CoreFoundation objects returned by the Create/Copy functions
template<typename T>
class CFRef
{
public:
    explicit CFRef(T ref = nullptr) : m_ref(ref) {}
    ~CFRef() { if (m_ref) CFRelease(m_ref); }
    CFRef(const CFRef &) = delete;
    CFRef &operator=(const CFRef &) = delete;
    T get() const { return m_ref; }
    explicit operator bool() const { return m_ref != nullptr; }

private:
    T m_ref;
};

// RAII for IOKit objects
class IORef
{
public:
    explicit IORef(io_object_t obj = 0) : m_obj(obj) {}
    ~IORef() { if (m_obj) IOObjectRelease(m_obj); }
    IORef(const IORef &) = delete;
    IORef &operator=(const IORef &) = delete;
    io_object_t get() const { return m_obj; }
    io_object_t *out() { return &m_obj; }

private:
    io_object_t m_obj;
};

QString toQString(CFTypeRef value)
{
    if (!value || CFGetTypeID(value) != CFStringGetTypeID())
        return {};
    auto str = static_cast<CFStringRef>(value);
    char buf[256] {};
    if (CFStringGetCString(str, buf, sizeof(buf), kCFStringEncodingUTF8))
        return QString::fromUtf8(buf).trimmed();
    return {};
}

quint64 toUInt64(CFTypeRef value)
{
    if (!value || CFGetTypeID(value) != CFNumberGetTypeID())
        return 0;
    qint64 n = 0;
    CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt64Type, &n);
    return n > 0 ? static_cast<quint64>(n) : 0;
}

CFTypeRef dictValue(CFDictionaryRef dict, const char *key)
{
    if (!dict)
        return nullptr;
    CFRef<CFStringRef> cfkey(CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8));
    return CFDictionaryGetValue(dict, cfkey.get());
}

CFTypeRef copyProperty(io_registry_entry_t entry, const char *key)
{
    CFRef<CFStringRef> cfkey(CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8));
    return IORegistryEntryCreateCFProperty(entry, cfkey.get(), kCFAllocatorDefault, 0);
}

} // namespace

namespace core {
namespace system {

QList<DiskStat> readDiskStats()
{
    QList<DiskStat> disks;

    IORef iter;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching(kIOBlockStorageDriverClass), iter.out())
        != KERN_SUCCESS) {
        qCWarning(app) << "Failed to enumerate IOBlockStorageDriver services";
        return disks;
    }

    io_object_t raw;
    while ((raw = IOIteratorNext(iter.get()))) {
        IORef driver(raw);

        // The block storage device (parent) holds the model and the interconnect type.
        IORef device;
        if (IORegistryEntryGetParentEntry(driver.get(), kIOServicePlane, device.out()) != KERN_SUCCESS)
            continue;

        CFRef<CFDictionaryRef> protocol(static_cast<CFDictionaryRef>(
            copyProperty(device.get(), kIOPropertyProtocolCharacteristicsKey)));
        const QString interconnect = toQString(dictValue(protocol.get(), kIOPropertyPhysicalInterconnectTypeKey));
        if (interconnect == QLatin1String(kIOPropertyPhysicalInterconnectTypeVirtual))
            continue; // disk images

        // The whole-disk media (child) holds the BSD name and the size.
        IORef media;
        if (IORegistryEntryGetChildEntry(driver.get(), kIOServicePlane, media.out()) != KERN_SUCCESS
            || !IOObjectConformsTo(media.get(), kIOMediaClass))
            continue;

        DiskStat disk;
        CFRef<CFTypeRef> bsdName(copyProperty(media.get(), kIOBSDNameKey));
        disk.name = toQString(bsdName.get()).toLatin1();
        if (disk.name.isEmpty())
            continue;

        CFRef<CFTypeRef> size(copyProperty(media.get(), kIOMediaSizeKey));
        disk.size = toUInt64(size.get());

        CFRef<CFDictionaryRef> characteristics(static_cast<CFDictionaryRef>(
            copyProperty(device.get(), kIOPropertyDeviceCharacteristicsKey)));
        disk.model = toQString(dictValue(characteristics.get(), kIOPropertyProductNameKey));

        CFRef<CFDictionaryRef> stats(static_cast<CFDictionaryRef>(
            copyProperty(driver.get(), kIOBlockStorageDriverStatisticsKey)));
        disk.bytesRead = toUInt64(dictValue(stats.get(), kIOBlockStorageDriverStatisticsBytesReadKey));
        disk.bytesWritten = toUInt64(dictValue(stats.get(), kIOBlockStorageDriverStatisticsBytesWrittenKey));
        disk.readOps = toUInt64(dictValue(stats.get(), kIOBlockStorageDriverStatisticsReadsKey));
        disk.writeOps = toUInt64(dictValue(stats.get(), kIOBlockStorageDriverStatisticsWritesKey));

        disks << disk;
    }

    return disks;
}

} // namespace system
} // namespace core
