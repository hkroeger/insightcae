#include "iqfunctionobjectlistmodel.h"

#include "iqofdictmodel.h"
#include "iqparametersetmodel.h"

#include "base/exception.h"
#include "openfoam/openfoamcase.h"
#include "openfoam/caseelements/analysiscaseelements.h"

#include <QFont>

#include <algorithm>


using namespace insight;




OFDictData::dict& IQFunctionObjectListModel::functions()
{
    return controlDict_.subDict("functions");
}




std::string IQFunctionObjectListModel::generatorName(const Row& r) const
{
    if (!r.parameters) return std::string();
    try
    {
        return r.parameters->getParameterSet()
            .get<StringParameter>("name")();
    }
    catch (...)
    {
        return std::string();
    }
}




bool IQFunctionObjectListModel::nameExists(const std::string& name) const
{
    auto fi = controlDict_.find("functions");
    if (fi!=controlDict_.end())
    {
        if (auto *f = boost::get<OFDictData::dict>(&fi->second))
        {
            if (f->count(name)) return true;
        }
    }
    for (const auto& r: rows_)
    {
        if (r->isGenerator() && generatorName(*r)==name) return true;
    }
    return false;
}




std::string IQFunctionObjectListModel::uniqueName(const std::string& base) const
{
    for (int i=1; ; ++i)
    {
        auto n = base+std::to_string(i);
        if (!nameExists(n)) return n;
    }
}




IQFunctionObjectListModel::IQFunctionObjectListModel(
    const OFDictData::dict& controlDict,
    OpenFOAMCase& cm,
    QObject* parent )
    : QAbstractListModel(parent),
      controlDict_(controlDict),
      cm_(cm)
{
    for (const auto& f: functions())
    {
        // only proper function object definitions
        if (boost::get<OFDictData::dict>(&f.second))
        {
            auto r = std::make_unique<Row>();
            r->name = f.first;
            rows_.push_back(std::move(r));
        }
    }
}




IQFunctionObjectListModel::~IQFunctionObjectListModel()
{}




int IQFunctionObjectListModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) return 0;
    return int(rows_.size());
}




QVariant IQFunctionObjectListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row()>=rowCount()) return QVariant();
    const auto& r = *rows_[index.row()];

    if (r.isGenerator())
    {
        auto name = QString::fromStdString(generatorName(r));
        auto type = QString::fromStdString(r.wrapperType);
        switch (role)
        {
        case Qt::DisplayRole:
            return tr("%1 (%2, not generated)").arg(name, type);
        case Qt::EditRole:
            return name;
        case Qt::ToolTipRole:
            return tr("New function object of type %1. It is added to the controlDict, when it is generated.").arg(type);
        case Qt::FontRole:
        {
            QFont f;
            f.setItalic(true);
            return f;
        }
        }
    }
    else
    {
        auto name = QString::fromStdString(r.name);
        QString type;
        auto fi = controlDict_.find("functions");
        if (fi!=controlDict_.end())
        {
            if (auto *f = boost::get<OFDictData::dict>(&fi->second))
            {
                auto i = f->find(r.name);
                if (i!=f->end())
                {
                    if (auto *fod = boost::get<OFDictData::dict>(&i->second))
                    {
                        auto ti = fod->find("type");
                        if (ti!=fod->end())
                            type = QString::fromStdString(OFDictData::toString(ti->second));
                    }
                }
            }
        }
        switch (role)
        {
        case Qt::DisplayRole:
            return type.isEmpty() ? name : tr("%1 (%2)").arg(name, type);
        case Qt::EditRole:
            return name;
        }
    }
    return QVariant();
}




Qt::ItemFlags IQFunctionObjectListModel::flags(const QModelIndex &index) const
{
    auto f = QAbstractListModel::flags(index);
    if (index.isValid() && !rows_[index.row()]->isGenerator())
        f |= Qt::ItemIsEditable; // rename
    return f;
}




bool IQFunctionObjectListModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || role!=Qt::EditRole) return false;
    auto& r = *rows_[index.row()];
    if (r.isGenerator()) return false;

    auto newName = value.toString().trimmed().toStdString();
    if (newName.empty() || newName==r.name || nameExists(newName))
        return false;

    auto& f = functions();
    auto i = f.find(r.name);
    if (i==f.end()) return false;
    auto d = i->second;
    f.erase(i);
    f[newName] = d;
    r.name = newName;

    Q_EMIT dataChanged(index, index);
    Q_EMIT controlDictChanged();
    return true;
}




std::vector<std::string> IQFunctionObjectListModel::availableWrapperTypes()
{
    std::vector<std::string> types;
    if (functionObject::factories_)
    {
        for (const auto& f: *functionObject::factories_)
            types.push_back(f.first);
    }
    std::sort(types.begin(), types.end());
    return types;
}




bool IQFunctionObjectListModel::isGenerator(const QModelIndex& index) const
{
    return index.isValid() && rows_[index.row()]->isGenerator();
}




bool IQFunctionObjectListModel::hasPendingGenerators() const
{
    return std::any_of(
        rows_.begin(), rows_.end(),
        [](const std::unique_ptr<Row>& r) { return r->isGenerator(); } );
}




QModelIndex IQFunctionObjectListModel::addGenerator(const std::string& wrapperType)
{
    auto ps = functionObject::defaultParametersFor(wrapperType);
    ps->setString("name", uniqueName(wrapperType));

    auto r = std::make_unique<Row>();
    r->wrapperType = wrapperType;
    r->parameters = new IQParameterSetModel(std::move(ps), boost::none, this);
    auto *rp = r.get();

    int row = rowCount();
    beginInsertRows(QModelIndex(), row, row);
    rows_.push_back(std::move(r));
    endInsertRows();

    // update displayed name
    connect(rp->parameters, &QAbstractItemModel::dataChanged, this,
            [this, rp]()
            {
                for (size_t i=0; i<rows_.size(); ++i)
                {
                    if (rows_[i].get()==rp)
                    {
                        auto idx = index(int(i));
                        Q_EMIT dataChanged(idx, idx);
                    }
                }
            });

    return index(row);
}




void IQFunctionObjectListModel::generate(const QModelIndex& index)
{
    if (!isGenerator(index)) return;
    auto& r = *rows_[index.row()];

    auto name = generatorName(r);
    if (name.empty())
        throw insight::Exception("The function object needs a name.");
    if (functions().count(name))
        throw insight::Exception(
            "There is already a function object named %s in the controlDict.", name.c_str());

    // generate into a copy, controlDict stays unchanged on error
    auto cd = controlDict_;
    auto generatedName = functionObject::generate(
        r.wrapperType, r.parameters->getParameterSet(), cm_, cd );
    controlDict_ = cd;

    auto *psm = r.parameters;
    r.parameters = nullptr;
    r.wrapperType.clear();
    r.name = generatedName;

    Q_EMIT dataChanged(index, index);
    Q_EMIT generated(index);
    Q_EMIT controlDictChanged();

    psm->deleteLater();
}




void IQFunctionObjectListModel::generateAll()
{
    for (int i=0; i<rowCount(); ++i)
    {
        auto idx = index(i);
        if (isGenerator(idx)) generate(idx);
    }
}




void IQFunctionObjectListModel::remove(const QModelIndex& index)
{
    if (!index.isValid()) return;
    int row = index.row();

    beginRemoveRows(QModelIndex(), row, row);
    auto& r = *rows_[row];
    if (r.isGenerator())
    {
        r.parameters->deleteLater();
    }
    else
    {
        functions().erase(r.name);
        if (r.dictModel) r.dictModel->deleteLater();
    }
    rows_.erase(rows_.begin()+row);
    endRemoveRows();

    Q_EMIT controlDictChanged();
}




IQParameterSetModel* IQFunctionObjectListModel::parameterSetModel(const QModelIndex& index) const
{
    if (!isGenerator(index)) return nullptr;
    return rows_[index.row()]->parameters;
}




IQOFDictModel* IQFunctionObjectListModel::dictModel(const QModelIndex& index)
{
    if (!index.isValid() || isGenerator(index)) return nullptr;
    auto *r = rows_[index.row()].get();

    if (!r->dictModel)
    {
        auto& f = functions();
        auto i = f.find(r->name);
        if (i==f.end()) return nullptr;
        auto *fod = boost::get<OFDictData::dict>(&i->second);
        if (!fod) return nullptr;

        r->dictModel = new IQOFDictModel(*fod, this);
        connect(r->dictModel, &IQOFDictModel::dictChanged, this,
                [this, r]()
                {
                    functions()[r->name] = r->dictModel->dict();
                    for (size_t i=0; i<rows_.size(); ++i)
                    {
                        if (rows_[i].get()==r)
                        {
                            auto idx = this->index(int(i));
                            Q_EMIT dataChanged(idx, idx); // type may have changed
                        }
                    }
                    Q_EMIT controlDictChanged();
                });
    }
    return r->dictModel;
}




std::string IQFunctionObjectListModel::wrapperType(const QModelIndex& index) const
{
    if (!isGenerator(index)) return std::string();
    return rows_[index.row()]->wrapperType;
}




const OFDictData::dict& IQFunctionObjectListModel::controlDict() const
{
    return controlDict_;
}
