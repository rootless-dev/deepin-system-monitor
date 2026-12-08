// Copyright (C) 2019 ~ 2026 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PROCESS_SET_H
#define PROCESS_SET_H

#include "process.h"
#include "common/common.h"

#include <QMap>
#include <QReadWriteLock>
#include <QThread>
#include <QVector>

#include <atomic>
#include <DConfig>

#include "am_icon_manager.h"

using namespace common::alloc;

// class Settings;
namespace core {
namespace process {

class SystemServiceClient;

enum FilterType { kFilterApps,
                  kFilterCurrentUser,
                  kNoFilter
                };

struct AMInstanceGroup {
    QString instancePath;
    QString appId;
    QString displayName;
    pid_t mainPid = 0;
    QList<pid_t> allPids;
};

struct RecentProcStage {
    qulonglong ptime = 0;
    qulonglong read_bytes = 0; // disk read bytes
    qulonglong write_bytes = 0; // disk write bytes
    qulonglong cancelled_write_bytes = 0;
    timeval uptime = {0, 0};
};

// Forward declaration
class Process;

class ProcessSet
{
public:
    explicit ProcessSet();
    ProcessSet(const ProcessSet &other);
    ~ProcessSet();

    const Process getProcessById(pid_t pid) const;
    QList<pid_t> getPIDList() const;
    // Consistent copy of all processes, taken under one lock. Use it instead of
    // getPIDList() + getProcessById() per pid, which locks once per process.
    QMap<pid_t, Process> snapshot() const;
    void removeProcess(pid_t pid);
    void updateProcessState(pid_t pid, char state);
    void updateProcessPriority(pid_t pid, int priority);
    std::weak_ptr<RecentProcStage> getRecentProcStage(pid_t pid) const;

    void refresh();

    AMInstanceGroup getInstanceGroup(const QString &instancePath) const;

private:
    void scanProcess();
    void mergeSubProcNetIO(pid_t ppid, qreal &recvBps, qreal &sendBps);
    void mergeSubProcCpu(pid_t ppid, qreal &cpu);
    void mergeSubProcGpu(pid_t ppid, qreal &gpu);
    void groupProcessesByAMInstance();

    class Iterator
    {
    public:
        Iterator();

        bool hasNext();
        Process next();

    private:
        // macOS: snapshot of proc_listallpids() instead of walking /proc
        QVector<pid_t> m_pids;
        int m_pos {0};
    };

private:
    // Settings *m_settings = nullptr;

    // The monitor thread rebuilds the sets below while the GUI thread reads them.
    // A scan holds the write lock and calls back into getRecentProcStage() on the
    // same thread; Qt 6 does not allow read-after-write even on a recursive lock,
    // so readers skip locking when they run on the thread that is writing.
    mutable QReadWriteLock m_lock;
    std::atomic<Qt::HANDLE> m_writerThread {nullptr};

    // Read lock, unless the calling thread is the one holding the write lock.
    class ReadGuard
    {
    public:
        explicit ReadGuard(const ProcessSet *set)
            : m_lock(set->m_writerThread == QThread::currentThreadId() ? nullptr : &set->m_lock)
        {
            if (m_lock)
                m_lock->lockForRead();
        }
        ~ReadGuard()
        {
            if (m_lock)
                m_lock->unlock();
        }
        ReadGuard(const ReadGuard &) = delete;
        ReadGuard &operator=(const ReadGuard &) = delete;

    private:
        QReadWriteLock *m_lock;
    };

    QMap<pid_t, Process> m_simpleSet;
    QMap<pid_t, Process> m_set;
    QMap<pid_t, std::shared_ptr<RecentProcStage>> m_recentProcStage {};

    QMap<pid_t, pid_t> m_pidCtoPMapping {}; // child to parent pid mapping
    QMultiMap<pid_t, pid_t> m_pidPtoCMapping {}; // parent to child pid mapping
    QList<pid_t> m_prePid;
    QList<pid_t> m_curPid;
    QList<pid_t> m_pidMyApps;

    // AM instance grouping
    QMap<QString, AMInstanceGroup> m_instanceGroups;
    QMap<pid_t, QString> m_pidToInstance;

    // System service client for DKapture data
    SystemServiceClient *m_systemServiceClient;
    bool m_useSystemService;
    
    // DConfig for configuration management
    DTK_CORE_NAMESPACE::DConfig *m_config;

    friend class Iterator;
};

} // namespace process
} // namespace core

#endif // PROCESS_SET_H
