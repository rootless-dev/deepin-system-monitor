// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "accounts_info_model.h"
#include "ddlog.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <grp.h>
#include <membership.h>
#include <pwd.h>
#include <unistd.h>
#include <utmpx.h>

#import <AppKit/AppKit.h>
#import <OpenDirectory/OpenDirectory.h>

using namespace DDLog;

namespace {

// macOS gives regular accounts uid 501 and up; service accounts sit below 500
constexpr uid_t kFirstRegularUid = 500;
// macOS has no session-change notification for other users: poll utmpx
constexpr int kOnlinePollIntervalMs = 5000;

bool isAdmin(uid_t uid)
{
    struct group *admin = getgrnam("admin");
    if (!admin)
        return false;
    uuid_t user;
    uuid_t group;
    if (mbr_uid_to_uuid(uid, user) != 0 || mbr_gid_to_uuid(admin->gr_gid, group) != 0)
        return false;
    int isMember = 0;
    return mbr_check_membership(user, group, &isMember) == 0 && isMember;
}

/**
 * The account picture as a file the widget can load: the photo the user chose
 * (JPEGPhoto, stored in the directory record) converted to PNG in the cache, or
 * else the stock picture the record points to (Picture).
 */
QString pictureFile(const QString &userName)
{
    @autoreleasepool {
        ODNode *node = [ODNode nodeWithSession:[ODSession defaultSession] type:kODNodeTypeLocalNodes error:nil];
        ODRecord *record = [node recordWithRecordType:kODRecordTypeUsers
                                                 name:userName.toNSString()
                                           attributes:@[kODAttributeTypeJPEGPhoto, kODAttributeTypePicture]
                                                error:nil];
        if (!record)
            return {};

        NSArray *photo = [record valuesForAttribute:kODAttributeTypeJPEGPhoto error:nil];
        if (photo.count > 0 && [photo.firstObject isKindOfClass:[NSData class]]) {
            NSBitmapImageRep *rep = [NSBitmapImageRep imageRepWithData:photo.firstObject];
            NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                + QStringLiteral("/user-pictures");
            QFile file(dir + QStringLiteral("/%1.png").arg(userName));
            if (png && QDir().mkpath(dir) && file.open(QIODevice::WriteOnly)) {
                file.write(static_cast<const char *>(png.bytes), static_cast<qint64>(png.length));
                return file.fileName();
            }
        }

        NSArray *picture = [record valuesForAttribute:kODAttributeTypePicture error:nil];
        if (picture.count > 0 && [picture.firstObject isKindOfClass:[NSString class]])
            return QString::fromNSString(picture.firstObject);
    }
    return {};
}

} // namespace

AccountsInfoModel::AccountsInfoModel(QObject *parent)
    : QObject(parent)
    , m_currentUserType(-1)
    , m_pollTimer(new QTimer(this))
{
    if (struct passwd *pw = getpwuid(getuid()))
        m_currentUserName = QString::fromUtf8(pw->pw_name);

    updateUserOnlineStatus();
    updateUserList();

    connect(m_pollTimer, &QTimer::timeout, this, &AccountsInfoModel::updateUserOnlineStatus);
    m_pollTimer->start(kOnlinePollIntervalMs);
}

AccountsInfoModel::~AccountsInfoModel()
{
    qDeleteAll(m_userMap.values());
    m_userMap.clear();
}

void AccountsInfoModel::updateUserList()
{
    qDeleteAll(m_userMap.values());
    m_userMap.clear();

    setpwent();
    while (struct passwd *pw = getpwent()) {
        if (pw->pw_uid < kFirstRegularUid || pw->pw_name[0] == '_')
            continue;

        User *user = new User;
        user->setName(QString::fromUtf8(pw->pw_name));
        user->setFullname(QString::fromUtf8(pw->pw_gecos));
        user->setUserUid(QString::number(pw->pw_uid));
        user->setUserType(isAdmin(pw->pw_uid) ? User::Administrator : User::StandardUser);
        user->setIconFile(pictureFile(user->name()));

        if (user->name() == m_currentUserName) {
            user->setIsCurrentUser(true);
            m_currentUserType = user->userType();
        }
        m_userMap.insert(user->name(), user);
    }
    endpwent();
}

void AccountsInfoModel::updateUserOnlineStatus()
{
    QStringList online;
    setutxent();
    while (struct utmpx *ut = getutxent()) {
        if (ut->ut_type != USER_PROCESS)
            continue;
        const QString name = QString::fromUtf8(ut->ut_user, static_cast<int>(strnlen(ut->ut_user, sizeof(ut->ut_user))));
        if (!online.contains(name))
            online << name;
    }
    endutxent();

    online.sort();
    if (online == m_onlineUsers)
        return;

    m_onlineUsers = online;
    Q_EMIT signalUserOnlineStatusUpdated();
}

QList<User *> AccountsInfoModel::userList() const
{
    QList<User *> onlineUsers;
    for (auto user : m_userMap.values()) {
        if (m_onlineUsers.contains(user->name())) {
            user->setOnline(true);
            onlineUsers << user;
        }
    }
    return onlineUsers;
}

User::UserType AccountsInfoModel::getCurrentUserType() const
{
    if (m_currentUserType == -1)
        return User::UserType::Customized;
    if (m_currentUserType == User::Administrator)
        return User::UserType::Administrator;
    return User::UserType::StandardUser;
}

bool AccountsInfoModel::lockSessionByUserName(const QString &userName)
{
    qCWarning(app) << "Locking a session is not supported on macOS:" << userName;
    return false;
}

bool AccountsInfoModel::activateSessionByUserName(const QString &userName)
{
    qCWarning(app) << "Switching to another session is not supported on macOS:" << userName;
    return false;
}

bool AccountsInfoModel::LogoutByUserName(const QString &userName)
{
    qCWarning(app) << "Logging a user out is not supported on macOS:" << userName;
    return false;
}

void AccountsInfoModel::EditAccount()
{
    QDesktopServices::openUrl(QUrl(QStringLiteral("x-apple.systempreferences:com.apple.Users-Groups-Settings.extension")));
}
