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

#include "resultviewwindow.h"
#include "ui_resultviewwindow.h"
#include "iqaddfilterdialog.h"

#include <QFileDialog>
#include <QCheckBox>
#include <QDebug>

#include "base/cppextensions.h"

#include "rapidxml/rapidxml_print.hpp"


ResultViewWindow::ResultViewWindow(QWidget *parent) :
  QMainWindow(parent),
  viewer_(new IQResultSetDisplayerWidget(this)),
  ui(new Ui::ResultViewWindow)
{
  ui->setupUi(this);

  setWindowTitle("InsightCAE Result Set Viewer");
  setWindowIcon(QIcon(":/logo_insight_cae.png"));

  setCentralWidget(viewer_);


  connect(ui->actionLoad, &QAction::triggered, viewer_,
          [this]() { viewer_->loadResultSet(); } );

  connect(ui->actionSaveAs, &QAction::triggered,
          viewer_, &IQResultSetDisplayerWidget::saveResultSetAs );

  connect(ui->actionRender, &QAction::triggered, viewer_,
          std::bind(&IQResultSetDisplayerWidget::renderReport, viewer_, nullptr) );

  connect(ui->actionLoad_filter, &QAction::triggered,
          viewer_, &IQResultSetDisplayerWidget::loadFilter );

  connect(ui->actionSave_filter, &QAction::triggered,
          viewer_, &IQResultSetDisplayerWidget::saveFilter );
}




ResultViewWindow::~ResultViewWindow()
{
    delete ui;
}




void ResultViewWindow::loadResults(
    std::unique_ptr<insight::ResultSet> results )
{
    viewer_->loadResults(std::move(results));
}




ComparisonViewWindow::ComparisonViewWindow(QWidget *parent)
  : QMainWindow(parent),
    viewer_(new insight::IQResultSetComparisonWidget(this))
{
  setWindowTitle("InsightCAE Result Set Comparison");
  setWindowIcon(QIcon(":/logo_insight_cae.png"));
  setCentralWidget(viewer_);
  resize(1400, 900);
}




void ComparisonViewWindow::loadResults(
    std::vector<std::unique_ptr<insight::ResultSet> >&& results,
    const QStringList& labels )
{
  viewer_->loadResults(std::move(results), labels);
  setWindowTitle("InsightCAE Result Set Comparison - "+labels.join(", "));
}
