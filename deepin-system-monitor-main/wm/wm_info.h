// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef WM_INFO_H
#define WM_INFO_H

#include <QPoint>
#include <QRect>

#include <sys/types.h>

#include <cstdint>
#include <list>
#include <memory>

namespace core {
namespace wm {

using WMWId = uint32_t; // CGWindowID

struct wm_window_area_t {
    WMWId wid;
    pid_t pid;
    QRect rect; // global coordinates, in points (same space as Qt's global coordinates)
};
using WMWindowArea = std::unique_ptr<struct wm_window_area_t>;

/**
 * On-screen windows, for the "click a window to end its application" mode.
 *
 * macOS: read from CGWindowListCopyWindowInfo() instead of the X11 window tree.
 * Only ordinary windows (layer 0) are considered: menu bar, Dock and overlays
 * live in higher layers.
 */
class WMInfo
{
public:
    WMInfo();
    ~WMInfo();

    // windows containing pos, front-most first
    std::list<WMWindowArea> selectWindow(const QPoint &pos) const;
    // 0 grabs the whole screen with QScreen::grabWindow()
    WMWId getRootWindow() const;
    // windows stacked above wid that overlap area
    std::list<WMWindowArea> getHoveredByWindowList(WMWId wid, QRect &area) const;
    bool isCursorHoveringDocks(const QPoint &pos) const;

private:
    std::list<WMWindowArea> windowsFrontToBack() const;
};

} // namespace wm
} // namespace core

#endif // WM_INFO_H
