// Copyright (C) 2019 ~ 2021 Uniontech Software Technology Co.,Ltd.
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "diskio_info.h"
#include "ddlog.h"
#include "common/common.h"
#include "system/sys_info.h"
#include "system/disk_stats.h"

using namespace DDLog;

namespace core {
namespace system {

DiskIOInfo::DiskIOInfo()
{
    qCDebug(app) << "DiskIOInfo constructor";
}

DiskIOInfo::~DiskIOInfo()
{
    // qCDebug(app) << "DiskIOInfo destructor";
}

qreal DiskIOInfo::diskIoReadBps()
{
    return m_readBps;
}

qreal DiskIOInfo::diskIoWriteBps()
{
    return m_writeBps;
}

// macOS: whole physical disks from IOKit (see disk_stats.cpp) instead of /proc/diskstats.
void DiskIOInfo::readDiskIOStats()
{
    timevalList[kLastStat] = timevalList[kCurrentStat];
    m_diskIoStatMap[kLastStat] = m_diskIoStatMap[kCurrentStat];
    m_diskIoStatMap[kCurrentStat].clear();
    timevalList[kCurrentStat] = SysInfo::instance()->uptime();

    for (const DiskStat &disk : readDiskStats()) {
        auto stat = std::make_shared<disk_io_stat>();
        stat->read_ios = disk.readOps;
        stat->read_sectors = disk.bytesRead / SECTOR_SIZE;
        stat->write_ios = disk.writeOps;
        stat->write_sectors = disk.bytesWritten / SECTOR_SIZE;
        stat->discard_ios = 0;
        stat->discard_sectors = 0;
        m_diskIoStatMap[kCurrentStat][QString::fromLatin1(disk.name)] = stat;
    }
}

void DiskIOInfo::calDiskIoStates()
{
    qCDebug(app) << "Calculating disk IO states...";
    qulonglong cur_read_sectors = 0;
    qulonglong cur_write_sectors = 0;
    qulonglong cur_discard_sectors = 0;
    timeval cur_time = timevalList[kCurrentStat];;

    qulonglong prev_read_sectors = 0;
    qulonglong prev_write_sectors = 0;
    qulonglong prev_discard_sectors = 0;
    timeval prev_time = timevalList[kLastStat];

    for (auto iter = m_diskIoStatMap[kCurrentStat].begin(); iter != m_diskIoStatMap[kCurrentStat].end(); iter++) {
        auto disk_io_iter = iter.value();
        if (disk_io_iter) {
            cur_read_sectors += disk_io_iter->read_sectors;
            cur_write_sectors += disk_io_iter->write_sectors;
            cur_discard_sectors += disk_io_iter->discard_sectors;
        }
    }

    for (auto iter = m_diskIoStatMap[kLastStat].begin(); iter != m_diskIoStatMap[kLastStat].end(); iter++) {
        auto disk_io_iter = iter.value();
        if (disk_io_iter) {
            prev_read_sectors += disk_io_iter->read_sectors;
            prev_write_sectors += disk_io_iter->write_sectors;
            prev_discard_sectors += disk_io_iter->discard_sectors;
        }
    }

    qCDebug(app) << "Current sectors: read=" << cur_read_sectors << "write=" << cur_write_sectors;
    qCDebug(app) << "Previous sectors: read=" << prev_read_sectors << "write=" << prev_write_sectors;

    // read increment between interval
    auto rdiff = (cur_read_sectors > prev_read_sectors) ? (cur_read_sectors - prev_read_sectors) : 0;
    // write increment between interval
    auto wdiff = (cur_write_sectors > prev_write_sectors) ? (cur_write_sectors - prev_write_sectors) : 0;
    // discarded increment between interval
    auto ddiff = (cur_discard_sectors > prev_discard_sectors) ? (cur_discard_sectors - prev_discard_sectors) : 0;

    // calculate actual size
    auto rsize = rdiff * SECTOR_SIZE;
    auto wsize = (wdiff + ddiff) * SECTOR_SIZE;

    auto ltime = prev_time.tv_sec + prev_time.tv_usec * 1. / 1000000;
    auto rtime = cur_time.tv_sec + cur_time.tv_usec * 1. / 1000000;
    auto interval = (rtime > ltime) ? (rtime - ltime) : 1;

    m_readBps = rsize / interval;
    m_writeBps = wsize / interval;
    qCDebug(app) << "Calculated disk IO: Read=" << m_readBps << "B/s, Write=" << m_writeBps << "B/s";
}

void DiskIOInfo::update()
{
    qCDebug(app) << "Updating DiskIOInfo...";
    readDiskIOStats();

    calDiskIoStates();
    qCDebug(app) << "DiskIOInfo update finished.";
}

} // namespace system
} // namespace core
