// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service_manager.h"
#include "ddlog.h"

#include "application.h"
#include "service/system_service_entry.h"
#include "service/service_manager_worker.h"

#include <DApplication>

#include <QHash>
#include <QList>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QTimer>

#include <CoreFoundation/CoreFoundation.h>
#include <ServiceManagement/ServiceManagement.h>

#include <unistd.h>

/*
 * macOS: services are launchd jobs instead of systemd units.
 *
 * The list comes from SMCopyAllJobDictionaries(), which works without privileges
 * for both the system domain (daemons) and the user's GUI domain (agents). The
 * API is deprecated but still the only one that lists jobs without parsing
 * `launchctl print`; there is no replacement for listing.
 *
 * The systemd columns are filled with launchd meanings:
 *   load state    "loaded" (launchd only reports loaded jobs)
 *   active state  "active" when it has a PID, "failed" when its last exit was
 *                 non-zero, "inactive" otherwise
 *   sub state     "running", "failed" or "waiting" (idle until launchd starts it)
 *   state         "enabled"/"disabled", from `launchctl print-disabled`
 *   startup mode  Auto for KeepAlive jobs (OnDemand = false), Manual otherwise
 *   description   [system] or [user], then the program path
 *
 * Actions run launchctl: kickstart (start), kill SIGTERM (stop), kickstart -k
 * (restart), enable/disable (startup mode). System daemons need root, which is
 * asked for through the standard macOS administrator prompt.
 */

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

using namespace DDLog;

std::atomic<ServiceManager *> ServiceManager::m_instance;
std::mutex ServiceManager::m_mutex;

namespace {

constexpr const char *kLaunchctl = "/bin/launchctl";
// appended to a system daemon's name when the user domain has a job with the same label
constexpr const char *kSystemSuffix = " [system]";

enum class Domain { User, System };

QString domainTarget(Domain domain)
{
    return domain == Domain::System ? QStringLiteral("system")
                                    : QStringLiteral("gui/%1").arg(getuid());
}

CFStringRef smDomain(Domain domain)
{
    return domain == Domain::System ? kSMDomainSystemLaunchd : kSMDomainUserLaunchd;
}

QString toQString(CFTypeRef value)
{
    if (!value || CFGetTypeID(value) != CFStringGetTypeID())
        return {};
    auto str = static_cast<CFStringRef>(value);
    const CFIndex len = CFStringGetMaximumSizeForEncoding(CFStringGetLength(str), kCFStringEncodingUTF8) + 1;
    QByteArray buf(static_cast<int>(len), '\0');
    if (!CFStringGetCString(str, buf.data(), len, kCFStringEncodingUTF8))
        return {};
    return QString::fromUtf8(buf.constData());
}

qint64 toInt(CFTypeRef value, qint64 fallback = 0)
{
    if (!value || CFGetTypeID(value) != CFNumberGetTypeID())
        return fallback;
    qint64 n = fallback;
    CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt64Type, &n);
    return n;
}

bool toBool(CFTypeRef value, bool fallback)
{
    if (!value)
        return fallback;
    if (CFGetTypeID(value) == CFBooleanGetTypeID())
        return CFBooleanGetValue(static_cast<CFBooleanRef>(value));
    return toInt(value, fallback) != 0;
}

// labels that `launchctl print-disabled` reports as disabled
QSet<QString> readDisabled(Domain domain)
{
    QProcess proc;
    proc.start(kLaunchctl, {QStringLiteral("print-disabled"), domainTarget(domain)});
    if (!proc.waitForFinished(5000))
        return {};

    // `"com.example.job" => disabled` (older releases print true/false)
    static const QRegularExpression re(QStringLiteral("\"([^\"]+)\"\\s*=>\\s*(disabled|true)"));
    QSet<QString> disabled;
    auto it = re.globalMatch(QString::fromUtf8(proc.readAllStandardOutput()));
    while (it.hasNext())
        disabled.insert(it.next().captured(1));
    return disabled;
}

SystemServiceEntry toEntry(CFDictionaryRef job, Domain domain, const QSet<QString> &disabled,
                           const QString &name)
{
    const QString label = toQString(CFDictionaryGetValue(job, CFSTR("Label")));
    const qint64 pid = toInt(CFDictionaryGetValue(job, CFSTR("PID")));
    const qint64 lastExit = toInt(CFDictionaryGetValue(job, CFSTR("LastExitStatus")));
    const bool onDemand = toBool(CFDictionaryGetValue(job, CFSTR("OnDemand")), true);

    QString program = toQString(CFDictionaryGetValue(job, CFSTR("Program")));
    if (program.isEmpty()) {
        auto args = static_cast<CFArrayRef>(CFDictionaryGetValue(job, CFSTR("ProgramArguments")));
        if (args && CFGetTypeID(args) == CFArrayGetTypeID() && CFArrayGetCount(args) > 0)
            program = toQString(CFArrayGetValueAtIndex(args, 0));
    }

    SystemServiceEntry entry;
    entry.setId(label);
    entry.setSName(name);
    entry.setUnitObjectPath(domainTarget(domain)); // the launchd domain, used by the actions
    entry.setLoadState(QStringLiteral("loaded"));

    if (pid > 0) {
        entry.setActiveState(QStringLiteral("active"));
        entry.setSubState(QStringLiteral("running"));
        entry.setMainPID(static_cast<quint32>(pid));
    } else if (lastExit != 0) {
        entry.setActiveState(QStringLiteral("failed"));
        entry.setSubState(QStringLiteral("failed"));
    } else {
        entry.setActiveState(QStringLiteral("inactive"));
        entry.setSubState(QStringLiteral("waiting"));
    }

    const bool isDisabled = disabled.contains(label);
    entry.setState(isDisabled ? QStringLiteral("disabled") : QStringLiteral("enabled"));
    entry.setStartupType((!isDisabled && !onDemand) ? kServiceAutoStartup : kServiceManualStartup);

    entry.setDescription(QStringLiteral("[%1] %2")
                             .arg(domain == Domain::System ? QStringLiteral("system") : QStringLiteral("user"),
                                  program));
    entry.setCanStart(true);
    entry.setCanStop(pid > 0);
    entry.setCanReload(false);
    return entry;
}

// Resolves a name from the table to its domain and label.
bool resolve(const QString &name, Domain &domain, QString &label)
{
    if (name.endsWith(QLatin1String(kSystemSuffix))) {
        domain = Domain::System;
        label = name.left(name.size() - static_cast<int>(strlen(kSystemSuffix)));
        return true;
    }
    for (Domain d : {Domain::User, Domain::System}) {
        CFStringRef cfLabel = CFStringCreateWithCString(kCFAllocatorDefault, name.toUtf8().constData(),
                                                        kCFStringEncodingUTF8);
        CFDictionaryRef job = SMJobCopyDictionary(smDomain(d), cfLabel);
        CFRelease(cfLabel);
        if (job) {
            CFRelease(job);
            domain = d;
            label = name;
            return true;
        }
    }
    return false;
}

ErrorContext makeError(const QString &title, const QString &message)
{
    ErrorContext ec;
    ec.setCode(ErrorContext::kErrorTypeSystem);
    ec.setErrorName(title);
    ec.setErrorMessage(message);
    return ec;
}

/**
 * Runs launchctl on a job. System daemons need root: the command then goes through
 * `osascript ... with administrator privileges`, which shows the standard macOS
 * password prompt. Labels are checked against a strict pattern because they end up
 * in a shell command.
 */
ErrorContext runLaunchctl(const QString &title, const QString &name, const QStringList &argsBefore)
{
    Domain domain;
    QString label;
    if (!resolve(name, domain, label))
        return makeError(title, DApplication::translate("Service.Action", "Service not found: %1").arg(name));

    static const QRegularExpression safeLabel(QStringLiteral("^[A-Za-z0-9._-]+$"));
    if (!safeLabel.match(label).hasMatch())
        return makeError(title, DApplication::translate("Service.Action", "Unsupported service name: %1").arg(label));

    QStringList args = argsBefore;
    args << QStringLiteral("%1/%2").arg(domainTarget(domain), label);

    QProcess proc;
    if (domain == Domain::System && geteuid() != 0) {
        const QString command = QStringLiteral("%1 %2").arg(kLaunchctl, args.join(' '));
        const QString script = QStringLiteral("do shell script \"%1\" with administrator privileges").arg(command);
        proc.start(QStringLiteral("/usr/bin/osascript"), {QStringLiteral("-e"), script});
    } else {
        proc.start(kLaunchctl, args);
    }

    // the administrator prompt waits for the user
    if (!proc.waitForFinished(5 * 60 * 1000)) {
        proc.kill();
        return makeError(title, DApplication::translate("Service.Action", "launchctl did not finish"));
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        QString message = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        if (message.isEmpty())
            message = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        if (message.isEmpty())
            message = QStringLiteral("launchctl exit code %1").arg(proc.exitCode());
        qCWarning(app) << "launchctl" << args << "failed:" << message;
        return makeError(title, message);
    }
    return ErrorContext();
}

} // namespace

CustomTimer::CustomTimer(ServiceManager *mgr, QObject *parent)
    : QObject(parent), m_mgr(mgr)
{
    m_timer = new QTimer(parent);
}

void CustomTimer::start(const QString &path)
{
    connect(m_timer, &QTimer::timeout, this, [=]() {
        SystemServiceEntry e = m_mgr->updateServiceEntry(path);
        if (m_cnt >= 6 || isFinalState(e.getActiveState().toLocal8Bit())) {
            m_timer->stop();
            this->deleteLater();
        } else {
            ++m_cnt;
            m_timer->stop();
            m_timer->start(m_cnt * m_cnt * 200);
        }
    });
    m_timer->start(200);
}

ServiceManager::ServiceManager(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<QList<SystemServiceEntry>>("ServiceEntryList");

    m_worker = new ServiceManagerWorker();
    m_worker->moveToThread(&m_workerThread);
    connect(this, &ServiceManager::beginUpdateList, m_worker, &ServiceManagerWorker::startJob);
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &ServiceManagerWorker::resultReady, this, &ServiceManager::serviceListUpdated);
    m_workerThread.start();
}

ServiceManager::~ServiceManager()
{
    m_workerThread.quit();
    m_workerThread.wait();
}

void ServiceManager::updateServiceList()
{
    qCInfo(app) << "Requesting service list update";
    Q_EMIT beginUpdateList();
}

QList<SystemServiceEntry> ServiceManager::listServices()
{
    QList<SystemServiceEntry> list;
    QSet<QString> userLabels;

    for (Domain domain : {Domain::User, Domain::System}) {
        CFArrayRef jobs = SMCopyAllJobDictionaries(smDomain(domain));
        if (!jobs) {
            qCWarning(app) << "SMCopyAllJobDictionaries failed for" << domainTarget(domain);
            continue;
        }
        const QSet<QString> disabled = readDisabled(domain);

        const CFIndex count = CFArrayGetCount(jobs);
        for (CFIndex i = 0; i < count; ++i) {
            auto job = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(jobs, i));
            if (!job || CFGetTypeID(job) != CFDictionaryGetTypeID())
                continue;
            const QString label = toQString(CFDictionaryGetValue(job, CFSTR("Label")));
            if (label.isEmpty())
                continue;

            QString name = label;
            if (domain == Domain::User)
                userLabels.insert(label);
            else if (userLabels.contains(label))
                name += QLatin1String(kSystemSuffix);

            list << toEntry(job, domain, disabled, name);
        }
        CFRelease(jobs);
    }

    return list;
}

// macOS: launchd labels need no normalization
QString ServiceManager::normalizeServiceId(const QString &id, const QString &param)
{
    Q_UNUSED(param)
    return id;
}

SystemServiceEntry ServiceManager::updateServiceEntry(const QString &id)
{
    SystemServiceEntry entry;
    Domain domain;
    QString label;
    if (resolve(id, domain, label)) {
        CFStringRef cfLabel = CFStringCreateWithCString(kCFAllocatorDefault, label.toUtf8().constData(),
                                                        kCFStringEncodingUTF8);
        CFDictionaryRef job = SMJobCopyDictionary(smDomain(domain), cfLabel);
        CFRelease(cfLabel);
        if (job) {
            entry = toEntry(job, domain, readDisabled(domain), id);
            CFRelease(job);
        }
    }

    if (entry.getSName().isEmpty()) {
        // no longer loaded in launchd
        entry.setId(id);
        entry.setSName(id);
        entry.setLoadState(QStringLiteral("not-found"));
        entry.setActiveState(QStringLiteral("inactive"));
        entry.setSubState(QStringLiteral("dead"));
    }

    Q_EMIT serviceStatusUpdated(entry);
    return entry;
}

ErrorContext ServiceManager::startService(const QString &id, const QString &param)
{
    Q_UNUSED(param)
    return runLaunchctl(DApplication::translate("Service.Action", "Failed to start service"),
                        id, {QStringLiteral("kickstart")});
}

ErrorContext ServiceManager::stopService(const QString &id)
{
    // stops the running instance; launchd may start a KeepAlive job again
    return runLaunchctl(DApplication::translate("Service.Action", "Failed to stop service"),
                        id, {QStringLiteral("kill"), QStringLiteral("SIGTERM")});
}

ErrorContext ServiceManager::restartService(const QString &id, const QString &param)
{
    Q_UNUSED(param)
    return runLaunchctl(DApplication::translate("Service.Action", "Failed to restart service"),
                        id, {QStringLiteral("kickstart"), QStringLiteral("-k")});
}

ErrorContext ServiceManager::setServiceStartupMode(const QString &id, bool autoStart)
{
    // enable/disable decides whether launchd loads the job at the next boot or login
    return runLaunchctl(DApplication::translate("Service.Action", "Failed to set service startup type"),
                        id, {autoStart ? QStringLiteral("enable") : QStringLiteral("disable")});
}

#pragma clang diagnostic pop
