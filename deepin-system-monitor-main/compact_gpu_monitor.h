// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef COMPACT_GPU_MONITOR_H
#define COMPACT_GPU_MONITOR_H

#include <QFont>
#include <QList>
#include <QPainterPath>
#include <QWidget>

/**
 * GPU block of the left monitor column (macOS): utilization, model, memory in
 * use and a utilization curve, in the style of the disk block.
 * Clicking it opens the GPU detail page.
 */
class CompactGpuMonitor : public QWidget
{
    Q_OBJECT

public:
    explicit CompactGpuMonitor(QWidget *parent = nullptr);

signals:
    void clicked(QString msgCode);

public slots:
    void updateStatus();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void changeFont(const QFont &font);
    void rebuildPath();

    QList<qreal> m_samples; // utilization, percent, oldest first
    QPainterPath m_path;
    int m_utilization {0};
    quint64 m_memInUse {0};
    QString m_model;
    QFont m_tagFont;
    QFont m_statFont;
    const QColor m_color {"#FFB340"};
};

#endif // COMPACT_GPU_MONITOR_H
