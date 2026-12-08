// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DISK_STATS_H
#define DISK_STATS_H

#include <QByteArray>
#include <QList>
#include <QString>

namespace core {
namespace system {

// Cumulative counters of one physical disk, since boot.
struct DiskStat {
    QByteArray name;        // BSD name, e.g. "disk0"
    QString model;          // e.g. "APPLE SSD AP0512Z"
    quint64 size {0};       // bytes
    quint64 bytesRead {0};
    quint64 bytesWritten {0};
    quint64 readOps {0};
    quint64 writeOps {0};
};

/**
 * Reads the statistics of every physical disk from IOKit (IOBlockStorageDriver).
 * Disk images and other virtual devices are left out, like loop devices on Linux.
 */
QList<DiskStat> readDiskStats();

} // namespace system
} // namespace core

#endif // DISK_STATS_H
