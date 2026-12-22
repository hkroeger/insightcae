#include "iqresultsetcomparisonmodel.h"
#include "iqresultsetmodel.h"

#include <QBrush>
#include <QPalette>
#include <QApplication>

namespace insight {


IQResultSetComparisonModel::IQResultSetComparisonModel(
    std::vector<std::unique_ptr<ResultSet> >&& results,
    const QStringList& labels,
    QObject* parent )
    : QAbstractItemModel(parent),
      labels_(labels)
{
    std::vector<const hierarchicalData::Element*> roots;
    for (auto& r: results)
    {
        auto *m = new IQResultSetModel(std::move(r), false, this);
        models_.push_back(m);
        roots.push_back(&m->resultSet());
    }
    while (labels_.size()<int(models_.size()))
        labels_.append(QString("set %1").arg(labels_.size()+1));

    root_ = buildComparisonTree(roots);
}


IQResultSetComparisonModel::~IQResultSetComparisonModel()
{}


size_t IQResultSetComparisonModel::nSets() const
{
    return models_.size();
}


const QStringList &IQResultSetComparisonModel::labels() const
{
    return labels_;
}


const ResultSet &IQResultSetComparisonModel::resultSet(size_t i) const
{
    return models_[i]->resultSet();
}


ComparisonNode *IQResultSetComparisonModel::nodeOfIndex(const QModelIndex &idx) const
{
    if (!idx.isValid()) return root_.get();
    return static_cast<ComparisonNode*>(idx.internalPointer());
}


IQHierarchicalDataElement *IQResultSetComparisonModel::wrapper(
    const ComparisonNode &node, size_t i ) const
{
    if (i>=models_.size() || !node.presentIn(i)) return nullptr;
    auto *m = models_[i];
    try
    {
        auto idx = m->indexOfElement(*node.elements[i], 0);
        if (!idx.isValid()) return nullptr;
        return m->iqElementOfIndex(idx);
    }
    catch (...)
    {
        // element not displayable in the tree (hidden)
        return nullptr;
    }
}


QModelIndex IQResultSetComparisonModel::index(
    int row, int column, const QModelIndex &parent ) const
{
    auto *pn = nodeOfIndex(parent);
    if (!pn || row<0 || row>=int(pn->children.size())
        || column<0 || column>=columnCount())
        return QModelIndex();
    return createIndex(row, column, pn->children[row].get());
}


QModelIndex IQResultSetComparisonModel::parent(const QModelIndex &index) const
{
    if (!index.isValid()) return QModelIndex();
    auto *n = nodeOfIndex(index);
    auto *p = n->parent;
    if (!p || p==root_.get()) return QModelIndex();
    return createIndex(p->indexInParent(), 0, p);
}


int IQResultSetComparisonModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid() && parent.column()!=0) return 0;
    auto *n = nodeOfIndex(parent);
    return n ? int(n->children.size()) : 0;
}


int IQResultSetComparisonModel::columnCount(const QModelIndex &) const
{
    return 1+int(models_.size());
}


QVariant IQResultSetComparisonModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) return QVariant();
    auto *n = nodeOfIndex(index);
    const size_t nS = models_.size();

    if (index.column()==0)
    {
        if (role==Qt::DisplayRole)
            return QString::fromStdString(n->name);

        if (role==Qt::ToolTipRole && n->nPresent()<nS)
        {
            QStringList pin;
            for (size_t i=0; i<nS; ++i)
                if (n->presentIn(i)) pin<<labels_[int(i)];
            return tr("only present in: %1").arg(pin.join(", "));
        }

        if (role==Qt::FontRole && n->nPresent()<nS)
        {
            auto f=QApplication::font();
            f.setItalic(true);
            return f;
        }
        return QVariant();
    }

    size_t i = size_t(index.column()-1);
    if (!n->presentIn(i))
    {
        if (role==Qt::DisplayRole) return QString::fromUtf8("—");
        if (role==Qt::ForegroundRole)
            return QBrush(QApplication::palette().color(QPalette::Disabled, QPalette::Text));
        if (role==Qt::ToolTipRole)
            return tr("not present in %1").arg(labels_[int(i)]);
        return QVariant();
    }

    if (auto *w = wrapper(*n, i))
    {
        if (auto *re = dynamic_cast<IQResultElement*>(w))
        {
            return re->previewInformation(role);
        }
        else if (role==Qt::DisplayRole)
        {
            return w->value();
        }
    }
    return QVariant();
}


QVariant IQResultSetComparisonModel::headerData(
    int section, Qt::Orientation orientation, int role ) const
{
    if (orientation==Qt::Horizontal && role==Qt::DisplayRole)
    {
        if (section==0) return tr("Element");
        if (section-1<labels_.size()) return labels_[section-1];
    }
    return QVariant();
}


} // namespace insight
