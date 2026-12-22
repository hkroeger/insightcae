/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */

#ifndef INSIGHT_QCHART_H
#define INSIGHT_QCHART_H

#include "toolkit_gui_export.h"
#include "base/resultelements/chart.h"

#include "qimage.h"

#include <QPixmap>

namespace insight {

class TOOLKIT_GUI_EXPORT QChart
 : public QImage
{
    Q_OBJECT

    /**
     * error message, if the chart could not be rendered.
     * Empty, if rendering succeeded.
     */
    QString renderError_;

public:
    declareType ( insight::Chart::typeName_() );

    /**
     * Renders the chart. Must not throw: the wrapper is created lazily
     * while the views are painted. If the constructor threw, the wrapper
     * would not be cached and every repaint (e.g. after dismissing the error
     * dialog) would retry and fail again, endlessly.
     */
    QChart(
        QObject* parent,
        IQHierarchicalDataModel* hdmodel,
        insight::hierarchicalData::Element* element );

    QVariant previewInformation(int role) const override;
    void createFullDisplay(QVBoxLayout *layout) override;
};

/**
 * @brief renderChartPixmap
 * renders the chart into a pixmap. Does not throw: if rendering fails,
 * a placeholder image is returned and the error message is stored in errorMessage.
 */
TOOLKIT_GUI_EXPORT QPixmap renderChartPixmap(
    const insight::Chart& chart,
    QString* errorMessage = nullptr );

} // namespace insight

#endif // INSIGHT_QCHART_H
