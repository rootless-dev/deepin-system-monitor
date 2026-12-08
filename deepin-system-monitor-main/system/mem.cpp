// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mem.h"
#include "private/mem_p.h"
#include "common/common.h"
#include "ddlog.h"

#include <errno.h>
#include <string.h>
#include <sys/sysctl.h>
#include <mach/mach.h>

using namespace common::error;
using namespace common::alloc;
using namespace DDLog;

namespace core {
namespace system {

MemInfo::MemInfo()
    : d(new MemInfoPrivate())
{
    qCDebug(app) << "MemInfo constructor";
}

MemInfo::MemInfo(const MemInfo &other)
    : d(other.d)
{
    qCDebug(app) << "MemInfo copy constructor";
}

MemInfo &MemInfo::operator=(const MemInfo &rhs)
{
    qCDebug(app) << "MemInfo assignment operator";
    if (this == &rhs)
        return *this;

    d = rhs.d;
    return *this;
}

MemInfo::~MemInfo()
{
    // qCDebug(app) << "MemInfo destructor";
}

qulonglong MemInfo::memTotal() const
{
    return d->mem_total_kb;
}

qulonglong MemInfo::memAvailable() const
{
    return d->mem_avail_kb;
}

qulonglong MemInfo::buffers() const
{
    return d->buffers_kb;
}

qulonglong MemInfo::cached() const
{
    return d->cached_kb;
}

qulonglong MemInfo::active() const
{
    return d->active_kb;
}

qulonglong MemInfo::inactive() const
{
    return d->inactive_kb;
}

qulonglong MemInfo::swapTotal() const
{
    return d->swap_total_kb;
}

qulonglong MemInfo::swapFree() const
{
    return d->swap_free_kb;
}

qulonglong MemInfo::swapCached() const
{
    return d->swap_cached_kb;
}

qulonglong MemInfo::shmem() const
{
    return d->shmem_kb;
}

qulonglong MemInfo::slab() const
{
    return d->slab_kb;
}

qulonglong MemInfo::dirty() const
{
    return d->dirty_kb;
}

qulonglong MemInfo::mapped() const
{
    return d->mapped_kb;
}

/**
 * macOS has no /proc/meminfo. Read the Mach VM statistics instead and fill the
 * Linux-shaped fields the UI consumes. "Used" follows Activity Monitor:
 * app memory (anonymous minus purgeable) + wired + compressed, and
 * available = total - used. Linux-only fields (buffers, shmem, slab, dirty,
 * mapped, swap cached) have no macOS counterpart and stay 0.
 */
void MemInfo::readMemInfo()
{
    uint64_t memsize = 0;
    size_t len = sizeof(memsize);
    if (sysctlbyname("hw.memsize", &memsize, &len, nullptr, 0) != 0) {
        qCWarning(app) << "Failed to read hw.memsize:" << strerror(errno);
        return;
    }

    vm_size_t pageSize = 0;
    host_page_size(mach_host_self(), &pageSize);

    vm_statistics64_data_t vm {};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64,
                          reinterpret_cast<host_info64_t>(&vm), &count) != KERN_SUCCESS) {
        qCWarning(app) << "host_statistics64(HOST_VM_INFO64) failed";
        return;
    }

    const auto kb = [pageSize](uint64_t pages) -> unsigned long long {
        return pages * pageSize / 1024;
    };

    const uint64_t appPages = vm.internal_page_count > vm.purgeable_count
                                  ? vm.internal_page_count - vm.purgeable_count
                                  : 0;
    const unsigned long long usedKb = kb(appPages + vm.wire_count + vm.compressor_page_count);

    d->mem_total_kb = memsize / 1024;
    d->mem_avail_kb = d->mem_total_kb > usedKb ? d->mem_total_kb - usedKb : 0;
    d->mem_free_kb = kb(vm.free_count + vm.speculative_count);
    d->cached_kb = kb(vm.external_page_count + vm.purgeable_count);
    d->active_kb = kb(vm.active_count);
    d->inactive_kb = kb(vm.inactive_count);

    xsw_usage swap {};
    len = sizeof(swap);
    if (sysctlbyname("vm.swapusage", &swap, &len, nullptr, 0) == 0) {
        d->swap_total_kb = swap.xsu_total / 1024;
        d->swap_free_kb = swap.xsu_avail / 1024;
    } else {
        qCWarning(app) << "Failed to read vm.swapusage:" << strerror(errno);
    }
}

} // namespace system
} // namespace core
