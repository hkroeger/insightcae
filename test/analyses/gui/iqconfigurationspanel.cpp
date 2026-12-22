#include <iostream>
#include "iqconfigurationspanel.h"

#include "base/exception.h"
#include "openfoam/ofes.h"

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"

#include <QLabel>
#include <QTableWidget>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QComboBox>
#include <QSpinBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMenu>
#include <QTimer>
#include <QDir>
#include <QCoreApplication>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QUrl>
#include <QEventLoop>
#include <QStandardPaths>
#include <QThread>
#include <QFontDatabase>
#include <QAction>
#include <QFileInfo>
#include <QKeySequence>

#include <fstream>

#ifdef Q_OS_UNIX
#include <unistd.h>
#include <signal.h>
#endif

namespace fs = boost::filesystem;

namespace insight {
namespace featuremanifest {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

enum Columns { ColId, ColTest, ColKind, ColLabel, ColResult, ColTime, ColFile, ColAssignments, NCols };

bool isSetupKind(const std::string& k)
{
    return k=="positive" || k=="negative" || k=="regression";
}

QColor stateColor(IQConfigurationsPanel::Job::State s)
{
    switch (s)
    {
    case IQConfigurationsPanel::Job::Passed: return QColor(0, 140, 0);
    case IQConfigurationsPanel::Job::Skipped: return QColor(150, 120, 0);
    case IQConfigurationsPanel::Job::Failed: return QColor(200, 0, 0);
    case IQConfigurationsPanel::Job::Running: return QColor(0, 0, 200);
    default: return QColor();
    }
}

const QColor failedInputBackground(255, 215, 215);
const QColor newConstraintBackground(255, 240, 180);

} // anonymous namespace


QString IQConfigurationsPanel::stateName(Job::State s)
{
    switch (s)
    {
    case Job::Idle: return QString();
    case Job::Queued: return tr("queued");
    case Job::Running: return tr("running");
    case Job::Passed: return tr("PASSED");
    case Job::Skipped: return tr("SKIPPED");
    case Job::Failed: return tr("FAILED");
    case Job::Stopped: return tr("stopped");
    }
    return QString();
}




IQConfigurationsPanel::IQConfigurationsPanel(ManifestSession* session, QWidget* parent)
    : QWidget(parent), session_(session)
{
    auto* l=new QVBoxLayout(this);

    auto* top=new QHBoxLayout;
    info_=new QLabel;
    info_->setWordWrap(true);
    top->addWidget(info_, 1);
    generate_=new QPushButton(tr("Regenerate"));
    generate_->setToolTip(tr("generate the configurations from the manifest"
                             " (with the learned constraints of the last validation or of the .configs file)"));
    validate_=new QPushButton(tr("Validate input data"));
    validate_->setToolTip(tr("generate with the input data validation of the analysis (supplementedInputData):"
                             " rejected combinations are learned as constraints,"
                             " one negative configuration (vioNN) each"));
    accept_=new QPushButton(tr("Accept constraints"));
    accept_->setToolTip(tr("approve the NEW learned constraints after reviewing them"
                           " (isAnalysisFeatureManifest accept-constraints)"));
    accept_->setEnabled(false);
    write_=new QPushButton(tr("Write .configs"));
    write_->setToolTip(tr("save the manifest and write the generated configurations"
                          " (isAnalysisFeatureManifest configs --write)"));
    top->addWidget(generate_);
    top->addWidget(validate_);
    top->addWidget(accept_);
    top->addWidget(write_);
    l->addLayout(top);

    auto* runBar=new QHBoxLayout;
    runBar->addWidget(new QLabel(tr("OpenFOAM:")));
    ofe_=new QComboBox;
    for (const auto& o: OFEs::all()) ofe_->addItem(qs(o));
    try
    {
        ofe_->setCurrentText(qs(OFEs::resolve("")));
    }
    catch (...) {}
    runBar->addWidget(ofe_);
    runBar->addWidget(new QLabel(tr("processors:")));
    nJobs_=new QSpinBox;
    nJobs_->setRange(1, std::max(1, QThread::idealThreadCount()));
    nJobs_->setValue(std::max(1, QThread::idealThreadCount()/2));
    nJobs_->setToolTip(tr("number of processors used by concurrent runs (a configuration with run/np=N uses N)"));
    runBar->addWidget(nJobs_);
    runBar->addWidget(new QLabel(tr("work directories in:")));
    workRoot_=new QLineEdit(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                .filePath("featuremanifest-runs"));
    runBar->addWidget(workRoot_, 1);
    l->addLayout(runBar);

    auto* runBar2=new QHBoxLayout;
    run_=new QPushButton(tr("Run selected"));
    runAll_=new QPushButton(tr("Run all of kind:"));
    runSetup_=new QCheckBox(tr("setup (cfg/neg/reg)"));
    runSetup_->setChecked(true);
    runSmoke_=new QCheckBox(tr("smoke/eval"));
    runReference_=new QCheckBox(tr("reference"));
    stop_=new QPushButton(tr("Stop all"));
    runBar2->addWidget(run_);
    runBar2->addWidget(runAll_);
    runBar2->addWidget(runSetup_);
    runBar2->addWidget(runSmoke_);
    runBar2->addWidget(runReference_);
    runBar2->addStretch();
    runBar2->addWidget(stop_);
    l->addLayout(runBar2);

    auto* split=new QSplitter(Qt::Vertical);
    table_=new QTableWidget(0, NCols);
    table_->setHorizontalHeaderLabels(
        {tr("ID"), tr("Test name"), tr("Kind"), tr("Label"), tr("Result"), tr("Time"), tr("vs. file"), tr("Assignments")});
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->verticalHeader()->hide();
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    table_->horizontalHeaderItem(ColTest)->setToolTip(
        tr("name of the ctest (for ctest -R or isAnalysisFeatureManifest ctest-rerun); Ctrl+C copies it"));
    split->addWidget(table_);
    {
        auto* copy=new QAction(tr("Copy test names"), table_);
        copy->setShortcut(QKeySequence::Copy);
        copy->setShortcutContext(Qt::WidgetShortcut);
        connect(copy, &QAction::triggered, this, &IQConfigurationsPanel::copyTestNames);
        table_->addAction(copy);
    }
    output_=new QPlainTextEdit;
    output_->setReadOnly(true);
    output_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    output_->setMaximumBlockCount(20000);
    split->addWidget(output_);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    table_->setMinimumHeight(50);
    output_->setMinimumHeight(30);
    l->addWidget(split, 1);

    tick_=new QTimer(this);
    tick_->setInterval(1000);
    connect(tick_, &QTimer::timeout, this, [this]()
    {
        for (auto& j: jobs_)
            if (j.second.state==Job::Running)
                updateRow(rowOf(j.first));
    });

    connect(ofe_, &QComboBox::currentTextChanged, this, &IQConfigurationsPanel::updateTestNames);
    connect(generate_, &QPushButton::clicked, this, &IQConfigurationsPanel::regenerate);
    connect(validate_, &QPushButton::clicked, this, &IQConfigurationsPanel::validateInputData);
    connect(accept_, &QPushButton::clicked, this, &IQConfigurationsPanel::acceptConstraints);
    connect(write_, &QPushButton::clicked, this, &IQConfigurationsPanel::writeConfigs);
    connect(run_, &QPushButton::clicked, this, [this]()
    {
        auto ids=selectedIds();
        if (ids.empty())
        {
            QMessageBox::information(this, tr("Run"), tr("Select configurations in the table."));
            return;
        }
        if (prepareRun()) enqueue(ids);
    });
    connect(runAll_, &QPushButton::clicked, this, [this]()
    {
        if (!prepareRun()) return;
        std::vector<std::string> ids;
        for (const auto& c: cs_.configurations)
        {
            if ( (isSetupKind(c.kind) && runSetup_->isChecked())
                || ((c.kind=="smoke" || c.kind=="eval") && runSmoke_->isChecked())
                || (c.kind=="reference" && runReference_->isChecked()) )
                ids.push_back(c.id);
        }
        enqueue(ids);
    });
    connect(stop_, &QPushButton::clicked, this, &IQConfigurationsPanel::stopAll);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &IQConfigurationsPanel::showOutput);
    connect(table_, &QTableWidget::customContextMenuRequested, this, &IQConfigurationsPanel::contextMenu);
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int, int)
    {
        auto id=currentId();
        if (!id.empty() && prepareRun()) enqueue({id});
    });
}


IQConfigurationsPanel::~IQConfigurationsPanel()
{
    stopAll();
}


void IQConfigurationsPanel::setOutdated()
{
    outdated_=true;
    if (isVisible()) regenerate();
}


void IQConfigurationsPanel::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (outdated_) regenerate();
}


void IQConfigurationsPanel::regenerate()
{
    outdated_=false;
    cs_=ConfigurationSet();
    onDisk_.clear();
    removedOnDisk_.clear();

    QString info;
    bool ok=false;
    if (!session_->canGenerateConfigurations())
    {
        info=tr("No configurations: the manifest could not be resolved (see the diagnostics).");
    }
    else if (session_->manifest()->kind==Manifest::Abstract)
    {
        info=tr("Abstract manifests have no configurations.");
    }
    else
    {
        bool hasErrors=false;
        for (const auto& i: session_->diagnostics().items)
            if (i.severity==Diagnostics::Item::Error) hasErrors=true;
        try
        {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            Diagnostics d;
            cs_=session_->generate(d);
            QApplication::restoreOverrideCursor();
            ok=true;

            auto cf=session_->manifest()->configsFile();
            QString state;
            switch (session_->configsState())
            {
            case ConfigsState::UpToDate: state=tr("<span style='color:green'>%1 is up to date</span>"); break;
            case ConfigsState::Outdated: state=tr("<span style='color:#c00000'>%1 is not up to date</span>"); break;
            case ConfigsState::Missing: state=tr("<span style='color:#c00000'>%1 does not exist</span>"); break;
            case ConfigsState::Unknown: state=tr("%1: unknown state"); break;
            case ConfigsState::Unapproved: state=tr("<span style='color:#c06000'>%1 is up to date,"
                                                    " but has NEW learned constraints (review and accept them)</span>"); break;
            }
            info=tr("factors: %1, required tuples: %2, configurations: %3. ")
                     .arg(cs_.nFactors).arg(cs_.nRequiredTuples).arg(cs_.configurations.size())
                 + state.arg(qs(cf.filename().string()).toHtmlEscaped());
            if (hasErrors)
                info+=tr("<br><span style='color:#c00000'>The manifest has errors: fix them before writing.</span>");
            for (const auto& w: cs_.warnings)
                info+="<br>warning: "+qs(w).toHtmlEscaped();
            if (!session_->effective()->oracle)
                info+=tr("<br>input data validation: off (oracle off)");
            else if (!session_->isValidated())
                info+=tr("<br>input data validation: not run in this session"
                         " (constraints from the .configs file)");
            for (const auto& lc: cs_.learned)
                info+="<br>"+QString(lc.approved ? tr("learned constraint ") : tr("<b>NEW</b> learned constraint "))
                      +qs(lc.id+": "+lc.tupleString()).toHtmlEscaped()
                      +" &mdash; "+qs(lc.message).toHtmlEscaped();
            for (const auto& lc: cs_.dropped)
                info+="<br>"+tr("dropped constraint (no longer violated) ")
                      +qs(lc.id+": "+lc.tupleString()).toHtmlEscaped();
            accept_->setEnabled(cs_.nNewConstraints()>0);
            {
                int nFailed=0;
                for (const auto& c: cs_.configurations)
                    if (!session_->inputDataFailure(c).empty()) ++nFailed;
                if (nFailed || cs_.nNewConstraints())
                    info+="<br><b>"+tr("To review:")+"</b> "
                          +(nFailed ? tr("<span style='background:#ffd7d7'>&nbsp;%1 configuration(s) with failed"
                                         " input data&nbsp;</span> (right click: declare as invalid combination,"
                                         " or fix the analysis/base parameters) ").arg(nFailed) : QString())
                          +(cs_.nNewConstraints() ? tr("<span style='background:#fff0b4'>&nbsp;%1 NEW learned"
                                         " constraint(s)&nbsp;</span> (right click on the vio row:"
                                         " confirm as invalid)").arg(cs_.nNewConstraints()) : QString());
            }

            if (fs::exists(cf))
            {
                try
                {
                    auto disk=ConfigurationSet::read(cf);
                    std::set<std::string> now;
                    for (const auto& c: cs_.configurations) now.insert(c.id);
                    for (const auto& c: disk.configurations)
                    {
                        onDisk_[c.id]=c.str();
                        if (!now.count(c.id)) removedOnDisk_.push_back(c.id);
                    }
                }
                catch (const std::exception& e)
                {
                    info+="<br>"+tr("cannot read %1: %2").arg(qs(cf.string()), qs(e.what())).toHtmlEscaped();
                }
            }
        }
        catch (const std::exception& e)
        {
            QApplication::restoreOverrideCursor();
            info=tr("Generation failed: %1").arg(qs(e.what()).toHtmlEscaped());
        }
    }
    info_->setText(info);
    write_->setEnabled(ok);

    // keep the run states of unchanged configurations
    std::map<std::string, Job> old;
    old.swap(jobs_);
    for (const auto& c: cs_.configurations)
    {
        Job j;
        auto i=old.find(c.id);
        if (i!=old.end()
            && (i->second.cfg.str()==c.str()
                || i->second.state==Job::Running || i->second.state==Job::Queued))
            j=i->second;
        j.cfg=c;
        j.np=1;
        for (const auto& a: c.assignments)
            if (a.first=="run/np")
            {
                try { j.np=std::max(1, std::stoi(a.second)); } catch (...) {}
            }
        jobs_[c.id]=j;
    }
    // running jobs of removed configurations keep running, but are not shown
    for (auto& o: old)
        if (!jobs_.count(o.first) && o.second.proc)
            o.second.proc->kill();

    table_->setRowCount(0);
    table_->setRowCount(int(cs_.configurations.size()+removedOnDisk_.size()));
    for (int r=0; r<int(cs_.configurations.size()); ++r)
    {
        const auto& c=cs_.configurations[r];
        table_->setItem(r, ColId, new QTableWidgetItem(qs(c.id)));
        table_->setItem(r, ColTest, new QTableWidgetItem(ctestName(c.id)));
        table_->setItem(r, ColKind, new QTableWidgetItem(
            c.issue.empty() ? qs(c.kind) : qs(c.kind+" ["+c.issue+"]")));
        table_->setItem(r, ColLabel, new QTableWidgetItem(qs(c.label)));
        table_->setItem(r, ColResult, new QTableWidgetItem);
        table_->setItem(r, ColTime, new QTableWidgetItem);
        QString f;
        auto di=onDisk_.find(c.id);
        if (onDisk_.empty()) f=QString();
        else if (di==onDisk_.end()) f=tr("new");
        else if (di->second!=c.str()) f=tr("changed");
        auto* fi=new QTableWidgetItem(f);
        if (!f.isEmpty()) fi->setForeground(QColor(200, 0, 0));
        if (di!=onDisk_.end() && di->second!=c.str()) fi->setToolTip(tr("in the file:\n")+qs(di->second));
        table_->setItem(r, ColFile, fi);
        auto* ai=new QTableWidgetItem(qs(c.assignmentString()));
        ai->setToolTip(qs(boost::replace_all_copy(c.assignmentString(), " ", "\n")));
        table_->setItem(r, ColAssignments, ai);

        // results of the input data validation
        auto failure=session_->inputDataFailure(c);
        const auto* lc=learnedOf(c);
        QColor bg;
        QString tip;
        if (!failure.empty())
        {
            bg=failedInputBackground;
            auto first=qs(failure).section('\n', 0, 0);
            table_->item(r, ColLabel)->setText(tr("input data failed: ")+first);
            tip=tr("The input data of this configuration could not be computed"
                   " (not a named constraint of the analysis):\n\n")+qs(failure)
                +tr("\n\nRight click: declare the combination as invalid (exclude rule),"
                    " or fix the analysis / the base parameters.");
        }
        else if (lc && !lc->approved)
        {
            bg=newConstraintBackground;
            table_->item(r, ColKind)->setText(qs(c.kind+" ["+c.issue+"] NEW"));
            tip=tr("learned constraint %1 (not yet approved):\n%2\n\nRight click: confirm as invalid.")
                    .arg(qs(lc->id), qs(lc->message));
        }
        else if (lc)
        {
            tip=tr("learned constraint %1 (approved):\n%2").arg(qs(lc->id), qs(lc->message));
        }
        for (int col=0; col<NCols; ++col)
        {
            if (auto* it=table_->item(r, col))
            {
                if (bg.isValid()) it->setBackground(bg);
                if (!tip.isEmpty() && col!=ColAssignments) it->setToolTip(tip);
            }
        }
        updateRow(r);
    }
    for (int k=0; k<int(removedOnDisk_.size()); ++k)
    {
        int r=int(cs_.configurations.size())+k;
        const auto& id=removedOnDisk_[k];
        table_->setItem(r, ColId, new QTableWidgetItem(qs(id)));
        auto* fi=new QTableWidgetItem(tr("removed"));
        fi->setForeground(QColor(200, 0, 0));
        table_->setItem(r, ColFile, fi);
        table_->setItem(r, ColAssignments, new QTableWidgetItem(qs(onDisk_[id])));
        for (int c=0; c<NCols; ++c)
        {
            if (!table_->item(r, c)) table_->setItem(r, c, new QTableWidgetItem);
            table_->item(r, c)->setForeground(Qt::gray);
            table_->item(r, c)->setFlags(Qt::ItemIsEnabled);
        }
    }
    table_->resizeColumnsToContents();
    ofe_->setEnabled(cs_.openfoam);
    updateTestNames();
}


const Configuration* IQConfigurationsPanel::configuration(const std::string& id) const
{
    for (const auto& c: cs_.configurations)
        if (c.id==id) return &c;
    return nullptr;
}


const LearnedConstraint* IQConfigurationsPanel::learnedOf(const Configuration& c) const
{
    if (c.issue.empty()) return nullptr;
    for (const auto& l: cs_.learned)
        if (l.id==c.issue) return &l;
    return nullptr;
}


void IQConfigurationsPanel::openParametersInWorkbench(const Configuration& c)
{
    try
    {
        if (!session_->effective())
            throw insight::Exception("the manifest is not resolved");
        auto params=configurationParameters(
            *session_->effective(), c,
            cs_.openfoam ? ofe_->currentText().toStdString() : std::string());
        QDir dir(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                     .filePath("featuremanifest-parameters"));
        dir.mkpath(".");
        QString ist=dir.filePath(manifestStem()+"_"+qs(c.id)+".ist");
        // relative file paths (e.g. geometry next to the base parameter set)
        // have to be valid relative to the new location
        params->resolveRelativePaths(fs::path(dir.absolutePath().toStdString()));
        params->saveToFile(fs::path(ist.toStdString()));
        QString wb=QDir(QCoreApplication::applicationDirPath()).filePath("workbench");
        if (!QFileInfo(wb).isExecutable()) wb="workbench";
        if (!QProcess::startDetached(wb, {ist}, dir.absolutePath()))
            QMessageBox::warning(this, tr("Workbench"), tr("Could not start the workbench."));
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, tr("Open input parameters"), qs(e.what()));
    }
}


void IQConfigurationsPanel::validateInputData()
{
    if (!session_->canGenerateConfigurations()) { regenerate(); return; }
    try
    {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        Diagnostics d;
        session_->validate(d, cs_.openfoam ? ofe_->currentText().toStdString() : std::string(), 60);
        QApplication::restoreOverrideCursor();
        regenerate();
        QStringList errs;
        for (const auto& i: d.items)
            if (i.severity==Diagnostics::Item::Error) errs << qs(i.message);
        if (!errs.isEmpty())
        {
            // full list: output pane and console
            output_->setPlainText(tr("The input data validation reported %1 error(s):\n\n").arg(errs.size())
                                  +errs.join("\n\n"));
            for (const auto& e: errs)
                std::cerr << "validation error: " << e.toStdString() << std::endl;

            // compact, non-blocking summary (the messages can be long and many)
            QStringList shortList;
            for (int k=0; k<std::min<int>(5, errs.size()); ++k)
            {
                auto e=errs[k];
                if (e.size()>300) e=e.left(300)+" ...";
                shortList << e;
            }
            if (errs.size()>shortList.size())
                shortList << tr("(%1 more)").arg(errs.size()-shortList.size());
            auto* box=new QMessageBox(
                QMessageBox::Warning, tr("Validate input data"),
                tr("The input data validation reported %1 error(s). The complete list is"
                   " shown in the output pane below the table.").arg(errs.size()),
                QMessageBox::Ok, this );
            box->setInformativeText(shortList.join("\n\n"));
            box->setDetailedText(errs.join("\n\n"));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
        }
    }
    catch (const std::exception& e)
    {
        QApplication::restoreOverrideCursor();
        QMessageBox::critical(this, tr("Validate input data"), qs(e.what()));
    }
}


void IQConfigurationsPanel::acceptConstraints()
{
    QStringList l;
    for (const auto& lc: cs_.learned)
        if (!lc.approved)
            l << qs(lc.id+": "+lc.tupleString()+"\n    "+lc.message);
    if (l.isEmpty()) return;
    if (QMessageBox::question(
            this, tr("Accept constraints"),
            tr("These combinations will no longer be tested as positive configurations."
               " Accept them only, if the analysis rightly rejects them:\n\n")+l.join("\n"))
        !=QMessageBox::Yes)
        return;
    session_->acceptConstraints();
    regenerate();
    Q_EMIT filesWritten();
}


bool IQConfigurationsPanel::writeConfigs()
{
    if (session_->isModified())
    {
        bool ok=false;
        Q_EMIT saveRequested(&ok);
        if (!ok) return false;
    }
    regenerate();
    if (!write_->isEnabled()) return false;
    for (const auto& i: session_->diagnostics().items)
    {
        if (i.severity==Diagnostics::Item::Error)
        {
            if (QMessageBox::question(this, tr("Write configurations"),
                    tr("The manifest has errors. Write the configurations anyway?"))!=QMessageBox::Yes)
                return false;
            break;
        }
    }
    try
    {
        std::string expected;
        session_->configsState(&expected);
        auto cf=session_->manifest()->configsFile();
        std::ofstream f(cf.string());
        f << expected;
        f.close();
        if (!f) throw insight::Exception("could not write %s", cf.string().c_str());
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, tr("Write configurations"), qs(e.what()));
        return false;
    }
    regenerate();
    Q_EMIT filesWritten();
    return true;
}


QString IQConfigurationsPanel::manifestStem() const
{
    // as the ctest names: <Analysis>[.<addon>]
    return qs(session_->file().stem().string());
}


QString IQConfigurationsPanel::ctestName(const std::string& id) const
{
    // as created by test/analyses/CMakeLists.txt: analysis_<stem>_<id>[_<OpenFOAM version>]
    QString n="analysis_"+manifestStem()+"_"+qs(id);
    if (cs_.openfoam && !ofe_->currentText().isEmpty()) n+="_"+ofe_->currentText();
    return n;
}


void IQConfigurationsPanel::updateTestNames()
{
    for (int r=0; r<int(cs_.configurations.size()) && r<table_->rowCount(); ++r)
        if (auto* it=table_->item(r, ColTest))
            it->setText(ctestName(cs_.configurations[r].id));
    table_->resizeColumnToContents(ColTest);
}


void IQConfigurationsPanel::copyTestNames()
{
    QStringList names;
    for (const auto& id: selectedIds()) names << ctestName(id);
    if (!names.isEmpty())
        QApplication::clipboard()->setText(names.join("\n"));
}


QString IQConfigurationsPanel::workdirOf(const std::string& id, const QString& ofe) const
{
    QString n="analysis_"+manifestStem()+"_"+qs(id);
    if (!ofe.isEmpty()) n+="_"+ofe;
    return QDir(workRoot_->text()).filePath(n);
}


QStringList IQConfigurationsPanel::dirArgs() const
{
    QStringList a;
    for (const auto& r: session_->context().registrations)
        a << "--dir" << qs(r.module+"="+r.dir.string());
    return a;
}


int IQConfigurationsPanel::rowOf(const std::string& id) const
{
    for (int r=0; r<int(cs_.configurations.size()); ++r)
        if (cs_.configurations[r].id==id) return r;
    return -1;
}


std::string IQConfigurationsPanel::currentId() const
{
    int r=table_->currentRow();
    if (r<0 || r>=int(cs_.configurations.size())) return std::string();
    return cs_.configurations[r].id;
}


std::vector<std::string> IQConfigurationsPanel::selectedIds() const
{
    std::set<int> rows;
    for (const auto* it: table_->selectedItems()) rows.insert(it->row());
    std::vector<std::string> ids;
    for (int r: rows)
        if (r<int(cs_.configurations.size()))
            ids.push_back(cs_.configurations[r].id);
    return ids;
}


void IQConfigurationsPanel::updateRow(int r)
{
    if (r<0 || r>=int(cs_.configurations.size())) return;
    const auto& j=jobs_[cs_.configurations[r].id];
    auto* ri=table_->item(r, ColResult);
    ri->setText(j.note.isEmpty() ? stateName(j.state) : stateName(j.state)+" ("+j.note+")");
    ri->setForeground(j.note.isEmpty() ? stateColor(j.state) : QColor(200, 110, 0));
    QFont f=ri->font();
    f.setBold(j.state==Job::Failed || j.state==Job::Passed);
    ri->setFont(f);
    qint64 ms = j.state==Job::Running ? j.timer.elapsed() : j.elapsedMs;
    table_->item(r, ColTime)->setText(ms<0 ? QString() : QString("%1 s").arg(ms/1000.0, 0, 'f', 1));
}


bool IQConfigurationsPanel::prepareRun()
{
    if (session_->isModified())
    {
        if (QMessageBox::question(this, tr("Run"),
                tr("The runs use the manifest and the configurations on disk. Save the manifest?"))!=QMessageBox::Yes)
            return false;
        bool ok=false;
        Q_EMIT saveRequested(&ok);
        if (!ok) return false;
    }
    if (outdated_) regenerate();
    auto st=session_->configsState();
    if (st==ConfigsState::Unknown)
    {
        QMessageBox::warning(this, tr("Run"), tr("The manifest could not be resolved."));
        return false;
    }
    if (st!=ConfigsState::UpToDate)
    {
        if (QMessageBox::question(this, tr("Run"),
                tr("The .configs file is not up to date. Write it now?"))!=QMessageBox::Yes)
            return false;
        if (!writeConfigs()) return false;
    }
    if (cs_.openfoam && ofe_->currentText().isEmpty())
    {
        QMessageBox::warning(this, tr("Run"), tr("No OpenFOAM environment is available."));
        return false;
    }
    return true;
}


void IQConfigurationsPanel::enqueue(const std::vector<std::string>& ids)
{
    QString ofe = cs_.openfoam ? ofe_->currentText() : QString();
    std::vector<std::string> add;
    for (const auto& id: ids)
    {
        auto i=jobs_.find(id);
        if (i==jobs_.end()) continue;
        // eval configurations evaluate the case of smk01
        if (i->second.cfg.kind=="eval")
        {
            auto& s=jobs_["smk01"];
            bool smkPending = s.state==Job::Queued || s.state==Job::Running
                              || std::find(add.begin(), add.end(), "smk01")!=add.end()
                              || std::find(ids.begin(), ids.end(), "smk01")!=ids.end();
            if (!smkPending && !(s.state==Job::Passed && s.ofe==ofe)
                && !QDir(workdirOf("smk01", ofe)).exists())
                add.push_back("smk01");
        }
        if (std::find(add.begin(), add.end(), id)==add.end()) add.push_back(id);
    }
    for (const auto& id: add)
    {
        auto& j=jobs_[id];
        if (j.state==Job::Queued || j.state==Job::Running) continue;
        j.state=Job::Queued;
        j.ofe=ofe;
        j.output.clear();
        j.elapsedMs=-1;
        queue_.push_back(id);
        updateRow(rowOf(id));
    }
    schedule();
}


void IQConfigurationsPanel::schedule()
{
    int used=0;
    for (const auto& j: jobs_)
        if (j.second.state==Job::Running) used+=j.second.np;

    for (auto qi=queue_.begin(); qi!=queue_.end(); )
    {
        auto& j=jobs_[*qi];
        if (j.state!=Job::Queued)
        {
            qi=queue_.erase(qi);
            continue;
        }
        if (j.cfg.kind=="eval")
        {
            const auto& s=jobs_["smk01"];
            if (s.state==Job::Queued || s.state==Job::Running) { ++qi; continue; }
            if (s.state==Job::Failed || s.state==Job::Stopped)
            {
                j.state=Job::Failed;
                j.output=tr("FAILED: smk01, whose case this configuration evaluates, did not pass\n");
                updateRow(rowOf(*qi));
                qi=queue_.erase(qi);
                continue;
            }
        }
        if (used>0 && used+j.np>nJobs_->value()) break; // keep the order
        used+=j.np;
        std::string id=*qi;
        qi=queue_.erase(qi);
        start(jobs_[id]);
    }
    bool running=isRunning();
    if (running && !tick_->isActive()) tick_->start();
    if (!running) tick_->stop();
}


void IQConfigurationsPanel::start(Job& j)
{
    std::string id=j.cfg.id;
    j.workdir=workdirOf(id, j.ofe);
    QDir().mkpath(workRoot_->text());

    QStringList args=dirArgs();
    args << "run" << qs(session_->file().string()) << qs(id);
    if (!j.ofe.isEmpty()) args << "--ofe" << j.ofe;
    args << "--workdir" << j.workdir;
    if (j.cfg.kind=="eval")
        args << "--case-from" << workdirOf("smk01", j.ofe);

    auto* p=new QProcess(this);
    auto env=QProcessEnvironment::systemEnvironment();
    if (!env.contains("INSIGHT_ADDITIONAL_MPIRUN_ARGS"))
        env.insert("INSIGHT_ADDITIONAL_MPIRUN_ARGS", "--bind-to none");
    p->setProcessEnvironment(env);
    p->setProcessChannelMode(QProcess::MergedChannels);
    p->setWorkingDirectory(workRoot_->text());
#ifdef Q_OS_UNIX
    // own process group: "stop" terminates the analysis with its children (mpirun, solvers)
    p->setChildProcessModifier([]() { ::setpgid(0, 0); });
#endif
    j.proc=p;
    j.state=Job::Running;
    j.output="$ "+QCoreApplication::applicationFilePath()+" "+args.join(" ")+"\n\n";
    j.timer.start();

    connect(p, &QProcess::readyRead, this, [this, id, p]()
    {
        auto t=QString::fromLocal8Bit(p->readAll());
        auto& jj=jobs_[id];
        jj.output+=t;
        if (currentId()==id)
        {
            output_->moveCursor(QTextCursor::End);
            output_->insertPlainText(t);
            output_->moveCursor(QTextCursor::End);
        }
    });
    connect(p, &QProcess::finished, this, [this, id, p](int code, QProcess::ExitStatus st)
    {
        finished(id, code, st);
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, this, [this, id, p](QProcess::ProcessError e)
    {
        if (e==QProcess::FailedToStart)
        {
            jobs_[id].output+=tr("could not start the process: %1\n").arg(p->errorString());
            finished(id, -1, QProcess::CrashExit);
            p->deleteLater();
        }
    });
    p->start(QCoreApplication::applicationFilePath(), args);
    updateRow(rowOf(id));
    if (currentId()==id) showOutput();
}


void IQConfigurationsPanel::finished(const std::string& id, int exitCode, QProcess::ExitStatus st)
{
    auto& j=jobs_[id];
    if (j.state!=Job::Running) return;
    j.elapsedMs=j.timer.elapsed();
    if (j.proc && j.proc->property("stopped").toBool()) j.state=Job::Stopped;
    else if (st!=QProcess::NormalExit) j.state=Job::Failed;
    else if (exitCode==0) j.state=Job::Passed;
    else if (exitCode==77) j.state=Job::Skipped;
    else j.state=Job::Failed;
    j.note.clear();
    if (j.output.contains("VALIDATION GAP")) j.note=tr("validation gap");
    else if (j.output.contains("UNCONFIRMED:")) j.note=tr("unconfirmed");
    else if (j.output.contains("input data rejected [")) j.note=tr("input data rejected");
    j.proc=nullptr;
    updateRow(rowOf(id));
    if (currentId()==id) showOutput();
    schedule();
}


bool IQConfigurationsPanel::isRunning() const
{
    for (const auto& j: jobs_)
        if (j.second.state==Job::Running) return true;
    return false;
}


void IQConfigurationsPanel::stopAll()
{
    for (auto& j: jobs_)
    {
        if (j.second.state==Job::Queued)
        {
            j.second.state=Job::Idle;
            updateRow(rowOf(j.first));
        }
    }
    queue_.clear();
    for (auto& j: jobs_)
    {
        if (j.second.state==Job::Running && j.second.proc)
        {
            auto* p=j.second.proc.data();
            p->setProperty("stopped", true);
#ifdef Q_OS_UNIX
            if (p->processId()>0) ::kill(-pid_t(p->processId()), SIGTERM);
#else
            p->terminate();
#endif
            if (!p->waitForFinished(5000))
            {
#ifdef Q_OS_UNIX
                if (p->processId()>0) ::kill(-pid_t(p->processId()), SIGKILL);
#endif
                p->kill();
                p->waitForFinished(2000);
            }
        }
    }
}


void IQConfigurationsPanel::showOutput()
{
    auto id=currentId();
    if (id.empty())
    {
        output_->clear();
        return;
    }
    const auto& j=jobs_[id];
    QString t=j.output;
    if (t.isEmpty() && j.state==Job::Idle)
        t=tr("%1 (%2) has not been run in this session.\nDouble click or \"Run selected\" runs it.")
              .arg(qs(id), qs(j.cfg.kind));
    output_->setPlainText(t);
    output_->moveCursor(QTextCursor::End);
}


void IQConfigurationsPanel::contextMenu(const QPoint& pos)
{
    auto id=currentId();
    if (id.empty()) return;
    auto& j=jobs_[id];
    QString ofe = cs_.openfoam ? ofe_->currentText() : QString();
    QString wd = j.workdir.isEmpty() ? workdirOf(id, ofe) : j.workdir;

    QMenu m;

    // review of the input data validation
    if (const auto* c=configuration(id))
    {
        const auto* lc=learnedOf(*c);
        if (lc && !lc->approved)
        {
            std::string cid=lc->id;
            m.addAction(tr("Confirm as invalid (accept constraint %1)").arg(qs(cid)), this, [this, cid]()
            {
                session_->acceptConstraints({cid});
                regenerate();
                Q_EMIT filesWritten();
            })->setToolTip(tr("the analysis rightly rejects this combination"));
        }
        if (c->kind=="positive")
        {
            auto failure=session_->inputDataFailure(*c);
            Configuration cc=*c;
            QString reason = failure.empty() ? QString()
                             : qs(failure).section('\n', 0, 0).left(120);
            m.addAction(failure.empty() ? tr("Declare as invalid combination (exclude rule)...")
                                        : tr("Declare as invalid combination (exclude rule) - input data failed..."),
                        this, [this, cc, reason]()
            {
                Q_EMIT excludeRequested(cc.assignments, reason);
            })->setToolTip(tr("add an exclude rule with (a subset of) the assignments of this"
                              " configuration: it is no longer generated, a negative test checks the rejection"));
        }
        auto* ow=m.addAction(tr("Open input parameters in the workbench"), this, [this, cc=*c]()
        {
            openParametersInWorkbench(cc);
        });
        ow->setToolTip(tr("the parameter set of this configuration (base + assignments), without running it"));
        m.addSeparator();
    }

    m.addAction(tr("Run"), this, [this]()
    {
        auto ids=selectedIds();
        if (!ids.empty() && prepareRun()) enqueue(ids);
    });
    auto* stop=m.addAction(tr("Stop"), this, [this, id]()
    {
        auto& jj=jobs_[id];
        if (jj.state==Job::Queued) { jj.state=Job::Idle; updateRow(rowOf(id)); }
        if (jj.state==Job::Running && jj.proc)
        {
            jj.proc->setProperty("stopped", true);
#ifdef Q_OS_UNIX
            if (jj.proc->processId()>0) ::kill(-pid_t(jj.proc->processId()), SIGTERM);
#else
            jj.proc->terminate();
#endif
        }
    });
    stop->setEnabled(j.state==Job::Running || j.state==Job::Queued);
    m.addSeparator();
    bool haveWd=QDir(wd).exists();
    auto* open=m.addAction(tr("Open work directory"), this, [wd]()
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(wd));
    });
    open->setEnabled(haveWd);
    QString ist=QDir(wd).filePath("configuration.ist");
    auto* wb=m.addAction(tr("Open configuration.ist in the workbench"), this, [this, ist]()
    {
        QString wb=QDir(QCoreApplication::applicationDirPath()).filePath("workbench");
        if (!QFileInfo(wb).isExecutable()) wb="workbench";
        if (!QProcess::startDetached(wb, {ist}, QFileInfo(ist).absolutePath()))
            QMessageBox::warning(this, tr("Workbench"), tr("Could not start the workbench."));
    });
    wb->setEnabled(QFile::exists(ist));
    m.addAction(tr("Copy reproduce command"), this, [wd, ist]()
    {
        QApplication::clipboard()->setText(QString("analyze -w %1 %2").arg(wd, ist));
    });
    QStringList rc;
    rc << QCoreApplication::applicationFilePath() << dirArgs() << "run"
       << qs(session_->file().string()) << qs(id);
    if (!ofe.isEmpty()) rc << "--ofe" << ofe;
    rc << "--workdir" << wd;
    QString testName=ctestName(id);
    m.addAction(tr("Copy test name (%1)").arg(testName), QKeySequence::Copy,
                this, &IQConfigurationsPanel::copyTestNames)
        ->setToolTip(tr("all selected test names, one per line"));
    m.addAction(tr("Copy debug arguments (ctest-rerun %1)").arg(testName), this, [testName]()
    {
        QApplication::clipboard()->setText("ctest-rerun "+testName);
    })->setToolTip(tr("arguments for a debugger run configuration of isAnalysisFeatureManifest"));
    m.addAction(tr("Copy run command"), this, [rc]()
    {
        QStringList q;
        for (const auto& a: rc)
            q << (a.contains(' ') || a.contains('"') ? "'"+a+"'" : a);
        QApplication::clipboard()->setText(q.join(" "));
    });
    m.exec(table_->viewport()->mapToGlobal(pos));
}


std::vector<std::string> IQConfigurationsPanel::runAndWait(const std::vector<std::string>& ids, int timeoutSeconds)
{
    if (outdated_) regenerate();
    enqueue(ids);
    QElapsedTimer t;
    t.start();
    while (true)
    {
        bool busy=false;
        for (const auto& id: ids)
        {
            auto s=jobs_[id].state;
            if (s==Job::Queued || s==Job::Running) busy=true;
        }
        if (!busy) break;
        if (t.elapsed()>timeoutSeconds*1000)
        {
            stopAll();
            break;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        QThread::msleep(20);
    }
    std::vector<std::string> bad;
    for (const auto& id: ids)
    {
        auto s=jobs_[id].state;
        if (s!=Job::Passed && s!=Job::Skipped) bad.push_back(id);
    }
    return bad;
}


} // namespace featuremanifest
} // namespace insight
