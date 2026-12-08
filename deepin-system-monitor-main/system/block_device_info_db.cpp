// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "block_device_info_db.h"
#include "block_device.h"
#include "disk_stats.h"
#include "ddlog.h"

#include <QReadLocker>
#include <QWriteLocker>

using namespace DDLog;

namespace core {
namespace system {

BlockDeviceInfoDB::BlockDeviceInfoDB()
    : m_deviceList {}
{
    qCDebug(app) << "BlockDeviceInfoDB constructor";
}

BlockDeviceInfoDB::~BlockDeviceInfoDB()
{
}

/**
 * Keeps one BlockDevice per physical disk reported by IOKit, in a stable order,
 * so each device keeps its previous sample to compute rates from.
 */
void BlockDeviceInfoDB::readDiskInfo()
{
    const QList<DiskStat> stats = readDiskStats();

    QList<BlockDevice> updated;
    for (const DiskStat &stat : stats) {
        if (stat.size == 0)
            continue;

        BlockDevice device;
        for (const BlockDevice &existing : m_deviceList) {
            if (existing.deviceName() == stat.name) {
                device = existing;
                break;
            }
        }
        device.update(stat);
        updated << device;
    }

    m_deviceList = updated;
}

void BlockDeviceInfoDB::update()
{
    QWriteLocker lock(&m_rwlock);
    readDiskInfo();
}

}   // namespace system
}   // namespace core
