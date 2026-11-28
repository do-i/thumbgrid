// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 do-i and thumbgrid contributors
// Part of thumbgrid, a fork of easymodo/qimgv (GPLv3).

#pragma once

#include <QPainter>
#include <QSplitter>

#include "settings.h"

// A tree-style resize triangle aligned with the grid edge of the handle.
class GripSplitterHandle : public QSplitterHandle {
public:
    GripSplitterHandle(Qt::Orientation orientation, QSplitter *parent) : QSplitterHandle(orientation, parent) {
        setAttribute(Qt::WA_Hover); // repaints on enter and leave
        setCursor(Qt::ArrowCursor);
    }

protected:
    void moveEvent(QMoveEvent *event) override {
        QSplitterHandle::moveEvent(event);
        update(); // The direction also changes after programmatic setSizes().
    }

    void paintEvent(QPaintEvent *) override {
        const ColorScheme &colors = settings->colorScheme();
        QPainter painter(this);
        painter.fillRect(rect(), colors.folderview);

        const bool horizontal = orientation() == Qt::Horizontal;
        const auto sizes = splitter()->sizes();
        const bool collapsed = !sizes.isEmpty() && sizes.first() == 0;
        const qreal edge = horizontal ? width() : height();
        const qreal center = (horizontal ? height() : width()) / 2.0;
        // Match the tree's small filled triangle: 4 px deep and 8 px tall.
        // No gap at the grid edge; the grid cells already provide spacing.
        const qreal base = collapsed ? edge - 4 : edge;
        const qreal tip = collapsed ? edge : edge - 4;
        QPolygonF triangle;
        if(horizontal)
            triangle << QPointF(base, center - 4) << QPointF(tip, center) << QPointF(base, center + 4);
        else
            triangle << QPointF(center - 4, base) << QPointF(center, tip) << QPointF(center + 4, base);

        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(underMouse() ? colors.accent : colors.text);
        painter.drawPolygon(triangle);
    }
};

class GripSplitter : public QSplitter {
public:
    using QSplitter::QSplitter;

protected:
    QSplitterHandle *createHandle() override {
        return new GripSplitterHandle(orientation(), this);
    }
};
