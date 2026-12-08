// SPDX-FileCopyrightText: 2026 rootless-dev
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "gpu_detail_view_widget.h"

#include "common/common.h"
#include "process/process.h"
#include "process/process_db.h"
#include "process/process_set.h"
#include "system/device_db.h"
#include "system/gpu_info.h"
#include "system/system_monitor.h"

#include <DApplication>
#include <DGuiApplicationHelper>
#include <DPalette>

#include <QPainter>
#include <QPainterPath>

#include <algorithm>

DGUI_USE_NAMESPACE
using namespace core::system;
using namespace core::process;
using namespace common::format;

namespace {

constexpr int kHistory = 60;     // seconds of history in the chart
constexpr int kChartHeight = 200;
constexpr int kTopCount = 5;
constexpr int kGridStep = 20;

const QColor kDeviceColor("#FFB340");
const QColor kRendererColor("#FFD07A");
const QColor kTilerColor("#B07A2A");

void pushSample(QList<int> &list, int value)
{
    list.append(value);
    while (list.size() > kHistory)
        list.removeFirst();
}

QPainterPath curve(const QList<int> &values, const QRectF &rect)
{
    QPainterPath path;
    const qreal step = rect.width() / (kHistory - 1);
    // newest sample on the right edge
    const int offset = kHistory - values.size();
    for (int i = 0; i < values.size(); ++i) {
        const QPointF p(rect.left() + (offset + i) * step, rect.bottom() - rect.height() * values.at(i) / 100.0);
        if (i == 0)
            path.moveTo(p);
        else
            path.lineTo(p);
    }
    return path;
}

} // namespace

GpuDetailPanel::GpuDetailPanel(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(kChartHeight + 220);
}

void GpuDetailPanel::onModelUpdate()
{
    GpuInfo *gpu = DeviceDB::instance()->gpuInfo();
    pushSample(m_device, gpu->deviceUtilization());
    pushSample(m_renderer, gpu->rendererUtilization());
    pushSample(m_tiler, gpu->tilerUtilization());
    m_model = gpu->model();
    m_cores = gpu->coreCount();
    m_memInUse = gpu->memoryInUse();
    m_memAllocated = gpu->memoryAllocated();

    // busiest processes, by their own share (children are not merged here)
    QList<TopProcess> top;
    const QMap<pid_t, Process> procs = ProcessDB::instance()->processSet()->snapshot();
    for (const Process &proc : procs) {
        if (proc.gpu() > 0.05)
            top.append({proc.displayName().isEmpty() ? proc.name() : proc.displayName(), proc.icon(), proc.gpu()});
    }
    std::sort(top.begin(), top.end(), [](const TopProcess &a, const TopProcess &b) { return a.gpu > b.gpu; });
    m_top = top.mid(0, kTopCount);

    update();
}

void GpuDetailPanel::fontChanged(const QFont &font)
{
    m_textFont = font;
    m_titleFont = font;
    m_titleFont.setWeight(QFont::Medium);
    update();
}

void GpuDetailPanel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRect chart(0, 0, width(), kChartHeight);
    paintChart(painter, chart);

    const int top = chart.bottom() + 40;
    const int half = width() / 2;
    paintFigures(painter, QRect(0, top, half - 16, height() - top));
    paintTop(painter, QRect(half + 16, top, width() - half - 16, height() - top));
}

void GpuDetailPanel::paintChart(QPainter &painter, const QRect &rect)
{
    const DPalette palette = DGuiApplicationHelper::instance()->applicationPalette();
    QColor frame = palette.color(DPalette::TextTips);
    frame.setAlphaF(0.3);

    // grid
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(QPen(frame, 1));
    painter.drawRect(rect.adjusted(0, 0, -1, -1));
    QPen dashed(frame, 0);
    dashed.setDashPattern({2, 2});
    painter.setPen(dashed);
    for (int x = rect.left() + kGridStep; x < rect.right(); x += kGridStep)
        painter.drawLine(x, rect.top() + 1, x, rect.bottom() - 1);
    for (int y = rect.top() + kGridStep; y < rect.bottom(); y += kGridStep)
        painter.drawLine(rect.left() + 1, y, rect.right() - 1, y);
    painter.restore();

    const QRectF area = QRectF(rect).adjusted(2, 4, -2, -2);

    // device utilization, filled
    QPainterPath fill = curve(m_device, area);
    if (!m_device.isEmpty()) {
        fill.lineTo(area.right(), area.bottom());
        fill.lineTo(area.left() + area.width() / (kHistory - 1) * (kHistory - m_device.size()), area.bottom());
        fill.closeSubpath();
        QColor tint = kDeviceColor;
        tint.setAlphaF(0.16);
        painter.fillPath(fill, tint);
    }
    painter.setPen(QPen(kTilerColor, 1.2));
    painter.drawPath(curve(m_tiler, area));
    painter.setPen(QPen(kRendererColor, 1.2));
    painter.drawPath(curve(m_renderer, area));
    painter.setPen(QPen(kDeviceColor, 2));
    painter.drawPath(curve(m_device, area));

    // legend under the chart
    const QFontMetrics fm(m_textFont);
    painter.setFont(m_textFont);
    int x = rect.left();
    const int y = rect.bottom() + 10;
    const struct { QString label; QColor color; } items[] = {
        {DApplication::translate("Process.Graph.View", "Device"), kDeviceColor},
        {DApplication::translate("Process.Graph.View", "Renderer"), kRendererColor},
        {DApplication::translate("Process.Graph.View", "Tiler"), kTilerColor},
    };
    for (const auto &item : items) {
        painter.setBrush(item.color);
        painter.setPen(Qt::NoPen);
        painter.drawEllipse(QRect(x, y + (fm.height() - 6) / 2, 6, 6));
        painter.setPen(palette.color(DPalette::TextTips));
        painter.drawText(QRect(x + 12, y, fm.horizontalAdvance(item.label), fm.height()), Qt::AlignVCenter, item.label);
        x += 12 + fm.horizontalAdvance(item.label) + 20;
    }
}

void GpuDetailPanel::paintFigures(QPainter &painter, const QRect &rect)
{
    const DPalette palette = DGuiApplicationHelper::instance()->applicationPalette();
    const QFontMetrics fm(m_textFont);
    const int line = fm.height() + 8;

    const QList<QPair<QString, QString>> rows = {
        {DApplication::translate("Process.Graph.View", "Utilization"), QStringLiteral("%1%").arg(m_device.isEmpty() ? 0 : m_device.last())},
        {DApplication::translate("Process.Graph.View", "Renderer"), QStringLiteral("%1%").arg(m_renderer.isEmpty() ? 0 : m_renderer.last())},
        {DApplication::translate("Process.Graph.View", "Tiler"), QStringLiteral("%1%").arg(m_tiler.isEmpty() ? 0 : m_tiler.last())},
        {DApplication::translate("Process.Graph.View", "Model"), m_model},
        {DApplication::translate("Process.Graph.View", "Cores"), m_cores > 0 ? QString::number(m_cores) : QStringLiteral("-")},
        {DApplication::translate("Process.Graph.View", "Memory in use"), formatUnit_memory_disk(m_memInUse, B, 1)},
        {DApplication::translate("Process.Graph.View", "Memory allocated"), formatUnit_memory_disk(m_memAllocated, B, 1)},
    };

    int labelWidth = 0;
    for (const auto &row : rows)
        labelWidth = qMax(labelWidth, fm.horizontalAdvance(row.first));

    int y = rect.top();
    for (const auto &row : rows) {
        painter.setFont(m_textFont);
        painter.setPen(palette.color(DPalette::TextTips));
        painter.drawText(QRect(rect.left(), y, labelWidth, fm.height()), Qt::AlignLeft | Qt::AlignVCenter, row.first);
        painter.setFont(m_titleFont);
        painter.setPen(palette.color(DPalette::TextTitle));
        const QRect value(rect.left() + labelWidth + 24, y, rect.width() - labelWidth - 24, fm.height());
        painter.drawText(value, Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(row.second, Qt::ElideRight, value.width()));
        y += line;
    }
}

void GpuDetailPanel::paintTop(QPainter &painter, const QRect &rect)
{
    const DPalette palette = DGuiApplicationHelper::instance()->applicationPalette();
    const QFontMetrics fm(m_textFont);

    painter.setFont(m_titleFont);
    painter.setPen(palette.color(DPalette::TextTitle));
    painter.drawText(QRect(rect.left(), rect.top(), rect.width(), fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                     DApplication::translate("Process.Graph.View", "Top GPU processes"));

    int y = rect.top() + fm.height() + 12;
    if (m_top.isEmpty()) {
        painter.setFont(m_textFont);
        painter.setPen(palette.color(DPalette::TextTips));
        painter.drawText(QRect(rect.left(), y, rect.width(), fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                         DApplication::translate("Process.Graph.View", "No process is using the GPU"));
        return;
    }

    const qreal maxGpu = m_top.first().gpu;
    QColor track = palette.color(DPalette::TextTips);
    track.setAlphaF(0.2);
    for (const TopProcess &proc : m_top) {
        const int iconSize = fm.height();
        proc.icon.paint(&painter, QRect(rect.left(), y, iconSize, iconSize));

        const QString value = QStringLiteral("%1%").arg(proc.gpu, 0, 'f', 1);
        const int valueWidth = fm.horizontalAdvance(QStringLiteral("100.0%"));
        painter.setFont(m_textFont);
        painter.setPen(palette.color(DPalette::TextTitle));
        const QRect name(rect.left() + iconSize + 8, y, rect.width() - iconSize - 8 - valueWidth - 8, fm.height());
        painter.drawText(name, Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(proc.name, Qt::ElideRight, name.width()));
        painter.drawText(QRect(rect.right() - valueWidth, y, valueWidth, fm.height()), Qt::AlignRight | Qt::AlignVCenter, value);

        // bar relative to the busiest process
        const QRectF bar(rect.left(), y + fm.height() + 4, rect.width(), 4);
        painter.setPen(Qt::NoPen);
        painter.setBrush(track);
        painter.drawRoundedRect(bar, 2, 2);
        painter.setBrush(kDeviceColor);
        painter.drawRoundedRect(QRectF(bar.left(), bar.top(), qMax(4.0, bar.width() * proc.gpu / maxGpu), bar.height()), 2, 2);

        y += fm.height() + 16;
    }
}

GpuDetailViewWidget::GpuDetailViewWidget(QWidget *parent)
    : BaseDetailViewWidget(parent)
    , m_panel(new GpuDetailPanel(this))
{
    setObjectName("GpuDetailViewWidget");
    setTitle(DApplication::translate("Process.Graph.Title", "GPU"));
    m_centralLayout->addWidget(m_panel);

    detailFontChanged(DApplication::font());
    onModelUpdate();
    connect(SystemMonitor::instance(), &SystemMonitor::statInfoUpdated, this, &GpuDetailViewWidget::onModelUpdate);
    connect(qobject_cast<QGuiApplication *>(DApplication::instance()), &DApplication::fontChanged,
            this, &GpuDetailViewWidget::detailFontChanged);
}

void GpuDetailViewWidget::onModelUpdate()
{
    setDetail(DeviceDB::instance()->gpuInfo()->model());
    m_panel->onModelUpdate();
}

void GpuDetailViewWidget::detailFontChanged(const QFont &font)
{
    BaseDetailViewWidget::detailFontChanged(font);
    m_panel->fontChanged(font);
}
