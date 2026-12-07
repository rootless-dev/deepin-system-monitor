// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef WIFI_INFO_H
#define WIFI_INFO_H

#include <QByteArray>

namespace core {
namespace system {

struct WifiInfo {
    QByteArray ssid;         // empty unless the app is authorized for Location Services
    int rssi {0};            // dBm
    int noise {0};           // dBm
    double txRateMbps {0};   // current transmit rate
};

/**
 * Reads the state of a Wi-Fi interface through CoreWLAN.
 * Returns false when ifname is not a Wi-Fi interface.
 */
bool readWifiInfo(const QByteArray &ifname, WifiInfo &info);

} // namespace system
} // namespace core

#endif // WIFI_INFO_H
