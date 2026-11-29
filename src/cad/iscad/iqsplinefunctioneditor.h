/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2026  Hannes Kroeger <hannes@kroegeronline.net>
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
 */

#ifndef IQSPLINEFUNCTIONEDITOR_H
#define IQSPLINEFUNCTIONEDITOR_H

#include <QMainWindow>

#include <functional>

#include "cadfunctions/splinefunction.h"
#include "cadfunctions/pointtable.h"

class QTableWidget;
class QComboBox;
class QLabel;
class QPushButton;
class QUndoStack;
class QChart;
class QLineSeries;
class QScatterSeries;
class QValueAxis;
class QAction;


/**
 * @brief The IQSplineFunctionEditor class
 * is a window for editing the support points of a SplineFunction.
 *
 * It shows the curve and its derivative (right axis) and a table of the support points.
 * Points can be dragged with the mouse or moved by the cursor keys
 * (step size changed with < and >). Values can be copied from and pasted to
 * a spreadsheet program and imported from or exported to CSV/ASCII files.
 *
 * The edited points are handed to the apply function on "Apply" and "OK".
 */
class IQSplineFunctionEditor
: public QMainWindow
{
  Q_OBJECT

public:
  typedef insight::cad::SplineFunction1D::Points Points;

  /**
   * @brief ApplyFunction
   * receives the edited points and the interpolation type,
   * returns true, if the result was accepted
   */
  typedef std::function<bool(const Points& points, bool linear)> ApplyFunction;

  struct State
  {
    Points points;
    bool linear;
    bool operator==(const State& o) const
    { return linear==o.linear && points==o.points; }
    bool operator!=(const State& o) const
    { return !operator==(o); }
  };

private:
  class ChartView;
  class StateChange;
  friend class ChartView;
  friend class StateChange;

  State state_, appliedState_;
  int selected_ = -1;
  int stepIndex_;

  ApplyFunction apply_;

  QUndoStack *undoStack_;

  ChartView *chartView_;
  QChart *chart_;
  QLineSeries *curve_, *derivative_;
  QScatterSeries *supportPoints_, *selectedPoint_;
  QValueAxis *axisX_, *axisY_, *axisDYDX_;

  QTableWidget *table_;
  QComboBox *interpolation_;
  QLabel *selectionLabel_, *stepLabel_;
  QPushButton *okButton_, *applyButton_;
  QAction *deleteAct_;

  bool updatingTable_ = false;

  // drag state
  bool dragging_ = false, dragMoved_ = false;
  bool keepView_ = false;
  State dragStartState_;

  // called by the undo command
  void setState(const State& s, int selected);

  /**
   * @brief commit
   * records a change in the undo stack and applies it
   * @param mergeId
   * consecutive changes with the same id >=0 are merged into one undo step
   */
  void commit(const State& newState, int selected, int mergeId=-1, const QString& text=QString());

  bool isValid(QString* reason=nullptr) const;
  bool isModified() const;

  void updateAll(bool rescale=true);
  void updateTable();
  void updateTableRow(int row);
  void updateChart(bool rescale);
  void updateStatus();
  void selectPoint(int i);

  double stepFraction() const;
  double xStep() const;
  double yStep() const;

  int findInsertPosition(double x) const;
  void insertPointAt(double x, double y);
  void movePoint(int i, double x, double y, bool clampX);
  QPointF clampToNeighbours(int i, const QPointF& p) const;

  Points tableToPoints(const insight::cad::NumericTable& t, int xcol, int ycol, int* skipped=nullptr) const;
  QList<int> selectedRows() const;

  void showTableContextMenu(const QPoint& pos);

protected:
  void closeEvent(QCloseEvent* e) override;
  bool eventFilter(QObject* o, QEvent* e) override;

public:
  IQSplineFunctionEditor(
      const Points& points,
      bool linear,
      ApplyFunction apply,
      const QString& title,
      QWidget* parent = nullptr );
  ~IQSplineFunctionEditor();

public Q_SLOTS:
  void importFile();
  void exportFile();
  void addPoint();
  void deleteSelectedPoints();
  void sortPoints();
  void copyToClipboard();
  void pasteFromClipboard(bool replaceAll=false);
  void increaseStep();
  void decreaseStep();

  bool applyChanges();
  void accept();
};

#endif // IQSPLINEFUNCTIONEDITOR_H
