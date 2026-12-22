#include "iqhierarchicaldatamodel.h"
#include "base/exception.h"
#include "base/translations.h"
#include "base/hierarchicalelement.h"
#include "cadsketchparameter.h"
#include "iqhierarchicaldataelement.h"
#include "qtextensions.h"

#include "base/parameter.h"
#include "base/parameters/selectionparameter.h"

#include <QTimer>
#include <QAbstractProxyModel>
#include <QApplication>
#include <QStyle>
#include <QStatusBar>
#include <QIcon>


IQHierarchicalDataElement*
IQHierarchicalDataModel::findWrapper(
    const insight::hierarchicalData::Element& e) const
{
    auto i =

    std::find_if
    (
        wrappers_.begin(), wrappers_.end(),

        [&](decltype(wrappers_)::const_reference_type v)
         { return v.first.valid() && (v.first.get()==&e); }

     );

    if (i==wrappers_.end())
        return nullptr;
    else
        return const_cast<IQHierarchicalDataElement*>(&(*i).first);
}




int IQHierarchicalDataModel::countDisplayedChildren(const QModelIndex &index) const
{
    auto iqp=iqElementOfIndex(index);
    int n=0;
    for (auto& c: iqp->children())
    {
        if (dynamic_cast<IQHierarchicalDataElement*>(c))
            ++n;
    }
    return n;
}




bool IQHierarchicalDataModel::editingIsEnabled() const
{
    return session_->editingIsEnabled();
}




insight::HierarchicalDataEditSession& IQHierarchicalDataModel::session()
{
    return *session_;
}


const insight::HierarchicalDataEditSession& IQHierarchicalDataModel::session() const
{
    return *session_;
}




void IQHierarchicalDataModel::updateUndoRedoActions()
{
    if (undoAction_)
    {
        if (session_->canUndo())
        {
            auto d = QString::fromStdString(session_->undoDescription());
            undoAction_->setText( initialUndoActionText_ + " (" + d + ")" );
            undoAction_->setEnabled(true);
            undoAction_->setToolTip(d);
        }
        else
        {
            undoAction_->setText(initialUndoActionText_);
            undoAction_->setEnabled(false);
            undoAction_->setToolTip(_("Nothing to be undone"));
        }
    }

    if (redoAction_)
    {
        if (session_->canRedo())
        {
            auto d = QString::fromStdString(session_->redoDescription());
            redoAction_->setText( initialRedoActionText_ + " (" + d + ")" );
            redoAction_->setEnabled(true);
            redoAction_->setToolTip(d);
        }
        else
        {
            redoAction_->setText(initialRedoActionText_);
            redoAction_->setEnabled(false);
            redoAction_->setToolTip(_("Nothing to be redone"));
        }
    }
}




void IQHierarchicalDataModel::addUndoAction(QAction* act)
{
    undoAction_=act;
    initialUndoActionText_ = act ? act->text() : QString();
    if (act)
    {
        connect(act, &QAction::triggered,
                this, &IQHierarchicalDataModel::undo );
    }
    updateUndoRedoActions();
}




void IQHierarchicalDataModel::addRedoAction(QAction* act)
{
    redoAction_=act;
    initialRedoActionText_ = act ? act->text() : QString();
    if (act)
    {
        connect(act, &QAction::triggered,
                this, &IQHierarchicalDataModel::redo );
    }
    updateUndoRedoActions();
}




void IQHierarchicalDataModel::undo()
{
    insight::CurrentExceptionContext ex(_("perform undo step"));
    session_->undo();
}




void IQHierarchicalDataModel::redo()
{
    insight::CurrentExceptionContext ex(_("perform redo step"));
    session_->redo();
}




std::shared_ptr<IQHierarchicalDataModel::UndoRecordingBlocker>
IQHierarchicalDataModel::blockUndoRecording()
{
    return session_->blockUndoRecording();
}




void IQHierarchicalDataModel::setCheckState(const QModelIndex &idx, bool checked)
{
    if (auto *e = elementOfIndex(idx))
    {
        // views are updated through session's checkStateChanged
        session_->setChecked(*e, checked);
    }
}




void IQHierarchicalDataModel::handleDataChangeForUndo(
    const QModelIndex &topLeft,
    const QModelIndex &bottomRight,
    const QVector<int> &roles)
{
    // pure appearance updates (see notifyElementAppearanceChange,
    // check states, error marks) do not modify data
    if ( !roles.isEmpty()
        && !roles.contains(Qt::DisplayRole)
        && !roles.contains(Qt::EditRole) )
        return;

    QString description  =
        "modification of "+
        data(topLeft.siblingAtColumn(labelCol), Qt::DisplayRole)
            .toString()
        ;

    if (topLeft.row()!=bottomRight.row())
    {
        description += " and more";
    }

    session_->recordUndoState(description.toStdString());
}




insight::hierarchicalData::Element*
IQHierarchicalDataModel::elementOfIndex(const QModelIndex& idx)
{
    return
        static_cast<insight::hierarchicalData::Element*>(
            idx.internalPointer() );
}





QModelIndex IQHierarchicalDataModel::sourceIndex(const QModelIndex &index)
{
    QModelIndex si = index.siblingAtColumn(0);
    while (auto *pm = dynamic_cast<const QAbstractProxyModel*>(si.model()))
    {
        si = pm->mapToSource(si);
    }
    return si;
}




IQHierarchicalDataElement *IQHierarchicalDataModel::wrapperFromIndex(const QModelIndex &index)
{
    auto si = sourceIndex(index);
    if (!si.isValid()
        || !dynamic_cast<const IQHierarchicalDataModel*>(si.model()))
        return nullptr;

    return static_cast<IQHierarchicalDataElement*>(
        si.siblingAtColumn(iqParamCol).data().value<void*>() );
}




IQHierarchicalDataElement* IQHierarchicalDataModel::iqElementOfIndex(
    const QModelIndex& idx )
{
    // create wrapper on the fly

    if (auto *p = elementOfIndex(idx))
    {
        auto *wrapper = findWrapper(*p);

        if (!wrapper)
        {
            // get non-const reference
            auto *model = const_cast<IQHierarchicalDataModel*>(this);

            if (!idx.parent().isValid())
            {
                wrapper=IQHierarchicalDataElement::create(model, model, p);
            }
            else
            {
                auto parentWrapper=iqElementOfIndex(idx.parent());
                wrapper=parentWrapper->createForChild(model, p);
            }

            wrappers_.insert( wrapper, 0 );
        }

        return wrapper;
    }

    return nullptr;
}




const IQHierarchicalDataElement* IQHierarchicalDataModel::iqElementOfIndex(
    const QModelIndex& idx) const
{
    return const_cast<IQHierarchicalDataModel*>(this)
    ->iqElementOfIndex(idx);
}




const insight::hierarchicalData::Element*
searchVisibleParent(const insight::hierarchicalData::Element& p, int* row=nullptr)
{
    if (!p.hasParent())
        return nullptr;

    const insight::hierarchicalData::Element *pp, *upmostParent;
    upmostParent = pp = &p.parent();
    while (pp)
    {
        int r=pp->childElementIndex(&p);
        if (r>=0)
        {
            upmostParent=pp;
            if (row) *row=r;

            if (pp->hasParent())
            {
                pp=&pp->parent();
                continue;
            }
        }
        break;
    }
    return upmostParent;
}




QModelIndex IQHierarchicalDataModel::indexOfElement(
    const insight::hierarchicalData::Element &p, int col) const
{
    insight::CurrentExceptionContext ex(
        insight::VerbosityLevel::Loops, "finding index of element %s (type %s, col %d)",
        p.path().c_str(), p.type().c_str(), col);

    auto *element = const_cast<insight::hierarchicalData::Element*>(&p);

    if (&p == &session_->data())
        return QModelIndex();


    int row=-1;
    auto *visP=searchVisibleParent(p, &row);
    if (!visP)
    {
        throw insight::Exception("no parent of hierarchical element found");
    }

    return createIndex(
        row, col, element );
}




QModelIndex IQHierarchicalDataModel::indexOfPath(
    const std::string &pp, int col ) const
{
    return indexOfElement(
        session_->data().get<insight::hierarchicalData::Element>(pp), col );
}




void IQHierarchicalDataModel::resetData(
    std::unique_ptr<insight::hierarchicalData::Element> &&data )
{
    beginResetModel();
    session_->resetData(nullptr);
    endResetModel();

    // create decorators that store parent relationship

    beginInsertRows(QModelIndex(), 0, data->nChildren()-1);
    session_->resetData(std::move(data));
    endInsertRows();
}




void IQHierarchicalDataModel::resetValue(
    const insight::hierarchicalData::Element &data)
{
    session_->resetValue(data);
}




IQHierarchicalDataModel::IQHierarchicalDataModel(
    std::unique_ptr<insight::hierarchicalData::Element> &&data,
    QObject *parent,
    bool selectableElements,
    bool editingIsDisabled )
: QAbstractItemModel(parent),
  session_(std::make_unique<insight::HierarchicalDataEditSession>(
        nullptr, selectableElements, editingIsDisabled ))
{
    resetData( std::move(data) );
    connectSession();
}




IQHierarchicalDataModel::IQHierarchicalDataModel(
    std::unique_ptr<insight::HierarchicalDataEditSession> &&session,
    QObject *parent )
: QAbstractItemModel(parent),
  session_(std::move(session))
{
    insight::assertion(bool(session_), "no edit session provided");
    // no views are attached yet: no model reset notification required
    connectSession();
}




void IQHierarchicalDataModel::connectSession()
{
    sessionConnections_.emplace_back(
        session_->undoStackChanged.connect(
            [this]() { updateUndoRedoActions(); } ) );

    sessionConnections_.emplace_back(
        session_->dataRestored.connect(
            [this]() { invalidateCachedStates(); } ) );

    sessionConnections_.emplace_back(
        session_->bulkUpdateFinished.connect(
            [this]() { Q_EMIT bulkUpdateFinished(); } ) );

    sessionConnections_.emplace_back(
        session_->checkStateChanged.connect(
            [this](const insight::hierarchicalData::Element& e)
            {
                if (&e == &session_->data() || !e.hasParent())
                    return;
                auto idx=indexOfElement(e, labelCol);
                if (idx.isValid())
                    Q_EMIT dataChanged(idx, idx, { Qt::CheckStateRole });
            } ) );

    sessionConnections_.emplace_back(
        session_->errorMarksChanged.connect(
            [this](const std::string& path)
            { notifyErrorMarkChange(path); } ) );

    connect(
        this, &IQHierarchicalDataModel::dataChanged,
        this, &IQHierarchicalDataModel::handleDataChangeForUndo
        );
}




void IQHierarchicalDataModel::notifyErrorMarkChange(const std::string& path)
{
    if (!session_->hasData() || !session_->data().hasPath(path))
        return;

    auto idx=indexOfPath(path, 0);
    if (idx.isValid())
    {
        Q_EMIT dataChanged(
            idx.siblingAtColumn(0),
            idx.siblingAtColumn(columnCount(idx)-1),
            { Qt::BackgroundRole, Qt::DecorationRole, Qt::ToolTipRole } );
    }
}




int IQHierarchicalDataModel::columnCount(const QModelIndex &parent) const
{
  return 2;
}




QVariant IQHierarchicalDataModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role==Qt::DisplayRole)
    {
        if (orientation==Qt::Horizontal)
        {
            if (section==0)
                return QString("Name");
            else if (section==1)
                return QString("Value");
        }
    }

    return QVariant();
}







int	IQHierarchicalDataModel::rowCount(const QModelIndex &parent) const
{
    int s=0;

    if (session_->hasData())
    {
        if (!parent.isValid())
        {
            s=session_->data().nChildren();
        }
        else if (auto* p = elementOfIndex(parent))
        {
            if (parent.column()==0)
            {
                s = p->nChildren(); // only first column has children
            }
        }
    }

    return s;
}




QModelIndex	IQHierarchicalDataModel::index(int row, int column, const QModelIndex &parent) const
{
    QModelIndex i;

    if (!parent.isValid()) // in root dict
    {
        if (row>=0 && row<session_->data().nChildren())
        {
            i=indexOfElement(
                session_->data().childElement(row), column );
        }
    }
    else if (auto* p=elementOfIndex(parent)) // down in tree
    {
        if ( (row>=0) && (row<p->nChildren()) )
        {
            i=indexOfElement(
                p->childElement(row), column );
        }
    }

    return i;
}




QModelIndex	IQHierarchicalDataModel::parent(const QModelIndex &index) const
{
    QModelIndex i;
    int row;

    if ( index.isValid() )
    {
        if (auto* e = elementOfIndex(index))
        {
            if (auto *pp=searchVisibleParent(*e, &row))
            {
                i = indexOfElement(*pp, 0);
            }
        }
    }

    return i;
}




Qt::ItemFlags IQHierarchicalDataModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
    {
        return 0;
    }

    auto flags=QAbstractItemModel::flags(index);

    auto *iqp=iqElementOfIndex(index);
    auto *p=iqp->get();


    flags |= Qt::ItemIsDragEnabled;

    if (editingIsEnabled())
    {
        flags |= Qt::ItemIsDropEnabled;

        if (index.column()==valueCol)
        {
            if ( iqp->canSetValue() )
                flags |= Qt::ItemIsEditable;

            if ( p->isBooleanData() )
                flags |= Qt::ItemIsUserCheckable;

            if (IQHierarchicalDataGridViewDelegateEditorWidget::has_createDelegate(iqp->type()))
            {
                flags |= Qt::ItemIsEditable;
            }
        }
    }

    if ( index.column() == 0 && session_->hasSelectableElements() )
        flags |= Qt::ItemIsUserCheckable;

    return flags;
}




QVariant IQHierarchicalDataModel::data(const QModelIndex &index, int role) const
{
    if (auto *iqp = iqElementOfIndex(index))
    {
        auto *p=iqp->get();

        if (session_->hasErrorMarks())
        {
            if (auto *em = session_->errorMark(p->path()))
            {
                bool isError =
                    em->severity()==insight::HierarchicalDataEditSession::Severity::Error;
                switch (role)
                {
                case Qt::BackgroundRole:
                    return QBrush( isError ? Qt::red : Qt::yellow );

                case Qt::DecorationRole:
                    if (index.column() == labelCol)
                    {
                        return QApplication::style()->standardIcon(
                            isError ?
                                QStyle::SP_MessageBoxCritical
                                : QStyle::SP_MessageBoxWarning );
                    }
                    break;

                case Qt::ToolTipRole:
                    return QString::fromStdString(em->explanation());
                }
            }
        }


        switch (role)
        {

        case Qt::DisplayRole:
        case Qt::EditRole:
            if (index.column()==labelCol) // name
            {
                return iqp->name();
            }
            else if (index.column()==valueCol) // data
            {
                return iqp->value();
            }
            else if (index.column()==stringPathCol) // full path (hidden)
            {
                return QString::fromStdString(p->path());
            }
            else if (index.column()==iqParamCol) // pointer to decorator (hidden)
            {
                return QVariant::fromValue(static_cast<void*>(
                    const_cast<IQHierarchicalDataElement*>(iqp)));
            }
            break;

        case Qt::CheckStateRole:
            if ( index.column()==0 && session_->hasSelectableElements() )
            {
                return QVariant( iqp->isChecked() );
            }
            else if (index.column()==valueCol) // data
            {
                if (p->isBooleanData())
                    return p->getAsBoolean() ? Qt::Checked : Qt::Unchecked;
            }
            break;

        case Qt::DecorationRole:
            if (index.column()==valueCol)
            {
                auto ip = session_->displayHints(*p).iconPath;
                if (!ip.empty())
                    return QIcon(QString::fromStdString(ip));
            }
            break;

        case Qt::BackgroundRole:
            return iqp->backgroundColor();
            break;

        case Qt::ForegroundRole:
            return iqp->textColor();
            break;

        case Qt::FontRole:
            return iqp->textFont();
            break;

        }
    }
    return QVariant();
}




bool IQHierarchicalDataModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (editingIsEnabled())
    {
        if (auto *iqp = iqElementOfIndex(index))
        {
            auto *p=iqp->get();

            switch (role)
            {

            case Qt::EditRole:
                if (index.column()==valueCol) // data
                {
                    return iqp->setValue(value);
                }
                break;

            case Qt::CheckStateRole:
                if ( (index.column()==0) && session_->hasSelectableElements() )
                {
                    setCheckState(index, value.toBool()?Qt::Checked:Qt::Unchecked);
                    return true;
                }
                else if (index.column()==valueCol) // data
                {
                    if (p->canSetFromBoolean())
                    {
                        p->setBoolean( value.value<Qt::CheckState>()==Qt::Checked );
                        return true;
                    }
                }
                break;
            }
        }
    }

    if (session_->hasSelectableElements())
    {
        if ( (role==Qt::CheckStateRole) && (index.column()==0) )
        {
            setCheckState(index, value.toBool()?Qt::Checked:Qt::Unchecked);
            return true;
        }
    }

    return false;
}




std::shared_ptr<IQHierarchicalDataModel::EditingDisabler>
IQHierarchicalDataModel::disableEditing()
{
    return session_->disableEditing();
}



std::shared_ptr<IQHierarchicalDataModel::BulkUpdateGuard>
IQHierarchicalDataModel::beginBulkUpdate()
{
    return session_->beginBulkUpdate();
}

bool IQHierarchicalDataModel::isBulkUpdateInProgress() const
{
    return session_->isBulkUpdateInProgress();
}




void IQHierarchicalDataModel::notifyElementChange(const insight::hierarchicalData::Element& p)
{
    // Elements not yet inserted into the hierarchy (between newItemAdded and
    // setParent in insertValueImpl) have no parent pointer. There is no view
    // row for them yet; childInsertionDone will refresh the view correctly.
    if (&p != &session_->data() && !p.hasParent())
        return;

    auto idx=indexOfElement(p, 0);
    if (idx.isValid())
    {
        notifyElementChange( idx );
    }
}




void IQHierarchicalDataModel::notifyElementChange(const QModelIndex &index)
{
    Q_ASSERT(index.isValid());

    Q_EMIT dataChanged(
        index.siblingAtColumn(0),
        index.siblingAtColumn(columnCount(index)-1)
        );
}




void IQHierarchicalDataModel::notifyElementAppearanceChange(
    const insight::hierarchicalData::Element& p )
{
    if (&p == &session_->data() || !p.hasParent())
        return;

    auto idx=indexOfElement(p, 0);
    if (idx.isValid())
    {
        Q_EMIT dataChanged(
            idx.siblingAtColumn(0),
            idx.siblingAtColumn(columnCount(idx)-1),
            { Qt::FontRole }
            );
    }
}




void IQHierarchicalDataModel::invalidateCachedStates()
{
    session_->invalidateCachedStates();

    // collect first: repainting might create new wrappers
    std::vector<IQHierarchicalDataElement*> ws;
    for (auto v: wrappers_)
    {
        if (v.first.valid())
            ws.push_back(const_cast<IQHierarchicalDataElement*>(&v.first));
    }

    for (auto *w: ws)
    {
        w->resetCachedState();
        notifyElementAppearanceChange(*w->get());
    }
}




const insight::hierarchicalData::Element &IQHierarchicalDataModel::getHierarchicalData() const
{
    return session_->data();
}




bool IQHierarchicalDataModel::hasData() const
{
    return session_->hasData();
}




void IQHierarchicalDataModel::issueEphemeralError(
    const std::string &parameterPath,
    const QString &explanation,
    ParameterErrorState::Severity s)
{
    auto err=session_->markError(
        parameterPath,
        explanation.toStdString(),
        s==ParameterErrorState::Red ?
            insight::HierarchicalDataEditSession::Severity::Error
            : insight::HierarchicalDataEditSession::Severity::Warning );

    if (auto *mainWin = getMainWindow())
    {
        mainWin->statusBar()
            ->showMessage(explanation, 10000);
    }

    // the mark detaches itself, if the model is deleted before the timer fires
    QTimer::singleShot(
        10000,
        [err]() mutable { err.reset(); }
    );
}
