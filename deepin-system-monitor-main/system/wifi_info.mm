// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "wifi_info.h"

#import <CoreWLAN/CoreWLAN.h>

namespace core {
namespace system {

bool readWifiInfo(const QByteArray &ifname, WifiInfo &info)
{
    @autoreleasepool {
        NSString *name = [NSString stringWithUTF8String:ifname.constData()];
        if (![[CWWiFiClient interfaceNames] containsObject:name])
            return false;

        CWInterface *iface = [[CWWiFiClient sharedWiFiClient] interfaceWithName:name];
        if (!iface)
            return false;

        NSString *ssid = iface.ssid;
        info.ssid = ssid ? QByteArray(ssid.UTF8String) : QByteArray();
        info.rssi = static_cast<int>(iface.rssiValue);
        info.noise = static_cast<int>(iface.noiseMeasurement);
        info.txRateMbps = iface.transmitRate;
        return true;
    }
}

} // namespace system
} // namespace core
