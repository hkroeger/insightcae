#include "iqresultsetcomparisonwidget.h"
#include "iqresultsetcomparisonmodel.h"
#include "iqresultsetmodel.h"
#include "qtextensions.h"

#include "base/resultsetcomparison.h"
#include "base/resultelements/attributeresulttable.h"
#include "base/resultelements/chart.h"
#include "base/resultelements/scalarresult.h"
#include "base/resultelements/tabularresult.h"
#include "base/resultelements/vectorresult.h"
#include "base/stringconv.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QScrollArea>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QShowEvent>
#include <QTreeView>
#include <QVBoxLayout>

#include <functional>
#include <map>

namespace insight {


namespace {


/**
 * all present elements as type T, if all of them are exactly of type T
 * (null for absent elements). Empty, if any present element has another type.
 */
template<class T>
std::vector<const T*> allOfType(const ComparisonNode& node)
{
    std::vector<const T*> res;
    for (const auto* e: node.elements)
    {
        if (!e)
        {
            res.push_back(nullptr);
            continue;
        }
        if (e->type()!=T::typeName_()) return {};
        auto *t = dynamic_cast<const T*>(e);
        if (!t) return {};
        res.push_back(t);
    }
    return res;
}


QTableWidget* makeTable(
    const QStringList& rowHeaders,
    const QStringList& colHeaders,
    const std::map<std::pair<int,int>, QString>& cells,
    bool showRowHeaders = true )
{
    auto *tw = new QTableWidget(rowHeaders.size(), colHeaders.size());
    tw->setHorizontalHeaderLabels(colHeaders);
    tw->setVerticalHeaderLabels(rowHeaders);
    tw->verticalHeader()->setVisible(showRowHeaders);
    tw->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tw->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    tw->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    tw->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    for (const auto& c: cells)
    {
        auto *it = new QTableWidgetItem(c.second);
        it->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
        tw->setItem(c.first.first, c.first.second, it);
    }
    tw->doItemsLayout();
    tw->resizeColumnsToContents();
    return tw;
}


QString unitSuffix(const ResultElement& e)
{
    auto u = QString::fromStdString(e.unit().toPlainText()).trimmed();
    return u.isEmpty() ? QString() : (" "+u);
}


}




IQResultSetComparisonWidget::IQResultSetComparisonWidget(QWidget* parent)
    : QWidget(parent),
      model_(nullptr),
      splitterAdjustPending_(true)
{
    auto *l = new QVBoxLayout(this);
    splitter_ = new QSplitter(Qt::Horizontal);
    l->addWidget(splitter_);

    toc_ = new QTreeView;
    toc_->setAlternatingRowColors(true);
    toc_->header()->setStretchLastSection(false);
    splitter_->addWidget(toc_);

    auto *sa = new QScrollArea;
    sa->setWidgetResizable(true);
    content_ = new QWidget;
    sa->setWidget(content_);
    splitter_->addWidget(sa);

    splitter_->setStretchFactor(0, 0);
    splitter_->setStretchFactor(1, 1);
}




void IQResultSetComparisonWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (splitterAdjustPending_)
    {
        splitterAdjustPending_=false;
        // the splitter has its final geometry only after the window is shown
        QTimer::singleShot(0, this, &IQResultSetComparisonWidget::adjustSplitter);
    }
}




void IQResultSetComparisonWidget::adjustSplitter()
{
    auto s=splitter_->sizes();
    if (s.size()<2) return;
    int sum=s[0]+s[1];
    if (sum<=0)
    {
        splitterAdjustPending_=true; // retry on next show
        return;
    }

    int w=toc_->frameWidth()*2 + 20; // frame + scroll bar margin
    if (model_)
        for (int c=0; c<model_->columnCount(); ++c)
            w+=toc_->columnWidth(c);

    s[0]=std::min(w, int(0.45*sum));
    s[1]=sum-s[0];
    splitter_->setSizes(s);
}




void IQResultSetComparisonWidget::loadResults(
    std::vector<std::unique_ptr<ResultSet> >&& results,
    const QStringList& labels )
{
    chartCache_.clear();
    chartModes_.clear();

    // remember the selected element, to show it again after reloading
    std::string selectedPath;
    if (model_)
    {
        auto ci = toc_->currentIndex();
        if (ci.isValid())
            if (auto *n = model_->nodeOfIndex(ci))
                selectedPath = n->path;
    }

    // the displayed content refers to the old sets
    qDeleteAll(content_->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly));
    delete content_->layout();

    auto *oldModel = model_;
    model_ = new IQResultSetComparisonModel(std::move(results), labels, this);
    toc_->setModel(model_);
    delete oldModel;

    auto showIndex = [this](const QModelIndex& idx)
    {
        if (auto *n = model_->nodeOfIndex(idx))
            if (idx.isValid()) showNode(*n);
    };
    connect(toc_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [showIndex](const QModelIndex& cur, const QModelIndex&) { showIndex(cur); } );

    toc_->expandAll();
    collapseMatchingNodes(
        toc_,
        [](const QModelIndex& idx) {
            return idx.data(Qt::DisplayRole).toString()
                   == QString::fromLatin1(ResultSet::inputParametersChildName);
        });

    for (int c=0; c<model_->columnCount(); ++c)
        toc_->resizeColumnToContents(c);

    if (!selectedPath.empty())
    {
        std::function<QModelIndex(const QModelIndex&)> findPath =
            [this,&selectedPath,&findPath](const QModelIndex& parent) -> QModelIndex
        {
            for (int r=0; r<model_->rowCount(parent); ++r)
            {
                auto idx = model_->index(r, 0, parent);
                auto *n = model_->nodeOfIndex(idx);
                if (n->path==selectedPath) return idx;
                if (selectedPath.rfind(n->path+"/", 0)==0)
                    return findPath(idx);
            }
            return QModelIndex();
        };
        auto idx = findPath(QModelIndex());
        if (idx.isValid())
            toc_->setCurrentIndex(idx);
    }

    if (isVisible())
        adjustSplitter();
}




void IQResultSetComparisonWidget::showNode(const ComparisonNode& node)
{
    qDeleteAll(content_->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly));
    delete content_->layout();

    auto *layout = new QVBoxLayout(content_);

    auto *title = new QLabel("<b>"+QString::fromStdString(node.path)+"</b>");
    title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(title);

    if (node.nPresent()<model_->nSets())
    {
        QStringList missing;
        for (size_t i=0; i<model_->nSets(); ++i)
            if (!node.presentIn(i)) missing << model_->labels()[int(i)];
        auto *ml = new QLabel(tr("Not present in: %1").arg(missing.join(", ")));
        ml->setEnabled(false);
        layout->addWidget(ml);
    }

    bool done = addChartComparison(node, layout)
                || addTableComparison(node, layout);

    if (!done)
        addSideBySide(node, layout);

    layout->addStretch();
}




void IQResultSetComparisonWidget::addDescription(
    const ComparisonNode& node, QVBoxLayout* layout )
{
    if (const auto* re = dynamic_cast<const ResultElement*>(node.firstPresent()))
    {
        for (const auto* d: { &re->shortDescription(), &re->longDescription() })
        {
            if (!d->empty())
            {
                auto *l = new QLabel(QString::fromStdString(d->toHTML(600)));
                l->setWordWrap(true);
                l->setTextInteractionFlags(Qt::TextSelectableByMouse);
                layout->addWidget(l);
            }
        }
    }
}




bool IQResultSetComparisonWidget::addChartComparison(
    const ComparisonNode& node, QVBoxLayout* layout )
{
    auto charts = allOfType<Chart>(node);
    if (charts.empty()) return false;

    addDescription(node, layout);

    layout->addWidget(
        new IQChartComparisonDisplay(
            node.path, charts, model_->labels(),
            &chartCache_, &chartModes_ ) );

    return true;
}




bool IQResultSetComparisonWidget::addTableComparison(
    const ComparisonNode& node, QVBoxLayout* layout )
{
    const auto& labels = model_->labels();
    const int nS = int(model_->nSets());

    QStringList rowHeaders, colHeaders;
    std::map<std::pair<int,int>, QString> cells;
    bool showRowHeaders=true;

    if (auto sr = allOfType<ScalarResult>(node); !sr.empty())
    {
        rowHeaders << tr("value");
        colHeaders = labels;
        for (int k=0; k<nS; ++k)
            if (sr[k])
                cells[{0,k}] = QString::number(sr[k]->value(), 'g', 8)+unitSuffix(*sr[k]);
    }
    else if (auto vr = allOfType<VectorResult>(node); !vr.empty())
    {
        colHeaders = labels;
        arma::uword nc=0;
        for (const auto* v: vr) if (v) nc=std::max(nc, v->value().n_elem);
        const QStringList xyz{"x", "y", "z"};
        for (arma::uword i=0; i<nc; ++i)
            rowHeaders << (nc==3 ? xyz[int(i)] : QString::number(i));
        for (int k=0; k<nS; ++k)
        {
            if (!vr[k]) continue;
            const auto& v=vr[k]->value();
            for (arma::uword i=0; i<v.n_elem; ++i)
                cells[{int(i),k}] = QString::number(v(i), 'g', 8)+unitSuffix(*vr[k]);
        }
    }
    else if (auto at = allOfType<AttributeTableResult>(node); !at.empty())
    {
        colHeaders = labels;
        std::map<QString,int> rowOfName;
        for (int k=0; k<nS; ++k)
        {
            if (!at[k]) continue;
            for (size_t i=0; i<at[k]->names().size(); ++i)
            {
                auto n = QString::fromStdString(at[k]->names()[i].toPlainText());
                auto r = rowOfName.find(n);
                if (r==rowOfName.end())
                {
                    r=rowOfName.insert({n, rowHeaders.size()}).first;
                    rowHeaders << n;
                }
                if (i<at[k]->values().size())
                    cells[{r->second,k}] = QString::fromStdString(toString(at[k]->values()[i]));
            }
        }
    }
    else if (auto tr_ = allOfType<TabularResult>(node); !tr_.empty())
    {
        // columns interleaved: heading j of all sets side by side
        size_t nH=0;
        bool allHaveRowLabels=true;
        for (const auto* t: tr_)
        {
            if (!t) continue;
            nH=std::max(nH, t->headings().size());
            allHaveRowLabels = allHaveRowLabels && t->hasRowLabels();
        }
        for (size_t j=0; j<nH; ++j)
        {
            QString h;
            for (const auto* t: tr_)
                if (t && j<t->headings().size())
                {
                    h=QString::fromStdString(t->headings()[j].toPlainText());
                    break;
                }
            for (int k=0; k<nS; ++k)
                colHeaders << (nS>1 ? QString("%1\n[%2]").arg(h, labels[k]) : h);
        }

        if (allHaveRowLabels)
        {
            std::map<QString,int> rowOfLabel;
            for (int k=0; k<nS; ++k)
            {
                if (!tr_[k]) continue;
                const auto& rl=tr_[k]->rowLabels();
                for (size_t i=0; i<tr_[k]->rows().size() && i<rl.size(); ++i)
                {
                    auto n = QString::fromStdString(rl[i].toPlainText());
                    auto r = rowOfLabel.find(n);
                    if (r==rowOfLabel.end())
                    {
                        r=rowOfLabel.insert({n, rowHeaders.size()}).first;
                        rowHeaders << n;
                    }
                    const auto& row=tr_[k]->rows()[i];
                    for (size_t j=0; j<row.size(); ++j)
                        cells[{r->second, int(j)*nS+k}] = QString::number(row[j], 'g', 8);
                }
            }
        }
        else
        {
            size_t nR=0;
            for (const auto* t: tr_) if (t) nR=std::max(nR, t->rows().size());
            for (size_t i=0; i<nR; ++i) rowHeaders << QString::number(i+1);
            for (int k=0; k<nS; ++k)
            {
                if (!tr_[k]) continue;
                for (size_t i=0; i<tr_[k]->rows().size(); ++i)
                {
                    const auto& row=tr_[k]->rows()[i];
                    for (size_t j=0; j<row.size(); ++j)
                        cells[{int(i), int(j)*nS+k}] = QString::number(row[j], 'g', 8);
                }
            }
        }
    }
    else
    {
        return false;
    }

    addDescription(node, layout);

    auto *tw = makeTable(rowHeaders, colHeaders, cells, showRowHeaders);
    layout->addWidget(tw);
    tw->setMaximumHeight(availableContentHeight(tw));

    return true;
}




void IQResultSetComparisonWidget::addSideBySide(
    const ComparisonNode& node, QVBoxLayout* layout )
{
    auto *hl = new QHBoxLayout;
    for (size_t k=0; k<model_->nSets(); ++k)
    {
        auto *col = new QVBoxLayout;
        col->addWidget(new QLabel("<b>"+model_->labels()[int(k)]+"</b>"));

        if (!node.presentIn(k))
        {
            auto *na = new QLabel(tr("(not present)"));
            na->setEnabled(false);
            col->addWidget(na);
        }
        else if (auto *w = model_->wrapper(node, k))
        {
            if (auto *re = dynamic_cast<IQResultElement*>(w))
            {
                re->createFullDisplay(col);
            }
            else
            {
                auto *vl = new QLabel(w->value().toString());
                vl->setWordWrap(true);
                vl->setTextInteractionFlags(Qt::TextSelectableByMouse);
                col->addWidget(vl);
            }
        }
        else
        {
            auto *vl = new QLabel(
                QString::fromStdString(node.elements[k]->plainTextRepresentation()) );
            vl->setWordWrap(true);
            col->addWidget(vl);
        }
        col->addStretch();
        hl->addLayout(col, 1);
    }
    layout->addLayout(hl);
}


} // namespace insight
