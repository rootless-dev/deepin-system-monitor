// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef WM_WINDOW_LIST_H
#define WM_WINDOW_LIST_H

#include <QImage>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>

#include <sys/types.h>

namespace core {
namespace process {
class Process;
}
}

namespace core {
namespace wm {

/**
 * Which processes are applications, as the user sees them.
 *
 * macOS: built from NSWorkspace's running applications instead of the X11 client
 * list. A "regular" app (Dock icon, windows) counts as a GUI app; an "accessory"
 * app (menu bar extra, no Dock icon) counts as a tray app.
 */
class WMWindowList : public QObject
{
    Q_OBJECT

public:
    explicit WMWindowList(QObject *parent = nullptr);
    ~WMWindowList() override = default;

    int getAppCount();

    QImage getWindowIcon(pid_t pid) const;
    QString getWindowTitle(pid_t pid) const;

    bool isTrayApp(pid_t pid) const;
    bool isGuiApp(pid_t pid) const;
    bool isDesktopEntryApp(pid_t pid) const;
    void addDesktopEntryApp(core::process::Process *proc);
    void removeDesktopEntryApp(pid_t pid);

    void updateWindowListCache();

private:
    struct AppEntry {
        QString title;
        QImage icon;
    };

    QMap<pid_t, AppEntry> m_guiAppcache;
    QMap<pid_t, AppEntry> m_trayAppcache;
    QList<pid_t> m_desktopEntryCache;
};

} // namespace wm
} // namespace core

#endif // WM_WINDOW_LIST_H
