#include "iqresultsetdisplayerwidget.h"
#include "base/exception.h"
#include "base/rapidxml.h"
#include "base/translations.h"
#include "ui_iqresultsetdisplayerwidget.h"

#include "iqaddfilterdialog.h"
#include "iqbackgroundtask.h"
#include "iqresultsetcomparisonwidget.h"

#include <QFileDialog>
#include <QCheckBox>
#include <qmessagebox.h>
#include <QTimer>
#include <QShowEvent>
#include <QStackedWidget>
#include <QLabel>
#include <QVBoxLayout>

#include "base/cppextensions.h"
#include "boost/filesystem.hpp"
#include "rapidxml/rapidxml_print.hpp"
#include "qtextensions.h"

bool ReferenceResultSet::ensureLoaded()
{
    if (!results)
    {
        if (!boost::filesystem::exists(file))
        {
            // the XML reader would terminate the program
            error = _("file not found");
            return false;
        }
        try
        {
            results = insight::ResultSet::createFromFile(file);
            error.clear();
        }
        catch (const std::exception& e)
        {
            results.reset();
            error = QString::fromStdString(e.what());
        }
        catch (...)
        {
            results.reset();
            error = _("unknown error");
        }
    }
    return bool(results);
}




IQResultSetDisplayerWidget::IQResultSetDisplayerWidget(QWidget *parent) :
    QWidget(parent),
    resultsModel_(nullptr),
    filteredResultsModel_(nullptr),
    filterModel_(new IQResultSetFilterModel(this)),
    tocWidthAdjustPending_(false),
    currentResultsLabel_(_("current")),
    comparisonMode_(false),
    comparisonDirty_(true),
    ui(new Ui::IQResultSetDisplayerWidget)
{
    ui->setupUi(this);

    // page 0: display of the current results only,
    // page 1: side-by-side comparison with the reference results
    stack_ = new QStackedWidget;
    ui->horizontalLayout->removeWidget(ui->hsplitter);
    singleView_ = ui->hsplitter;
    stack_->addWidget(singleView_);

    comparisonPage_ = new QWidget;
    {
        auto *l = new QVBoxLayout(comparisonPage_);
        l->setContentsMargins(0,0,0,0);
        comparisonInfo_ = new QLabel;
        comparisonInfo_->setWordWrap(true);
        comparisonInfo_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        comparisonInfo_->hide();
        l->addWidget(comparisonInfo_);
        comparisonView_ = new insight::IQResultSetComparisonWidget;
        l->addWidget(comparisonView_);
    }
    stack_->addWidget(comparisonPage_);

    ui->horizontalLayout->addWidget(stack_);

    ui->lvResultElementFilters->setModel(filterModel_);

    ui->lvFilteredResultSetToC->header()->setStretchLastSection(false);

    insight::connectToCWithContentsDisplay(
            ui->lvFilteredResultSetToC,
            ui->wiResultElementContent);

    connect(filterModel_, &QAbstractItemModel::dataChanged, this,
            [this](const QModelIndex &topLeft, const QModelIndex &bottomRight, const QVector<int> &roles)
            {
                filteredResultsModel_->resetFilter( filterModel_->filter() );
            }
    );
    connect(filterModel_, &QAbstractItemModel::modelReset, this,
            [this]()
            {
                filteredResultsModel_->resetFilter( filterModel_->filter() );
                ui->btnDeleteFilter->setEnabled( false );
            }
    );

    connect(ui->btnAddFilter, &QPushButton::clicked, this,
            [this]()
            {
                if (resultsModel_->hasData())
                {
                    IQAddFilterDialog dlg(resultsModel_->resultSet(), this);
                    if (dlg.exec() == QDialog::Accepted)
                    {
                        auto f = filterModel_->filter();
                        auto nf = dlg.filter();
                        f.insert( nf.begin(), nf.end() );
                        filterModel_->resetFilter(f);
                    }
                }
            }
    );


    connect(ui->btnDeleteFilter, &QPushButton::clicked, this,
            [this]()
            {
                auto i = ui->lvResultElementFilters->currentIndex();
                if (i.isValid())
                {
                    filterModel_->removeRow(i.row(), i.parent());
                    filteredResultsModel_->resetFilter(filterModel_->filter());
                }
            }
    );

    connect(ui->btnClearFilter, &QPushButton::clicked, this,
            [this]()
            {
                filterModel_->clear();
            }
    );

    connect(ui->lvResultElementFilters->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex &current, const QModelIndex &previous)
            {
                ui->btnDeleteFilter->setEnabled( current.isValid() );
            }
    );

}

IQResultSetDisplayerWidget::~IQResultSetDisplayerWidget()
{
    delete ui;
}

void IQResultSetDisplayerWidget::clear()
{
    loadResults(nullptr);
}

void IQResultSetDisplayerWidget::loadResults(
    std::unique_ptr<insight::ResultSet> results)
{
    auto oldrm = resultsModel_;
    auto foldrm = filteredResultsModel_;

    if (results)
    {
        resultsModel_ = new insight::IQResultSetModel(std::move(results), false, this);
        filteredResultsModel_ = new insight::IQFilteredResultSetModel(this);
        filteredResultsModel_->resetFilter( filterModel_->filter() );
        filteredResultsModel_->setSourceModel(resultsModel_);
        ui->lvFilteredResultSetToC->setModel(filteredResultsModel_);
    }
    else
    {
        ui->lvFilteredResultSetToC->setModel(nullptr);
        resultsModel_=nullptr;
        filteredResultsModel_=nullptr;
    }

    if (foldrm) delete foldrm;
    if (oldrm) delete oldrm;

    ui->lvFilteredResultSetToC->expandAll();

    // Collapse Input Parameters nodes — they are rarely needed at a glance
    collapseMatchingNodes(
        ui->lvFilteredResultSetToC,
        [](const QModelIndex& idx) {
            return idx.data(Qt::DisplayRole).toString()
                == QString::fromLatin1(insight::ResultSet::inputParametersChildName);
        });

    auto s=ui->hsplitter->sizes();
    if (isVisible() && (s.size()>=2) && (s[0]+s[1]>0))
    {
        adjustToCWidth();
    }
    else
    {
        // splitter has no geometry yet (widget not shown):
        // sizing now would collapse both panes, so defer until shown
        tocWidthAdjustPending_=true;
    }

    markComparisonDirty();
}



void IQResultSetDisplayerWidget::markComparisonDirty()
{
    comparisonDirty_=true;
    updateComparisonIfNeeded();
}



void IQResultSetDisplayerWidget::updateComparisonIfNeeded()
{
    // rebuild only when actually displayed (cloning the sets is not free)
    if (!comparisonMode_ || !comparisonDirty_ || !isVisible())
        return;

    comparisonDirty_=false;

    std::vector<std::unique_ptr<insight::ResultSet> > sets;
    QStringList labels;

    if (hasResults())
    {
        sets.push_back(
            resultsModel_->resultSet().cloneAs<insight::ResultSet>() );
        labels << currentResultsLabel_;
    }

    QStringList failed;
    for (auto& r: references_)
    {
        bool hadError = !r.error.isEmpty();
        if (!r.results && hadError) continue; // don't retry on every update

        if (r.ensureLoaded())
        {
            sets.push_back(r.results->cloneAs<insight::ResultSet>());
            labels << r.label;
        }
        else
        {
            failed << QString("%1 (%2): %3")
                          .arg(r.label,
                               QString::fromStdString(r.file.string()),
                               r.error);
        }
    }

    QStringList info;
    if (!hasResults())
        info << _("There are no current results. Only the reference results are shown.");
    if (references_.size()>0 && sets.size()<=size_t(hasResults()?1:0))
        info << _("None of the reference result sets could be loaded.");
    comparisonInfo_->setText(info.join("\n"));
    comparisonInfo_->setVisible(!info.isEmpty());

    comparisonView_->loadResults(std::move(sets), labels);

    if (!failed.isEmpty())
    {
        QMessageBox::warning(
            this, _("Reference results"),
            _("The following reference result sets could not be loaded:\n")
                + failed.join("\n") );
    }
}



void IQResultSetDisplayerWidget::setReferenceResults(const ReferenceResultSetList &refs)
{
    references_=refs;
    markComparisonDirty();
    Q_EMIT referenceResultsChanged();
}



const ReferenceResultSetList &IQResultSetDisplayerWidget::referenceResults() const
{
    return references_;
}



bool IQResultSetDisplayerWidget::hasReferenceResults() const
{
    return !references_.empty();
}



void IQResultSetDisplayerWidget::setCurrentResultsLabel(const QString &label)
{
    if (label!=currentResultsLabel_)
    {
        currentResultsLabel_=label;
        markComparisonDirty();
    }
}



const QString &IQResultSetDisplayerWidget::currentResultsLabel() const
{
    return currentResultsLabel_;
}



bool IQResultSetDisplayerWidget::comparisonMode() const
{
    return comparisonMode_;
}



const insight::IQResultSetComparisonWidget *
IQResultSetDisplayerWidget::comparisonView() const
{
    return comparisonView_;
}



void IQResultSetDisplayerWidget::setComparisonMode(bool on)
{
    if (on==comparisonMode_) return;

    comparisonMode_=on;
    stack_->setCurrentWidget(on ? comparisonPage_ : singleView_);
    updateComparisonIfNeeded();

    Q_EMIT comparisonModeChanged(on);
}



void IQResultSetDisplayerWidget::adjustToCWidth()
{
    ui->lvFilteredResultSetToC->resizeColumnToContents(0);
    ui->lvFilteredResultSetToC->resizeColumnToContents(1);

    int w = ui->lvFilteredResultSetToC->columnWidth(0);
    w += ui->lvFilteredResultSetToC->columnWidth(1);

    auto s=ui->hsplitter->sizes();
    if (s.size()<2) return;

    int sum=s[0]+s[1];
    if (sum<=0) return; // never collapse the panes

    int wframe=s[0]-ui->lvFilteredResultSetToC->viewport()->width();

    s[0]=std::min<int>(w+wframe, sum/2);
    s[1]=sum-s[0];

    ui->hsplitter->setSizes(s);
}



void IQResultSetDisplayerWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (tocWidthAdjustPending_)
    {
        tocWidthAdjustPending_=false;
        QTimer::singleShot(0, this, &IQResultSetDisplayerWidget::adjustToCWidth);
    }
    updateComparisonIfNeeded();
}

bool IQResultSetDisplayerWidget::hasResults() const
{
    return ((resultsModel_!=nullptr) && (resultsModel_->hasData()));
}


void IQResultSetDisplayerWidget::setFilter(
    const insight::hierarchicalData::Filter &filter )
{
    filterModel_->resetFilter(filter);
}


void IQResultSetDisplayerWidget::loadResultSet()
{
    if (auto f = getFileName(
            this, _("Load result set"),
            GetFileMode::Open,
            {{ "isr", _("InsightCAE Result Set") }} ) )
    {
      loadResults( insight::ResultSet::createFromFile(f) );
    }
}


void IQResultSetDisplayerWidget::saveResultSetAs()
{
    if (resultsModel_)
    {

        QFileDialog fd(this);
        fd.setOption(QFileDialog::DontUseNativeDialog, true);
        fd.setWindowTitle("Save Result Set");
        QStringList filters;
        filters << "InsightCAE Result Set (*.isr)";
        fd.setNameFilters(filters);

        QCheckBox* cb = new QCheckBox;
        cb->setText("Save filtered result set");
        QGridLayout *fdl = static_cast<QGridLayout*>(fd.layout());
        int last_row=fdl->rowCount(); // id of new row below
        fdl->addWidget(cb, last_row, 0, 1, -1);

        cb->setChecked(true);

        if ( fd.exec() == QDialog::Accepted )
        {
          boost::filesystem::path outf =
                  insight::ensureFileExtension(
                      fd.selectedFiles()[0].toStdString(),
                      ".isr"
                  );

          if (cb->isChecked())
          {
              resultsModel_->resultSet().saveToFile(
                  outf,
                  insight::hierarchicalData::Element::OutputProperties(
                      filteredResultsModel_->filter() ) );
              // filteredResultsModel_->filteredResultSet()->saveToFile(outf);
          }
          else
          {
              resultsModel_->resultSet().saveToFile(outf);
          }
        }
    }
}

void IQResultSetDisplayerWidget::renderReport(insight::ProgressDisplayer *pd)
{
    if (resultsModel_)
    {

        QFileDialog fd(this);
        fd.setOption(QFileDialog::DontUseNativeDialog, true);
        fd.setWindowTitle("Render Report");

        QString PDF("PDF document (*.pdf)");
        QString TEX("LaTeX input file (*.tex)");
        fd.setNameFilters(QStringList{PDF, TEX});

        QCheckBox* cb = new QCheckBox;
        cb->setText("Save filtered result set");
        QGridLayout *fdl = static_cast<QGridLayout*>(fd.layout());
        int last_row=fdl->rowCount(); // id of new row below
        fdl->addWidget(cb, last_row, 0, 1, -1);

        cb->setChecked(true);

        if ( fd.exec() == QDialog::Accepted )
        {
            auto filename=fd.selectedFiles()[0];
            bool saveFiltered=cb->isChecked();

            auto bt=new IQBackgroundTask("Creating report", pd);

            connect(
                bt, &IQBackgroundTask::finished, this,
                [this]()
                {
                    QMessageBox::information(
                        this, "Report finished",
                        "The report has been created",
                        QMessageBox::Ok, QMessageBox::Ok);
                });

            if (fd.selectedNameFilter()==PDF)
            {
                bt->start(
                    [this,filename,saveFiltered,pd](insight::ActionProgress& ap)
                    {
                        boost::filesystem::path outf =
                            insight::ensureFileExtension(
                                filename.toStdString(),
                                ".pdf"
                                );
                        if (saveFiltered)
                        {
                            resultsModel_->resultSet().generatePDF(
                                outf, &ap,
                                insight::hierarchicalData::Element::OutputProperties(
                                    filteredResultsModel_->filter() )
                                );
                        }
                        else
                        {
                            resultsModel_->resultSet().generatePDF(outf);
                        }
                    });
            }
            else if (fd.selectedNameFilter()==TEX)
            {
                bt->start(
                    [this,filename,saveFiltered,pd](insight::ActionProgress& ap)
                    {
                        boost::filesystem::path outf =
                            insight::ensureFileExtension(
                                filename.toStdString(),
                                ".tex"
                                );
                        if (saveFiltered)
                        {
                            resultsModel_->resultSet().writeLatexFile(
                                outf, &ap,
                                insight::hierarchicalData::Element::OutputProperties(
                                    filteredResultsModel_->filter() )
                                );
                        }
                        else
                        {
                            resultsModel_->resultSet().writeLatexFile(outf);
                        }
                    });
            }
            else
            {
                delete bt;
                throw insight::UnhandledSelection();
            }
        }
    }
}


void IQResultSetDisplayerWidget::loadFilter()
{
    if (auto inf = getFileName(
                this, "Select result filter file",
            GetFileMode::Open,
            {{ "irf", "InsightCAE Result Set Filter" }} ) )
    {
        insight::CurrentExceptionContext ex("reading result set filter from file "+inf.asString());

        insight::XMLDocument doc(inf);
        insight::hierarchicalData::Filter rsf;
        rsf.readFromNode(*doc.rootNode);
        filterModel_->resetFilter(rsf);
    }
}

void IQResultSetDisplayerWidget::saveFilter()
{
    if (auto outf = getFileName(
            this,
            "Select result filter file",
            GetFileMode::Save,
            {{ "irf", "InsightCAE Result Set Filter" }} ) )
    {
        insight::CurrentExceptionContext ex("writing result set filter into file "+outf.asString());

      //   std::cout<<"Writing parameterset to file "<<file<<std::endl;


        // prepare XML document
        insight::XMLDocument doc;
        filterModel_->filter().appendToNode(doc, *doc.rootNode);
        doc.saveToFile(outf);
    }
}
