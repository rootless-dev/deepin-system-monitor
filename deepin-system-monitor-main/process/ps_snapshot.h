// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PS_SNAPSHOT_H
#define PS_SNAPSHOT_H

#include <QHash>
#include <QMutex>

#include <sys/types.h>

namespace core {
namespace process {

/**
 * CPU time and memory of every process, read through /bin/ps.
 *
 * Without root, macOS refuses proc_pidinfo()/proc_pid_rusage() for processes of
 * other users (root daemons included). /bin/ps is setuid root and reports them,
 * so the numbers are the ones any local user can already see. The snapshot is
 * taken once per process scan; Process falls back to it when the direct calls
 * fail.
 *
 * Limits for those processes: memory is the resident size (not the physical
 * footprint used for the user's own processes), and there is no thread count or
 * disk I/O.
 */
class PsSnapshot
{
public:
    struct Entry {
        unsigned long long rssKb {0};
        unsigned long long vszKb {0};
        unsigned long long cpuTicks {0}; // user + system, in clock ticks (HZ)
    };

    static PsSnapshot *instance();

    void refresh();
    bool lookup(pid_t pid, Entry &entry) const;

private:
    PsSnapshot() = default;

    QHash<pid_t, Entry> m_entries;
    mutable QMutex m_mutex;
};

} // namespace process
} // namespace core

#endif // PS_SNAPSHOT_H
