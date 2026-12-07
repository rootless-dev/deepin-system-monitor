// SPDX-FileCopyrightText: 2015 - 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "osxwindow.h"

#include <Cocoa/Cocoa.h>

namespace OSX {

void HideWindowTitlebar(long winId)
{
    NSView *view = reinterpret_cast<NSView *>(winId);
    NSWindow* window = [view window];

    [window setStyleMask: [window styleMask] | NSFullSizeContentViewWindowMask | NSWindowTitleHidden];

    [window setTitlebarAppearsTransparent:YES];
    [window setMovableByWindowBackground:YES];

    // The native close/minimize/zoom buttons stay: DTitlebar draws no window
    // buttons outside X11 and reserves room for these on macOS. Hiding them did
    // not stick anyway, Qt shows them again when it updates the window flags.

    window.titleVisibility = NSWindowTitleHidden;
}

}
