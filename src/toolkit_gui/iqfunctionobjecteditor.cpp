#include "iqfunctionobjecteditor.h"

#include "iqfunctionobjectlistmodel.h"
#include "iqofdictmodel.h"
#include "iqofdicteditor.h"
#include "iqparametersetmodel.h"
#include "parametereditorwidget.h"

#include "openfoam/caseelements/openfoamcaseelement.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>


using namespace insight;




IQFunctionObjectEditor::IQFunctionObjectEditor(
    IQFunctionObjectListModel* model, QWidget* parent )
    : QWidget(parent),
      model_(model)
{
    auto *mainLayout = new QHBoxLayout(this);
    auto *splitter = new QSplitter(Qt::Horizontal);
    mainLayout->addWidget(splitter);

    // left: list of function objects
    auto *left = new QWidget;
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0,0,0,0);
    leftLayout->addWidget(new QLabel(tr("Function objects")));
    list_ = new QListView;
    list_->setModel(model_);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setToolTip(tr("Double-click a function object to rename it."));
    leftLayout->addWidget(list_);

    auto *btns = new QHBoxLayout;
    addBtn_ = new QPushButton(tr("Add..."));
    addBtn_->setToolTip(tr("Add a new function object from an InsightCAE template"));
    auto *addMenu = new QMenu(addBtn_);
    for (const auto& t: IQFunctionObjectListModel::availableWrapperTypes())
    {
        auto qt = QString::fromStdString(t);
        addMenu->addAction(qt, this,
                           [this, t]()
                           {
                               auto idx = model_->addGenerator(t);
                               list_->setCurrentIndex(idx);
                           });
    }
    addBtn_->setMenu(addMenu);
    btns->addWidget(addBtn_);

    generateBtn_ = new QPushButton(tr("Generate"));
    generateBtn_->setToolTip(tr("Add the selected new function object to the controlDict. "
                                "Afterwards it can only be edited as a dictionary."));
    connect(generateBtn_, &QPushButton::clicked,
            this, &IQFunctionObjectEditor::generateSelected);
    btns->addWidget(generateBtn_);

    removeBtn_ = new QPushButton(tr("Remove"));
    connect(removeBtn_, &QPushButton::clicked,
            this, &IQFunctionObjectEditor::removeSelected);
    btns->addWidget(removeBtn_);
    leftLayout->addLayout(btns);
    splitter->addWidget(left);

    // right: editor of selected entry
    auto *right = new QWidget;
    editorLayout_ = new QVBoxLayout(right);
    editorLayout_->setContentsMargins(0,0,0,0);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);

    connect(list_->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex& cur, const QModelIndex& prev)
            {
                if (reselecting_) return;
                if (!commitCurrentEditor())
                {
                    if (QMessageBox::question(
                            this, tr("Unparsed text changes"),
                            tr("The text of the current function object could not be parsed.\n"
                               "Discard the text changes?") )
                        != QMessageBox::Yes)
                    {
                        // go back, without rebuilding the editor
                        reselecting_=true;
                        list_->setCurrentIndex(prev);
                        reselecting_=false;
                        return;
                    }
                }
                showEditorFor(cur);
            });

    connect(model_, &IQFunctionObjectListModel::generated,
            this, [this](const QModelIndex& idx)
            {
                if (idx==list_->currentIndex())
                    showEditorFor(idx);
            });

    connect(model_, &QAbstractItemModel::rowsAboutToBeRemoved,
            this, [this](const QModelIndex&, int first, int last)
            {
                int cr = list_->currentIndex().row();
                if (cr>=first && cr<=last && currentEditor_)
                    delete currentEditor_;
            });

    showEditorFor(QModelIndex());
}




void IQFunctionObjectEditor::updateButtons()
{
    auto idx = list_->currentIndex();
    generateBtn_->setEnabled(model_->isGenerator(idx));
    removeBtn_->setEnabled(idx.isValid());
}




void IQFunctionObjectEditor::showEditorFor(const QModelIndex& index)
{
    if (currentEditor_)
        delete currentEditor_;

    updateButtons();

    if (!index.isValid())
    {
        currentEditor_ = new QLabel(tr("Select a function object or add a new one."));
    }
    else if (auto *psm = model_->parameterSetModel(index))
    {
        auto type = model_->wrapperType(index);

        ParameterSet_ValidatorPtr vali;
        try
        {
            vali = OpenFOAMCaseElement::validatorFor(type);
        }
        catch (...)
        { /* no validator */ }

        auto *pe = new ParameterEditorWidget(
            nullptr,
            PECADParameterSetVisualizerBuilder(),
            CADParameterSetModelVisualizer::CreateGUIActionsFunctions::Function(),
            vali );
        pe->setModel(psm);
        currentEditor_ = pe;
    }
    else if (auto *dm = model_->dictModel(index))
    {
        auto *de = new IQOFDictEditor(dm, dictMode_);
        connect(de, &IQOFDictEditor::modeChanged, this,
                [this](IQOFDictEditor::Mode m) { dictMode_ = m; });
        currentEditor_ = de;
    }
    else
    {
        currentEditor_ = new QLabel(tr("This entry is not a dictionary and cannot be edited."));
    }

    editorLayout_->addWidget(currentEditor_);
}




bool IQFunctionObjectEditor::commitCurrentEditor()
{
    if (auto *de = qobject_cast<IQOFDictEditor*>(currentEditor_.data()))
        return de->applyText();
    return true;
}




void IQFunctionObjectEditor::generateSelected()
{
    auto idx = list_->currentIndex();
    if (!model_->isGenerator(idx)) return;
    try
    {
        model_->generate(idx);
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(
            this, tr("Generation failed"),
            tr("The function object could not be generated:\n%1").arg(e.what()) );
    }
}




void IQFunctionObjectEditor::removeSelected()
{
    auto idx = list_->currentIndex();
    if (!idx.isValid()) return;
    if (QMessageBox::question(
            this, tr("Remove function object"),
            tr("Remove %1?").arg(idx.data().toString()) )
        == QMessageBox::Yes)
    {
        model_->remove(idx);
    }
}
