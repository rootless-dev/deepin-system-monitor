// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GPU_INFO_H
#define GPU_INFO_H

#include <QElapsedTimer>
#include <QHash>
#include <QMutex>
#include <QString>

#include <sys/types.h>

namespace core {
namespace system {

/**
 * GPU usage from IOKit, without privileges (macOS).
 *
 * - the accelerator's PerformanceStatistics: device, renderer and tiler
 *   utilization in percent, GPU memory in use and allocated;
 * - its user clients' AppUsage: accumulated GPU time per process, from which
 *   each process's share of the GPU over the last interval is derived, the way
 *   Activity Monitor shows it.
 *
 * Updated by the system monitor thread; read from the GUI thread.
 */
class GpuInfo
{
public:
    void update();

    bool isAvailable() const;
    QString model() const;
    int coreCount() const;

    int deviceUtilization() const;   // percent
    int rendererUtilization() const; // percent
    int tilerUtilization() const;    // percent
    quint64 memoryInUse() const;     // bytes
    quint64 memoryAllocated() const; // bytes

    // share of the GPU used by the process over the last interval, in percent
    qreal processUsage(pid_t pid) const;

private:
    void readProcessTimes(unsigned int accelerator);

    mutable QMutex m_mutex;
    bool m_available {false};
    QString m_model;
    int m_coreCount {0};
    int m_device {0};
    int m_renderer {0};
    int m_tiler {0};
    quint64 m_memInUse {0};
    quint64 m_memAllocated {0};

    QHash<pid_t, quint64> m_gpuTimeNs; // accumulated GPU time at the last sample
    QHash<pid_t, qreal> m_usage;
    QElapsedTimer m_clock;
};

} // namespace system
} // namespace core

#endif // GPU_INFO_H
