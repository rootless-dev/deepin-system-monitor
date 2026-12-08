// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MAC_SIDEBAR_GLASS_H
#define MAC_SIDEBAR_GLASS_H

#include <QObject>
#include <QPointer>
#include <QRect>

class QWidget;

/**
 * Frosted glass behind the left column of the process page (macOS).
 *
 * The main window is made translucent and a native NSVisualEffectView (sidebar
 * material, blurring what lies behind the window) is placed under Qt's view,
 * covering the strip from the window's left edge to the right panel. The rest of
 * the window keeps the theme's solid window color, painted here, and the glass
 * goes away while another page is shown.
 *
 * Must be created before the window is shown: WA_TranslucentBackground only
 * applies to native windows created after it is set.
 */
class MacSidebarGlass : public QObject
{
public:
    // window: the top-level window; solid: the widget filling the window below the
    // titlebar (its area outside the glass is painted solid); page: the page that
    // shows the glass; rightPanel: the glass ends where it starts
    MacSidebarGlass(QWidget *window, QWidget *solid, QWidget *page, QWidget *rightPanel);
    ~MacSidebarGlass() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QRect glassRect() const; // window coordinates; empty when the page is hidden
    void sync();
    void paintSolid(QWidget *widget);

    QPointer<QWidget> m_window;
    QPointer<QWidget> m_solid;
    QPointer<QWidget> m_page;
    QPointer<QWidget> m_rightPanel;
    void *m_effectView {nullptr}; // NSVisualEffectView, retained
};

#endif // MAC_SIDEBAR_GLASS_H
