// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "block_device.h"
#include "disk_stats.h"
#include "ddlog.h"

#include <QSharedData>

#include "system/sys_info.h"
#include "common/common.h"

using namespace DDLog;

/*
 * macOS: the counters come from IOKit (see disk_stats.cpp) instead of /proc/diskstats.
 * IOKit reports bytes and operations; sector counts are derived with SECTOR_SIZE so
 * the sector-based accessors keep their Linux meaning. macOS does not merge requests
 * the way the Linux block layer reports it, so the "merged" figures stay 0.
 */

namespace core {
namespace system {

BlockDevice::BlockDevice()
    : d(new BlockDevicePrivate())
{
}

BlockDevice::BlockDevice(const BlockDevice &other)
    : d(other.d)
{
}

BlockDevice &BlockDevice::operator=(const BlockDevice &rhs)
{
    if (this == &rhs)
        return *this;

    d = rhs.d;
    return *this;
}

BlockDevice::~BlockDevice()
{
}

void BlockDevice::setDeviceName(const QByteArray &deviceName)
{
    d->name = deviceName;
}

void BlockDevice::update(const DiskStat &stat)
{
    timevalList[0] = timevalList[1];
    timevalList[1] = SysInfo::instance()->uptime();

    const bool firstSample = (timevalList[0].tv_sec == 0 && timevalList[0].tv_usec == 0);
    const double ltime = timevalList[0].tv_sec + timevalList[0].tv_usec / 1000000.;
    const double rtime = timevalList[1].tv_sec + timevalList[1].tv_usec / 1000000.;
    const double interval = (rtime > ltime) ? (rtime - ltime) : 1.;

    const quint64 sectorsRead = stat.bytesRead / SECTOR_SIZE;
    const quint64 sectorsWritten = stat.bytesWritten / SECTOR_SIZE;

    const auto delta = [](quint64 cur, quint64 prev) -> quint64 {
        return cur > prev ? cur - prev : 0;
    };

    if (!firstSample) {
        d->read_speed = static_cast<quint64>(delta(stat.bytesRead, d->bytes_read) / interval);
        d->wirte_speed = static_cast<quint64>(delta(stat.bytesWritten, d->bytes_wrtn) / interval);
        d->r_ps = delta(stat.readOps, d->read_iss) / interval;
        d->w_ps = delta(stat.writeOps, d->write_com) / interval;
        d->rsec_ps = delta(sectorsRead, d->blk_read) / interval;
        d->wsec_ps = delta(sectorsWritten, d->blk_wrtn) / interval;
        d->tps = static_cast<quint64>(d->r_ps + d->w_ps);
    }

    d->name = stat.name;
    d->model = stat.model;
    d->capacity = stat.size;
    d->bytes_read = stat.bytesRead;
    d->bytes_wrtn = stat.bytesWritten;
    d->blk_read = sectorsRead;
    d->blk_wrtn = sectorsWritten;
    d->read_iss = stat.readOps;
    d->write_com = stat.writeOps;
}

} // namespace system
} // namespace core
