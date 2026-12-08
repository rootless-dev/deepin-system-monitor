// Copyright (C) 2019 ~ 2021 Uniontech Software Technology Co.,Ltd.
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "net_info.h"
#include "netif.h"
#include "nettop_monitor.h"
#include "common/common.h"
#include "system/sys_info.h"
#include "ddlog.h"

#include <ifaddrs.h>
#include <net/if.h>
#include <string.h>

using namespace common::error;
using namespace DDLog;

namespace core {
namespace system {

NetInfo::NetInfo()
{
    qCDebug(app) << "NetInfo constructor";
}

NetInfo::~NetInfo()
{
    // qCDebug(app) << "NetInfo destructor";
}

qreal NetInfo::recvBps()
{
    return m_recvBps;
}

qreal NetInfo::sentBps()
{
    return m_sentBps;
}

qulonglong NetInfo::totalRecvBytes()
{
    return m_totalRecvBytes;
}

qulonglong NetInfo::totalSentBytes()
{
    return m_totalSentBytes;
}

void NetInfo::resdNetInfo()
{
    qCDebug(app) << "Reading network info...";
    // 时间间隔
    timevalList[kLastStat] = timevalList[kCurrentStat];
    timevalList[kCurrentStat] = SysInfo::instance()->uptime();

    bool b = false;

    auto statSum = QSharedPointer<struct net_stat>(new net_stat {});
    memset(statSum.data(), 0, sizeof(struct net_stat));
    strncpy(statSum->iface, "(sum)", 6);

    // macOS: sum the per-interface counters of getifaddrs() instead of /proc/net/dev.
    // Loopback is left out, as Activity Monitor does.
    struct ifaddrs *list = nullptr;
    if (getifaddrs(&list) != 0) {
        qCWarning(app) << "getifaddrs failed:" << strerror(errno);
        return;
    }
    for (struct ifaddrs *ifa = list; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_LINK || !ifa->ifa_data)
            continue;
        if (ifa->ifa_flags & IFF_LOOPBACK)
            continue;
        quint64 rx = 0, tx = 0;
        if (!readInterfaceCounters(if_nametoindex(ifa->ifa_name), rx, tx))
            continue;
        statSum->rx_bytes += rx;
        statSum->tx_bytes += tx;
        b = true;
    }
    freeifaddrs(list);

    // Without root, macOS reports 0 received bytes on every interface. Fall back to
    // the per-process sum from nettop: the traffic of every process seen since it
    // started, so "total received" covers less than the interface would since boot.
    if (statSum->rx_bytes == 0)
        statSum->rx_bytes = NettopMonitor::instance()->totalReceivedBytes();
    if (!b) {
        qCWarning(app) << "No network interface statistics found";
    }

    m_netStat[kLastStat] = m_netStat[kCurrentStat];
    m_netStat[kCurrentStat] = statSum;

    qulonglong prxb {}, ptxb{}, crxb {}, ctxb {};
    if (!m_netStat[kCurrentStat].isNull()) {
        crxb = m_netStat[kCurrentStat]->rx_bytes;
        ctxb = m_netStat[kCurrentStat]->tx_bytes;
    }
    if (!m_netStat[kLastStat].isNull()) {
        prxb = m_netStat[kLastStat]->rx_bytes;
        ptxb = m_netStat[kLastStat]->tx_bytes;
    }
    qCDebug(app) << "Current bytes: rx=" << crxb << "tx=" << ctxb;
    qCDebug(app) << "Previous bytes: rx=" << prxb << "tx=" << ptxb;
    if(m_netStat[kLastStat].isNull()){
        m_recvBps = 1;   // Bps
        m_sentBps = 1;
        qCDebug(app) << "First run, setting bps to 1";
        return ;
    }
    // receive increment between interval
    auto rxdiff = (crxb > prxb) ? (crxb - prxb) : 0;
    // transfer increment between interval
    auto txdiff = (ctxb > ptxb) ? (ctxb - ptxb) : 0;

    // 计算时间间隔
    timeval cur_time = timevalList[kCurrentStat];
    timeval prev_time = timevalList[kLastStat];
    auto ltime = prev_time.tv_sec + prev_time.tv_usec * 1. / 1000000;
    auto rtime = cur_time.tv_sec + cur_time.tv_usec * 1. / 1000000;
    auto interval = (rtime > ltime) ? (rtime - ltime) : 1;

    // 得出当前速度和总流量大小
    m_totalRecvBytes = crxb;
    m_totalSentBytes = ctxb;
    m_recvBps = rxdiff / interval;   // Bps
    m_sentBps = txdiff / interval;
    qCDebug(app) << "Calculated network IO: Recv=" << m_recvBps << "B/s, Sent=" << m_sentBps << "B/s";
}

} // namespace system
} // namespace core
