// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef NETTOP_MONITOR_H
#define NETTOP_MONITOR_H

#include <QHash>
#include <QMutex>
#include <QObject>

#include <sys/types.h>

class QProcess;

namespace core {
namespace system {

/**
 * Network traffic per process, from a long-running `nettop` child.
 *
 * macOS reports 0 received bytes in the interface counters to processes without
 * root, and per-process attribution by packet capture needs BPF access. nettop
 * (NetworkStatistics) reports both directions per process without privileges,
 * for the processes of every user. Loopback traffic is left out (-t external).
 *
 * Lives on the GUI thread (QProcess needs an event loop); the accessors are
 * thread-safe and read by the system monitor thread.
 */
class NettopMonitor : public QObject
{
    Q_OBJECT

public:
    static NettopMonitor *instance();

    void start();
    void stop();

    // bytes since the process started (first sample) plus everything seen since
    bool processTraffic(pid_t pid, quint64 &rxBytes, quint64 &txBytes) const;
    // sum over every process seen, including those that already exited
    quint64 totalReceivedBytes() const;
    quint64 totalSentBytes() const;

private:
    explicit NettopMonitor(QObject *parent = nullptr);
    void onReadyRead();
    void parseLine(const QByteArray &line);

    struct Traffic {
        quint64 rx {0};
        quint64 tx {0};
    };

    QProcess *m_proc {nullptr};
    QByteArray m_buffer;
    // the first sample of a process is its total since it started; later ones are deltas
    QHash<pid_t, Traffic> m_traffic;
    quint64 m_totalRx {0};
    quint64 m_totalTx {0};
    mutable QMutex m_mutex;
};

} // namespace system
} // namespace core

#endif // NETTOP_MONITOR_H
