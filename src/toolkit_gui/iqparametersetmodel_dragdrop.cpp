

#include "base/parameter.h"
#include "base/parameters/labeledarrayparameter.h"
#include "base/parameters/selectablesubsetparameter.h"
#include "base/parameters/subsetparameter.h"
#include "iqparametersetmodel.h"

#include "iqparameters/iqlabeledarrayparameter.h"

#include <QMimeData>

bool IQParameterSetModel::isInsertableContainer(const QModelIndex &index) const
{
    auto *ip=elementOfIndex(index);
    return
        dynamic_cast<const insight::ArrayParameter*>(ip)
        || dynamic_cast<const insight::LabeledArrayParameter*>(ip)
        ;
}


Qt::ItemFlags IQParameterSetModel::flags(const QModelIndex &index) const
{
    auto flags = IQHierarchicalDataModel::flags(index);

    if (index.isValid())
    {
        auto *iqp=iqElementOfIndex(index);
        auto *p=iqp->get();


        if (editingIsEnabled())
        {
            if (index.column()==labelCol)
            {
                if (parameterSession().isLabelEditable(p->path()))
                    flags |= Qt::ItemIsEditable;
            }

            if (index.isValid())
            {
                flags |= Qt::ItemIsDragEnabled;
            // if (isInsertableContainer(index)) // only insertable containers as drop targets
                flags |= Qt::ItemIsDropEnabled;
            }
        }
    }

    return flags;
}



Qt::DropActions IQParameterSetModel::supportedDragActions() const
{
    if (editingIsEnabled())
    {
        return Qt::CopyAction | Qt::MoveAction;
    }
    else
        return IQHierarchicalDataModel::supportedDragActions();
}


Qt::DropActions IQParameterSetModel::supportedDropActions() const
{
    if (editingIsEnabled())
    {
        return Qt::CopyAction | Qt::MoveAction;
    }
    else
        return IQHierarchicalDataModel::supportedDropActions();
}




QStringList IQParameterSetModel::mimeTypes() const
{
    return { "application/xml", "text/plain" };
}




QMimeData *IQParameterSetModel::mimeData(const QModelIndexList &indexes) const
{
    std::vector<std::string> paths;
    for (const auto& index: indexes)
    {
        if (index.column()==0) // one index per col is issued
        {
            paths.push_back(elementOfIndex(index)->path());
        }
    }

    auto* mimeData = new QMimeData();
    mimeData->setData(
        "application/xml",
        QByteArray::fromStdString(
            parameterSession().serializeElements(paths) ) );

    return mimeData;
}



bool IQParameterSetModel::canDropMimeData(
    const QMimeData *data,
    Qt::DropAction /*action*/, int /*row*/, int /*col*/,
    const QModelIndex &/*parent*/) const
{
    // incompatible drops are accepted and reported by an error mark
    // (see ParameterEditSession::drop)
    return data->hasFormat("application/xml");
}




bool IQParameterSetModel::dropMimeData(
    const QMimeData *data,
    Qt::DropAction action,
    int row, int /*column*/,
    const QModelIndex &parent )
{
    if (action == Qt::IgnoreAction)
    {
        return true;
    }
    else if (action == Qt::MoveAction || action == Qt::CopyAction)
    {
        if ( auto *ip = dynamic_cast<insight::Parameter*>(
                elementOfIndex(parent)) )
        {
            auto r = parameterSession().drop(
                ip->path(),
                data->data("application/xml").toStdString(),
                row );

            for (const auto& err: r.errors)
            {
                issueEphemeralError(err.first, QString::fromStdString(err.second));
            }

            // true: the view removes the sources of a move
            return r.sourcesMayBeRemoved;
        }
    }

    return false;
}
