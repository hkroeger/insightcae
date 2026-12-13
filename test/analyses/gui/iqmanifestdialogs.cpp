#include "iqmanifestdialogs.h"

#include "base/exception.h"
#include "base/analysis.h"
#include "base/parameterset.h"

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"

#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QCheckBox>
#include <QLabel>
#include <QTableWidget>
#include <QHeaderView>
#include <QStackedWidget>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QFileDialog>

namespace fs = boost::filesystem;

namespace insight {
namespace featuremanifest {


namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string ss(const QString& s) { return s.trimmed().toStdString(); }

QDialogButtonBox* okCancel(QDialog* d)
{
    auto* bb=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    QObject::connect(bb, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return bb;
}

std::vector<std::string> splitValues(const std::string& s)
{
    try
    {
        return tokenize(s);
    }
    catch (...)
    {
        return {};
    }
}

/**
 * the directive parsed in a minimal manifest: errors of its line
 */
std::vector<std::string> directiveErrors(const std::string& directive, const fs::path& file)
{
    Diagnostics d;
    parseManifestText("analysis \"x\"\nlibrary x\n"+directive+"\n", file, d);
    std::vector<std::string> r;
    for (const auto& i: d.items)
        if (i.severity==Diagnostics::Item::Error && i.loc.line==3)
            r.push_back(i.message);
    return r;
}

} // anonymous namespace




// ============================================================
// IQFeatureEntryDialog
// ============================================================

IQFeatureEntryDialog::IQFeatureEntryDialog(const FeatureRow& row, Mode initialMode, QWidget* parent)
    : QDialog(parent), row_(row)
{
    setWindowTitle(tr("Classification of %1").arg(qs(row.path)));
    auto* l=new QVBoxLayout(this);

    auto* info=new QLabel;
    QString txt = QString("<b>%1</b><br>%2").arg(qs(row.path).toHtmlEscaped(), qs(row.kind).toHtmlEscaped());
    if (!row.defaultValue.empty())
        txt+=tr(", default (base): %1").arg(qs(row.defaultValue).toHtmlEscaped());
    if (row.isSwitch)
        txt+=tr("<br>values: %1").arg(qs(boost::join(row.availableValues, " ")).toHtmlEscaped());
    if (row.status==FeatureRow::Inherited)
        txt+=tr("<br><i>classified in %1: the line is overridden in this manifest</i>")
                 .arg(qs(row.entry->loc.file.filename().string()).toHtmlEscaped());
    if (row.ignoredBy && !(row.ownIgnore && row.ignoredBy->pattern==row.path))
        txt+=tr("<br><i>ignored by pattern \"%1\" (%2:%3)</i>")
                 .arg(qs(row.ignoredBy->pattern).toHtmlEscaped(),
                      qs(row.ignoredBy->loc.file.filename().string()).toHtmlEscaped())
                 .arg(row.ignoredBy->loc.line);
    info->setText(txt);
    info->setWordWrap(true);
    l->addWidget(info);

    auto* fl=new QFormLayout;
    mode_=new QComboBox;
    mode_->addItem(tr("feature: vary the listed values"), AsFeature);
    mode_->addItem(tr("value: vary representative values (no switch)"), AsValue);
    mode_->addItem(tr("ignore: don't vary"), AsIgnore);
    mode_->addItem(tr("no line in this manifest"), NoLine);
    fl->addRow(tr("Classification"), mode_);
    l->addLayout(fl);

    pages_=new QStackedWidget;
    l->addWidget(pages_);

    const Entry* e=row.entry;

    // feature page
    {
        auto* w=new QWidget;
        auto* pl=new QFormLayout(w);
        values_=new QListWidget;
        std::vector<std::string> vals=row.availableValues;
        std::set<std::string> listed;
        if (e && e->type==Entry::Feature)
        {
            listed.insert(e->values.begin(), e->values.end());
            for (const auto& v: e->values)
                if (std::find(vals.begin(), vals.end(), v)==vals.end())
                    vals.push_back(v); // e.g. values of not loaded add-ons
        }
        for (const auto& v: vals)
        {
            auto* it=new QListWidgetItem(qs(v), values_);
            it->setFlags(it->flags()|Qt::ItemIsUserCheckable);
            bool on = (e && e->type==Entry::Feature) ? listed.count(v)>0 : true;
            it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            if (std::find(row.availableValues.begin(), row.availableValues.end(), v)==row.availableValues.end())
                it->setToolTip(tr("not available (module not loaded?)"));
        }
        pl->addRow(tr("Tested values"), values_);
        addValue_=new QLineEdit;
        addValue_->setPlaceholderText(tr("additional value of an open feature, Enter adds it"));
        connect(addValue_, &QLineEdit::returnPressed, this, [this]()
        {
            auto v=addValue_->text().trimmed();
            if (v.isEmpty()) return;
            auto* it=new QListWidgetItem(v, values_);
            it->setFlags(it->flags()|Qt::ItemIsUserCheckable);
            it->setCheckState(Qt::Checked);
            addValue_->clear();
            updateState();
        });
        pl->addRow("", addValue_);
        open_=new QCheckBox(tr("open (factory-backed selection: only representatives are tested)"));
        open_->setChecked(e && e->open);
        pl->addRow("", open_);
        restrict_=new QLineEdit(e ? qs(e->restrictReason) : QString());
        restrict_->setPlaceholderText(tr("reason, why not all values are tested"));
        pl->addRow(tr("restrict"), restrict_);
        scope_=new QComboBox;
        scope_->addItems({"case", "mesh", "eval"});
        if (e) scope_->setCurrentText(qs(e->scope));
        scope_->setToolTip(tr("eval: only affects the evaluation (varied in the evlNN tests)"));
        pl->addRow(tr("scope"), scope_);
        reason_=new QLineEdit(e ? qs(e->reason) : QString());
        reason_->setPlaceholderText(tr("optional"));
        pl->addRow(tr("reason"), reason_);
        connect(values_, &QListWidget::itemChanged, this, &IQFeatureEntryDialog::updateState);
        connect(open_, &QCheckBox::toggled, this, &IQFeatureEntryDialog::updateState);
        pages_->addWidget(w);
    }

    // value page
    {
        auto* w=new QWidget;
        auto* pl=new QFormLayout(w);
        std::string vs;
        if (e && e->type==Entry::Value)
        {
            std::vector<std::string> q;
            for (const auto& v: e->values) q.push_back(quoteIfNeeded(v));
            vs=boost::join(q, " ");
        }
        leafValues_=new QLineEdit(qs(vs));
        leafValues_->setPlaceholderText(tr("values, separated by spaces (quote values with spaces)"));
        pl->addRow(tr("Values"), leafValues_);
        leafScope_=new QComboBox;
        leafScope_->addItems({"case", "mesh", "eval"});
        if (e) leafScope_->setCurrentText(qs(e->scope));
        pl->addRow(tr("scope"), leafScope_);
        pages_->addWidget(w);
    }

    // ignore page
    {
        auto* w=new QWidget;
        auto* pl=new QFormLayout(w);
        pattern_=new QLineEdit(qs(row.ignoredBy && row.ownIgnore ? row.ignoredBy->pattern : row.path));
        pattern_->setToolTip(tr("glob: * matches any characters, including /"));
        pl->addRow(tr("Pattern"), pattern_);
        auto* parentGlob=new QPushButton(tr("all below the parent"));
        connect(parentGlob, &QPushButton::clicked, this, [this]()
        {
            auto p=row_.path;
            auto i=p.rfind('/');
            if (i!=std::string::npos) pattern_->setText(qs(p.substr(0, i)+"/*"));
        });
        pl->addRow("", parentGlob);
        ignoreReason_=new QLineEdit(row.ignoredBy ? qs(row.ignoredBy->reason) : QString());
        ignoreReason_->setPlaceholderText(tr("why it is not varied"));
        pl->addRow(tr("Reason"), ignoreReason_);
        pages_->addWidget(w);
    }

    // no line
    {
        auto* w=new QLabel(tr("The line of this manifest is removed."));
        w->setWordWrap(true);
        pages_->addWidget(w);
    }

    hint_=new QLabel;
    hint_->setWordWrap(true);
    hint_->setStyleSheet("color: #b05000");
    l->addWidget(hint_);
    l->addWidget(okCancel(this));

    if (!row.isSwitch)
    {
        // a parameter cannot be a feature
        mode_->removeItem(0);
        if (initialMode==AsFeature) initialMode=AsValue;
    }
    else
    {
        mode_->removeItem(1);
        if (initialMode==AsValue) initialMode=AsFeature;
    }
    mode_->setCurrentIndex(mode_->findData(initialMode));

    connect(mode_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &IQFeatureEntryDialog::updateState);
    updateState();
    resize(560, 520);
}


IQFeatureEntryDialog::Mode IQFeatureEntryDialog::mode() const
{
    return Mode(mode_->currentData().toInt());
}


void IQFeatureEntryDialog::updateState()
{
    auto m=mode();
    pages_->setCurrentIndex(int(m));
    QString hint;
    if (m==AsFeature)
    {
        int nUnchecked=0;
        for (int i=0; i<values_->count(); ++i)
            if (values_->item(i)->checkState()!=Qt::Checked) ++nUnchecked;
        restrict_->setEnabled(nUnchecked>0 && !open_->isChecked());
        if (nUnchecked>0 && !open_->isChecked())
            hint=tr("Not all values are tested: a restrict reason is required (or mark the feature open).");
        if (row_.ignoredBy && row_.ownIgnore && row_.ignoredBy->pattern!=row_.path)
            hint+=tr(" The path is also matched by an ignore pattern: narrow the pattern.");
    }
    else if (m==NoLine && row_.status==FeatureRow::Classified && row_.isSwitch)
        hint=tr("Without a line, the switch is unclassified (error), unless an ignore pattern matches it.");
    hint_->setText(hint.trimmed());
    hint_->setVisible(!hint.isEmpty());
}


std::string IQFeatureEntryDialog::directive() const
{
    switch (mode())
    {
    case AsFeature:
    {
        Entry e;
        e.type=Entry::Feature;
        e.path=row_.path;
        for (int i=0; i<values_->count(); ++i)
            if (values_->item(i)->checkState()==Qt::Checked)
                e.values.push_back(ss(values_->item(i)->text()));
        e.open=open_->isChecked();
        if (restrict_->isEnabled()) e.restrictReason=ss(restrict_->text());
        e.scope=ss(scope_->currentText());
        e.reason=ss(reason_->text());
        return entryLine(e);
    }
    case AsValue:
    {
        Entry e;
        e.type=Entry::Value;
        e.path=row_.path;
        e.values=splitValues(ss(leafValues_->text()));
        e.scope=ss(leafScope_->currentText());
        return entryLine(e);
    }
    case AsIgnore:
        return ignoreLine({ignorePattern()}, ss(ignoreReason_->text()));
    case NoLine:
        break;
    }
    return std::string();
}


std::string IQFeatureEntryDialog::ignorePattern() const
{
    return ss(pattern_->text());
}


void IQFeatureEntryDialog::accept()
{
    auto m=mode();
    QString err;
    if (m==AsFeature)
    {
        int n=0, nUnchecked=0;
        for (int i=0; i<values_->count(); ++i)
            (values_->item(i)->checkState()==Qt::Checked ? n : nUnchecked)++;
        if (n==0) err=tr("Select at least one value.");
        else if (nUnchecked>0 && !open_->isChecked() && restrict_->text().trimmed().isEmpty())
            err=tr("Not all values are selected: give a restrict reason or mark the feature open.");
    }
    else if (m==AsValue)
    {
        if (splitValues(ss(leafValues_->text())).empty())
            err=tr("Give at least one value.");
    }
    else if (m==AsIgnore)
    {
        if (ignorePattern().empty()) err=tr("The pattern is empty.");
        else if (ss(ignoreReason_->text()).empty())
        {
            if (QMessageBox::question(this, windowTitle(), tr("Ignore without a reason?"))!=QMessageBox::Yes)
                return;
        }
    }
    if (err.isEmpty() && m!=NoLine)
    {
        auto errs=directiveErrors(directive(), row_.entry ? row_.entry->loc.file : fs::path("x.features"));
        if (!errs.empty()) err=qs(boost::join(errs, "\n"));
    }
    if (!err.isEmpty())
    {
        QMessageBox::warning(this, windowTitle(), err);
        return;
    }
    QDialog::accept();
}




// ============================================================
// IQRuleDialog
// ============================================================

IQRuleDialog::IQRuleDialog(Rule::Kind kind, const EffectiveManifest& em, const Rule* existing, QWidget* parent)
    : QDialog(parent), kind_(kind)
{
    for (const auto& e: em.entries)
        entryValues_[e.first]=e.second.values;

    auto* l=new QVBoxLayout(this);
    if (kind==Rule::Interact)
    {
        setWindowTitle(tr("interact rule"));
        l->addWidget(new QLabel(tr("Coupled features: all their combinations are covered.")));
        paths_=new QListWidget;
        std::set<std::string> sel;
        if (existing) sel.insert(existing->paths.begin(), existing->paths.end());
        for (const auto& e: entryValues_)
        {
            auto* it=new QListWidgetItem(qs(e.first), paths_);
            it->setFlags(it->flags()|Qt::ItemIsUserCheckable);
            it->setCheckState(sel.count(e.first) ? Qt::Checked : Qt::Unchecked);
            it->setToolTip(qs(boost::join(e.second, " ")));
        }
        l->addWidget(paths_);
    }
    else
    {
        bool excl= kind==Rule::Exclude;
        setWindowTitle(excl ? tr("exclude rule") : tr("regression rule"));
        l->addWidget(new QLabel(
            excl ? tr("Invalid combination: never generated; a negative test checks that the analysis rejects it.\n"
                      "Several values of one path are written v1|v2.")
                 : tr("Fixed configuration, always tested. One value per path.")));
        auto* fl=new QFormLayout;
        label_=new QLineEdit(existing ? qs(existing->label) : QString());
        fl->addRow(excl ? tr("Reason") : tr("Name"), label_);
        l->addLayout(fl);

        conditions_=new QTableWidget(0, 2);
        conditions_->setHorizontalHeaderLabels({tr("Path"), tr("Value(s)")});
        conditions_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        conditions_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        l->addWidget(conditions_);
        auto* bl=new QHBoxLayout;
        auto* add=new QPushButton(tr("Add condition"));
        auto* rem=new QPushButton(tr("Remove condition"));
        bl->addWidget(add);
        bl->addWidget(rem);
        bl->addStretch();
        l->addLayout(bl);
        connect(add, &QPushButton::clicked, this, [this]() { addConditionRow("", ""); });
        connect(rem, &QPushButton::clicked, this, [this]()
        {
            int r=conditions_->currentRow();
            if (r>=0) conditions_->removeRow(r);
        });
        if (existing)
            for (const auto& c: existing->conditions)
                addConditionRow(c.path, boost::join(c.values, "|"));
        else
            addConditionRow("", "");
    }
    l->addWidget(okCancel(this));
    resize(620, 420);
}


void IQRuleDialog::addConditionRow(const std::string& path, const std::string& values)
{
    int r=conditions_->rowCount();
    conditions_->insertRow(r);
    auto* pc=new QComboBox;
    pc->setEditable(true);
    for (const auto& e: entryValues_) pc->addItem(qs(e.first));
    pc->setCurrentText(qs(path));
    auto* vc=new QComboBox;
    vc->setEditable(true);
    auto fill=[this, vc](const QString& p)
    {
        auto cur=vc->currentText();
        vc->clear();
        auto i=entryValues_.find(ss(p));
        if (i!=entryValues_.end())
            for (const auto& v: i->second) vc->addItem(qs(v));
        vc->setCurrentText(cur);
    };
    fill(pc->currentText());
    vc->setCurrentText(qs(values));
    connect(pc, &QComboBox::currentTextChanged, this, fill);
    conditions_->setCellWidget(r, 0, pc);
    conditions_->setCellWidget(r, 1, vc);
}


Rule IQRuleDialog::rule() const
{
    Rule r;
    r.kind=kind_;
    if (kind_==Rule::Interact)
    {
        for (int i=0; i<paths_->count(); ++i)
            if (paths_->item(i)->checkState()==Qt::Checked)
                r.paths.push_back(ss(paths_->item(i)->text()));
    }
    else
    {
        r.label=ss(label_->text());
        for (int i=0; i<conditions_->rowCount(); ++i)
        {
            auto* pc=qobject_cast<QComboBox*>(conditions_->cellWidget(i, 0));
            auto* vc=qobject_cast<QComboBox*>(conditions_->cellWidget(i, 1));
            Condition c;
            c.path=ss(pc->currentText());
            std::vector<std::string> vals;
            auto vs=ss(vc->currentText());
            boost::split(vals, vs, boost::is_any_of("|"));
            for (auto& v: vals)
            {
                boost::trim(v);
                if (!v.empty()) c.values.insert(v);
            }
            if (!c.path.empty()) r.conditions.push_back(c);
        }
    }
    return r;
}


void IQRuleDialog::accept()
{
    auto r=rule();
    QStringList err;
    if (kind_==Rule::Interact)
    {
        if (r.paths.size()<2) err<<tr("Select at least two features.");
    }
    else
    {
        if (r.label.empty())
            err<<(kind_==Rule::Exclude ? tr("An exclude rule needs a reason.") : tr("A regression needs a name."));
        if (r.conditions.empty()) err<<tr("Give at least one condition.");
        for (const auto& c: r.conditions)
        {
            auto i=entryValues_.find(c.path);
            if (i==entryValues_.end())
            {
                err<<tr("\"%1\" is not a feature or value of this manifest.").arg(qs(c.path));
                continue;
            }
            if (c.values.empty()) err<<tr("No value for \"%1\".").arg(qs(c.path));
            if (kind_==Rule::Regression && c.values.size()>1)
                err<<tr("Regression conditions need exactly one value (%1).").arg(qs(c.path));
            for (const auto& v: c.values)
                if (std::find(i->second.begin(), i->second.end(), v)==i->second.end())
                    err<<tr("\"%1\" is not a listed value of \"%2\".").arg(qs(v), qs(c.path));
        }
    }
    if (!err.isEmpty())
    {
        QMessageBox::warning(this, windowTitle(), err.join("\n"));
        return;
    }
    QDialog::accept();
}




// ============================================================
// IQNewManifestDialog
// ============================================================

IQNewManifestDialog::IQNewManifestDialog(ManifestContext& ctx, const std::string& analysis, QWidget* parent)
    : QDialog(parent), ctx_(ctx)
{
    setWindowTitle(tr("New feature manifest"));
    auto* l=new QVBoxLayout(this);
    auto* fl=new QFormLayout;

    analysis_=new QComboBox;
    for (const auto& a: ctx.mi.providerOfAnalysis)
    {
        QString label=qs(a.first);
        if (ctx.repo.analysisManifest(a.first)) label+=tr("  (has a manifest)");
        analysis_->addItem(label, qs(a.first));
    }
    int i=analysis_->findData(qs(analysis));
    if (i>=0) analysis_->setCurrentIndex(i);
    fl->addRow(tr("Analysis"), analysis_);

    library_=new QLabel;
    fl->addRow(tr("Library"), library_);

    inherits_=new QListWidget;
    for (const auto& m: ctx.repo.manifests)
    {
        if (m.kind!=Manifest::Abstract) continue;
        auto* it=new QListWidgetItem(qs(m.name), inherits_);
        it->setFlags(it->flags()|Qt::ItemIsUserCheckable);
        it->setCheckState(Qt::Unchecked);
    }
    inherits_->setMaximumHeight(100);
    fl->addRow(tr("Inherits"), inherits_);

    auto* fw=new QWidget;
    auto* fh=new QHBoxLayout(fw);
    fh->setContentsMargins(0,0,0,0);
    file_=new QLineEdit;
    auto* browse=new QPushButton(tr("..."));
    fh->addWidget(file_);
    fh->addWidget(browse);
    fl->addRow(tr("File"), fw);
    connect(file_, &QLineEdit::textEdited, this, [this]() { fileEdited_=true; });
    connect(browse, &QPushButton::clicked, this, [this]()
    {
        auto f=QFileDialog::getSaveFileName(this, tr("Manifest file"), file_->text(), "Feature manifests (*.features)");
        if (!f.isEmpty())
        {
            file_->setText(f);
            fileEdited_=true;
        }
    });

    l->addLayout(fl);
    auto* note=new QLabel(tr("The skeleton lists every switch with all its values. "
                             "Classify them in the editor, then provide a base parameter set."));
    note->setWordWrap(true);
    l->addWidget(note);
    l->addWidget(okCancel(this));

    connect(analysis_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &IQNewManifestDialog::analysisChanged);
    analysisChanged();
    resize(600, 380);
}


void IQNewManifestDialog::analysisChanged()
{
    auto a=analysis();
    auto pi=ctx_.mi.providerOfAnalysis.find(a);
    std::string lib = pi==ctx_.mi.providerOfAnalysis.end() ? std::string() : pi->second;
    library_->setText(qs(lib));

    // OpenFOAM analyses inherit OpenFOAMAnalysis (as in the command line tool)
    bool isOF=false;
    try
    {
        auto ps=loadBaseParameters(a, fs::path());
        isOF=ps->hasPath("run/OFEname");
    }
    catch (...) {}
    for (int i=0; i<inherits_->count(); ++i)
    {
        auto* it=inherits_->item(i);
        if (it->text()=="OpenFOAMAnalysis")
            it->setCheckState(isOF ? Qt::Checked : Qt::Unchecked);
    }

    if (!fileEdited_)
    {
        std::string tool;
        bool up=true;
        for (char c: a)
        {
            if (isalnum(c)) { tool+= up ? toupper(c) : c; up=false; }
            else up=true;
        }
        auto dir=ctx_.registeredDir(lib);
        file_->setText(qs(((dir.empty() ? fs::current_path() : dir)/(tool+".features")).string()));
    }
}


std::string IQNewManifestDialog::analysis() const
{
    return ss(analysis_->currentData().toString());
}


std::string IQNewManifestDialog::library() const
{
    return ss(library_->text());
}


std::vector<std::string> IQNewManifestDialog::inherits() const
{
    std::vector<std::string> r;
    for (int i=0; i<inherits_->count(); ++i)
        if (inherits_->item(i)->checkState()==Qt::Checked)
            r.push_back(ss(inherits_->item(i)->text()));
    return r;
}


fs::path IQNewManifestDialog::file() const
{
    return fs::path(ss(file_->text()));
}


void IQNewManifestDialog::accept()
{
    if (analysis().empty() || library().empty())
    {
        QMessageBox::warning(this, windowTitle(), tr("Select an available analysis."));
        return;
    }
    if (file().empty() || file().extension()!=".features")
    {
        QMessageBox::warning(this, windowTitle(), tr("The file name has to end with .features."));
        return;
    }
    if (fs::exists(file()))
    {
        QMessageBox::warning(this, windowTitle(), tr("%1 exists already.").arg(qs(file().string())));
        return;
    }
    if (ctx_.repo.analysisManifest(analysis())
        && QMessageBox::question(this, windowTitle(),
               tr("\"%1\" has a manifest already. Create a second one?").arg(qs(analysis())))!=QMessageBox::Yes)
        return;
    QDialog::accept();
}




// ============================================================
// IQDirectiveDialog
// ============================================================

IQDirectiveDialog::IQDirectiveDialog(
    const QString& title,
    const std::string& text,
    const fs::path& manifestFile,
    const QString& help,
    QWidget* parent )
    : QDialog(parent), manifestFile_(manifestFile)
{
    setWindowTitle(title);
    auto* l=new QVBoxLayout(this);
    if (!help.isEmpty())
    {
        auto* h=new QLabel(help);
        h->setWordWrap(true);
        h->setTextFormat(Qt::PlainText);
        l->addWidget(h);
    }
    text_=new QLineEdit(qs(text));
    text_->setMinimumWidth(600);
    l->addWidget(text_);
    l->addWidget(okCancel(this));
}


std::string IQDirectiveDialog::directive() const
{
    return ss(text_->text());
}


void IQDirectiveDialog::accept()
{
    auto d=directive();
    std::vector<std::string> t;
    try
    {
        t=tokenize(d);
    }
    catch (const std::exception& e)
    {
        QMessageBox::warning(this, windowTitle(), e.what());
        return;
    }
    if (t.empty())
    {
        QMessageBox::warning(this, windowTitle(), tr("The line is empty."));
        return;
    }
    if (t[0]!="analysis" && t[0]!="abstract" && t[0]!="extend" && t[0]!="library")
    {
        auto errs=directiveErrors(d, manifestFile_);
        if (!errs.empty())
        {
            QMessageBox::warning(this, windowTitle(), qs(boost::join(errs, "\n")));
            return;
        }
    }
    QDialog::accept();
}


} // namespace featuremanifest
} // namespace insight
