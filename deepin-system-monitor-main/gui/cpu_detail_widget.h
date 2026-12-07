// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd
// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CPU_DETAIL_WIDGET_H
#define CPU_DETAIL_WIDGET_H

#include <QWidget>
#include <DPushButton>
#include <QScrollArea>

#include "base/base_detail_view_widget.h"

class CPUInfoModel;
class QScrollArea;
class CPUDetailGrapTableItem : public QWidget
{
    Q_OBJECT

public:
    explicit CPUDetailGrapTableItem(CPUInfoModel *model, int index, QWidget *parent = nullptr);

    ~CPUDetailGrapTableItem();

    void setMode(int mode);

    inline void setMultiCoreMode(bool isMutilCoreMode) { m_isMutliCoreMode = isMutilCoreMode; }

    void sethorizontal(bool isHorizontalLast);

    void setVerticalLast(bool isVerticalLast);

    void setColor(QColor color);

    // Name drawn in tile mode, e.g. "P1" or "E3"
    void setLabel(const QString &label);

    // Samples already collected, newest first, so a new item starts with the
    // last 60 s instead of an empty chart
    void setHistory(const QList<qreal> &percents);

public slots:
    void updateStat();

protected:
    void paintEvent(QPaintEvent *event);

    void drawNormalMode(QPainter &painter);

    void drawSimpleMode(QPainter &painter);

    void drawTextMode(QPainter &painter);

    // One core of the per-core grid: name and current usage above a filled
    // 60 s curve
    void drawTileMode(QPainter &painter);

    //!
    //! \brief drawSingleCoreMode 绘制单核模式的视图
    //! \param painter 绘图工具类
    //!
    void drawSingleCoreMode(QPainter &painter);

    /**
     * @brief drawBackground
     * 绘制边框和表格线
     * @param painter
     * @param graphicRect
     */
    void drawBackground(QPainter &painter, const QRect &graphicRect);

private:
    QList<qreal>  m_cpuPercents;
    CPUInfoModel *m_cpuInfomodel = nullptr;
    QColor m_color;
    QString m_label;
    int m_mode  = 1;        //1:normal 2:simple 3:text 4:tile
    int m_index = -1;
    bool m_isHorizontalLast = false;
    bool m_isVerticalLast = false;
    bool m_isMutliCoreMode = false; // 是否多核显示
};

// Title row of a core group in the per-core grid: colored dot, group name and
// the group's current average usage
class CPUCoreGroupHeader : public QWidget
{
    Q_OBJECT

public:
    CPUCoreGroupHeader(const QString &title, const QColor &color, const QList<int> &cores, QWidget *parent = nullptr);

public slots:
    void updateStat();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_title;
    QColor m_color;
    QList<int> m_cores;
    qreal m_average = 0.;
};

class CPUDetailGrapTable : public QWidget
{
    Q_OBJECT
public:
    CPUDetailGrapTable(CPUInfoModel *model, QWidget *parent);

    //!
    //! \brief setMutliCoreMode 设置多核单核模式
    //! \param isMutliCoreMode 参数是否是多核模式
    //!
    void setMutliCoreMode(bool isMutliCoreMode);

    //!
    //! \brief setSingleModeLayout 设置单核模式布局
    //! \param model
    //!
    void setSingleModeLayout(CPUInfoModel *model);
    //!
    //! \brief setMultiModeLayout 设置多核模式布局
    //! \param model
    //!
    void setMultiModeLayout(CPUInfoModel *model);

private:
    void recordSample();

    bool m_isMutliCoreMode = false;

    CPUInfoModel *m_cpuInfoModel {};

    // last 31 samples (0..1, newest first), kept in both modes so switching
    // does not start the charts empty
    QList<qreal> m_allHistory;
    QVector<QList<qreal>> m_coreHistory;
};

class CPUDetailSummaryTable;
class CPUDetailWidget : public BaseDetailViewWidget
{
    Q_OBJECT

public:
    explicit CPUDetailWidget(QWidget *parent = nullptr);

private slots:
    void detailFontChanged(const QFont &font);

private:
    CPUDetailGrapTable *m_graphicsTable = nullptr;
    CPUDetailSummaryTable *m_summary = nullptr;
};

#endif // CPU_DETAIL_WIDGET_H
