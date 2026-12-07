// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "nettop_monitor.h"
#include "ddlog.h"

#include <QCoreApplication>
#include <QMutexLocker>
#include <QProcess>

#include <errno.h>
#include <signal.h>

using namespace DDLog;

namespace {

// forget processes that exited, so a reused pid does not inherit their traffic
constexpr int kPruneEverySamples = 30;

} // namespace

namespace core {
namespace system {

NettopMonitor *NettopMonitor::instance()
{
    static NettopMonitor *monitor = new NettopMonitor();
    return monitor;
}

NettopMonitor::NettopMonitor(QObject *parent)
    : QObject(parent)
{
}

void NettopMonitor::start()
{
    if (m_proc)
        return;

    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &NettopMonitor::onReadyRead);
    connect(m_proc, &QProcess::errorOccurred, this, [](QProcess::ProcessError error) {
        qCWarning(app) << "nettop failed:" << error;
    });

    // Two quirks of nettop:
    // - writing to a pipe in endless mode it never flushes (nothing arrives, ever),
    //   so it runs under a pseudo-terminal through script(1);
    // - it keeps running when its reader dies, and macOS has no parent-death
    //   signal, so a small sh supervisor kills it when this app is gone (crash,
    //   kill -9) and passes on our terminate(). Closing the pty ends nettop.
    const QString supervisor = QStringLiteral(
        "/usr/bin/script -q /dev/null /usr/bin/nettop \"$@\" < /dev/null &\n"
        "n=$!\n"
        "trap 'kill $n 2>/dev/null; exit 0' TERM INT HUP\n"
        "while kill -0 $PPID 2>/dev/null && kill -0 $n 2>/dev/null; do sleep 1; done\n"
        "kill $n 2>/dev/null\n");

    // -P per process, -L 0 endless CSV, -d deltas after the first sample,
    // -x raw numbers, -n no name resolution, -t external no loopback
    m_proc->start(QStringLiteral("/bin/sh"),
                  {QStringLiteral("-c"), supervisor, QStringLiteral("nettop-supervisor"),
                   QStringLiteral("-P"), QStringLiteral("-L"), QStringLiteral("0"),
                   QStringLiteral("-s"), QStringLiteral("1"), QStringLiteral("-d"),
                   QStringLiteral("-x"), QStringLiteral("-n"),
                   QStringLiteral("-t"), QStringLiteral("external"),
                   QStringLiteral("-J"), QStringLiteral("bytes_in,bytes_out")});

    connect(qApp, &QCoreApplication::aboutToQuit, this, &NettopMonitor::stop);
}

void NettopMonitor::stop()
{
    if (!m_proc || m_proc->state() == QProcess::NotRunning)
        return;
    m_proc->terminate();
    if (!m_proc->waitForFinished(2000))
        m_proc->kill();
}

void NettopMonitor::onReadyRead()
{
    m_buffer += m_proc->readAllStandardOutput();
    int end;
    while ((end = m_buffer.indexOf('\n')) >= 0) {
        // the pty turns line endings into \r\n
        parseLine(m_buffer.left(end).trimmed());
        m_buffer.remove(0, end + 1);
    }
}

// "<name>.<pid>,<bytes_in>,<bytes_out>," — the name may contain dots;
// each sample starts with the ",bytes_in,bytes_out," header
void NettopMonitor::parseLine(const QByteArray &line)
{
    if (line.startsWith(',')) {
        if (++m_samples % kPruneEverySamples == 0) {
            QMutexLocker locker(&m_mutex);
            for (auto it = m_traffic.begin(); it != m_traffic.end();) {
                if (kill(it.key(), 0) != 0 && errno == ESRCH)
                    it = m_traffic.erase(it);
                else
                    ++it;
            }
        }
        return;
    }

    const QList<QByteArray> fields = line.split(',');
    if (fields.size() < 3)
        return;
    const QByteArray &process = fields[0];
    const int dot = process.lastIndexOf('.');
    if (dot < 0)
        return;

    bool okPid = false, okIn = false, okOut = false;
    const pid_t pid = static_cast<pid_t>(process.mid(dot + 1).toInt(&okPid));
    const quint64 rx = fields[1].toULongLong(&okIn);
    const quint64 tx = fields[2].toULongLong(&okOut);
    if (!okPid || !okIn || !okOut || (rx == 0 && tx == 0))
        return;

    QMutexLocker locker(&m_mutex);
    m_totalRx += rx;
    m_totalTx += tx;

    // The first sample holds what each process moved since it started. Counting
    // it per process would show as one huge burst in the process's rate, so the
    // per-process counters only take the deltas that follow.
    if (m_samples <= 1)
        return;
    Traffic &traffic = m_traffic[pid];
    traffic.rx += rx;
    traffic.tx += tx;
}

bool NettopMonitor::processTraffic(pid_t pid, quint64 &rxBytes, quint64 &txBytes) const
{
    QMutexLocker locker(&m_mutex);
    auto it = m_traffic.constFind(pid);
    if (it == m_traffic.constEnd())
        return false;
    rxBytes = it->rx;
    txBytes = it->tx;
    return true;
}

quint64 NettopMonitor::totalReceivedBytes() const
{
    QMutexLocker locker(&m_mutex);
    return m_totalRx;
}

quint64 NettopMonitor::totalSentBytes() const
{
    QMutexLocker locker(&m_mutex);
    return m_totalTx;
}

} // namespace system
} // namespace core
