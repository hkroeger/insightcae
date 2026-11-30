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

#include "iqsplinefunctioneditor.h"

#include "base/linearalgebra.h"
#include "base/translations.h"
#include "base/exception.h"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextStream>
#include <QToolBar>
#include <QUndoStack>
#include <QVBoxLayout>

#include <QtCharts/QChart>
#include <QtCharts/QChartView>
#include <QtCharts/QLegend>
#include <QtCharts/QLegendMarker>
#include <QtCharts/QLineSeries>
#include <QtCharts/QScatterSeries>
#include <QtCharts/QValueAxis>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>


namespace {

const int numSteps = 12;  // 0.01% ... 50%
const int defaultStepIndex = 6; // 1%
const double pickRadius = 8.; // pixel

double stepFractionForIndex(int i)
{
  const double m[3] = {1., 2., 5.};
  return m[i%3] * std::pow(10., i/3 - 4);
}

QString formatValue(double v)
{
  return QString::number(v, 'g', 10);
}

bool parseValue(const QString& t, double& v)
{
  bool ok=false;
  v=QLocale::c().toDouble(t.trimmed(), &ok);
  if (!ok) v=QLocale().toDouble(t.trimmed(), &ok);
  return ok && std::isfinite(v);
}

/**
 * set a tight range with dynamic ticks at "nice" intervals
 * (applyNiceNumbers would extend the range too much)
 */
void setAxisRange(QValueAxis* a, double mi, double ma)
{
  if (!std::isfinite(mi) || !std::isfinite(ma) || !(ma>mi))
    return;

  // Switch to fixed ticks before changing the range: with dynamic ticks,
  // the new range would be laid out with the old tick interval first.
  // After a large range change (e.g. when the derivative appears),
  // this creates millions of ticks and freezes the GUI.
  a->setTickType(QValueAxis::TicksFixed);
  a->setTickCount(7);
  a->setRange(mi, ma);
  a->setLabelFormat("%g");

  double raw=(ma-mi)/6.;
  double mag=std::pow(10., std::floor(std::log10(raw)));
  double f=raw/mag;
  double nice = (f<1.5 ? 1. : f<3.5 ? 2. : f<7.5 ? 5. : 10.)*mag;
  if (std::isfinite(nice) && nice>0. && (ma-mi)/nice<=50.)
  {
    // anchor next to the range: Qt steps from the anchor to the range
    double anchor=std::floor(mi/nice)*nice;
    if (std::isfinite(anchor))
    {
      a->setTickAnchor(anchor);
      a->setTickInterval(nice);
      a->setTickType(QValueAxis::TicksDynamic);

      // enough digits to distinguish neighbouring ticks
      double maxAbs=std::max(std::fabs(mi), std::fabs(ma));
      int niceExp=int(std::floor(std::log10(nice)+1e-9));
      if (maxAbs<1e7 && niceExp>=-6)
      {
        a->setLabelFormat(QString("%.%1f").arg(std::max(0, -niceExp)));
      }
      else
      {
        int sig=int(std::floor(std::log10(maxAbs))) - niceExp + 2;
        a->setLabelFormat(QString("%.%1g").arg(std::clamp(sig, 3, 15)));
      }
    }
  }
}


/**
 * sort the points by ascending x.
 * Appends a note about duplicate x-values to msg.
 * @return true, if the order was changed
 */
bool sortByX(IQSplineFunctionEditor::Points& pts, QString& msg)
{
  auto org=pts;
  std::stable_sort(pts.begin(), pts.end(),
                   [](const std::pair<double,double>& a, const std::pair<double,double>& b)
                   { return a.first<b.first; } );
  for (std::size_t i=1; i<pts.size(); ++i)
  {
    if (pts[i].first==pts[i-1].first)
    {
      msg+=QString(_(" Duplicate x-value %1: please remove or move one of the points."))
               .arg(formatValue(pts[i].first));
      break;
    }
  }
  return pts!=org;
}

void range(double& mi, double& ma)
{
  if (!(ma>mi))
  {
    double d = std::max(1e-3, 0.5*std::fabs(mi));
    mi-=d;
    ma+=d;
  }
  else
  {
    double d=0.05*(ma-mi);
    mi-=d;
    ma+=d;
  }
}

}



// ===================================================================
// undo command

class IQSplineFunctionEditor::StateChange
    : public QUndoCommand
{
  IQSplineFunctionEditor* editor_;
  State before_, after_;
  int selBefore_, selAfter_;
  int id_;

public:
  StateChange(
      IQSplineFunctionEditor* editor,
      const State& before, int selBefore,
      const State& after, int selAfter,
      int id, const QString& text )
    : QUndoCommand(text),
      editor_(editor),
      before_(before), after_(after),
      selBefore_(selBefore), selAfter_(selAfter),
      id_(id)
  {}

  int id() const override { return id_; }

  bool mergeWith(const QUndoCommand* other) override
  {
    auto o=static_cast<const StateChange*>(other);
    if (o->selBefore_!=selAfter_) return false;
    after_=o->after_;
    selAfter_=o->selAfter_;
    return true;
  }

  void undo() override { editor_->setState(before_, selBefore_); }
  void redo() override { editor_->setState(after_, selAfter_); }
};



// ===================================================================
// chart view with mouse and keyboard interaction

class IQSplineFunctionEditor::ChartView
    : public QChartView
{
  IQSplineFunctionEditor* e_;

  QPointF toChart(const QPoint& viewPos) const
  {
    return chart()->mapFromScene(mapToScene(viewPos));
  }

  QPointF toValue(const QPoint& viewPos) const
  {
    return chart()->mapToValue(toChart(viewPos), e_->supportPoints_);
  }

  int pick(const QPoint& viewPos) const
  {
    QPointF cp=toChart(viewPos);
    int best=-1;
    double bestDist=pickRadius;
    const auto& pts=e_->state_.points;
    for (int i=0; i<int(pts.size()); ++i)
    {
      QPointF pp=chart()->mapToPosition(
          QPointF(pts[i].first, pts[i].second), e_->supportPoints_ );
      double d=std::hypot(pp.x()-cp.x(), pp.y()-cp.y());
      if (d<=bestDist)
      {
        best=i;
        bestDist=d;
      }
    }
    return best;
  }

public:
  ChartView(QChart* c, IQSplineFunctionEditor* e)
    : QChartView(c), e_(e)
  {
    setRenderHint(QPainter::Antialiasing);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setContextMenuPolicy(Qt::DefaultContextMenu);
  }

protected:
  void mousePressEvent(QMouseEvent* ev) override
  {
    setFocus();
    if (ev->button()==Qt::LeftButton)
    {
      int i=pick(ev->pos());
      e_->selectPoint(i);
      if (i>=0)
      {
        e_->dragging_=true;
        e_->dragMoved_=false;
        e_->dragStartState_=e_->state_;
        setCursor(Qt::ClosedHandCursor);
      }
      ev->accept();
      return;
    }
    QChartView::mousePressEvent(ev);
  }

  void mouseMoveEvent(QMouseEvent* ev) override
  {
    if (e_->dragging_ && e_->selected_>=0)
    {
      QPointF v=toValue(ev->pos());
      e_->movePoint(e_->selected_, v.x(), v.y(), true);
      e_->dragMoved_=true;
      ev->accept();
      return;
    }
    setCursor( pick(ev->pos())>=0 ? Qt::OpenHandCursor : Qt::ArrowCursor );
    QChartView::mouseMoveEvent(ev);
  }

  void mouseReleaseEvent(QMouseEvent* ev) override
  {
    if (e_->dragging_)
    {
      e_->dragging_=false;
      setCursor(Qt::OpenHandCursor);
      if (e_->dragMoved_)
      {
        State moved=e_->state_;
        int sel=e_->selected_;
        // restore the state before the drag and record the change
        e_->state_=e_->dragStartState_;
        e_->commit(moved, sel, -1, _("Move point"));
      }
      ev->accept();
      return;
    }
    QChartView::mouseReleaseEvent(ev);
  }

  void mouseDoubleClickEvent(QMouseEvent* ev) override
  {
    if (ev->button()==Qt::LeftButton && pick(ev->pos())<0)
    {
      QPointF v=toValue(ev->pos());
      e_->insertPointAt(v.x(), v.y());
      ev->accept();
      return;
    }
    QChartView::mouseDoubleClickEvent(ev);
  }

  void contextMenuEvent(QContextMenuEvent* ev) override
  {
    int i=pick(ev->pos());
    QPointF v=toValue(ev->pos());
    if (i>=0) e_->selectPoint(i);

    QMenu menu;
    auto *ins=menu.addAction(_("Insert point here"));
    connect(ins, &QAction::triggered, ins,
            [this,v]() { e_->insertPointAt(v.x(), v.y()); } );
    auto *del=menu.addAction(_("Delete point"));
    del->setEnabled(i>=0 && e_->state_.points.size()>2);
    connect(del, &QAction::triggered, e_,
            &IQSplineFunctionEditor::deleteSelectedPoints );
    menu.addSeparator();
    auto *fit=menu.addAction(_("Fit view"));
    connect(fit, &QAction::triggered, fit,
            [this]() { e_->updateChart(true); } );
    menu.exec(ev->globalPos());
  }

  void keyPressEvent(QKeyEvent* ev) override
  {
    const auto& pts=e_->state_.points;
    int n=int(pts.size());
    int sel=e_->selected_;

    if (ev->text()==">") { e_->increaseStep(); return; }
    if (ev->text()=="<") { e_->decreaseStep(); return; }

    switch (ev->key())
    {
      case Qt::Key_Left:
      case Qt::Key_Right:
      case Qt::Key_Up:
      case Qt::Key_Down:
        if (sel>=0 && sel<n)
        {
          double x=pts[sel].first, y=pts[sel].second;
          switch (ev->key())
          {
            case Qt::Key_Left: x-=e_->xStep(); break;
            case Qt::Key_Right: x+=e_->xStep(); break;
            case Qt::Key_Up: y+=e_->yStep(); break;
            case Qt::Key_Down: y-=e_->yStep(); break;
          }
          State ns=e_->state_;
          QPointF p=e_->clampToNeighbours(sel, QPointF(x, y));
          ns.points[sel]={p.x(), p.y()};
          // merge consecutive keyboard moves of the same point,
          // keep the view (the step depends on the axis range)
          e_->keepView_=true;
          e_->commit(ns, sel, 1, _("Move point"));
          e_->keepView_=false;
        }
        else if (n>0)
        {
          e_->selectPoint(0);
        }
        return;

      case Qt::Key_PageUp:
        if (n>0) e_->selectPoint( sel<0 ? n-1 : std::max(0, sel-1) );
        return;
      case Qt::Key_PageDown:
        if (n>0) e_->selectPoint( sel<0 ? 0 : std::min(n-1, sel+1) );
        return;
      case Qt::Key_Home:
        if (n>0) e_->selectPoint(0);
        return;
      case Qt::Key_End:
        if (n>0) e_->selectPoint(n-1);
        return;
      case Qt::Key_Delete:
      case Qt::Key_Backspace:
        e_->deleteSelectedPoints();
        return;
      case Qt::Key_Insert:
        e_->addPoint();
        return;
      case Qt::Key_Escape:
        e_->selectPoint(-1);
        return;
    }
    QChartView::keyPressEvent(ev);
  }
};



// ===================================================================
// editor window

IQSplineFunctionEditor::IQSplineFunctionEditor(
    const Points& points,
    bool linear,
    ApplyFunction apply,
    const QString& title,
    QWidget* parent )
  : QMainWindow(parent, Qt::Window),
    state_{points, linear},
    appliedState_{points, linear},
    stepIndex_(defaultStepIndex),
    apply_(apply),
    undoStack_(new QUndoStack(this))
{
  setAttribute(Qt::WA_DeleteOnClose);
  setWindowTitle(title.isEmpty() ? QString(_("Edit Spline Function")) : title);

  // ---- chart
  chart_ = new QChart;
  curve_ = new QLineSeries;
  curve_->setName(_("y(x)"));
  derivative_ = new QLineSeries;
  derivative_->setName(_("dy/dx (right axis)"));
  {
    QPen p(QColor(0xE0, 0x70, 0x10));
    p.setWidthF(1.5);
    p.setStyle(Qt::DashLine);
    derivative_->setPen(p);
  }
  {
    QPen p(QColor(0x20, 0x60, 0xC0));
    p.setWidthF(2.);
    curve_->setPen(p);
  }
  supportPoints_ = new QScatterSeries;
  supportPoints_->setName(_("support points"));
  supportPoints_->setMarkerSize(10.);
  supportPoints_->setColor(QColor(0x20, 0x60, 0xC0));
  supportPoints_->setBorderColor(Qt::white);
  selectedPoint_ = new QScatterSeries;
  selectedPoint_->setMarkerSize(15.);
  selectedPoint_->setColor(QColor(0xD0, 0x20, 0x20));
  selectedPoint_->setBorderColor(Qt::white);

  chart_->addSeries(derivative_);
  chart_->addSeries(curve_);
  chart_->addSeries(supportPoints_);
  chart_->addSeries(selectedPoint_);

  axisX_ = new QValueAxis;
  axisX_->setTitleText("x");
  axisY_ = new QValueAxis;
  axisY_->setTitleText("y");
  axisDYDX_ = new QValueAxis;
  axisDYDX_->setTitleText("dy/dx");
  axisDYDX_->setLinePenColor(QColor(0xE0, 0x70, 0x10));
  axisDYDX_->setLabelsColor(QColor(0xE0, 0x70, 0x10));
  chart_->addAxis(axisX_, Qt::AlignBottom);
  chart_->addAxis(axisY_, Qt::AlignLeft);
  chart_->addAxis(axisDYDX_, Qt::AlignRight);
  for (QAbstractSeries* s: std::initializer_list<QAbstractSeries*>{
                              curve_, supportPoints_, selectedPoint_ })
  {
    s->attachAxis(axisX_);
    s->attachAxis(axisY_);
  }
  derivative_->attachAxis(axisX_);
  derivative_->attachAxis(axisDYDX_);

  for (auto* m: chart_->legend()->markers(selectedPoint_))
    m->setVisible(false);
  chart_->legend()->setAlignment(Qt::AlignTop);

  chartView_ = new ChartView(chart_, this);
  chartView_->setMinimumSize(400, 300);
  chartView_->setToolTip(
      _("Drag points with the mouse, double-click to insert a point.\n"
        "Cursor keys: move the selected point, < / >: decrease/increase step,\n"
        "PgUp/PgDn/Home/End: select point, Del: delete, Ins: insert point.") );

  // ---- table
  table_ = new QTableWidget(0, 2);
  table_->setHorizontalHeaderLabels({"x", "y"});
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  table_->setSelectionBehavior(QAbstractItemView::SelectItems);
  table_->setContextMenuPolicy(Qt::CustomContextMenu);
  table_->installEventFilter(this);
  table_->setMinimumWidth(250);
  connect(table_, &QTableWidget::customContextMenuRequested,
          this, &IQSplineFunctionEditor::showTableContextMenu);
  connect(table_, &QTableWidget::itemChanged, this,
          [this](QTableWidgetItem* item)
          {
            if (updatingTable_) return;
            int r=item->row(), c=item->column();
            if (r<0 || r>=int(state_.points.size())) return;
            double v;
            if (!parseValue(item->text(), v))
            {
              statusBar()->showMessage(
                  QString(_("Invalid number: \"%1\"")).arg(item->text()), 5000 );
              updateTableRow(r);
              return;
            }
            State ns=state_;
            if (c==0) ns.points[r].first=v; else ns.points[r].second=v;
            if (ns!=state_) commit(ns, r, -1, _("Edit value"));
          } );
  connect(table_, &QTableWidget::currentCellChanged, this,
          [this](int row, int, int, int)
          {
            if (updatingTable_) return;
            if (row!=selected_ && row>=0 && row<int(state_.points.size()))
            {
              selected_=row;
              updateChart(false);
              updateStatus();
            }
          } );

  auto *splitter = new QSplitter(Qt::Horizontal);
  splitter->addWidget(chartView_);
  splitter->addWidget(table_);
  splitter->setStretchFactor(0, 3);
  splitter->setStretchFactor(1, 1);
  splitter->setSizes({700, 280});

  // ---- buttons
  auto *bb = new QDialogButtonBox(
      QDialogButtonBox::Ok|QDialogButtonBox::Apply|QDialogButtonBox::Cancel );
  okButton_ = bb->button(QDialogButtonBox::Ok);
  applyButton_ = bb->button(QDialogButtonBox::Apply);
  connect(okButton_, &QPushButton::clicked, this, &IQSplineFunctionEditor::accept);
  connect(applyButton_, &QPushButton::clicked, this, &IQSplineFunctionEditor::applyChanges);
  connect(bb, &QDialogButtonBox::rejected, this, &QWidget::close);

  auto *central = new QWidget;
  auto *vl = new QVBoxLayout(central);
  vl->addWidget(splitter, 1);
  vl->addWidget(bb);
  setCentralWidget(central);

  // ---- toolbar and actions
  auto *tb = addToolBar(_("Spline function"));
  tb->setObjectName("splineFunctionToolBar");

  auto *importAct = tb->addAction(_("Import..."), this, &IQSplineFunctionEditor::importFile);
  importAct->setToolTip(_("Import support points from a CSV or ASCII data file"));
  auto *exportAct = tb->addAction(_("Export..."), this, &IQSplineFunctionEditor::exportFile);
  exportAct->setToolTip(_("Export the support points to a CSV or ASCII data file"));
  tb->addSeparator();

  auto *undoAct = new QAction(_("Undo"), this);
  undoAct->setShortcut(QKeySequence::Undo);
  undoAct->setShortcutContext(Qt::WindowShortcut);
  undoAct->setEnabled(false);
  connect(undoAct, &QAction::triggered, undoStack_, &QUndoStack::undo);
  connect(undoStack_, &QUndoStack::canUndoChanged, undoAct, &QAction::setEnabled);
  connect(undoStack_, &QUndoStack::undoTextChanged, undoAct,
          [undoAct](const QString& t) { undoAct->setToolTip(QString(_("Undo %1")).arg(t)); } );
  auto *redoAct = new QAction(_("Redo"), this);
  redoAct->setShortcut(QKeySequence::Redo);
  redoAct->setShortcutContext(Qt::WindowShortcut);
  redoAct->setEnabled(false);
  connect(redoAct, &QAction::triggered, undoStack_, &QUndoStack::redo);
  connect(undoStack_, &QUndoStack::canRedoChanged, redoAct, &QAction::setEnabled);
  connect(undoStack_, &QUndoStack::redoTextChanged, redoAct,
          [redoAct](const QString& t) { redoAct->setToolTip(QString(_("Redo %1")).arg(t)); } );
  tb->addAction(undoAct);
  tb->addAction(redoAct);
  tb->addSeparator();

  auto *addAct = tb->addAction(_("Add point"), this, &IQSplineFunctionEditor::addPoint);
  addAct->setToolTip(_("Insert a point after the selected point (Ins)"));
  deleteAct_ = tb->addAction(_("Delete point"), this, &IQSplineFunctionEditor::deleteSelectedPoints);
  deleteAct_->setToolTip(_("Delete the selected points (Del)"));
  auto *sortAct = tb->addAction(_("Sort by x"), this, &IQSplineFunctionEditor::sortPoints);
  sortAct->setToolTip(_("Sort the support points by ascending x"));
  tb->addSeparator();

  tb->addWidget(new QLabel(_("Interpolation: ")));
  interpolation_ = new QComboBox;
  interpolation_->addItem(_("cubic"));
  interpolation_->addItem(_("linear"));
  tb->addWidget(interpolation_);
  connect(interpolation_, QOverload<int>::of(&QComboBox::activated), this,
          [this](int i)
          {
            State ns=state_;
            ns.linear=(i==1);
            if (ns!=state_) commit(ns, selected_, -1, _("Change interpolation"));
          } );

  // ---- status bar
  selectionLabel_ = new QLabel;
  stepLabel_ = new QLabel;
  statusBar()->addPermanentWidget(selectionLabel_);
  statusBar()->addPermanentWidget(stepLabel_);

  connect(undoStack_, &QUndoStack::cleanChanged, this, [this](bool) { updateStatus(); });

  resize(1000, 550);

  updateAll(true);
  if (!state_.points.empty()) selectPoint(0);
  chartView_->setFocus();
}


IQSplineFunctionEditor::~IQSplineFunctionEditor()
{
  // the undo stack references this window
  undoStack_->disconnect(this);
  undoStack_->clear();
}


void IQSplineFunctionEditor::setState(const State& s, int selected)
{
  bool linearChanged = (s.linear!=state_.linear);
  bool sizeChanged = (s.points.size()!=state_.points.size());
  state_=s;
  selected_ = (selected>=0 && selected<int(state_.points.size())) ? selected : -1;
  // keep the view during keyboard moves, unless the curve leaves it
  updateAll(sizeChanged || linearChanged || !keepView_);
}


void IQSplineFunctionEditor::commit(
    const State& newState, int selected, int mergeId, const QString& text )
{
  undoStack_->push(
      new StateChange(
          this,
          state_, selected_,
          newState, selected,
          mergeId, text.isEmpty() ? QString(_("Change points")) : text ) );
}


bool IQSplineFunctionEditor::isValid(QString* reason) const
{
  const auto& p=state_.points;
  if (p.size()<2)
  {
    if (reason) *reason=_("At least two support points are required.");
    return false;
  }
  for (std::size_t i=1; i<p.size(); ++i)
  {
    if (!(p[i].first > p[i-1].first))
    {
      if (reason) *reason=QString(
            _("The x-values need to be strictly ascending (row %1). Use \"Sort by x\" to fix the order.") )
            .arg(i+1);
      return false;
    }
  }
  return true;
}


bool IQSplineFunctionEditor::isModified() const
{
  return state_!=appliedState_;
}


void IQSplineFunctionEditor::updateAll(bool rescale)
{
  interpolation_->setCurrentIndex(state_.linear ? 1 : 0);
  updateTable();
  updateChart(rescale);
  updateStatus();
}


void IQSplineFunctionEditor::updateTableRow(int r)
{
  bool upd=updatingTable_;
  updatingTable_=true;

  const auto& p=state_.points;
  bool rowValid = (r==0 || p[r].first>p[r-1].first)
               && (r+1>=int(p.size()) || p[r+1].first>p[r].first);
  for (int c=0; c<2; ++c)
  {
    auto *it=table_->item(r, c);
    if (!it)
    {
      it=new QTableWidgetItem;
      table_->setItem(r, c, it);
    }
    it->setText(formatValue(c==0 ? p[r].first : p[r].second));
    if (c==0 && !rowValid)
    {
      it->setBackground(QColor(255, 170, 170));
      it->setData(Qt::ToolTipRole,
                  QString(_("x must be greater than in the previous row and smaller than in the next row.\n"
                            "Use \"Sort by x\" to fix the order.")) );
    }
    else
    {
      it->setBackground(QBrush());
      it->setData(Qt::ToolTipRole,
                  QString::number(c==0 ? p[r].first : p[r].second, 'g', 17) );
    }
  }

  updatingTable_=upd;
}


void IQSplineFunctionEditor::updateTable()
{
  updatingTable_=true;

  int n=int(state_.points.size());
  if (table_->rowCount()!=n) table_->setRowCount(n);
  for (int r=0; r<n; ++r) updateTableRow(r);

  if (selected_>=0)
  {
    if (table_->currentRow()!=selected_)
    {
      int c=std::max(0, table_->currentColumn());
      table_->setCurrentCell(selected_, c);
    }
    table_->scrollToItem(table_->item(selected_, 0));
  }

  updatingTable_=false;
}


void IQSplineFunctionEditor::updateChart(bool rescale)
{
  const auto& p=state_.points;
  int n=int(p.size());

  QList<QPointF> sp;
  double xmin=std::numeric_limits<double>::max(), xmax=-xmin;
  double ymin=xmin, ymax=-xmin, dmin=0, dmax=0;
  for (const auto& pt: p)
  {
    sp.append(QPointF(pt.first, pt.second));
    xmin=std::min(xmin, pt.first);
    xmax=std::max(xmax, pt.first);
    ymin=std::min(ymin, pt.second);
    ymax=std::max(ymax, pt.second);
  }
  supportPoints_->replace(sp);

  QList<QPointF> selp;
  if (selected_>=0 && selected_<n)
    selp.append(QPointF(p[selected_].first, p[selected_].second));
  selectedPoint_->replace(selp);

  QList<QPointF> cp, dp;
  if (n==0)
  {
    xmin=0; xmax=1; ymin=0; ymax=1;
  }
  else if (isValid())
  {
    double xl=xmin-0.05*(xmax-xmin), xr=xmax+0.05*(xmax-xmin);

    if (state_.linear)
    {
      cp.append(QPointF(xl, p.front().second));
      cp.append(sp);
      cp.append(QPointF(xr, p.back().second));

      dp.append(QPointF(xl, 0.));
      dp.append(QPointF(p.front().first, 0.));
      for (int i=0; i+1<n; ++i)
      {
        double s=(p[i+1].second-p[i].second)/(p[i+1].first-p[i].first);
        dp.append(QPointF(p[i].first, s));
        dp.append(QPointF(p[i+1].first, s));
      }
      dp.append(QPointF(p.back().first, 0.));
      dp.append(QPointF(xr, 0.));
    }
    else
    {
      try
      {
        arma::mat xy(n, 2);
        for (int i=0; i<n; ++i)
        {
          xy(i,0)=p[i].first;
          xy(i,1)=p[i].second;
        }
        insight::Interpolator ipol(xy, false);

        const int ns=400;
        cp.append(QPointF(xl, p.front().second));
        dp.append(QPointF(xl, 0.));
        dp.append(QPointF(p.front().first, 0.));
        int j=1; // next support point
        for (int i=0; i<=ns; ++i)
        {
          double x=p.front().first + (p.back().first-p.front().first)*double(i)/double(ns);
          // include the support points exactly
          while (j<n-1 && p[j].first<=x)
          {
            if (p[j].first<x)
            {
              cp.append(QPointF(p[j].first, p[j].second));
              dp.append(QPointF(p[j].first, ipol.dydx(p[j].first)));
            }
            ++j;
          }
          cp.append(QPointF(x, ipol.y(x)));
          dp.append(QPointF(x, ipol.dydx(x)));
        }
        cp.append(QPointF(xr, p.back().second));
        dp.append(QPointF(p.back().first, 0.));
        dp.append(QPointF(xr, 0.));
      }
      catch (const std::exception& e)
      {
        cp.clear();
        dp.clear();
        statusBar()->showMessage(
            QString(_("Interpolation failed: %1")).arg(e.what()), 5000 );
      }
    }

    // keep the axis ranges finite
    auto notFinite = [](const QPointF& pt)
    { return !std::isfinite(pt.x()) || !std::isfinite(pt.y()); };
    cp.erase(std::remove_if(cp.begin(), cp.end(), notFinite), cp.end());
    dp.erase(std::remove_if(dp.begin(), dp.end(), notFinite), dp.end());

    for (const auto& pt: cp)
    {
      ymin=std::min(ymin, pt.y());
      ymax=std::max(ymax, pt.y());
    }
    if (!dp.empty())
    {
      dmin=dmax=dp.front().y();
      for (const auto& pt: dp)
      {
        dmin=std::min(dmin, pt.y());
        dmax=std::max(dmax, pt.y());
      }
    }
  }
  curve_->replace(cp);
  derivative_->replace(dp);

  range(xmin, xmax);
  range(ymin, ymax);
  range(dmin, dmax);

  if (rescale)
  {
    setAxisRange(axisX_, xmin, xmax);
    setAxisRange(axisY_, ymin, ymax);
    setAxisRange(axisDYDX_, dmin, dmax);
  }
  else
  {
    // only extend, if something leaves the view
    if (xmin<axisX_->min() || xmax>axisX_->max())
      setAxisRange(axisX_, std::min(xmin, axisX_->min()), std::max(xmax, axisX_->max()));
    if (ymin<axisY_->min() || ymax>axisY_->max())
      setAxisRange(axisY_, std::min(ymin, axisY_->min()), std::max(ymax, axisY_->max()));
    if (dmin<axisDYDX_->min() || dmax>axisDYDX_->max())
      setAxisRange(axisDYDX_, std::min(dmin, axisDYDX_->min()), std::max(dmax, axisDYDX_->max()));
  }

  updateStatus();
}


void IQSplineFunctionEditor::updateStatus()
{
  const auto& p=state_.points;
  if (selected_>=0 && selected_<int(p.size()))
  {
    selectionLabel_->setText(
        QString(_("Point %1/%2: (%3, %4)"))
            .arg(selected_+1).arg(p.size())
            .arg(formatValue(p[selected_].first))
            .arg(formatValue(p[selected_].second)) );
  }
  else
  {
    selectionLabel_->setText(QString(_("%1 points")).arg(p.size()));
  }

  stepLabel_->setText(
      QString(_("Step %1% (dx=%2, dy=%3)"))
          .arg(100.*stepFraction())
          .arg(QString::number(xStep(), 'g', 3))
          .arg(QString::number(yStep(), 'g', 3)) );

  QString reason;
  bool valid=isValid(&reason);
  okButton_->setEnabled(valid || !isModified());
  applyButton_->setEnabled(valid && isModified());
  deleteAct_->setEnabled(p.size()>2);
  if (!valid)
    statusBar()->showMessage(reason);
  else if (statusBar()->currentMessage().startsWith(_("At least"))
           || statusBar()->currentMessage().startsWith(_("The x-values")))
    statusBar()->clearMessage();

  setWindowModified(isModified());
}


void IQSplineFunctionEditor::selectPoint(int i)
{
  if (i<0 || i>=int(state_.points.size())) i=-1;
  if (i==selected_) return;
  selected_=i;
  updatingTable_=true;
  if (i>=0)
  {
    table_->setCurrentCell(i, std::max(0, table_->currentColumn()));
    table_->scrollToItem(table_->item(i, 0));
  }
  else
    table_->clearSelection();
  updatingTable_=false;
  updateChart(false);
}


double IQSplineFunctionEditor::stepFraction() const
{
  return stepFractionForIndex(stepIndex_);
}


double IQSplineFunctionEditor::xStep() const
{
  return stepFraction()*(axisX_->max()-axisX_->min());
}


double IQSplineFunctionEditor::yStep() const
{
  return stepFraction()*(axisY_->max()-axisY_->min());
}


void IQSplineFunctionEditor::increaseStep()
{
  stepIndex_=std::min(numSteps-1, stepIndex_+1);
  updateStatus();
}


void IQSplineFunctionEditor::decreaseStep()
{
  stepIndex_=std::max(0, stepIndex_-1);
  updateStatus();
}


QPointF IQSplineFunctionEditor::clampToNeighbours(int i, const QPointF& p) const
{
  const auto& pts=state_.points;
  if (!isValid()) return p; // order is broken anyway

  double x=p.x();
  double span=std::max(1e-300, pts.back().first-pts.front().first);
  double eps=1e-6*span;
  if (i>0) x=std::max(x, pts[i-1].first+eps);
  if (i+1<int(pts.size())) x=std::min(x, pts[i+1].first-eps);
  return QPointF(x, p.y());
}


void IQSplineFunctionEditor::movePoint(int i, double x, double y, bool clampX)
{
  QPointF p(x, y);
  if (clampX) p=clampToNeighbours(i, p);
  state_.points[i]={p.x(), p.y()};
  updateTableRow(i);
  updateChart(false);
}


int IQSplineFunctionEditor::findInsertPosition(double x) const
{
  const auto& p=state_.points;
  int i=0;
  while (i<int(p.size()) && p[i].first<x) ++i;
  return i;
}


void IQSplineFunctionEditor::insertPointAt(double x, double y)
{
  int i=findInsertPosition(x);
  if (i<int(state_.points.size()) && state_.points[i].first==x)
  {
    statusBar()->showMessage(_("There is already a point at this x-value."), 5000);
    return;
  }
  State ns=state_;
  ns.points.insert(ns.points.begin()+i, {x, y});
  commit(ns, i, -1, _("Insert point"));
}


void IQSplineFunctionEditor::addPoint()
{
  const auto& p=state_.points;
  int n=int(p.size());
  double x, y;
  if (n==0)
  {
    x=0; y=0;
  }
  else if (n==1)
  {
    x=p[0].first+1.; y=p[0].second;
  }
  else
  {
    int i = selected_>=0 ? selected_ : n-1;
    if (i<n-1)
    {
      // midpoint to the next point
      x=0.5*(p[i].first+p[i+1].first);
      y=0.5*(p[i].second+p[i+1].second);
    }
    else
    {
      // extrapolate the last segment
      x=2.*p[n-1].first-p[n-2].first;
      y=2.*p[n-1].second-p[n-2].second;
    }
  }

  // insert after the selected point (keeps the table position even if unsorted)
  State ns=state_;
  int i = (n>=2 && isValid()) ? findInsertPosition(x)
                             : (selected_>=0 ? selected_+1 : n);
  ns.points.insert(ns.points.begin()+i, {x, y});
  commit(ns, i, -1, _("Insert point"));
}


QList<int> IQSplineFunctionEditor::selectedRows() const
{
  QList<int> rows;
  if (table_->hasFocus() || !table_->selectedRanges().isEmpty())
  {
    for (const auto& r: table_->selectedRanges())
      for (int i=r.topRow(); i<=r.bottomRow(); ++i)
        if (!rows.contains(i)) rows.append(i);
  }
  if (rows.isEmpty() && selected_>=0) rows.append(selected_);
  std::sort(rows.begin(), rows.end());
  return rows;
}


void IQSplineFunctionEditor::deleteSelectedPoints()
{
  auto rows=selectedRows();
  if (rows.isEmpty()) return;
  if (int(state_.points.size())-rows.size() < 2)
  {
    statusBar()->showMessage(_("At least two support points have to remain."), 5000);
    return;
  }
  State ns=state_;
  for (int k=rows.size()-1; k>=0; --k)
    ns.points.erase(ns.points.begin()+rows[k]);
  int sel=std::min(rows.front(), int(ns.points.size())-1);
  commit(ns, sel, -1, rows.size()>1 ? _("Delete points") : _("Delete point"));
}


void IQSplineFunctionEditor::sortPoints()
{
  State ns=state_;
  QString msg;
  bool changed=sortByX(ns.points, msg);
  int sel=-1;
  if (selected_>=0)
  {
    auto it=std::find(ns.points.begin(), ns.points.end(), state_.points[selected_]);
    sel=int(it-ns.points.begin());
  }
  if (changed) commit(ns, sel, -1, _("Sort points"));

  if (!msg.isEmpty())
    statusBar()->showMessage(msg.trimmed(), 8000);
}


void IQSplineFunctionEditor::copyToClipboard()
{
  auto rows=selectedRows();
  Points pts;
  if (rows.size()<=1)
    pts=state_.points; // single cell: copy everything
  else
    for (int r: rows) pts.push_back(state_.points[r]);

  QApplication::clipboard()->setText(
      QString::fromStdString(insight::cad::formatPointTable(pts, '\t')) );
  statusBar()->showMessage(
      QString(_("Copied %1 points to the clipboard.")).arg(pts.size()), 3000 );
}


IQSplineFunctionEditor::Points IQSplineFunctionEditor::tableToPoints(
    const insight::cad::NumericTable& t, int xcol, int ycol, int* skipped ) const
{
  Points pts;
  int s=0;
  for (const auto& r: t.rows)
  {
    if (int(r.size())>std::max(xcol, ycol))
      pts.push_back({r[xcol], r[ycol]});
    else
      ++s;
  }
  if (skipped) *skipped=s;
  return pts;
}


void IQSplineFunctionEditor::pasteFromClipboard(bool replaceAll)
{
  QString text=QApplication::clipboard()->text();
  bool decimalComma = (QLocale().decimalPoint()==QStringLiteral(","));
  auto t=insight::cad::parseNumericTable(text.toStdString(), decimalComma);
  if (t.rows.empty())
  {
    statusBar()->showMessage(_("The clipboard contains no numeric data."), 5000);
    return;
  }

  int n=int(state_.points.size());
  int row=std::max(0, table_->currentRow());
  int col=std::max(0, table_->currentColumn());
  if (n==0) replaceAll=true;

  // whole table selected
  if (!replaceAll && n>0)
  {
    auto rows=selectedRows();
    if (rows.size()==n && table_->selectedItems().size()==2*n)
      replaceAll=true;
  }

  State ns=state_;
  QString msg;

  if (t.minColumns()==1 && t.maxColumns()==1 && !replaceAll)
  {
    // fill a single column
    int k=0;
    for (; k<int(t.rows.size()) && row+k<n; ++k)
    {
      auto& p=ns.points[row+k];
      (col==0 ? p.first : p.second) = t.rows[k][0];
    }
    if (k<int(t.rows.size()))
      msg=QString(_("Only %1 of %2 values were pasted: the table has no more rows."))
             .arg(k).arg(t.rows.size());
  }
  else
  {
    if (t.maxColumns()<2)
    {
      statusBar()->showMessage(
          _("Two columns (x and y) are required to replace the points."), 5000 );
      return;
    }

    int skipped=0;
    Points pp=tableToPoints(t, 0, 1, &skipped);
    if (replaceAll)
    {
      // like import: a complete series is sorted
      // (partial pastes stay as they are, the user edits specific rows there)
      ns.points=pp;
      row=0;
      QString sortMsg;
      if (sortByX(ns.points, sortMsg))
        msg+=_(" The points were sorted by x.");
      msg+=sortMsg;
    }
    else
    {
      for (std::size_t k=0; k<pp.size(); ++k)
      {
        if (row+int(k)<n)
          ns.points[row+k]=pp[k];
        else
          ns.points.push_back(pp[k]);
      }
    }
    if (skipped>0)
      msg+=QString(_(" %1 rows with only one column were ignored.")).arg(skipped);
    else if (t.maxColumns()>2)
      msg+=_(" Only the first two columns were pasted.");
  }

  if (t.skippedLines>0)
    msg+=QString(_(" %1 non-numeric lines were ignored.")).arg(t.skippedLines);

  if (ns!=state_)
    commit(ns, std::min(row, int(ns.points.size())-1), -1, _("Paste"));
  if (!msg.isEmpty())
    statusBar()->showMessage(msg.trimmed(), 8000);
}


void IQSplineFunctionEditor::showTableContextMenu(const QPoint& pos)
{
  int r=table_->rowAt(pos.y());
  if (r>=0 && !table_->item(r, 0)->isSelected() && !table_->item(r, 1)->isSelected())
    table_->setCurrentCell(r, std::max(0, table_->columnAt(pos.x())));

  QMenu menu;
  auto *above=menu.addAction(_("Insert row above"));
  connect(above, &QAction::triggered, this,
          [this,r]()
          {
            State ns=state_;
            int i=std::max(0, r);
            std::pair<double,double> p{0., 0.};
            if (!ns.points.empty())
            {
              p=ns.points[std::min(i, int(ns.points.size())-1)];
              if (i>0)
                p={0.5*(p.first+ns.points[i-1].first), 0.5*(p.second+ns.points[i-1].second)};
            }
            ns.points.insert(ns.points.begin()+i, p);
            commit(ns, i, -1, _("Insert point"));
          } );
  auto *below=menu.addAction(_("Insert row below"));
  connect(below, &QAction::triggered, this,
          [this,r]()
          {
            State ns=state_;
            int i = r<0 ? int(ns.points.size()) : r+1;
            std::pair<double,double> p{0., 0.};
            if (!ns.points.empty())
            {
              p=ns.points[i-1];
              if (i<int(ns.points.size()))
                p={0.5*(p.first+ns.points[i].first), 0.5*(p.second+ns.points[i].second)};
            }
            ns.points.insert(ns.points.begin()+i, p);
            commit(ns, i, -1, _("Insert point"));
          } );
  auto *del=menu.addAction(_("Delete rows"));
  del->setEnabled(state_.points.size()>2);
  connect(del, &QAction::triggered, this, &IQSplineFunctionEditor::deleteSelectedPoints);
  menu.addSeparator();
  auto *copy=menu.addAction(_("Copy"));
  copy->setShortcut(QKeySequence::Copy);
  connect(copy, &QAction::triggered, this, &IQSplineFunctionEditor::copyToClipboard);
  auto *paste=menu.addAction(_("Paste"));
  paste->setShortcut(QKeySequence::Paste);
  connect(paste, &QAction::triggered, this, [this]() { pasteFromClipboard(false); } );
  auto *pasteAll=menu.addAction(_("Paste, replacing all points"));
  connect(pasteAll, &QAction::triggered, this, [this]() { pasteFromClipboard(true); } );
  menu.addSeparator();
  auto *sort=menu.addAction(_("Sort by x"));
  connect(sort, &QAction::triggered, this, &IQSplineFunctionEditor::sortPoints);

  menu.exec(table_->viewport()->mapToGlobal(pos));
}


bool IQSplineFunctionEditor::eventFilter(QObject* o, QEvent* e)
{
  // during cell editing, the key events go to the cell editor widget
  if (o==table_ && e->type()==QEvent::KeyPress)
  {
    auto *ke=static_cast<QKeyEvent*>(e);
    if (ke->matches(QKeySequence::Copy))
    {
      copyToClipboard();
      return true;
    }
    if (ke->matches(QKeySequence::Paste))
    {
      pasteFromClipboard(false);
      return true;
    }
    if (ke->key()==Qt::Key_Delete)
    {
      deleteSelectedPoints();
      return true;
    }
    if (ke->key()==Qt::Key_Insert)
    {
      addPoint();
      return true;
    }
  }
  return QMainWindow::eventFilter(o, e);
}


void IQSplineFunctionEditor::importFile()
{
  QString fn=QFileDialog::getOpenFileName(
      this, _("Import support points"), QString(),
      _("Data files (*.csv *.txt *.dat *.tsv);;All files (*)") );
  if (fn.isEmpty()) return;

  QFile f(fn);
  if (!f.open(QIODevice::ReadOnly))
  {
    QMessageBox::critical(this, _("Import"),
                          QString(_("Could not open file %1")).arg(fn));
    return;
  }
  auto t=insight::cad::parseNumericTable(f.readAll().toStdString());

  if (t.maxColumns()<2)
  {
    QMessageBox::critical(
        this, _("Import"),
        QString(_("No data with at least two numeric columns found in %1.")).arg(fn) );
    return;
  }

  int xcol=0, ycol=1;
  if (t.maxColumns()>2)
  {
    QDialog dlg(this);
    dlg.setWindowTitle(_("Select columns"));
    auto *fl=new QFormLayout(&dlg);
    fl->addRow(new QLabel(
        QString(_("The file contains %1 columns.")).arg(t.maxColumns()) ));
    auto *xs=new QSpinBox; xs->setRange(1, int(t.maxColumns())); xs->setValue(1);
    auto *ys=new QSpinBox; ys->setRange(1, int(t.maxColumns())); ys->setValue(2);
    fl->addRow(_("Column of x:"), xs);
    fl->addRow(_("Column of y:"), ys);
    auto *bb=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    fl->addRow(bb);
    if (dlg.exec()!=QDialog::Accepted) return;
    xcol=xs->value()-1;
    ycol=ys->value()-1;
  }

  int skipped=0;
  State ns=state_;
  ns.points=tableToPoints(t, xcol, ycol, &skipped);

  QString msg=QString(_("Imported %1 points.")).arg(ns.points.size());
  if (skipped+t.skippedLines>0)
    msg+=QString(_(" %1 lines were ignored.")).arg(skipped+t.skippedLines);
  sortByX(ns.points, msg);

  commit(ns, ns.points.empty() ? -1 : 0, -1, _("Import"));
  statusBar()->showMessage(msg, 8000);
}


void IQSplineFunctionEditor::exportFile()
{
  QString selectedFilter;
  QString fn=QFileDialog::getSaveFileName(
      this, _("Export support points"), QString(),
      _("CSV file (*.csv);;ASCII data file (*.dat *.txt)"), &selectedFilter );
  if (fn.isEmpty()) return;

  bool csv=false;
  QString suffix=QFileInfo(fn).suffix().toLower();
  if (suffix.isEmpty())
  {
    csv=selectedFilter.contains("*.csv");
    fn+= csv ? ".csv" : ".dat";
  }
  else
    csv=(suffix=="csv");

  std::string content = csv ?
        insight::cad::formatPointTable(state_.points, ',', "x,y")
      : insight::cad::formatPointTable(state_.points, '\t', "# x\ty");

  QFile f(fn);
  if (!f.open(QIODevice::WriteOnly|QIODevice::Truncate)
      || f.write(content.data(), qint64(content.size()))!=qint64(content.size()) )
  {
    QMessageBox::critical(this, _("Export"),
                          QString(_("Could not write file %1")).arg(fn));
    return;
  }
  statusBar()->showMessage(
      QString(_("Exported %1 points to %2.")).arg(state_.points.size()).arg(fn), 5000 );
}


bool IQSplineFunctionEditor::applyChanges()
{
  QString reason;
  if (!isValid(&reason))
  {
    QMessageBox::warning(this, windowTitle(), reason);
    return false;
  }
  if (!isModified()) return true;

  if (apply_ && apply_(state_.points, state_.linear))
  {
    appliedState_=state_;
    updateStatus();
    statusBar()->showMessage(_("Changes were inserted into the script."), 3000);
    return true;
  }
  return false;
}


void IQSplineFunctionEditor::accept()
{
  if (applyChanges())
  {
    appliedState_=state_;
    close();
  }
}


void IQSplineFunctionEditor::closeEvent(QCloseEvent* e)
{
  if (isModified())
  {
    auto answer=QMessageBox::question(
        this, windowTitle(),
        _("The support points have been modified. Discard the changes?"),
        QMessageBox::Discard|QMessageBox::Cancel );
    if (answer!=QMessageBox::Discard)
    {
      e->ignore();
      return;
    }
  }
  e->accept();
}
