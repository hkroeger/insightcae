#include "iqofdictmodel.h"

#include <boost/algorithm/string.hpp>

#include <QColor>

#include <sstream>


namespace insight {
namespace OFDictTree {




int Node::row() const
{
    if (!parent) return 0;
    for (int i=0; i<parent->nChildren(); ++i)
    {
        if (parent->children[i].get()==this) return i;
    }
    return -1;
}


Node* Node::child(int i) const
{
    if (i<0 || i>=nChildren()) return nullptr;
    return children[i].get();
}


int Node::nChildren() const
{
    return int(children.size());
}


void Node::assign(const OFDictData::data& d)
{
    children.clear();
    value = std::string();

    if (auto *dd = boost::get<OFDictData::dict>(&d))
    {
        kind = Dict;
        for (const auto& e: *dd)
        {
            auto c = fromData(e.second, e.first);
            c->parent = this;
            children.push_back(std::move(c));
        }
    }
    else if (auto *l = boost::get<OFDictData::list>(&d))
    {
        kind = List;
        for (const auto& e: *l)
        {
            auto c = fromData(e);
            c->parent = this;
            children.push_back(std::move(c));
        }
    }
    else
    {
        kind = Value;
        value = d;
    }
}




std::unique_ptr<Node> fromData(const OFDictData::data& d, const std::string& key)
{
    auto n = std::make_unique<Node>();
    n->key = key;
    n->assign(d);
    return n;
}




OFDictData::data toData(const Node& n)
{
    switch (n.kind)
    {
    case Node::Dict:
        return toDict(n);
    case Node::List:
    {
        OFDictData::list l;
        for (const auto& c: n.children)
            l.push_back(toData(*c));
        return l;
    }
    case Node::Value:
        break;
    }
    return n.value;
}




OFDictData::dict toDict(const Node& n)
{
    OFDictData::dict d;
    for (const auto& c: n.children)
    {
        d[c->key] = toData(*c);
    }
    return d;
}




bool parseValue(const std::string& text, OFDictData::data& result)
{
    // parse as entry of a dummy dictionary.
    // The newline terminates a possible line comment in text.
    std::istringstream is("x " + text + "\n;");
    OFDictData::dict d;
    try
    {
        if (!readOpenFOAMDict(is, d)) return false;
    }
    catch (...)
    {
        return false;
    }

    if (d.size()!=1) return false;
    auto i = d.find("x");
    if (i==d.end()) return false;

    result = i->second;
    if (auto *s = boost::get<std::string>(&result))
    {
        boost::trim(*s); // raw values may contain trailing whitespace
    }
    return true;
}




std::string valueText(const OFDictData::data& d)
{
    std::ostringstream os;
    os.precision(12);
    os << d;
    auto s = os.str();
    boost::replace_all(s, "\n", " ");
    boost::trim(s);
    std::string so;
    do {
        so = s;
        boost::replace_all(s, "  ", " ");
    } while (so!=s);
    return s;
}




std::string dictText(const OFDictData::dict& d)
{
    std::ostringstream os;
    os.precision(15);
    for (const auto& e: d)
    {
        if (auto *sd = boost::get<OFDictData::dict>(&e.second))
        {
            os << e.first << "\n";
            sd->write(os, 0);
        }
        else
        {
            os << e.first << " " << e.second << ";\n";
        }
    }
    return os.str();
}




} // namespace OFDictTree
} // namespace insight




using namespace insight;
using namespace insight::OFDictTree;




IQOFDictModel::IQOFDictModel(const OFDictData::dict& d, QObject* parent)
    : QAbstractItemModel(parent),
      root_(fromData(d))
{}




Node* IQOFDictModel::node(const QModelIndex& index) const
{
    if (!index.isValid()) return root_.get();
    return static_cast<Node*>(index.internalPointer());
}




QModelIndex IQOFDictModel::indexOf(Node* n, int column) const
{
    if (!n || n==root_.get()) return QModelIndex();
    return createIndex(n->row(), column, n);
}




QModelIndex IQOFDictModel::index(int row, int column, const QModelIndex &parent) const
{
    if (column<0 || column>=2) return QModelIndex();
    auto *p = node(parent);
    if (auto *c = p->child(row))
        return createIndex(row, column, c);
    return QModelIndex();
}




QModelIndex IQOFDictModel::parent(const QModelIndex &index) const
{
    if (!index.isValid()) return QModelIndex();
    auto *n = node(index);
    return indexOf(n->parent);
}




int IQOFDictModel::rowCount(const QModelIndex &parent) const
{
    if (parent.column()>0) return 0;
    return node(parent)->nChildren();
}




int IQOFDictModel::columnCount(const QModelIndex &) const
{
    return 2;
}




QVariant IQOFDictModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) return QVariant();
    auto *n = node(index);

    if (index.column()==0)
    {
        if (role==Qt::DisplayRole || role==Qt::EditRole)
        {
            if (n->parent && n->parent->kind==Node::List)
                return QString("[%1]").arg(index.row());
            return QString::fromStdString(n->key);
        }
    }
    else if (index.column()==1)
    {
        if (role==Qt::EditRole)
        {
            if (n->kind!=Node::Dict)
                return QString::fromStdString(valueText(toData(*n)));
        }
        else if (role==Qt::DisplayRole || role==Qt::ToolTipRole)
        {
            switch (n->kind)
            {
            case Node::Value:
                return QString::fromStdString(valueText(n->value));
            case Node::List:
            {
                bool flat=true;
                for (const auto& c: n->children)
                    if (c->kind!=Node::Value) flat=false;
                if (flat && (n->nChildren()<=12 || role==Qt::ToolTipRole))
                    return QString::fromStdString(valueText(toData(*n)));
                return tr("( %1 items )").arg(n->nChildren());
            }
            case Node::Dict:
                return tr("{ %1 entries }").arg(n->nChildren());
            }
        }
        else if (role==Qt::ForegroundRole)
        {
            if (n->kind==Node::Dict)
                return QVariant(QColor(Qt::gray));
        }
    }
    return QVariant();
}




QVariant IQOFDictModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation==Qt::Horizontal && role==Qt::DisplayRole)
    {
        if (section==0) return tr("Name");
        if (section==1) return tr("Value");
    }
    return QVariant();
}




Qt::ItemFlags IQOFDictModel::flags(const QModelIndex &index) const
{
    if (!index.isValid()) return Qt::NoItemFlags;
    auto f = QAbstractItemModel::flags(index);
    auto *n = node(index);
    if (index.column()==0 && n->parent && n->parent->kind==Node::Dict)
        f |= Qt::ItemIsEditable;
    if (index.column()==1 && n->kind!=Node::Dict)
        f |= Qt::ItemIsEditable;
    return f;
}




void IQOFDictModel::replaceContent(const QModelIndex& idx0, const OFDictData::data& d)
{
    auto idx = idx0.sibling(idx0.row(), 0);
    auto *n = node(idx);

    if (n->nChildren()>0)
    {
        beginRemoveRows(idx, 0, n->nChildren()-1);
        n->children.clear();
        endRemoveRows();
    }

    auto tmp = fromData(d);
    if (tmp->nChildren()>0)
    {
        beginInsertRows(idx, 0, tmp->nChildren()-1);
        n->kind = tmp->kind;
        n->value = tmp->value;
        for (auto& c: tmp->children)
        {
            c->parent = n;
            n->children.push_back(std::move(c));
        }
        endInsertRows();
    }
    else
    {
        n->kind = tmp->kind;
        n->value = tmp->value;
    }

    Q_EMIT dataChanged(idx, idx.sibling(idx.row(), 1));
}




bool IQOFDictModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || role!=Qt::EditRole) return false;
    auto *n = node(index);

    if (index.column()==0)
    {
        if (!n->parent || n->parent->kind!=Node::Dict) return false;
        auto newKey = value.toString().trimmed().toStdString();
        if (newKey==n->key) return false;
        if (newKey.empty())
        {
            Q_EMIT editError(tr("The entry name must not be empty."));
            return false;
        }
        for (const auto& s: n->parent->children)
        {
            if (s->key==newKey)
            {
                Q_EMIT editError(tr("There is already an entry named %1.")
                                     .arg(QString::fromStdString(newKey)));
                return false;
            }
        }
        n->key = newKey;
        Q_EMIT dataChanged(index, index);
        Q_EMIT dictChanged();
        return true;
    }
    else if (index.column()==1)
    {
        if (n->kind==Node::Dict) return false;

        OFDictData::data d;
        if (!parseValue(value.toString().toStdString(), d))
        {
            Q_EMIT editError(tr("Could not parse the value \"%1\".").arg(value.toString()));
            return false;
        }
        replaceContent(index, d);
        Q_EMIT dictChanged();
        return true;
    }
    return false;
}




OFDictData::dict IQOFDictModel::dict() const
{
    return toDict(*root_);
}




void IQOFDictModel::setDict(const OFDictData::dict& d)
{
    beginResetModel();
    root_ = fromData(d);
    endResetModel();
    Q_EMIT dictChanged();
}




bool IQOFDictModel::isDict(const QModelIndex& index) const
{
    return node(index)->kind==Node::Dict;
}




bool IQOFDictModel::isList(const QModelIndex& index) const
{
    return node(index)->kind==Node::List;
}




QModelIndex IQOFDictModel::addEntry(
    const QModelIndex& containerIndex0,
    const QString& key,
    const OFDictData::data& value )
{
    auto containerIndex = containerIndex0.isValid() ?
        containerIndex0.sibling(containerIndex0.row(), 0) : QModelIndex();
    auto *c = node(containerIndex);

    std::string k;
    if (c->kind==Node::Dict)
    {
        k = key.trimmed().toStdString();
        if (k.empty())
        {
            Q_EMIT editError(tr("The entry name must not be empty."));
            return QModelIndex();
        }
        for (const auto& s: c->children)
        {
            if (s->key==k)
            {
                Q_EMIT editError(tr("There is already an entry named %1.").arg(key));
                return QModelIndex();
            }
        }
    }
    else if (c->kind!=Node::List)
    {
        Q_EMIT editError(tr("Entries can only be added to dictionaries and lists."));
        return QModelIndex();
    }

    int r = c->nChildren();
    beginInsertRows(containerIndex, r, r);
    auto n = fromData(value, k);
    n->parent = c;
    c->children.push_back(std::move(n));
    endInsertRows();

    Q_EMIT dictChanged();
    return index(r, 0, containerIndex);
}




void IQOFDictModel::removeEntry(const QModelIndex& index)
{
    if (!index.isValid()) return;
    auto *n = node(index);
    auto *p = n->parent;
    int r = n->row();
    beginRemoveRows(indexOf(p), r, r);
    p->children.erase(p->children.begin()+r);
    endRemoveRows();
    Q_EMIT dictChanged();
}
