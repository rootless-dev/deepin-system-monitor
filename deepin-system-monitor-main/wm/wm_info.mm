// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "wm_info.h"

#include <QGuiApplication>
#include <QScreen>

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>

namespace core {
namespace wm {

WMInfo::WMInfo() = default;

WMInfo::~WMInfo() = default;

std::list<WMWindowArea> WMInfo::windowsFrontToBack() const
{
    std::list<WMWindowArea> windows;

    @autoreleasepool {
        CFArrayRef list = CGWindowListCopyWindowInfo(
            kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
        if (!list)
            return windows;

        NSArray *infos = CFBridgingRelease(list);
        for (NSDictionary *info in infos) {
            if ([info[(id)kCGWindowLayer] intValue] != 0)
                continue;

            CGRect bounds;
            if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)info[(id)kCGWindowBounds], &bounds))
                continue;
            if (bounds.size.width <= 1 || bounds.size.height <= 1)
                continue;

            WMWindowArea area(new wm_window_area_t());
            area->wid = [info[(id)kCGWindowNumber] unsignedIntValue];
            area->pid = [info[(id)kCGWindowOwnerPID] intValue];
            area->rect = QRect(static_cast<int>(bounds.origin.x), static_cast<int>(bounds.origin.y),
                               static_cast<int>(bounds.size.width), static_cast<int>(bounds.size.height));
            windows.push_back(std::move(area));
        }
    }

    return windows;
}

std::list<WMWindowArea> WMInfo::selectWindow(const QPoint &pos) const
{
    std::list<WMWindowArea> selected;
    for (auto &window : windowsFrontToBack()) {
        if (window->rect.contains(pos))
            selected.push_back(std::move(window));
    }
    return selected;
}

WMWId WMInfo::getRootWindow() const
{
    return 0;
}

std::list<WMWindowArea> WMInfo::getHoveredByWindowList(WMWId wid, QRect &area) const
{
    std::list<WMWindowArea> above;
    for (auto &window : windowsFrontToBack()) {
        if (window->wid == wid)
            break; // everything after this one is below it
        if (window->rect.intersects(area))
            above.push_back(std::move(window));
    }
    return above;
}

bool WMInfo::isCursorHoveringDocks(const QPoint &pos) const
{
    // The Dock (and the menu bar) are what a screen's available geometry leaves out.
    for (QScreen *screen : QGuiApplication::screens()) {
        if (screen->geometry().contains(pos))
            return !screen->availableGeometry().contains(pos);
    }
    return false;
}

} // namespace wm
} // namespace core
