// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "macblur.h"

#include <QEvent>
#include <QObject>
#include <QVariant>
#include <QWidget>

#import <AppKit/AppKit.h>

namespace {

constexpr const char *kBlurProperty = "_d_chameleon_mac_blur_radius";
NSString *const kEffectViewId = @"chameleon-blur";

NSImage *roundedMask(CGFloat radius)
{
    const CGFloat edge = radius * 2 + 1;
    NSImage *image = [NSImage imageWithSize:NSMakeSize(edge, edge)
                                    flipped:NO
                             drawingHandler:^BOOL(NSRect rect) {
                                 [[NSColor blackColor] setFill];
                                 [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:radius yRadius:radius] fill];
                                 return YES;
                             }];
    // stretch the middle, keep the corners
    image.capInsets = NSEdgeInsetsMake(radius, radius, radius, radius);
    image.resizingMode = NSImageResizingModeStretch;
    return image;
}

// Puts the effect view under Qt's content view, once per native window.
void installEffectView(QWidget *widget, CGFloat radius)
{
    NSView *qtView = (__bridge NSView *)reinterpret_cast<void *>(widget->winId());
    NSWindow *window = qtView.window;
    if (!window)
        return;

    NSView *frame = window.contentView.superview ?: window.contentView;
    for (NSView *sub in frame.subviews) {
        if ([sub.identifier isEqualToString:kEffectViewId])
            return;
    }

    window.opaque = NO;
    window.backgroundColor = NSColor.clearColor;
    window.hasShadow = YES;

    NSVisualEffectView *effect = [[NSVisualEffectView alloc] initWithFrame:frame.bounds];
    effect.identifier = kEffectViewId;
    effect.material = NSVisualEffectMaterialMenu;
    effect.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    effect.state = NSVisualEffectStateActive;
    effect.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    effect.maskImage = roundedMask(radius);
    [frame addSubview:effect positioned:NSWindowBelow relativeTo:window.contentView];

    // the shadow follows the window's alpha, which changed
    [window invalidateShadow];
}

class MenuBlurFilter : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show) {
            auto *widget = static_cast<QWidget *>(watched);
            installEffectView(widget, widget->property(kBlurProperty).toDouble());
        }
        return false;
    }
};

MenuBlurFilter *filter()
{
    static MenuBlurFilter *instance = new MenuBlurFilter();
    return instance;
}

} // namespace

namespace chameleon {

void enableMacMenuBlur(QWidget *window, double radius)
{
    if (!window || !window->isWindow() || hasMacMenuBlur(window))
        return;

    // A native window that already exists ignores WA_TranslucentBackground:
    // destroy it so the next show creates a transparent one.
    if (window->testAttribute(Qt::WA_WState_Created) && !window->isVisible()) {
        class Destroyer : public QWidget
        {
        public:
            using QWidget::destroy;
        };
        reinterpret_cast<Destroyer *>(window)->destroy(true, false);
    }

    window->setAttribute(Qt::WA_TranslucentBackground);
    window->setProperty(kBlurProperty, radius);
    window->installEventFilter(filter());
}

bool hasMacMenuBlur(const QWidget *window)
{
    return window && window->property(kBlurProperty).isValid();
}

} // namespace chameleon
