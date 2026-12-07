// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "wm_window_list.h"
#include "process/process.h"
#include "common/common.h"
#include "ddlog.h"

#import <AppKit/AppKit.h>

using namespace DDLog;
using namespace core::process;
using namespace common::init;

namespace {

// Icons are shown at 24-32 px in the process table; 64 px covers HiDPI.
constexpr CGFloat kIconSize = 64;

QImage toQImage(NSImage *image)
{
    if (!image)
        return {};

    NSRect rect = NSMakeRect(0, 0, kIconSize, kIconSize);
    CGImageRef cgImage = [image CGImageForProposedRect:&rect context:nil hints:nil];
    if (!cgImage)
        return {};

    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:cgImage];
    NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if (!png)
        return {};

    return QImage::fromData(QByteArray::fromRawData(static_cast<const char *>(png.bytes),
                                                    static_cast<int>(png.length)),
                            "PNG");
}

} // namespace

namespace core {
namespace wm {

WMWindowList::WMWindowList(QObject *parent)
    : QObject(parent)
{
}

void WMWindowList::addDesktopEntryApp(Process *proc)
{
    if (!proc)
        return;

    auto pid = proc->pid();
    if (isTrayApp(pid) || isGuiApp(pid) || m_desktopEntryCache.contains(pid))
        return;

    // check if cmd is a shell or scripting language
    auto isCmdInList = [](const QString &cmd) {
        auto subCmd = cmd.mid(cmd.lastIndexOf('/') + 1);
        for (const auto &s : shellList) {
            if (subCmd.startsWith(s))
                return true;
        }
        for (const auto &s : scriptList) {
            if (cmd.startsWith(s))
                return true;
        }
        return false;
    };

    bool isShellOrScript = false;
    if (proc->cmdline().size() > 0) {
        const QString cmd = QString::fromLocal8Bit(proc->cmdline()[0]);
        if (cmd.startsWith('/')) {
            isShellOrScript = isCmdInList(cmd);
        } else {
            for (auto p : pathList) {
                isShellOrScript = isCmdInList(p.append('/').append(cmd));
                if (isShellOrScript)
                    break;
            }
        }
    }

    if (!isShellOrScript)
        m_desktopEntryCache << pid;
}

int WMWindowList::getAppCount()
{
    // NSWorkspace only lists the applications of the current login session.
    return m_guiAppcache.size() + m_trayAppcache.size() + m_desktopEntryCache.size();
}

bool WMWindowList::isTrayApp(pid_t pid) const
{
    return m_trayAppcache.contains(pid);
}

bool WMWindowList::isGuiApp(pid_t pid) const
{
    return m_guiAppcache.contains(pid);
}

bool WMWindowList::isDesktopEntryApp(pid_t pid) const
{
    return m_desktopEntryCache.contains(pid);
}

void WMWindowList::removeDesktopEntryApp(pid_t pid)
{
    m_desktopEntryCache.removeAll(pid);
}

QImage WMWindowList::getWindowIcon(pid_t pid) const
{
    if (m_guiAppcache.contains(pid))
        return m_guiAppcache.value(pid).icon;
    return m_trayAppcache.value(pid).icon;
}

QString WMWindowList::getWindowTitle(pid_t pid) const
{
    if (m_guiAppcache.contains(pid))
        return m_guiAppcache.value(pid).title;
    return m_trayAppcache.value(pid).title;
}

void WMWindowList::updateWindowListCache()
{
    m_desktopEntryCache.clear();

    QMap<pid_t, AppEntry> gui;
    QMap<pid_t, AppEntry> tray;

    @autoreleasepool {
        for (NSRunningApplication *app in [[NSWorkspace sharedWorkspace] runningApplications]) {
            const pid_t pid = app.processIdentifier;
            if (pid <= 0 || app.terminated)
                continue;

            QMap<pid_t, AppEntry> *target = nullptr;
            const QMap<pid_t, AppEntry> *previous = nullptr;
            switch (app.activationPolicy) {
            case NSApplicationActivationPolicyRegular:
                target = &gui;
                previous = &m_guiAppcache;
                break;
            case NSApplicationActivationPolicyAccessory:
                target = &tray;
                previous = &m_trayAppcache;
                break;
            default:
                continue;
            }

            AppEntry entry;
            entry.title = QString::fromNSString(app.localizedName);
            // converting icons is the expensive part: reuse the one we already have
            if (previous->contains(pid))
                entry.icon = previous->value(pid).icon;
            else
                entry.icon = toQImage(app.icon);

            target->insert(pid, entry);
        }
    }

    m_guiAppcache = gui;
    m_trayAppcache = tray;
}

} // namespace wm
} // namespace core
