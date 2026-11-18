#include "iqofdicteditor.h"

#include "iqofdictmodel.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QStackedWidget>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <sstream>


using namespace insight;




IQOFDictEditor::IQOFDictEditor(IQOFDictModel* model, Mode mode, QWidget* parent)
    : QWidget(parent),
      model_(model),
      mode_(TreeMode)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);

    // mode switch
    auto *bl = new QHBoxLayout;
    bl->addWidget(new QLabel(tr("View:")));
    treeBtn_ = new QToolButton;
    treeBtn_->setText(tr("Tree"));
    treeBtn_->setCheckable(true);
    textBtn_ = new QToolButton;
    textBtn_->setText(tr("Text"));
    textBtn_->setCheckable(true);
    bl->addWidget(treeBtn_);
    bl->addWidget(textBtn_);
    bl->addStretch();
    layout->addLayout(bl);

    connect(treeBtn_, &QToolButton::clicked, this, [this]() { setMode(TreeMode); });
    connect(textBtn_, &QToolButton::clicked, this, [this]() { setMode(TextMode); });

    stack_ = new QStackedWidget;
    layout->addWidget(stack_);

    // tree page
    {
        auto *w = new QWidget;
        auto *l = new QVBoxLayout(w);
        l->setContentsMargins(0,0,0,0);
        auto *hint = new QLabel(
            tr("Double-click a name or value to edit it. "
               "Values are entered in OpenFOAM syntax, e.g. 1e-3, (0 0 1) or Gauss linear. "
               "Use the context menu to add or remove entries.") );
        hint->setWordWrap(true);
        l->addWidget(hint);

        tree_ = new QTreeView;
        tree_->setModel(model_);
        tree_->setContextMenuPolicy(Qt::CustomContextMenu);
        tree_->expandAll();
        tree_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        connect(tree_, &QWidget::customContextMenuRequested,
                this, &IQOFDictEditor::treeContextMenu);
        connect(model_, &IQOFDictModel::editError, this,
                [this](const QString& msg)
                {
                    QMessageBox::warning(this, tr("Invalid input"), msg);
                });
        l->addWidget(tree_);
        stack_->addWidget(w);
    }

    // text page
    {
        auto *w = new QWidget;
        auto *l = new QVBoxLayout(w);
        l->setContentsMargins(0,0,0,0);
        text_ = new QPlainTextEdit;
        text_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        text_->setLineWrapMode(QPlainTextEdit::NoWrap);
        l->addWidget(text_);
        textStatus_ = new QLabel;
        textStatus_->setWordWrap(true);
        textStatus_->setStyleSheet("QLabel { color: red; }");
        textStatus_->hide();
        l->addWidget(textStatus_);
        connect(text_, &QPlainTextEdit::textChanged,
                textStatus_, &QWidget::hide);
        stack_->addWidget(w);
    }

    stack_->setCurrentIndex(0);
    if (mode==TextMode) setMode(TextMode);
    updateButtons();
}




IQOFDictEditor::Mode IQOFDictEditor::mode() const
{
    return mode_;
}




bool IQOFDictEditor::hasPendingTextChanges() const
{
    return mode_==TextMode && text_->document()->isModified();
}




void IQOFDictEditor::updateButtons()
{
    treeBtn_->setChecked(mode_==TreeMode);
    textBtn_->setChecked(mode_==TextMode);
}




bool IQOFDictEditor::setMode(Mode mode)
{
    if (mode!=mode_)
    {
        if (mode==TextMode)
        {
            text_->setPlainText(
                QString::fromStdString(OFDictTree::dictText(model_->dict())) );
            text_->document()->setModified(false);
            textStatus_->hide();
            stack_->setCurrentIndex(1);
            mode_ = TextMode;
            Q_EMIT modeChanged(mode_);
        }
        else
        {
            if (applyText())
            {
                tree_->expandAll();
                stack_->setCurrentIndex(0);
                mode_ = TreeMode;
                Q_EMIT modeChanged(mode_);
            }
        }
    }
    updateButtons();
    return mode_==mode;
}




bool IQOFDictEditor::applyText()
{
    if (!hasPendingTextChanges()) return true;

    OFDictData::dict d;
    bool ok=false;
    try
    {
        std::istringstream is(text_->toPlainText().toStdString());
        ok = readOpenFOAMDict(is, d);
    }
    catch (...)
    {
        ok=false;
    }

    if (!ok)
    {
        textStatus_->setText(
            tr("The text could not be parsed as OpenFOAM dictionary. "
               "The changes were not applied.") );
        textStatus_->show();
        return false;
    }

    model_->setDict(d);
    text_->document()->setModified(false);
    textStatus_->hide();
    tree_->expandAll();
    return true;
}




void IQOFDictEditor::treeContextMenu(const QPoint& pos)
{
    auto idx = tree_->indexAt(pos);
    if (idx.isValid()) idx = idx.sibling(idx.row(), 0);

    // container, into which new entries are inserted
    QModelIndex container;
    if (!idx.isValid() || model_->isDict(idx) || model_->isList(idx))
        container = idx;
    else
        container = idx.parent();

    auto addEntry = [this, container](const OFDictData::data& value, bool editValue)
    {
        QString key;
        if (model_->isDict(container))
        {
            bool ok=false;
            key = QInputDialog::getText(
                this, tr("Add entry"), tr("Name of the new entry:"),
                QLineEdit::Normal, QString(), &ok );
            if (!ok) return;
        }
        auto ni = model_->addEntry(container, key, value);
        if (ni.isValid())
        {
            tree_->expand(container);
            tree_->setCurrentIndex(ni);
            if (editValue)
                tree_->edit(ni.sibling(ni.row(), 1));
        }
    };

    QMenu menu;
    QString what = model_->isList(container) ? tr("list item") : tr("entry");
    menu.addAction(tr("Add %1").arg(what), this,
                   [addEntry]() { addEntry(std::string(), true); });
    menu.addAction(tr("Add subdictionary"), this,
                   [addEntry]() { addEntry(OFDictData::dict(), false); });
    menu.addAction(tr("Add list"), this,
                   [addEntry]() { addEntry(OFDictData::list(), false); });
    if (idx.isValid())
    {
        menu.addSeparator();
        menu.addAction(tr("Remove"), this,
                       [this, idx]() { model_->removeEntry(idx); });
    }
    menu.exec(tree_->viewport()->mapToGlobal(pos));
}
