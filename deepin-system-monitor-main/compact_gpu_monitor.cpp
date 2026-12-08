// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "compact_gpu_monitor.h"

#include "common/common.h"
#include "system/device_db.h"
#include "system/gpu_info.h"
#include "system/system_monitor.h"

#include <DApplication>
#include <DGuiApplicationHelper>
#include <DPalette>

#include <QMouseEvent>
#include <QPainter>
#include <QtMath>

DWIDGET_USE_NAMESPACE
DGUI_USE_NAMESPACE
using namespace core::system;
using namespace common::format;

namespace {

constexpr int kPoints = 30;     // samples on screen, one per refresh
constexpr int kGridSize = 10;
constexpr int kCurveHeight = 40;
constexpr int kBulletSize = 6;
constexpr int kMargin = 10;

} // namespace

CompactGpuMonitor::CompactGpuMonitor(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(common::getStatusBarMaxWidth());
    setFixedHeight(100);

    for (int i = 0; i <= kPoints; ++i)
        m_samples.append(0);

    connect(SystemMonitor::instance(), &SystemMonitor::statInfoUpdated, this, &CompactGpuMonitor::updateStatus);

    changeFont(DApplication::font());
    connect(qobject_cast<QGuiApplication *>(DApplication::instance()), &DApplication::fontChanged,
            this, &CompactGpuMonitor::changeFont);
}

void CompactGpuMonitor::updateStatus()
{
    GpuInfo *gpu = DeviceDB::instance()->gpuInfo();
    m_utilization = gpu->deviceUtilization();
    m_memInUse = gpu->memoryInUse();
    m_model = gpu->model();

    m_samples.append(m_utilization);
    while (m_samples.size() > kPoints + 1)
        m_samples.pop_front();

    rebuildPath();
    update();
}

// smooth curve over a fixed 0-100 % scale
void CompactGpuMonitor::rebuildPath()
{
    QPainterPath path;
    const qreal step = (width() - 2) * 1.0 / kPoints;
    qreal x = 0;
    for (int i = 0; i < m_samples.size() - 1; ++i) {
        const QPointF sp(x, kCurveHeight * m_samples.at(i) / 100.0);
        const QPointF ep(x + step, kCurveHeight * m_samples.at(i + 1) / 100.0);
        x += step;
        path.cubicTo(QPointF((sp.x() + ep.x()) / 2.0, sp.y()), QPointF((sp.x() + ep.x()) / 2.0, ep.y()), ep);
    }
    m_path = path;
}

void CompactGpuMonitor::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const DPalette palette = DGuiApplicationHelper::instance()->applicationPalette();
    const QColor tagColor = palette.color(DPalette::TextTitle);
    const QColor statColor = palette.color(DPalette::TextTips);
    QColor frameColor = palette.color(DPalette::TextTips);
    frameColor.setAlphaF(0.3);

    const QFontMetrics fm(m_tagFont);
    const QFontMetrics fmStat(m_statFont);

    // "● GPU  12%                 Apple M3 Pro"
    const QString tag = QStringLiteral("GPU");
    const QString stat = QStringLiteral("%1%").arg(m_utilization);
    const QRect tagRect(kBulletSize * 2 + 2, 0, fm.horizontalAdvance(tag), fm.height());
    const QRect statRect(tagRect.right() + kMargin, 0, fmStat.horizontalAdvance(stat), fmStat.height());
    const QRect modelRect(statRect.right() + kMargin, 0, width() - statRect.right() - kMargin, fmStat.height());

    QPainterPath bullet;
    bullet.addEllipse(QRect(0, (tagRect.height() - kBulletSize) / 2, kBulletSize, kBulletSize));
    painter.fillPath(bullet, m_color);

    painter.setPen(tagColor);
    painter.setFont(m_tagFont);
    painter.drawText(tagRect, Qt::AlignLeft | Qt::AlignVCenter, tag);
    painter.setPen(statColor);
    painter.setFont(m_statFont);
    painter.drawText(statRect, Qt::AlignLeft | Qt::AlignVCenter, stat);
    painter.drawText(modelRect, Qt::AlignRight | Qt::AlignVCenter,
                     fmStat.elidedText(m_model, Qt::ElideRight, modelRect.width()));

    // "Memory in use  1.4 GB"
    const QString memTag = DApplication::translate("Process.Graph.View", "Memory in use");
    const QString memStat = formatUnit_memory_disk(m_memInUse, B, 1);
    const QRect memTagRect(tagRect.x(), tagRect.bottom() + 1, fm.horizontalAdvance(memTag), fm.height());
    painter.setPen(tagColor);
    painter.setFont(m_tagFont);
    painter.drawText(memTagRect, Qt::AlignLeft | Qt::AlignVCenter, memTag);
    painter.setPen(statColor);
    painter.setFont(m_statFont);
    painter.drawText(QRect(memTagRect.right() + kMargin, memTagRect.y(), width(), memTagRect.height()),
                     Qt::AlignLeft | Qt::AlignVCenter, memStat);

    // grid, as in the other blocks
    painter.setRenderHint(QPainter::Antialiasing, false);
    const int penSize = 1;
    const QRect grid(penSize, memTagRect.bottom() + kMargin, width() - 2 * penSize, kCurveHeight + 4 * penSize);
    painter.setPen(QPen(frameColor, penSize));
    painter.drawRect(grid);

    QPen gridPen(frameColor, 0);
    gridPen.setDashPattern({2, 2});
    painter.setPen(gridPen);
    for (int x = grid.x() + kGridSize + penSize; x < grid.right(); x += kGridSize + penSize)
        painter.drawLine(x, grid.y() + 1, x, grid.bottom() - 1);
    for (int y = grid.y() + kGridSize + penSize; y < grid.bottom(); y += kGridSize + penSize)
        painter.drawLine(grid.x() + 1, y, grid.right() - 1, y);

    // curve, bottom-up
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setClipRect(grid);
    painter.translate(grid.x() + 2, grid.bottom() - 2);
    painter.scale(1, -1);
    painter.setPen(QPen(m_color, 1.2));
    painter.drawPath(m_path);

    setFixedHeight(grid.bottom() + 2 * penSize);
}

void CompactGpuMonitor::changeFont(const QFont &font)
{
    m_tagFont = font;
    m_tagFont.setPointSizeF(m_tagFont.pointSizeF() - 1);
    m_tagFont.setWeight(QFont::Medium);
    m_statFont = font;
    m_statFont.setPointSizeF(m_statFont.pointSizeF() - 1);
}

void CompactGpuMonitor::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        emit clicked(QStringLiteral("MSG_GPU"));
}
