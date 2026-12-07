// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ps_snapshot.h"
#include "ddlog.h"

#include "common/common.h"

#include <QMutexLocker>
#include <QProcess>

using namespace DDLog;
using common::init::HZ; // clock ticks per second, set at startup

namespace {

// ps prints cumulative CPU time as [[dd-]hh:]mm:ss.cc; macOS uses minutes:seconds.centiseconds
// (e.g. "1027:40.59"). Returns clock ticks (HZ, 100/s).
bool parseCpuTime(const QByteArray &text, unsigned long long &ticks)
{
    QByteArray rest = text;
    unsigned long long days = 0;
    const int dash = rest.indexOf('-');
    if (dash >= 0) {
        bool ok = false;
        days = rest.left(dash).toULongLong(&ok);
        if (!ok)
            return false;
        rest = rest.mid(dash + 1);
    }

    const QList<QByteArray> parts = rest.split(':');
    double seconds = 0;
    for (int i = 0; i < parts.size(); ++i) {
        bool ok = false;
        const double value = parts[i].toDouble(&ok);
        if (!ok)
            return false;
        seconds = seconds * 60 + value;
    }
    seconds += days * 86400.0;
    ticks = static_cast<unsigned long long>(seconds * HZ + 0.5);
    return true;
}

} // namespace

namespace core {
namespace process {

PsSnapshot *PsSnapshot::instance()
{
    static PsSnapshot snapshot;
    return &snapshot;
}

void PsSnapshot::refresh()
{
    QProcess ps;
    ps.start(QStringLiteral("/bin/ps"), {QStringLiteral("-A"), QStringLiteral("-o"), QStringLiteral("pid=,rss=,vsz=,time=")});
    if (!ps.waitForFinished(3000) || ps.exitCode() != 0) {
        qCWarning(app) << "ps failed:" << ps.errorString();
        ps.kill();
        return;
    }

    QHash<pid_t, Entry> entries;
    const QList<QByteArray> lines = ps.readAllStandardOutput().split('\n');
    for (const QByteArray &line : lines) {
        const QList<QByteArray> fields = line.simplified().split(' ');
        if (fields.size() < 4)
            continue;

        bool okPid = false, okRss = false, okVsz = false;
        const pid_t pid = static_cast<pid_t>(fields[0].toInt(&okPid));
        Entry entry;
        entry.rssKb = fields[1].toULongLong(&okRss);
        entry.vszKb = fields[2].toULongLong(&okVsz);
        if (okPid && okRss && okVsz && parseCpuTime(fields[3], entry.cpuTicks))
            entries.insert(pid, entry);
    }

    QMutexLocker locker(&m_mutex);
    m_entries.swap(entries);
}

bool PsSnapshot::lookup(pid_t pid, Entry &entry) const
{
    QMutexLocker locker(&m_mutex);
    auto it = m_entries.constFind(pid);
    if (it == m_entries.constEnd())
        return false;
    entry = *it;
    return true;
}

} // namespace process
} // namespace core
