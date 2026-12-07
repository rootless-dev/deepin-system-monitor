// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service_manager_worker.h"
#include "ddlog.h"
#include "service/system_service_entry.h"
#include "service_manager.h"

using namespace DDLog;

ServiceManagerWorker::ServiceManagerWorker(QObject *parent)
    : QObject(parent)
{
}

// runs on the worker thread: list the launchd jobs (see service_manager.cpp)
void ServiceManagerWorker::startJob()
{
    const QList<SystemServiceEntry> list = ServiceManager::listServices();
    qCInfo(app) << "Service list ready:" << list.size() << "launchd jobs";
    Q_EMIT resultReady(list);
}
