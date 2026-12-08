// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CHAMELEON_MACBLUR_H
#define CHAMELEON_MACBLUR_H

class QWidget;

namespace chameleon {

// corner radius of blurred menus, shared by the effect view and the painted tint
constexpr double kMacMenuRadius = 12;

/**
 * macOS stand-in for the window blur the Deepin X11 platform gives menus.
 *
 * Makes the top-level widget's window translucent and, each time it is shown,
 * puts a native NSVisualEffectView (menu material, blurring what lies behind the
 * window, rounded corners) under Qt's content view. The style then paints the
 * menu background with partial alpha so the blur shows through.
 */
void enableMacMenuBlur(QWidget *window, double radius);

// True when the widget is a window set up by enableMacMenuBlur().
bool hasMacMenuBlur(const QWidget *window);

} // namespace chameleon

#endif // CHAMELEON_MACBLUR_H
