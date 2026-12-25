#include "iqreferenceresultsetsdialog.h"

#include "base/resultsetcomparison.h"
#include "base/translations.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "boost/filesystem.hpp"




IQReferenceResultSetsDialog::IQReferenceResultSetsDialog(
    const ReferenceResultSetList &refs,
    const QString &currentResultsLabel,
    QWidget *parent )
    : QDialog(parent),
      refs_(refs)
{
    setWindowTitle(_("Reference results for comparison"));

    auto *l = new QVBoxLayout(this);

    auto *fl = new QFormLayout;
    currentLabel_ = new QLineEdit(currentResultsLabel);
    currentLabel_->setToolTip(_("Label of the current analysis results in the comparison view"));
    fl->addRow(_("Label of current results:"), currentLabel_);
    l->addLayout(fl);

    l->addWidget(new QLabel(_("Reference result sets (displayed right of the current results, in this order):")));

    auto *hl = new QHBoxLayout;
    table_ = new QTableWidget(0, 3);
    table_->setHorizontalHeaderLabels({ _("Label"), _("File"), _("Status") });
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->horizontalHeader()->setSectionResizeMode(LabelCol, QHeaderView::Interactive);
    table_->horizontalHeader()->setSectionResizeMode(FileCol, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(StatusCol, QHeaderView::ResizeToContents);
    table_->verticalHeader()->setVisible(false);
    hl->addWidget(table_);

    auto *bl = new QVBoxLayout;
    auto *btnAdd = new QPushButton(_("&Add..."));
    btnRemove_ = new QPushButton(_("&Remove"));
    btnUp_ = new QPushButton(_("Move &up"));
    btnDown_ = new QPushButton(_("Move &down"));
    btnClear_ = new QPushButton(_("&Clear"));
    for (auto *b: {btnAdd, btnRemove_, btnUp_, btnDown_, btnClear_})
        bl->addWidget(b);
    bl->addStretch();
    hl->addLayout(bl);
    l->addLayout(hl);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    l->addWidget(bb);

    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(btnAdd, &QPushButton::clicked, this, &IQReferenceResultSetsDialog::onAdd);
    connect(btnRemove_, &QPushButton::clicked, this, &IQReferenceResultSetsDialog::onRemove);
    connect(btnClear_, &QPushButton::clicked, this, &IQReferenceResultSetsDialog::onClear);
    connect(btnUp_, &QPushButton::clicked, this, [this]() { moveCurrent(-1); });
    connect(btnDown_, &QPushButton::clicked, this, [this]() { moveCurrent(+1); });
    connect(table_, &QTableWidget::itemSelectionChanged,
            this, &IQReferenceResultSetsDialog::updateButtons);

    fillTable();
    resize(800, 400);
}




void IQReferenceResultSetsDialog::fillTable()
{
    table_->setRowCount(int(refs_.size()));
    for (int i=0; i<int(refs_.size()); ++i)
    {
        const auto& r=refs_[size_t(i)];

        auto *li = new QTableWidgetItem(r.label);
        table_->setItem(i, LabelCol, li);

        auto fn = QString::fromStdString(r.file.string());
        auto *fi = new QTableWidgetItem(QString::fromStdString(r.file.filename().string()));
        fi->setToolTip(fn);
        fi->setFlags(fi->flags() & ~Qt::ItemIsEditable);
        table_->setItem(i, FileCol, fi);

        QString status;
        if (r.results) status=_("loaded");
        else if (!r.error.isEmpty()) status=_("error: ")+r.error;
        else if (!boost::filesystem::exists(r.file)) status=_("file not found");
        else status=_("not loaded yet");
        auto *si = new QTableWidgetItem(status);
        si->setToolTip(status);
        si->setFlags(si->flags() & ~Qt::ItemIsEditable);
        if (!r.error.isEmpty())
            si->setForeground(Qt::red);
        table_->setItem(i, StatusCol, si);
    }
    table_->resizeColumnToContents(LabelCol);
    updateButtons();
}




void IQReferenceResultSetsDialog::readLabelsFromTable()
{
    for (int i=0; i<table_->rowCount() && i<int(refs_.size()); ++i)
    {
        if (auto *it=table_->item(i, LabelCol))
            refs_[size_t(i)].label=it->text();
    }
}




void IQReferenceResultSetsDialog::updateButtons()
{
    int r = table_->currentRow();
    bool sel = !table_->selectedItems().isEmpty() && r>=0;
    btnRemove_->setEnabled(sel);
    btnUp_->setEnabled(sel && r>0);
    btnDown_->setEnabled(sel && r<table_->rowCount()-1);
    btnClear_->setEnabled(table_->rowCount()>0);
}




void IQReferenceResultSetsDialog::moveCurrent(int delta)
{
    readLabelsFromTable();
    int r=table_->currentRow();
    int n=r+delta;
    if (r<0 || n<0 || n>=int(refs_.size())) return;
    std::swap(refs_[size_t(r)], refs_[size_t(n)]);
    fillTable();
    table_->selectRow(n);
}




void IQReferenceResultSetsDialog::addFiles(const QStringList &files)
{
    readLabelsFromTable();

    size_t nOld=refs_.size();
    QStringList failed;
    for (const auto& f: files)
    {
        auto p = boost::filesystem::absolute(f.toStdString());

        bool already=false;
        for (const auto& r: refs_)
            if (r.file==p) already=true;
        if (already) continue;

        ReferenceResultSet r;
        r.file=p;
        if (!r.ensureLoaded())
            failed << QString("%1: %2").arg(f, r.error);
        refs_.push_back(r);
    }

    // default labels of the new entries: distinguishing among all files
    std::vector<std::string> fnl;
    for (const auto& r: refs_)
        fnl.push_back(r.file.string());
    auto labels = insight::distinguishingLabels(fnl);
    for (size_t i=nOld; i<refs_.size(); ++i)
        refs_[i].label=QString::fromStdString(labels[i]);

    fillTable();

    if (!failed.isEmpty())
    {
        QMessageBox::warning(
            this, _("Reference results"),
            _("The following result sets could not be loaded:\n")
                + failed.join("\n") );
    }
}




ReferenceResultSetList IQReferenceResultSetsDialog::referenceResults() const
{
    auto res=refs_;
    for (int i=0; i<table_->rowCount() && i<int(res.size()); ++i)
    {
        if (auto *it=table_->item(i, LabelCol))
            res[size_t(i)].label=it->text();
    }
    return res;
}




QString IQReferenceResultSetsDialog::currentResultsLabel() const
{
    return currentLabel_->text();
}




void IQReferenceResultSetsDialog::onAdd()
{
    QFileDialog fd(this);
    fd.setOption(QFileDialog::DontUseNativeDialog, true);
    fd.setWindowTitle(_("Add reference result sets"));
    fd.setNameFilters({ _("InsightCAE Result Set (*.isr)") });
    fd.setFileMode(QFileDialog::ExistingFiles);
    if (fd.exec()==QDialog::Accepted)
    {
        addFiles(fd.selectedFiles());
    }
}




void IQReferenceResultSetsDialog::onRemove()
{
    readLabelsFromTable();
    int r=table_->currentRow();
    if (r>=0 && r<int(refs_.size()))
    {
        refs_.erase(refs_.begin()+r);
        fillTable();
    }
}




void IQReferenceResultSetsDialog::onClear()
{
    refs_.clear();
    fillTable();
}
