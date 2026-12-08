// Copyright (C) 2019 - 2026 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cpu_detail_widget.h"
#include "model/cpu_info_model.h"
#include "smooth_curve_generator.h"
#include "common/common.h"
#include "process/process_db.h"
#include "system/device_db.h"
#include "model/cpu_info_model.h"
#include "model/cpu_list_model.h"
#include "system/cpu_set.h"
#include "cpu_summary_view_widget.h"
#include "ddlog.h"

#include <DApplication>
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
#include <DApplicationHelper>
#else
#include <DGuiApplicationHelper>
#endif
#include <DPalette>
#include <DStyleHelper>
#include <DLabel>
#include <DFontSizeManager>

#include <QApplication>
#include <QDebug>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <QMouseEvent>
#include <QGridLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QScrollArea>
#include <QPaintEvent>

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

#include <algorithm>
#include <cmath>

DWIDGET_USE_NAMESPACE

using namespace common;
using namespace DDLog;

namespace {

// widest per-core grid row; groups with more cores wrap
const int kMaxCoreColumns = 6;

struct CoreGroup {
    QString title;
    QString prefix;     // tile label prefix ("P", "E"); empty means "CPU<n>"
    QColor color;
    QList<int> cores;   // logical CPU numbers
};

// Logical CPU numbers per cluster type ('P' performance, 'E' efficiency), from
// the cluster-type of each cpu node in the device tree
QMap<char, QList<int>> coreClusters()
{
    QMap<char, QList<int>> clusters;
    io_registry_entry_t cpus = IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/cpus");
    if (cpus == MACH_PORT_NULL)
        return clusters;

    io_iterator_t iter = MACH_PORT_NULL;
    if (IORegistryEntryGetChildIterator(cpus, kIODeviceTreePlane, &iter) == KERN_SUCCESS) {
        io_object_t cpu;
        while ((cpu = IOIteratorNext(iter))) {
            CFTypeRef type = IORegistryEntryCreateCFProperty(cpu, CFSTR("cluster-type"), kCFAllocatorDefault, 0);
            CFTypeRef id = IORegistryEntryCreateCFProperty(cpu, CFSTR("logical-cpu-id"), kCFAllocatorDefault, 0);
            if (type && id && CFGetTypeID(type) == CFDataGetTypeID() && CFGetTypeID(id) == CFNumberGetTypeID()
                    && CFDataGetLength(static_cast<CFDataRef>(type)) > 0) {
                int n = -1;
                CFNumberGetValue(static_cast<CFNumberRef>(id), kCFNumberIntType, &n);
                clusters[char(CFDataGetBytePtr(static_cast<CFDataRef>(type))[0])].append(n);
            }
            if (type)
                CFRelease(type);
            if (id)
                CFRelease(id);
            IOObjectRelease(cpu);
        }
        IOObjectRelease(iter);
    }
    IOObjectRelease(cpus);

    for (QList<int> &cores : clusters)
        std::sort(cores.begin(), cores.end());
    return clusters;
}

// Performance cores first, then efficiency cores. Falls back to a single group
// when the device tree does not describe every online CPU.
QList<CoreGroup> coreGroups(int cpuCount)
{
    const QMap<char, QList<int>> clusters = coreClusters();
    int described = 0;
    for (const QList<int> &cores : clusters)
        described += cores.size();

    QList<CoreGroup> groups;
    if (described == cpuCount && clusters.size() == clusters.count('P') + clusters.count('E')) {
        if (clusters.contains('P'))
            groups << CoreGroup {QCoreApplication::translate("CPUDetailGrapTable", "Performance cores (%1)").arg(clusters['P'].size()),
                                 "P", QColor("#1094D8"), clusters['P']};
        if (clusters.contains('E'))
            groups << CoreGroup {QCoreApplication::translate("CPUDetailGrapTable", "Efficiency cores (%1)").arg(clusters['E'].size()),
                                 "E", QColor("#00B4C7"), clusters['E']};
        return groups;
    }

    CoreGroup all {QCoreApplication::translate("CPUDetailGrapTable", "Cores (%1)").arg(cpuCount), QString(), QColor("#1094D8"), {}};
    for (int i = 0; i < cpuCount; ++i)
        all.cores << i;
    groups << all;
    return groups;
}

} // namespace

CPUDetailGrapTableItem::CPUDetailGrapTableItem(CPUInfoModel *model, int index, QWidget *parent): QWidget(parent), m_cpuInfomodel(model), m_index(index)
{
    qCDebug(app) << "CPUDetailGrapTableItem constructor for index" << index;
    m_cpuInfomodel = CPUInfoModel::instance();
    connect(m_cpuInfomodel, &CPUInfoModel::modelUpdated, this, &CPUDetailGrapTableItem::updateStat);
}

CPUDetailGrapTableItem::~CPUDetailGrapTableItem()
{
    // qCDebug(app) << "CPUDetailGrapTableItem destructor for index" << m_index;
}

void CPUDetailGrapTableItem::setMode(int mode)
{
    qCDebug(app) << "CPUDetailGrapTableItem::setMode" << mode;
    m_mode = mode;
    setToolTip((3 == m_mode || 4 == m_mode) ? ("CPU" + QString::number(m_index)) : "");
    update();
}

void CPUDetailGrapTableItem::setLabel(const QString &label)
{
    m_label = label;
    update();
}

void CPUDetailGrapTableItem::setHistory(const QList<qreal> &percents)
{
    m_cpuPercents = percents;
    update();
}

void CPUDetailGrapTableItem::sethorizontal(bool isHorizontalLast)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::sethorizontal: " << isHorizontalLast;
    m_isHorizontalLast = isHorizontalLast;
}

void CPUDetailGrapTableItem::setVerticalLast(bool isVerticalLast)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::setVerticalLast: " << isVerticalLast;
    m_isVerticalLast = isVerticalLast;
}

void CPUDetailGrapTableItem::setColor(QColor color)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::setColor";
    m_color = color;
    update();
}

void CPUDetailGrapTableItem::updateStat()
{
    qCDebug(app) << "CPUDetailGrapTableItem::updateStat";
    // 多核模式时保留原来逻辑
    if (m_isMutliCoreMode) {
        if (std::isnan(m_cpuInfomodel->cpuPercentList().value(m_index))) {
            m_cpuPercents.insert(0, 0);
        } else {
            m_cpuPercents.insert(0, m_cpuInfomodel->cpuPercentList().value(m_index) / 100.0);
        }
    } else {
        if (std::isnan(m_cpuInfomodel->cpuAllPercent())) {
            m_cpuPercents.insert(0, 0);
        } else {
            m_cpuPercents.insert(0, m_cpuInfomodel->cpuAllPercent() / 100.0);
        }
    }
    while (m_cpuPercents.count() > 31)
        m_cpuPercents.pop_back();

    update();
}

void CPUDetailGrapTableItem::paintEvent(QPaintEvent *event)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::paintEvent";
    Q_UNUSED(event)

    QPainter painter(this);

    if (1 == m_mode)
        drawNormalMode(painter);
    else if (2 == m_mode)
        drawSimpleMode(painter);
    else if (3 == m_mode)
        drawTextMode(painter);
    else if (4 == m_mode)
        drawTileMode(painter);
}

void CPUDetailGrapTableItem::drawTileMode(QPainter &painter)
{
    const int pensize = 1;
    auto palette = DGuiApplicationHelper::instance()->applicationPalette();

    QFont font = DApplication::font();
    font.setPointSizeF(font.pointSizeF() - 1);
    painter.setFont(font);
    painter.setRenderHints(QPainter::Antialiasing);
    const int textHeight = painter.fontMetrics().height();

    const QRect textRect(pensize, 0, width() - 2 * pensize, textHeight);
    painter.setPen(palette.color(DPalette::TextTips));
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, m_label);

    QFont valueFont = font;
    valueFont.setWeight(QFont::Medium);
    painter.setFont(valueFont);
    painter.setPen(palette.color(QPalette::Text));
    painter.drawText(textRect, Qt::AlignRight | Qt::AlignVCenter,
                     QString("%1%").arg(qRound(m_cpuPercents.value(0) * 100)));

    const QRect graphicRect(pensize, textHeight + 2, width() - 2 * pensize, height() - textHeight - 2 - pensize);
    drawBackground(painter, graphicRect);

    if (m_cpuPercents.isEmpty())
        return;

    painter.setClipRect(graphicRect);

    // newest sample at the right edge, 30 intervals back to the left edge
    auto pointAt = [&](int i) {
        return QPointF(graphicRect.x() + graphicRect.width() * (1.0 - i / 30.0),
                       graphicRect.y() + (1.0 - m_cpuPercents.value(i)) * graphicRect.height());
    };
    QPainterPath curve;
    QPointF sp = pointAt(0);
    curve.moveTo(sp);
    for (int i = 1; i <= 30 && i < m_cpuPercents.count(); ++i) {
        const QPointF ep = pointAt(i);
        curve.cubicTo(QPointF((sp.x() + ep.x()) / 2, sp.y()), QPointF((sp.x() + ep.x()) / 2, ep.y()), ep);
        sp = ep;
    }

    QPainterPath area = curve;
    area.lineTo(sp.x(), graphicRect.bottom() + 1);
    area.lineTo(graphicRect.right() + 1, graphicRect.bottom() + 1);
    area.closeSubpath();
    QColor fill = m_color;
    fill.setAlphaF(0.2);
    painter.fillPath(area, fill);

    painter.setPen(QPen(m_color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(curve);
}

void CPUDetailGrapTableItem::drawNormalMode(QPainter &painter)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::drawNormalMode";
    const int pensize = 1;
    QFont font = DApplication::font();
    font.setPointSizeF(font.pointSizeF() - 1);
    painter.setFont(font);

    QFont midFont = font;
    midFont.setPointSizeF(font.pointSizeF() - 1);

    int textHeight = painter.fontMetrics().height();
    //draw background
    QRect graphicRect = QRect(pensize, textHeight, this->width() - 2 * pensize, this->height() - textHeight - QFontMetrics(midFont).height());
    drawBackground(painter, graphicRect);

    //draw text
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    auto *dAppHelper = DApplicationHelper::instance();
#else
    auto *dAppHelper = DGuiApplicationHelper::instance();
#endif
    auto palette = dAppHelper->applicationPalette();
    painter.setPen(palette.color(DPalette::TextTips));
    painter.setRenderHints(QPainter::Antialiasing);

    if (m_isMutliCoreMode) {
        // qCDebug(app) << "m_isMutliCoreMode";
        painter.drawText(QRect(pensize, 0, this->width() - 2 * pensize, textHeight), Qt::AlignLeft | Qt::AlignTop, "CPU" + QString::number(m_index));
    } else {
        // qCDebug(app) << "m_isMutliCoreMode not";
        painter.drawText(QRect(pensize, 0, this->width() - 2 * pensize, textHeight), Qt::AlignLeft | Qt::AlignTop, "CPU");
    }


    painter.setFont(midFont);
    int midTextHeight = painter.fontMetrics().height();

    painter.save();
    QColor midTextColor(palette.color(DPalette::ToolTipText));
    midTextColor.setAlphaF(0.3);
    QPen midTextPen = painter.pen();
    midTextPen.setColor(midTextColor);
    painter.setPen(midTextPen);
    painter.drawText(QRect(pensize, 0, this->width() - 2 * pensize, textHeight), Qt::AlignRight | Qt::AlignBottom, "100%");
    painter.drawText(QRect(pensize, graphicRect.bottom() + pensize, this->width() - 2 * pensize, midTextHeight), Qt::AlignLeft | Qt::AlignVCenter, tr("60 seconds"));
    painter.drawText(QRect(pensize, graphicRect.bottom() + pensize, this->width() - 2 * pensize, midTextHeight), Qt::AlignRight | Qt::AlignVCenter, "0");
    painter.restore();

    // draw cpu
    painter.setClipRect(graphicRect);
    if (m_cpuPercents.count() > 0) {
        painter.setPen(QPen(m_color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);

        QPainterPath Painterpath;

        QPointF sp = QPointF(graphicRect.width() + graphicRect.x(), (1.0 - m_cpuPercents.value(0)) * graphicRect.height() + graphicRect.y());
        Painterpath.moveTo(sp);

        for (int i = 0; i < 30; ++i) {
            if (m_cpuPercents.count() > i) {
                QPointF ep = QPointF((graphicRect.width() - static_cast<double>(graphicRect.width()) / (30.0 / static_cast<double>(i + 1))) + graphicRect.x(), (1.0 - m_cpuPercents.value(i + 1)) * graphicRect.height() + graphicRect.y());
                QPointF c1 = QPointF((sp.x() + ep.x()) / 2, sp.y());
                QPointF c2 = QPointF((sp.x() + ep.x()) / 2, ep.y());
                Painterpath.cubicTo(c1, c2, ep);
                sp = ep;
            }
        }

        painter.drawPath(Painterpath);
    }
}

void CPUDetailGrapTableItem::drawSimpleMode(QPainter &painter)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::drawSimpleMode";
    //draw background
    const int pensize = 1;
    QRect graphicRect = QRect(pensize, pensize, this->width() - 2 * pensize, this->height() - 2 * pensize);
    drawBackground(painter, graphicRect);

    // draw cpu
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setClipRect(graphicRect);

    if (m_cpuPercents.count() > 0) {
        painter.setPen(QPen(m_color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);

        QPainterPath Painterpath;

        QPointF sp = QPointF(graphicRect.width() + graphicRect.x(), (1.0 - m_cpuPercents.value(0)) * graphicRect.height() + graphicRect.y());
        Painterpath.moveTo(sp);

        for (int i = 0; i < 30; ++i) {
            if (m_cpuPercents.count() > i) {
                QPointF ep = QPointF((graphicRect.width() - static_cast<double>(graphicRect.width()) / (30.0 / static_cast<double>(i + 1))) + graphicRect.x(), (1.0 - m_cpuPercents.value(i + 1)) * graphicRect.height() + graphicRect.y());
                QPointF c1 = QPointF((sp.x() + ep.x()) / 2, sp.y());
                QPointF c2 = QPointF((sp.x() + ep.x()) / 2, ep.y());
                Painterpath.cubicTo(c1, c2, ep);
                sp = ep;
            }
        }

        painter.drawPath(Painterpath);
    }
}

void CPUDetailGrapTableItem::drawTextMode(QPainter &painter)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::drawTextMode";
    QRect rect = QRect(0, 0, this->width() - (m_isHorizontalLast ? 1 : 0), this->height() - (m_isVerticalLast ? 1 : 0));

    // draw frame
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    auto *dAppHelper = DApplicationHelper::instance();
#else
    auto *dAppHelper = DGuiApplicationHelper::instance();
#endif
    auto palette = dAppHelper->applicationPalette();
    QColor frameColor = palette.color(DPalette::FrameBorder);
    painter.setPen(frameColor);
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(rect);

    painter.setPen(m_color);
    painter.drawText(rect, Qt::AlignCenter, QString::number(m_cpuPercents.value(0) * 100, 'f', 1) + "%");
}

void CPUDetailGrapTableItem::drawSingleCoreMode(QPainter &painter)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::drawSingleCoreMode";
    const int pensize = 1;
    QFont font = DApplication::font();
    font.setPointSizeF(font.pointSizeF() - 1);
    painter.setFont(font);

    QFont midFont = font;
    midFont.setPointSizeF(font.pointSizeF() - 1);

    int textHeight = painter.fontMetrics().height();
    //draw background
    QRect graphicRect = QRect(pensize, textHeight, this->width() - 2 * pensize, this->height() - textHeight - QFontMetrics(midFont).height());
    drawBackground(painter, graphicRect);

    //draw text
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    auto *dAppHelper = DApplicationHelper::instance();
#else
    auto *dAppHelper = DGuiApplicationHelper::instance();
#endif
    auto palette = dAppHelper->applicationPalette();
    painter.setPen(palette.color(DPalette::TextTips));
    painter.setRenderHints(QPainter::Antialiasing);

    painter.drawText(QRect(pensize, 0, this->width() - 2 * pensize, textHeight), Qt::AlignLeft | Qt::AlignTop, "CPU" + QString::number(m_index));

    painter.setFont(midFont);
    int midTextHeight = painter.fontMetrics().height();

    painter.drawText(QRect(pensize, 0, this->width() - 2 * pensize, textHeight), Qt::AlignRight | Qt::AlignBottom, "100%");
    painter.drawText(QRect(pensize, graphicRect.bottom() + pensize, this->width() - 2 * pensize, midTextHeight), Qt::AlignLeft | Qt::AlignVCenter, tr("60 seconds"));
    painter.drawText(QRect(pensize, graphicRect.bottom() + pensize, this->width() - 2 * pensize, midTextHeight), Qt::AlignRight | Qt::AlignVCenter, "0");

    // draw cpu
    painter.setClipRect(graphicRect);
    if (m_cpuPercents.count() > 0) {
        painter.setPen(QPen(m_color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);

        QPainterPath Painterpath;

        QPointF sp = QPointF(graphicRect.width() + graphicRect.x(), (1.0 - m_cpuPercents.value(0)) * graphicRect.height() + graphicRect.y());
        Painterpath.moveTo(sp);

        for (int i = 0; i < 30; ++i) {
            if (m_cpuPercents.count() > 0) {
                QPointF ep = QPointF((graphicRect.width() - static_cast<double>(graphicRect.width()) / (30.0 / static_cast<double>(1))) + graphicRect.x(), (1.0 - m_cpuPercents.value(1)) * graphicRect.height() + graphicRect.y());
                QPointF c1 = QPointF((sp.x() + ep.x()) / 2, sp.y());
                QPointF c2 = QPointF((sp.x() + ep.x()) / 2, ep.y());
                Painterpath.cubicTo(c1, c2, ep);
                sp = ep;
            }
        }

        painter.drawPath(Painterpath);
    }
}

void CPUDetailGrapTableItem::drawBackground(QPainter &painter, const QRect &graphicRect)
{
    // qCDebug(app) << "CPUDetailGrapTableItem::drawBackground";
    // draw frame
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    auto *dAppHelper = DApplicationHelper::instance();
#else
    auto *dAppHelper = DGuiApplicationHelper::instance();
#endif
    auto palette = dAppHelper->applicationPalette();
    QColor frameColor = palette.color(DPalette::TextTips);
    frameColor.setAlphaF(0.3);

    painter.setPen(QPen(frameColor, 1));
    painter.setBrush(palette.color(QPalette::Base));
    painter.drawRect(graphicRect);

    // draw grid
    QPen gridPen;
    QVector<qreal> dashes;
    qreal space = 2;
    dashes << space << space;
    gridPen.setDashPattern(dashes);
    gridPen.setColor(frameColor);
    //set to 0 lead to line with always 1px
    gridPen.setWidth(0);
    painter.setPen(gridPen);
    int section = 10;

    int totalHeight = graphicRect.height() - 2;
    int currentHeight = graphicRect.y() + section;
    while (currentHeight < totalHeight + graphicRect.y()) {
        painter.drawLine(graphicRect.x() + 1, currentHeight, graphicRect.x() + graphicRect.width() - 1, currentHeight);
        currentHeight += section;
    }

    int totalWidth = graphicRect.width() - 2;
    int currentWidth = graphicRect.x() + section;
    while (currentWidth < totalWidth + graphicRect.x()) {
        painter.drawLine(currentWidth, graphicRect.y() + 1, currentWidth, graphicRect.y() + graphicRect.height() - 1);
        currentWidth += section;
    }
}

CPUDetailWidget::CPUDetailWidget(QWidget *parent) : BaseDetailViewWidget(parent)
{
    qCDebug(app) << "CPUDetailWidget constructor";
    this->setObjectName("CPUDetailWidget");

    TimePeriod period(TimePeriod::kNoPeriod, {2, 0});
    CPUInfoModel *cpuInfomodel = CPUInfoModel::instance();

    m_graphicsTable = new CPUDetailGrapTable(cpuInfomodel, this);
    // the switch button restores the last mode chosen
    if (m_isMultiCoreMode)
        m_graphicsTable->setMutliCoreMode(true);
    m_summary  = new  CPUDetailSummaryTable(cpuInfomodel, this);
    m_summary->setObjectName("Summary");
    m_summary->setAccessibleName("Summary");

    m_centralLayout->addWidget(m_graphicsTable);
    m_centralLayout->addWidget(m_summary);

    setTitle(DApplication::translate("Process.Graph.View", "CPU"));
    setDetail(cpuInfomodel->cpuSet()->modelName());

    detailFontChanged(DApplication::font());

    connect(this, &CPUDetailWidget::sigClickSwitchMutliCoreButton, this, [ = ](bool isMutliCoreMode) {
        m_graphicsTable->setMutliCoreMode(isMutliCoreMode);
    });

    connect(dynamic_cast<QGuiApplication *>(DApplication::instance()), &DApplication::fontChanged,
            this, &CPUDetailWidget::detailFontChanged);
}

void CPUDetailWidget::detailFontChanged(const QFont &font)
{
    qCDebug(app) << "CPUDetailWidget::detailFontChanged";
    BaseDetailViewWidget::detailFontChanged(font);
    m_summary->fontChanged(font);
}

CPUDetailGrapTable::CPUDetailGrapTable(CPUInfoModel *model, QWidget *parent): QWidget(parent)
{
    qCDebug(app) << "CPUDetailGrapTable constructor";
    // connected before any item, so items created on a later update already
    // see that update's sample in the history
    connect(model, &CPUInfoModel::modelUpdated, this, &CPUDetailGrapTable::recordSample);
    if (m_isMutliCoreMode) {
        qCDebug(app) << "Setting multi-core layout";
        setMultiModeLayout(model);
    } else {
        qCDebug(app) << "Setting single-core layout";
        setSingleModeLayout(model);
    }
    m_cpuInfoModel = model;
}

void CPUDetailGrapTable::recordSample()
{
    auto push = [](QList<qreal> &history, qreal percent) {
        history.prepend(std::isnan(percent) ? 0. : percent / 100.0);
        while (history.size() > 31)
            history.removeLast();
    };

    push(m_allHistory, m_cpuInfoModel->cpuAllPercent());
    const QList<qreal> percents = m_cpuInfoModel->cpuPercentList();
    if (m_coreHistory.size() < percents.size())
        m_coreHistory.resize(percents.size());
    for (int i = 0; i < percents.size(); ++i)
        push(m_coreHistory[i], percents.at(i));
}

void CPUDetailGrapTable::setMutliCoreMode(bool isMutliCoreMode)
{
    qCDebug(app) << "CPUDetailGrapTable::setMutliCoreMode" << isMutliCoreMode;
    m_isMutliCoreMode = isMutliCoreMode;
    // 获取当前布局所有的子控件，删除子控件
    QLayout *p = this->layout();
    while (p->count()) {
        QWidget *pWidget = p->itemAt(0)->widget();
        pWidget->setParent(nullptr);
        p->removeWidget(pWidget);
        delete pWidget;
    }
    this->layout()->removeItem(this->layout()->itemAt(0));
    delete this->layout();
    if (m_isMutliCoreMode) {
        qCDebug(app) << "Switching to multi-core layout";
        setMultiModeLayout(m_cpuInfoModel);
    } else {
        qCDebug(app) << "Switching to single-core layout";
        setSingleModeLayout(m_cpuInfoModel);
    }
}

void CPUDetailGrapTable::setSingleModeLayout(CPUInfoModel *model)
{
    qCDebug(app) << "CPUDetailGrapTable::setSingleModeLayout";
    QGridLayout  *graphicsLayout = new QGridLayout(this);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    graphicsLayout->setMargin(0);
#else
    graphicsLayout->setContentsMargins(0, 0, 0, 0);
#endif
    graphicsLayout->setHorizontalSpacing(10);
    graphicsLayout->setVerticalSpacing(10);

    QColor cpuColor("#1094D8");

    CPUDetailGrapTableItem *item = new CPUDetailGrapTableItem(model, 0, this);
    item->setMode(1);
    item->setMultiCoreMode(false);
    item->setColor(cpuColor);
    item->setHistory(m_allHistory);
    graphicsLayout->addWidget(item, 0, 0);

    setLayout(graphicsLayout);
}

void CPUDetailGrapTable::setMultiModeLayout(CPUInfoModel *model)
{
    qCDebug(app) << "CPUDetailGrapTable::setMultiModeLayout";
    QGridLayout  *graphicsLayout = new QGridLayout(this);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    graphicsLayout->setMargin(0);
#else
    graphicsLayout->setContentsMargins(0, 0, 0, 0);
#endif
    graphicsLayout->setHorizontalSpacing(10);
    graphicsLayout->setVerticalSpacing(10);

    graphicsLayout->setVerticalSpacing(6);

    const QList<CoreGroup> groups = coreGroups(int(sysconf(_SC_NPROCESSORS_ONLN)));

    // the same column count for every group keeps all tiles the same width
    int columns = 1;
    for (const CoreGroup &group : groups)
        columns = qMax(columns, qMin(int(group.cores.size()), kMaxCoreColumns));
    for (int c = 0; c < columns; ++c)
        graphicsLayout->setColumnStretch(c, 1);

    int row = 0;
    for (const CoreGroup &group : groups) {
        auto *header = new CPUCoreGroupHeader(group.title, group.color, group.cores, this);
        graphicsLayout->addWidget(header, row++, 0, 1, columns);

        for (int i = 0; i < group.cores.size(); ++i) {
            const int core = group.cores.at(i);
            auto *item = new CPUDetailGrapTableItem(model, core, this);
            item->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            item->setMode(4);
            item->setMultiCoreMode(true);
            item->setColor(group.color);
            item->setHistory(m_coreHistory.value(core));
            item->setLabel(group.prefix.isEmpty() ? QString("CPU%1").arg(core)
                                                  : group.prefix + QString::number(i + 1));
            graphicsLayout->addWidget(item, row + i / columns, i % columns);
        }
        const int tileRows = int(group.cores.size() + columns - 1) / columns;
        for (int r = row; r < row + tileRows; ++r)
            graphicsLayout->setRowStretch(r, 1);
        row += tileRows;
    }

    setLayout(graphicsLayout);
}

CPUCoreGroupHeader::CPUCoreGroupHeader(const QString &title, const QColor &color, const QList<int> &cores, QWidget *parent)
    : QWidget(parent), m_title(title), m_color(color), m_cores(cores)
{
    QFont font = DApplication::font();
    font.setPointSizeF(font.pointSizeF() - 1);
    setFont(font);
    setFixedHeight(QFontMetrics(font).height() + 6);
    connect(CPUInfoModel::instance(), &CPUInfoModel::modelUpdated, this, &CPUCoreGroupHeader::updateStat);
    updateStat();
}

void CPUCoreGroupHeader::updateStat()
{
    const QList<qreal> percents = CPUInfoModel::instance()->cpuPercentList();
    qreal sum = 0.;
    int n = 0;
    for (int core : m_cores) {
        const qreal v = percents.value(core, qQNaN());
        if (!std::isnan(v)) {
            sum += v;
            ++n;
        }
    }
    m_average = n ? sum / n : 0.;
    update();
}

void CPUCoreGroupHeader::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto palette = DGuiApplicationHelper::instance()->applicationPalette();

    const int dot = 8;
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_color);
    painter.drawEllipse(QRectF(1, (height() - dot) / 2.0, dot, dot));

    const QRect textRect = rect().adjusted(dot + 8, 0, -1, 0);
    painter.setPen(palette.color(DPalette::TextTips));
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, m_title);
    painter.drawText(textRect, Qt::AlignRight | Qt::AlignVCenter, tr("Average %1%").arg(qRound(m_average)));
}
