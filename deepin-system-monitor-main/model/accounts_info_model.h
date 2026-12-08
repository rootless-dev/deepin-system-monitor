// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ACCOUNTS_INFO_MODEL_H
#define ACCOUNTS_INFO_MODEL_H

#include "user.h"

#include <QMap>
#include <QObject>
#include <QStringList>

class QTimer;

/**
 * Local accounts and which of them are logged in.
 *
 * macOS: accounts come from the local directory (getpwent + OpenDirectory for the
 * picture) instead of AccountsService, and logged-in users from utmpx instead of
 * logind. macOS emits no session signal, so the online state is polled.
 */
class AccountsInfoModel : public QObject
{
    Q_OBJECT

public:
    explicit AccountsInfoModel(QObject *parent = nullptr);
    virtual ~AccountsInfoModel();

    void updateUserList();
    QList<User *> userList() const;
    User::UserType getCurrentUserType() const;

    // Session control is not exposed in the UI (the menu entries are commented
    // out upstream); macOS has no public API to switch or lock another user's
    // session, so these report failure.
    bool lockSessionByUserName(const QString &userName);
    bool activateSessionByUserName(const QString &userName);
    bool LogoutByUserName(const QString &userName);

    // opens System Settings > Users & Groups
    void EditAccount();

Q_SIGNALS:
    void signalUserOnlineStatusUpdated();

public Q_SLOTS:
    void updateUserOnlineStatus();

private:
    QMap<QString, User *> m_userMap;
    QStringList m_onlineUsers;
    QString m_currentUserName;
    int m_currentUserType;
    QTimer *m_pollTimer;
};

#endif // ACCOUNTS_INFO_MODEL_H
