// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GPU_DETAIL_VIEW_WIDGET_H
#define GPU_DETAIL_VIEW_WIDGET_H

#include "base/base_detail_view_widget.h"

#include <QIcon>
#include <QList>

/**
 * GPU detail page (macOS): utilization history of the last 60 s (device,
 * renderer, tiler), the GPU's figures, and the processes using it the most.
 */
class GpuDetailPanel : public QWidget
{
    Q_OBJECT

public:
    explicit GpuDetailPanel(QWidget *parent = nullptr);

    void onModelUpdate();
    void fontChanged(const QFont &font);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    struct TopProcess {
        QString name;
        QIcon icon;
        qreal gpu;
    };

    void paintChart(QPainter &painter, const QRect &rect);
    void paintFigures(QPainter &painter, const QRect &rect);
    void paintTop(QPainter &painter, const QRect &rect);

    QList<int> m_device;
    QList<int> m_renderer;
    QList<int> m_tiler;
    QList<TopProcess> m_top;
    QString m_model;
    int m_cores {0};
    quint64 m_memInUse {0};
    quint64 m_memAllocated {0};
    QFont m_textFont;
    QFont m_titleFont;
};

class GpuDetailViewWidget : public BaseDetailViewWidget
{
    Q_OBJECT

public:
    explicit GpuDetailViewWidget(QWidget *parent = nullptr);

public slots:
    void onModelUpdate();
    void detailFontChanged(const QFont &font);

private:
    GpuDetailPanel *m_panel;
};

#endif // GPU_DETAIL_VIEW_WIDGET_H
