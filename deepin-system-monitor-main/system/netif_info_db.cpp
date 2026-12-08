// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "netif_info_db.h"
#include "ddlog.h"

#include "common/thread_manager.h"
#include "netif_monitor_thread.h"
#include "system/sys_info.h"

#include <QSet>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <netinet/in.h>

#include <memory>

using namespace common::core;
using namespace DDLog;

namespace {

// Linux rtnetlink scope values, which the UI prints as they are
constexpr int kScopeUniverse = 0;
constexpr int kScopeLink = 253;
constexpr int kScopeHost = 254;

QByteArray addrText(const struct sockaddr *sa)
{
    if (!sa)
        return {};
    char buf[INET6_ADDRSTRLEN + 1] {};
    if (sa->sa_family == AF_INET)
        inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(sa)->sin_addr, buf, sizeof(buf));
    else if (sa->sa_family == AF_INET6)
        inet_ntop(AF_INET6, &reinterpret_cast<const sockaddr_in6 *>(sa)->sin6_addr, buf, sizeof(buf));
    return QByteArray(buf);
}

int prefixLength(const struct sockaddr *mask)
{
    if (!mask || mask->sa_family != AF_INET6)
        return 0;
    const auto &bytes = reinterpret_cast<const sockaddr_in6 *>(mask)->sin6_addr.s6_addr;
    int len = 0;
    for (int i = 0; i < 16; ++i)
        len += __builtin_popcount(bytes[i]);
    return len;
}

bool isLinkLocal6(const struct sockaddr *sa)
{
    return sa && sa->sa_family == AF_INET6
           && IN6_IS_ADDR_LINKLOCAL(&reinterpret_cast<const sockaddr_in6 *>(sa)->sin6_addr);
}

} // namespace

namespace core {
namespace system {

NetifInfoDB::NetifInfoDB()
{
    qCDebug(app) << "NetifInfoDB constructor";
}

void NetifInfoDB::update_addr(const struct ifaddrs *list)
{
    m_addrIpv4DB.clear();
    m_addrIpv6DB.clear();

    for (const struct ifaddrs *ifa = list; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr)
            continue;
        const int ifindex = static_cast<int>(if_nametoindex(ifa->ifa_name));

        if (ifa->ifa_addr->sa_family == AF_INET) {
            auto ip4net = std::make_shared<struct inet_addr4_t>();
            ip4net->family = AF_INET;
            ip4net->addr = addrText(ifa->ifa_addr);
            ip4net->mask = addrText(ifa->ifa_netmask);
            if (ifa->ifa_flags & IFF_BROADCAST)
                ip4net->bcast = addrText(ifa->ifa_broadaddr);
            m_addrIpv4DB.insert(ifindex, ip4net);
        } else if (ifa->ifa_addr->sa_family == AF_INET6) {
            auto ip6net = std::make_shared<struct inet_addr6_t>();
            ip6net->family = AF_INET6;
            ip6net->addr = addrText(ifa->ifa_addr);
            ip6net->prefixlen = prefixLength(ifa->ifa_netmask);
            if (ifa->ifa_flags & IFF_LOOPBACK)
                ip6net->scope = kScopeHost;
            else if (isLinkLocal6(ifa->ifa_addr))
                ip6net->scope = kScopeLink;
            else
                ip6net->scope = kScopeUniverse;
            m_addrIpv6DB.insert(ifindex, ip6net);
        }
    }
}

/**
 * macOS has many interfaces nobody would call a network card (utun*, awdl0, llw0,
 * anpi*, gif0, stf0, ...). Show an interface when it is up, is not the loopback,
 * and carries an IPv4 address or a routable IPv6 address.
 */
void NetifInfoDB::update_netif_info(const struct ifaddrs *list)
{
    QSet<QByteArray> withAddress;
    for (const struct ifaddrs *ifa = list; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr)
            continue;
        if (ifa->ifa_addr->sa_family == AF_INET
            || (ifa->ifa_addr->sa_family == AF_INET6 && !isLinkLocal6(ifa->ifa_addr)))
            withAddress.insert(QByteArray(ifa->ifa_name));
    }

    QMap<QByteArray, NetifInfoPtr> old_infoDB = m_infoDB;

    timevalList[kLastStat] = timevalList[kCurrentStat];
    timevalList[kCurrentStat] = SysInfo::instance()->uptime();

    m_infoDB.clear();
    for (const struct ifaddrs *ifa = list; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_LINK)
            continue;
        if ((ifa->ifa_flags & IFF_LOOPBACK) || !(ifa->ifa_flags & IFF_UP))
            continue;
        if (!withAddress.contains(QByteArray(ifa->ifa_name)))
            continue;

        NetifInfoPtr item = std::make_shared<NetifInfo>();
        item->updateLinkInfo(ifa);
        item->updateAddr4Info(m_addrIpv4DB.values(item->index()));
        item->updateAddr6Info(m_addrIpv6DB.values(item->index()));

        // Keyed by MAC address like on Linux; tunnels have none, so fall back to the name.
        const QByteArray key = item->linkAddress().isEmpty() ? item->ifname() : item->linkAddress();

        if (old_infoDB.contains(key)) {
            auto old_item = old_infoDB.value(key);
            auto rxdiff = (item->rxBytes() > old_item->rxBytes()) ? (item->rxBytes() - old_item->rxBytes()) : 0;
            auto txdiff = (item->txBytes() > old_item->txBytes()) ? (item->txBytes() - old_item->txBytes()) : 0;

            timeval cur_time = timevalList[kCurrentStat];
            timeval prev_time = timevalList[kLastStat];

            auto ltime = prev_time.tv_sec + prev_time.tv_usec * 1. / 1000000;
            auto rtime = cur_time.tv_sec + cur_time.tv_usec * 1. / 1000000;
            auto interval = (rtime > ltime) ? (rtime - ltime) : 1;
            item->set_recv_bps(rxdiff / interval);   // Bps
            item->set_sent_bps(txdiff / interval);
        }

        m_infoDB.insert(key, item);
    }
}

void NetifInfoDB::update()
{
    struct ifaddrs *list = nullptr;
    if (getifaddrs(&list) != 0) {
        qCWarning(app) << "getifaddrs failed:" << strerror(errno);
        return;
    }
    update_addr(list);
    update_netif_info(list);
    freeifaddrs(list);
}

} // namespace system
} // namespace core
