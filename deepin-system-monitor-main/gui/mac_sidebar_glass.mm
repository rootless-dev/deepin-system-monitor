// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mac_sidebar_glass.h"

#include <DGuiApplicationHelper>
#include <DPalette>

#include <QEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QRegion>
#include <QWidget>

#import <AppKit/AppKit.h>

DGUI_USE_NAMESPACE

MacSidebarGlass::MacSidebarGlass(QWidget *window, QWidget *solid, QWidget *page, QWidget *rightPanel)
    : QObject(window)
    , m_window(window)
    , m_solid(solid)
    , m_page(page)
    , m_rightPanel(rightPanel)
{
    // WA_TranslucentBackground only gives the backing store an alpha channel when
    // the native window is created after it is set; without one, the dirty regions
    // are not cleared and every repaint of the glass column stacks on the previous.
    // DMainWindow already created the native window (to hide the titlebar), so
    // recreate it.
    if (window->testAttribute(Qt::WA_WState_Created) && !window->isVisible()) {
        class Destroyer : public QWidget
        {
        public:
            using QWidget::destroy;
        };
        reinterpret_cast<Destroyer *>(window)->destroy(true, false);
    }
    window->setAttribute(Qt::WA_TranslucentBackground);

    // Recreate it now and restore what DMainWindow did to the old one
    // (dtkwidget/src/platforms/mac/osxwindow.mm): content under the titlebar.
    NSView *qtView = (__bridge NSView *)reinterpret_cast<void *>(window->winId());
    if (NSWindow *nsWindow = qtView.window) {
        nsWindow.styleMask |= NSWindowStyleMaskFullSizeContentView;
        nsWindow.titlebarAppearsTransparent = YES;
        nsWindow.titleVisibility = NSWindowTitleHidden;
    }

    window->installEventFilter(this);
    solid->installEventFilter(this);
    page->installEventFilter(this);
    rightPanel->installEventFilter(this);
}

MacSidebarGlass::~MacSidebarGlass()
{
    if (m_effectView) {
        NSView *effect = (__bridge_transfer NSView *)m_effectView;
        [effect removeFromSuperview];
        m_effectView = nullptr;
    }
}

bool MacSidebarGlass::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::Paint:
        // fill before the widget paints itself, outside the glass
        if (watched == m_solid)
            paintSolid(m_solid);
        break;
    case QEvent::Show:
    case QEvent::Hide:
    case QEvent::Resize:
    case QEvent::Move:
    case QEvent::LayoutRequest:
        sync();
        break;
    default:
        break;
    }
    return false;
}

QRect MacSidebarGlass::glassRect() const
{
    if (!m_window || !m_page || !m_rightPanel || !m_page->isVisible())
        return {};

    const int top = m_page->mapTo(m_window, QPoint(0, 0)).y();
    const int right = m_rightPanel->mapTo(m_window, QPoint(0, 0)).x();
    return QRect(QPoint(0, top), QPoint(right - 1, m_window->height() - 1));
}

void MacSidebarGlass::paintSolid(QWidget *widget)
{
    const QRect glass(widget->mapFrom(m_window, glassRect().topLeft()), glassRect().size());
    QRegion solid(widget->rect());
    if (!glass.isEmpty())
        solid -= glass;

    const DPalette palette = DGuiApplicationHelper::instance()->applicationPalette();
    QPainter painter(widget);
    painter.setClipRegion(solid);
    painter.fillRect(widget->rect(), palette.color(DPalette::Window));
}

void MacSidebarGlass::sync()
{
    if (!m_window || !m_window->testAttribute(Qt::WA_WState_Created))
        return;

    NSView *qtView = (__bridge NSView *)reinterpret_cast<void *>(m_window->winId());
    NSView *frame = qtView.superview;
    if (!frame)
        return;

    NSVisualEffectView *effect = (__bridge NSVisualEffectView *)m_effectView;
    if (!effect) {
        effect = [[NSVisualEffectView alloc] initWithFrame:NSZeroRect];
        effect.material = NSVisualEffectMaterialSidebar;
        effect.blendingMode = NSVisualEffectBlendingModeBehindWindow;
        effect.state = NSVisualEffectStateFollowsWindowActiveState;
        [frame addSubview:effect positioned:NSWindowBelow relativeTo:qtView];
        m_effectView = (__bridge_retained void *)effect;
    }

    const QRect glass = glassRect();
    effect.hidden = glass.isEmpty();
    if (!glass.isEmpty()) {
        // Qt's view is flipped (top-left origin); let AppKit convert to the frame view
        const NSRect inView = NSMakeRect(glass.x(), glass.y(), glass.width(), glass.height());
        effect.frame = [qtView convertRect:inView toView:frame];
    }

    if (m_solid)
        m_solid->update();
}
