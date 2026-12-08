// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "netif.h"
#include "ddlog.h"
#include "wifi_info.h"

#include <QtGlobal>

#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_mib.h>
#include <net/if_types.h>
#include <sys/socket.h>
#include <sys/sysctl.h>

using namespace DDLog;

namespace {

QByteArray formatLinkAddress(const struct sockaddr_dl *sdl)
{
    if (!sdl || sdl->sdl_alen == 0)
        return {};
    const auto *mac = reinterpret_cast<const unsigned char *>(LLADDR(sdl));
    QByteArray buffer;
    for (int i = 0; i < sdl->sdl_alen; ++i) {
        if (i)
            buffer.append(':');
        buffer.append(QByteArray::number(mac[i], 16).rightJustified(2, '0'));
    }
    return buffer;
}

QByteArray connectionTypeName(uint8_t ifiType, const QByteArray &ifname)
{
    switch (ifiType) {
    case IFT_ETHER: return "Ethernet"; // Wi-Fi too, like ARPHRD_ETHER on Linux
    case IFT_LOOP: return "Local Loopback";
    case IFT_GIF: return "Generic Tunnel";
    case IFT_STF: return "6to4";
    case IFT_BRIDGE: return "Bridge";
    case IFT_PPP: return "PPP";
    case IFT_CELLULAR: return "Cellular";
    default: break;
    }
    if (ifname.startsWith("utun") || ifname.startsWith("ipsec"))
        return "Tunnel";
    return "Unknown";
}

} // namespace

namespace core {
namespace system {

bool readInterfaceCounters(unsigned int ifindex, quint64 &rxBytes, quint64 &txBytes)
{
    int mib[6] = {CTL_NET, PF_LINK, NETLINK_GENERIC, IFMIB_IFDATA, static_cast<int>(ifindex), IFDATA_GENERAL};
    struct ifmibdata data {};
    size_t len = sizeof(data);
    if (sysctl(mib, 6, &data, &len, nullptr, 0) != 0)
        return false;
    rxBytes = data.ifmd_data.ifi_ibytes;
    txBytes = data.ifmd_data.ifi_obytes;
    return true;
}

NetifInfo::NetifInfo() : d(new NetifInfoPrivate()) {}

NetifInfo::NetifInfo(const NetifInfo &other) : d(other.d) {}

NetifInfo &NetifInfo::operator=(const NetifInfo &rhs)
{
    if (this == &rhs)
        return *this;

    d = rhs.d;
    return *this;
}

NetifInfo::~NetifInfo() {}

void NetifInfo::set_recv_bps(qreal recv_bps) { d->recv_bps = recv_bps; }

void NetifInfo::set_sent_bps(qreal sent_bps) { d->sent_bps = sent_bps; }

void NetifInfo::updateLinkInfo(const struct ifaddrs *ifa)
{
    if (!ifa || !ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_LINK) {
        qCWarning(app) << "updateLinkInfo needs the AF_LINK entry of an interface";
        return;
    }

    const auto *sdl = reinterpret_cast<const struct sockaddr_dl *>(ifa->ifa_addr);
    const auto *data = static_cast<const struct if_data *>(ifa->ifa_data);

    d->ifname = ifa->ifa_name;
    d->index = sdl->sdl_index;
    d->flags = ifa->ifa_flags;
    d->hw_addr = formatLinkAddress(sdl);
    d->carrier = (ifa->ifa_flags & IFF_RUNNING) ? 1 : 0;
    d->oper_stat = d->carrier;

    if (data) {
        d->mtu = data->ifi_mtu;
        d->arp_type = data->ifi_type;
        d->conn_type = connectionTypeName(data->ifi_type, d->ifname);
        // ifi_baudrate is in bit/s; the UI expects Mbit/s like ethtool reports
        d->speed = static_cast<uint>(data->ifi_baudrate / 1000000);

        d->rx_packets = data->ifi_ipackets;
        d->rx_bytes = data->ifi_ibytes;
        d->rx_errors = data->ifi_ierrors;
        d->rx_dropped = data->ifi_iqdrops;
        d->tx_packets = data->ifi_opackets;
        d->tx_bytes = data->ifi_obytes;
        quint64 rx = 0, tx = 0;
        if (readInterfaceCounters(sdl->sdl_index, rx, tx)) {
            d->rx_bytes = rx;
            d->tx_bytes = tx;
        }
        d->tx_errors = data->ifi_oerrors;
        d->collisions = data->ifi_collisions;
    }

    updateWirelessInfo();
}

void NetifInfo::updateWirelessInfo()
{
    WifiInfo wifi;
    if (!readWifiInfo(d->ifname, wifi)) {
        d->isWireless = false;
        return;
    }

    d->isWireless = true;
    d->iw_info->essid = wifi.ssid;
    // Map RSSI to the 0-100 scale the UI expects (-100 dBm -> 0 %, -40 dBm -> 100 %),
    // the inverse of the mapping done in NetInfoModel.
    const int percent = qBound(0, static_cast<int>((wifi.rssi + 100) * 100 / 60), 100);
    d->iw_info->qual.qual = static_cast<uint8_t>(percent);
    d->iw_info->qual.level = percent;
    d->iw_info->qual.noise = wifi.noise;
    if (wifi.txRateMbps > 0)
        d->speed = static_cast<uint>(wifi.txRateMbps);
}

} // namespace system
} // namespace core
