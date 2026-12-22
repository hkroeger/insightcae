#include "iqhierarchicaldataelement.h"
#include "base/hierarchicalelement.h"

#include <QLabel>
#include <QColor>
#include <QFont>
#include <QAbstractProxyModel>
#include "qtextensions.h"

#include <QMenu>
#include <QAction>
#include <QHBoxLayout>
#include <QPushButton>
#include <QInputDialog>
#include <QLineEdit>

void IQHierarchicalDataElement::invalidate()
{
    deleteLater();
    std::observer_ptr<insight::hierarchicalData::Element>::invalidate();
}




defineType(IQHierarchicalDataElement);
defineFactoryTable
    (
        IQHierarchicalDataElement,
        LIST(
            QObject* parent,
            IQHierarchicalDataModel* model,
            insight::hierarchicalData::Element* element),
        LIST(parent,
             model,
             element )
        );




// used in createForChild and for root element
IQHierarchicalDataElement* IQHierarchicalDataElement::create(
    QObject *parent,
    IQHierarchicalDataModel* model,
    insight::hierarchicalData::Element *e )
{
    IQHierarchicalDataElement *ne{ nullptr };

    if (IQHierarchicalDataElement::has_factory(e->type()))
    {
        ne = IQHierarchicalDataElement::lookup(e->type(), parent, model, e);
    }
    else
    {
        ne = new IQHierarchicalDataElement(parent, model, e);
    }

    ne->connectSignals();

    return ne;
}

IQHierarchicalDataElement *IQHierarchicalDataElement::createForChild(
    IQHierarchicalDataModel *model,
    insight::hierarchicalData::Element *ce )
{
    return create( this, model, ce );
}



IQHierarchicalDataElement::IQHierarchicalDataElement(
    QObject *parent,
    IQHierarchicalDataModel* model,
    insight::hierarchicalData::Element *element )
    : std::observer_ptr<insight::hierarchicalData::Element>(element),
    QObject(parent),
    model_(model)
{}



IQHierarchicalDataElement::~IQHierarchicalDataElement()
{}




void IQHierarchicalDataElement::removeFromViews(bool deleteLater)
{
    auto *parentParameter =
        dynamic_cast<IQHierarchicalDataElement*>(
            this->parentElement());

    auto *m=this->model();
    auto myIndex=m->indexOfElement(*this->get(), 0);
    auto parentIndex=myIndex.parent();
    auto row=myIndex.row();

    m->beginRemoveRows(parentIndex, row, row);

    if (deleteLater)
    {
        this->deleteLater();
    }

    QObject::connect(
        this, &QObject::destroyed, this,
        [m]() { m->endRemoveRows(); } );
}

IQHierarchicalDataElement *IQHierarchicalDataElement::visibleParent() const
{
    return dynamic_cast<IQHierarchicalDataElement*>(parent());
}


IQHierarchicalDataElement *IQHierarchicalDataElement::parentElement() const
{
    if (get()->hasParent())
        if (auto *iqp=model_->findWrapper(get()->parent()))
            return iqp;
    return nullptr;
}


QList<IQHierarchicalDataElement *> IQHierarchicalDataElement::children() const
{
    QList<IQHierarchicalDataElement *> ch;
    for (auto& p: *get())
    {
        if (auto *iqp=model_->findWrapper(p))
            ch.append(iqp);
    }
    return ch;
}

void IQHierarchicalDataElement::connectSignals()
{
    // connect outside constructor because of virtual "path" function is involved
    disconnectAtEOL(
        (*this)->valueChanged.connect(
            [this]() {
                DBG_SLOT(valueChanged);
                model_->notifyElementChange( *this );
            }
            )
        );

    disconnectAtEOL(
        (*this)->beforeChildInsertion.connect(
            [this](int r0, int r1)
            {
                DBG_SLOT(beforeChildInsertion);

                QModelIndex idx=model_->indexOfElement(*this, 0);
                model_->beginInsertRows( idx, r0, r1 );
            }
            )
        );

    disconnectAtEOL(
        (*this)->childInsertionDone.connect(
            [this](int, int)
            {
                DBG_SLOT(childInsertionDone);

                model_->endInsertRows();
            }
            )
        );

    disconnectAtEOL(
        (*this)->beforeChildRemoval.connect(
            [this](int r0, int r1)
            {
                DBG_SLOT(beforeChildRemoval);

                QModelIndex idx=model_->indexOfElement(*this, 0);
                model_->beginRemoveRows( idx, r0, r1 );
            }
            )
        );

    disconnectAtEOL(
        (*this)->childRemovalDone.connect(
            [this](int, int)
            {
                DBG_SLOT(childRemovalDone);

                model_->endRemoveRows();
            }
            )
        );

    disconnectAtEOL(
        (*this)->beforeChildPositionMove.connect(
            [this](int iold, int inew)
            {
                DBG_SLOT(beforeChildPositionMove)<<"iold="<<iold<<", inew="<<inew<<std::endl;

                QModelIndex idx=model_->indexOfElement(*this, 0);
                model_->beginMoveRows(idx, iold, iold, idx, inew);
            }
            )
        );

    disconnectAtEOL(
        (*this)->childPositionMoveDone.connect(
            [this](int, int)
            {
                DBG_SLOT(childPositionMoveDone);

                model_->endMoveRows();
            }
            )
        );
}





IQHierarchicalDataModel *IQHierarchicalDataElement::model() const
{
    return model_;
}

QString IQHierarchicalDataElement::name() const
{
    return QString::fromStdString(get()->name());
}





QVariant IQHierarchicalDataElement::value() const
{
    return QString::fromStdString(
        (*this)->summaryText() );
}

bool IQHierarchicalDataElement::canSetValue() const
{
    return get()->canSetDataFromString();
}



bool IQHierarchicalDataElement::setValue(QVariant value)
{
    auto &e=(*this);
    if (e->canSetDataFromString())
    {
        bool ok=false;
        e->setDataFromString(value.toString().toStdString(), &ok);
        return ok;
    }
    else
    {
        return false;
    }
}



Qt::CheckState IQHierarchicalDataElement::isChecked() const
{
    switch (model_->session().checkState(*get()))
    {
    case insight::HierarchicalDataEditSession::CheckState::Unchecked:
        return Qt::Unchecked;
    case insight::HierarchicalDataEditSession::CheckState::PartiallyChecked:
        return Qt::PartiallyChecked;
    default:
        return Qt::Checked;
    }
}



void IQHierarchicalDataElement::setChecked( Qt::CheckState cs )
{
    // propagates to children and parents
    model_->session().setChecked( *get(), cs!=Qt::Unchecked );
}



QVariant IQHierarchicalDataElement::backgroundColor() const
{
    if (model_->session().displayHints(*get()).necessary)
        return QColor(Qt::yellow);

    return QVariant();
}

QVariant IQHierarchicalDataElement::textColor() const
{
    auto dh = model_->session().displayHints(*get());
    if (dh.expert)
        return QColor(Qt::lightGray);

    return QVariant();
}

QVariant IQHierarchicalDataElement::textFont() const
{
    if (model_->session().displayHints(*get()).modified)
    {
        QFont f;
        f.setBold(true);
        return f;
    }
    return QVariant();
}

void IQHierarchicalDataElement::resetCachedState()
{}

void IQHierarchicalDataElement::populateContextMenu(
    QMenu* cm,
    IQCADModel3DViewer */*viewer*/)
{
    addActionsToMenu(cm);
}




void IQHierarchicalDataElement::executeAction(
    QWidget* parent,
    const insight::ElementAction& action )
{
    typedef insight::ElementAction::InputNeed Need; // not "IN": empty macro in <windows.h>

    insight::ElementAction::Input in;

    switch (action.inputNeed)
    {
    case Need::OpenFile:
    case Need::SaveFile:
    {
        std::set<FileTypeByExtension> filters;
        bool first=true;
        for (const auto& f: action.fileFilters)
        {
            filters.insert(FileTypeByExtension(f.extension, f.description, first));
            first=false;
        }
        if (filters.empty())
        {
            filters.insert(FileTypeByExtension("*", "all files", true));
        }

        auto fn = getFileName(
            parent,
            QString::fromStdString(
                action.inputPrompt.empty() ? action.label : action.inputPrompt ),
            action.inputNeed==Need::OpenFile ? GetFileMode::Open : GetFileMode::Save,
            filters );
        if (!fn)
            return;
        in.file = fn.asFilesystemPath();
        break;
    }

    case Need::Text:
    {
        bool ok=false;
        auto text = QInputDialog::getText(
            parent,
            QString::fromStdString(action.label),
            QString::fromStdString(action.inputPrompt),
            QLineEdit::Normal,
            QString::fromStdString(action.defaultText),
            &ok );
        if (!ok)
            return;
        in.text = text.toStdString();
        break;
    }

    case Need::None:
        break;
    }

    action.execute(in);
}




void IQHierarchicalDataElement::addActionsToMenu(QMenu* cm)
{
    auto *m = model_;
    for (const auto& action: m->session().actions((*this)->path()))
    {
        if (!action.showInContextMenu())
            continue;

        auto *qa = new QAction(QString::fromStdString(action.label), cm);
        qa->setEnabled(action.enabled);
        // the action might delete this wrapper: capture only the action
        QObject::connect(
            qa, &QAction::triggered, cm,
            [action, cm]()
            {
                executeAction(cm->parentWidget(), action);
            } );
        cm->addAction(qa);
    }
}




void IQHierarchicalDataElement::addActionButtons(
    QVBoxLayout* layout,
    QWidget* editControlsContainer )
{
    QHBoxLayout *buttons=nullptr;

    for (const auto& action: model_->session().actions((*this)->path()))
    {
        if (!action.showInEditControls())
            continue;

        if (!buttons)
            buttons=new QHBoxLayout;

        auto *btn = new QPushButton(
            QString::fromStdString(action.label),
            editControlsContainer );
        btn->setEnabled(action.enabled);
        buttons->addWidget(btn);

        // the controls may stay visible across changes of the data:
        // look up the action again on click (current state and path)
        QObject::connect(
            btn, &QPushButton::clicked, this,
            [this, id=action.id, editControlsContainer]()
            {
                for (const auto& a: model_->session().actions((*this)->path()))
                {
                    if (a.id==id)
                    {
                        if (a.enabled)
                            executeAction(editControlsContainer, a);
                        break;
                    }
                }
            } );
    }

    if (buttons)
        layout->addLayout(buttons);
}


bool IQHierarchicalDataElement::activate(IQCADModel3DViewer *)
{
    return false;
}




QVBoxLayout* IQHierarchicalDataElement::populateEditControls(
    QWidget* editControlsContainer,
    IQCADModel3DViewer * )
{


    QVBoxLayout *layout=new QVBoxLayout;

    auto *nameLabel = new QLabel(
        QString::fromStdString((*this)->name()),
        editControlsContainer );
    QFont f=nameLabel->font(); f.setBold(true); nameLabel->setFont(f);
    layout->addWidget(nameLabel);

    addActionButtons(layout, editControlsContainer);

    editControlsContainer->setLayout(layout);

    return layout;
}

void IQHierarchicalDataElement::checkEnabledOrDisabled()
{
    Q_EMIT setControlsEnabled(model_->editingIsEnabled());
}

















defineStaticFunctionTableWithArgs(
    IQHierarchicalDataGridViewDelegateEditorWidget,
    createDelegate, QAbstractItemDelegate*,
    LIST( QObject* parent ),
    LIST( parent )
    );

IQHierarchicalDataGridViewDelegateEditorWidget::IQHierarchicalDataGridViewDelegateEditorWidget(
    QObject* parent,
    const IQHierarchicalDataElement& parameter,
    const QModelIndex& index)
    : QObject(parent), index_(index)
{
    if (IQHierarchicalDataGridViewDelegateEditorWidget::has_createDelegate(parameter.type()))
    {
        delegate_=
            IQHierarchicalDataGridViewDelegateEditorWidget::createDelegateFor(
                parameter.type(), this);
    }
    else
    {
        delegate_=new QStyledItemDelegate(this);
    }
}





const IQHierarchicalDataGridViewDelegateEditorWidget*
IQHierarchicalDataGridViewSelectorDelegate::delegateWidgetForIndex(
    const QModelIndex &idx) const
{
    for (auto& c: children())
    {
        if (auto *delw =
            dynamic_cast<const IQHierarchicalDataGridViewDelegateEditorWidget*>(c))
        {
            if (delw->index()==idx)
                return delw;
        }
    }
    return nullptr;
}




void IQHierarchicalDataGridViewSelectorDelegate::destroyEditor(
    QWidget *editor, const QModelIndex &index) const
{
    if (auto *d=delegateWidgetForIndex(index))
    {
        d->delegate()->destroyEditor(editor, index);
        const_cast<IQHierarchicalDataGridViewDelegateEditorWidget*>(d)->deleteLater();
    }
    else
        QStyledItemDelegate::destroyEditor(editor, index);
}




bool IQHierarchicalDataGridViewSelectorDelegate::editorEvent(
    QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (auto *d=delegateWidgetForIndex(index))
    {
        return d->delegate()->editorEvent(event, model, option, index);
    }
    else
        return QStyledItemDelegate::editorEvent(event, model, option, index);
}




bool IQHierarchicalDataGridViewSelectorDelegate::helpEvent(
    QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (auto *d=delegateWidgetForIndex(index))
    {
        return d->delegate()->helpEvent(event, view, option, index);
    }
    else
        return QStyledItemDelegate::helpEvent(event, view, option, index);
}




void IQHierarchicalDataGridViewSelectorDelegate::paint(
    QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    if (auto *d=delegateWidgetForIndex(index))
    {
        d->delegate()->paint(painter, option, index);
    }
    else
        QStyledItemDelegate::paint(painter, option, index);
}




QWidget* IQHierarchicalDataGridViewSelectorDelegate::createEditor(
    QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    // the view might show the data model through proxy models (e.g. for filtering)
    QModelIndex sourceIndex = IQHierarchicalDataModel::sourceIndex(index);

    if (auto *psm =dynamic_cast<const IQHierarchicalDataModel*>(
            sourceIndex.model()))
    {
        auto &iqp = dynamic_cast<const IQHierarchicalDataElement&>(
            *psm->iqElementOfIndex(sourceIndex));
        auto dw = new IQHierarchicalDataGridViewDelegateEditorWidget(
            const_cast<IQHierarchicalDataGridViewSelectorDelegate*>(this),
            iqp, index);
        return dw->delegate()->createEditor(parent, option, index);
    }
    return QStyledItemDelegate::createEditor(parent, option, index);
}



void IQHierarchicalDataGridViewSelectorDelegate::setEditorData(
    QWidget *editor, const QModelIndex &index) const
{
    if (auto *d=delegateWidgetForIndex(index))
    {
        d->delegate()->setEditorData(editor, index);
    }
    else
        QStyledItemDelegate::setEditorData(editor, index);
}


void IQHierarchicalDataGridViewSelectorDelegate::setModelData(
    QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const
{
    if (auto *d=delegateWidgetForIndex(index))
    {
        d->delegate()->setModelData(editor, model, index);
    }
    else
        QStyledItemDelegate::setModelData(editor, model, index);
}



QSize IQHierarchicalDataGridViewSelectorDelegate::sizeHint(
    const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    if (auto *d=delegateWidgetForIndex(index))
    {
        return d->delegate()->sizeHint(option, index);
    }
    else
        return QStyledItemDelegate::sizeHint(option, index);
}


void IQHierarchicalDataGridViewSelectorDelegate::updateEditorGeometry(
    QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    if (auto *d=delegateWidgetForIndex(index))
    {
        d->delegate()->updateEditorGeometry(editor, option, index);
    }
    else
        QStyledItemDelegate::updateEditorGeometry(editor, option, index);
}


