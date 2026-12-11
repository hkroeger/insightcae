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

#ifndef RESULTVIEWWINDOW_H
#define RESULTVIEWWINDOW_H

#include <QMainWindow>

#include "iqresultsetdisplayerwidget.h"
#include "iqresultsetcomparisonwidget.h"

namespace Ui {
class ResultViewWindow;
}

class ResultViewWindow : public QMainWindow
{
  Q_OBJECT

  IQResultSetDisplayerWidget *viewer_;

public:
  explicit ResultViewWindow(QWidget *parent = nullptr);
  ~ResultViewWindow();

  void loadResults(std::unique_ptr<insight::ResultSet> results);

private:
  Ui::ResultViewWindow *ui;
};



/**
 * @brief The ComparisonViewWindow class
 * shows several result sets side by side
 */
class ComparisonViewWindow : public QMainWindow
{
  Q_OBJECT

  insight::IQResultSetComparisonWidget *viewer_;

public:
  explicit ComparisonViewWindow(QWidget *parent = nullptr);

  void loadResults(
      std::vector<std::unique_ptr<insight::ResultSet> >&& results,
      const QStringList& labels );
};

#endif // RESULTVIEWWINDOW_H
