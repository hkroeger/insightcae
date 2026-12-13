#include "iqfeaturemanifestwindow.h"
#include "iqmanifesteditor.h"
#include "iqmanifestdialogs.h"

#include "base/exception.h"

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"

#include <QTabWidget>
#include <QTreeWidget>
#include <QHeaderView>
#include <QDockWidget>
#include <QToolBar>
#include <QMenuBar>
#include <QMenu>
#include <QLabel>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QInputDialog>
#include <QFileDialog>
#include <QCloseEvent>
#include <QApplication>
#include <QStyle>
#include <QDesktopServices>
#include <QUrl>
#include <QStatusBar>
#include <QRegularExpression>

#include <fstream>

namespace fs = boost::filesystem;

namespace insight {
namespace featuremanifest {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string ss(const QString& s) { return s.trimmed().toStdString(); }

enum ItemType { TModule=1, TManifest, TNotYetCovered, TUncovered, TUnregistered };
enum Roles { RType=Qt::UserRole, RFile, RLine, RModule, RAnalysis };

void writeText(const fs::path& f, const std::string& t)
{
    std::ofstream os(f.string());
    os << t;
    os.close();
    if (!os) throw insight::Exception("could not write %s", f.string().c_str());
}

} // anonymous namespace




IQFeatureManifestWindow::IQFeatureManifestWindow(ManifestContext& ctx)
    : ctx_(ctx)
{
    setWindowTitle(tr("Analysis Feature Manifests"));

    tabs_=new QTabWidget;
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    tabs_->setDocumentMode(true);
    setCentralWidget(tabs_);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int i)
    {
        auto* ed=editor(i);
        if (ed && !ed->maybeSave()) return;
        tabs_->removeTab(i);
        delete ed;
    });

    // repository dock
    {
        auto* dock=new QDockWidget(tr("Manifest directories"), this);
        dock->setObjectName("repository");
        repoTree_=new QTreeWidget;
        repoTree_->setHeaderLabels({tr("Module / manifest"), tr("Status")});
        repoTree_->setContextMenuPolicy(Qt::CustomContextMenu);
        dock->setWidget(repoTree_);
        addDockWidget(Qt::LeftDockWidgetArea, dock);
        repoDock_=dock;
        connect(repoTree_, &QTreeWidget::customContextMenuRequested, this, &IQFeatureManifestWindow::repositoryContextMenu);
        connect(repoTree_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* it, int) { repositoryActivated(it); });
    }
    // check dock
    {
        auto* dock=new QDockWidget(tr("Repository check"), this);
        dock->setObjectName("check");
        auto* w=new QWidget;
        auto* l=new QVBoxLayout(w);
        l->setContentsMargins(0,0,0,0);
        checkInfo_=new QLabel(tr("Not checked yet (\"Check all\" runs the gate test on the saved files)."));
        checkInfo_->setWordWrap(true);
        l->addWidget(checkInfo_);
        checkList_=new QTreeWidget;
        checkList_->setHeaderLabels({tr("Severity"), tr("Location"), tr("Message")});
        checkList_->setRootIsDecorated(false);
        l->addWidget(checkList_);
        dock->setWidget(w);
        addDockWidget(Qt::BottomDockWidgetArea, dock);
        checkDock_=dock;
        connect(checkList_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* it, int) { checkItemActivated(it); });
    }

    auto* st=style();
    auto* tb=addToolBar(tr("Repository"));
    tb->setObjectName("repositorytoolbar");
    tb->addAction(st->standardIcon(QStyle::SP_FileIcon), tr("New manifest..."), this, [this]() { newManifest(); });
    tb->addAction(st->standardIcon(QStyle::SP_DialogOpenButton), tr("Open..."), this, [this]()
    {
        auto f=QFileDialog::getOpenFileName(this, tr("Open manifest"), QString(), tr("Feature manifests (*.features)"));
        if (!f.isEmpty()) openManifest(fs::path(ss(f)));
    });
    tb->addSeparator();
    tb->addAction(st->standardIcon(QStyle::SP_BrowserReload), tr("Reload"), this, &IQFeatureManifestWindow::reloadRepository)
        ->setToolTip(tr("reload the manifests and NOT_YET_COVERED files from disk"));
    tb->addAction(st->standardIcon(QStyle::SP_DialogApplyButton), tr("Check all"), this, &IQFeatureManifestWindow::checkAll)
        ->setToolTip(tr("the gate test (isAnalysisFeatureManifest check) on the saved files"));

    auto* fm=menuBar()->addMenu(tr("&File"));
    fm->addAction(tr("&New manifest..."), this, [this]() { newManifest(); });
    fm->addAction(tr("&Close tab"), QKeySequence::Close, this, [this]()
    {
        int i=tabs_->currentIndex();
        if (i>=0) Q_EMIT tabs_->tabCloseRequested(i);
    });
    fm->addSeparator();
    fm->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

    QString regs;
    for (const auto& r: ctx_.registrations) regs+=qs(r.module)+" ";
    statusBar()->showMessage(ctx_.registrations.empty()
        ? tr("No manifest directories registered (--dir / --dirs-file)")
        : tr("Registered modules: %1").arg(regs.trimmed()));

    buildRepositoryTree();
    resize(1500, 950);
    resizeDocks({repoDock_}, {320}, Qt::Horizontal);
    resizeDocks({checkDock_}, {130}, Qt::Vertical);
}


int IQFeatureManifestWindow::editorCount() const
{
    return tabs_->count();
}


IQManifestEditor* IQFeatureManifestWindow::editor(int i) const
{
    return qobject_cast<IQManifestEditor*>(tabs_->widget(i));
}


void IQFeatureManifestWindow::updateTabTitle(IQManifestEditor* ed)
{
    int i=tabs_->indexOf(ed);
    if (i<0) return;
    tabs_->setTabText(i, ed->title());
    tabs_->setTabToolTip(i, qs(ed->session().file().string()));
}


IQManifestEditor* IQFeatureManifestWindow::openManifest(const fs::path& file, int line)
{
    auto af=fs::absolute(file).lexically_normal();
    for (int i=0; i<tabs_->count(); ++i)
    {
        if (editor(i)->session().file()==af)
        {
            tabs_->setCurrentIndex(i);
            if (line>0) editor(i)->goToLine(line);
            return editor(i);
        }
    }
    if (!fs::exists(af))
    {
        QMessageBox::warning(this, tr("Open"), tr("%1 does not exist.").arg(qs(af.string())));
        return nullptr;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto* ed=new IQManifestEditor(ctx_, af);
    QApplication::restoreOverrideCursor();
    int i=tabs_->addTab(ed, ed->title());
    tabs_->setCurrentIndex(i);
    updateTabTitle(ed);
    connect(ed, &IQManifestEditor::titleChanged, this, [this, ed]() { updateTabTitle(ed); });
    connect(ed, &IQManifestEditor::saved, this, [this](const fs::path&) { reloadRepository(); });
    connect(ed, &IQManifestEditor::filesWritten, this, &IQFeatureManifestWindow::reloadRepository);
    if (line>0) ed->goToLine(line);
    return ed;
}


void IQFeatureManifestWindow::reloadRepository()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    ctx_.reload();
    buildRepositoryTree();
    // the open editors refer to manifests of the repository (inherited, extended)
    for (int i=0; i<tabs_->count(); ++i)
        editor(i)->analyzeNow();
    QApplication::restoreOverrideCursor();
}


void IQFeatureManifestWindow::buildRepositoryTree()
{
    std::set<QString> expanded;
    for (QTreeWidgetItemIterator it(repoTree_); *it; ++it)
        if ((*it)->isExpanded()) expanded.insert((*it)->text(0));
    bool first=repoTree_->topLevelItemCount()==0;
    repoTree_->clear();

    auto* st=style();
    auto severityIcon=[&](const fs::path& f) -> QIcon
    {
        if (!checked_) return QIcon();
        auto i=fileSeverity_.find(fs::absolute(f).lexically_normal().string());
        int s = i==fileSeverity_.end() ? -1 : i->second;
        if (s==Diagnostics::Item::Error) return st->standardIcon(QStyle::SP_MessageBoxCritical);
        if (s==Diagnostics::Item::Warning) return st->standardIcon(QStyle::SP_MessageBoxWarning);
        return st->standardIcon(QStyle::SP_DialogApplyButton);
    };

    std::set<std::string> registered;
    for (const auto& r: ctx_.registrations)
    {
        registered.insert(r.module);
        auto* mi=new QTreeWidgetItem(repoTree_);
        mi->setText(0, qs(r.module));
        mi->setToolTip(0, qs(r.dir.string()));
        mi->setData(0, RType, TModule);
        mi->setData(0, RModule, qs(r.module));
        mi->setData(0, RFile, qs(r.dir.string()));
        auto f=mi->font(0);
        f.setBold(true);
        mi->setFont(0, f);
        if (!ctx_.mi.isLoaded(r.module) && r.module!="toolkit")
            mi->setText(1, tr("not loaded"));

        int nUncovered=0;
        for (const auto& m: ctx_.repo.manifests)
        {
            if (m.module!=r.module) continue;
            auto* it=new QTreeWidgetItem(mi);
            it->setText(0, qs(m.file.filename().string()));
            QString kind = m.kind==Manifest::Analysis ? tr("analysis \"%1\"")
                         : m.kind==Manifest::Abstract ? tr("abstract %1") : tr("fragment for \"%1\"");
            QString status=kind.arg(qs(m.name));
            if (m.kind!=Manifest::Abstract && !fs::exists(m.configsFile()))
                status+=tr(", no .configs");
            if (!m.markerLines.empty()) status+=tr(", %1 markers").arg(m.markerLines.size());
            it->setText(1, status);
            it->setToolTip(0, qs(m.file.string()));
            it->setIcon(0, severityIcon(m.file));
            it->setData(0, RType, TManifest);
            it->setData(0, RFile, qs(m.file.string()));
            it->setData(0, RAnalysis, qs(m.name));
        }
        for (const auto& n: ctx_.repo.notYetCovered)
        {
            if (n.loc.file.parent_path()!=fs::absolute(r.dir).lexically_normal()
                && n.loc.file.parent_path()!=r.dir) continue;
            auto* it=new QTreeWidgetItem(mi);
            it->setText(0, qs(n.analysis));
            it->setText(1, tr("not yet covered: %1").arg(qs(n.reason)));
            it->setForeground(0, QColor(150, 110, 0));
            it->setData(0, RType, TNotYetCovered);
            it->setData(0, RFile, qs(n.loc.file.string()));
            it->setData(0, RLine, n.loc.line);
            it->setData(0, RModule, qs(r.module));
            it->setData(0, RAnalysis, qs(n.analysis));
        }
        auto am=ctx_.mi.analysesOfModule.find(r.module);
        if (am!=ctx_.mi.analysesOfModule.end())
        {
            for (const auto& a: am->second)
            {
                if (ctx_.repo.analysisManifest(a)) continue;
                bool nyc=false;
                for (const auto& n: ctx_.repo.notYetCovered) if (n.analysis==a) nyc=true;
                if (nyc) continue;
                ++nUncovered;
                auto* it=new QTreeWidgetItem(mi);
                it->setText(0, qs(a));
                it->setText(1, tr("NO MANIFEST"));
                it->setForeground(0, QColor(200, 0, 0));
                it->setForeground(1, QColor(200, 0, 0));
                it->setData(0, RType, TUncovered);
                it->setData(0, RModule, qs(r.module));
                it->setData(0, RAnalysis, qs(a));
            }
        }
        if (nUncovered)
        {
            mi->setText(1, tr("%1 analyses without manifest").arg(nUncovered));
            mi->setForeground(1, QColor(200, 0, 0));
        }
        mi->sortChildren(0, Qt::AscendingOrder);
        mi->setExpanded(first || expanded.count(mi->text(0)));
    }

    // modules with analyses, which registered no directory
    QTreeWidgetItem* unreg=nullptr;
    for (const auto& ma: ctx_.mi.analysesOfModule)
    {
        if (registered.count(ma.first) || ma.second.empty()) continue;
        if (!unreg)
        {
            unreg=new QTreeWidgetItem(repoTree_);
            unreg->setText(0, tr("modules without manifest directory"));
            unreg->setForeground(0, QColor(200, 0, 0));
        }
        auto* it=new QTreeWidgetItem(unreg);
        it->setText(0, qs(ma.first));
        it->setText(1, tr("%1 analyses; register with insight_register_analysis_manifests").arg(ma.second.size()));
        it->setData(0, RType, TUnregistered);
    }

    // problems while loading
    for (const auto& i: ctx_.repoDiag.items)
    {
        if (i.severity!=Diagnostics::Item::Error) continue;
        auto* it=new QTreeWidgetItem(repoTree_);
        it->setText(0, tr("load error"));
        it->setText(1, qs(i.loc.str()+i.message));
        it->setForeground(0, QColor(200, 0, 0));
        it->setData(0, RFile, qs(i.loc.file.string()));
        it->setData(0, RLine, i.loc.line);
        it->setData(0, RType, i.loc.file.extension()==".features" ? TManifest : 0);
    }

    repoTree_->resizeColumnToContents(0);
}


void IQFeatureManifestWindow::repositoryActivated(QTreeWidgetItem* it)
{
    if (!it) return;
    int t=it->data(0, RType).toInt();
    if (t==TManifest)
        openManifest(fs::path(ss(it->data(0, RFile).toString())), it->data(0, RLine).toInt());
    else if (t==TUncovered || t==TNotYetCovered)
        newManifest(ss(it->data(0, RAnalysis).toString()));
}


void IQFeatureManifestWindow::repositoryContextMenu(const QPoint& pos)
{
    auto* it=repoTree_->itemAt(pos);
    if (!it) return;
    int t=it->data(0, RType).toInt();
    auto file=fs::path(ss(it->data(0, RFile).toString()));
    int line=it->data(0, RLine).toInt();
    auto module=ss(it->data(0, RModule).toString());
    auto analysis=ss(it->data(0, RAnalysis).toString());

    QMenu m;
    if (t==TModule)
    {
        m.addAction(tr("New manifest..."), this, [this]() { newManifest(); });
        auto* a=m.addAction(tr("Add all analyses without manifest to NOT_YET_COVERED..."), this,
                            [this, module]() { addAllNotYetCovered(module); });
        a->setEnabled(ctx_.mi.analysesOfModule.count(module)>0);
        m.addAction(tr("Open directory"), this, [file]()
        {
            QDesktopServices::openUrl(QUrl::fromLocalFile(qs(file.string())));
        });
    }
    else if (t==TManifest)
    {
        m.addAction(tr("Open"), this, [this, file, line]() { openManifest(file, line); });
    }
    else if (t==TUncovered)
    {
        m.addAction(tr("Generate manifest..."), this, [this, analysis]() { newManifest(analysis); });
        m.addAction(tr("Add to NOT_YET_COVERED..."), this, [this, module, analysis]()
        {
            addNotYetCovered(module, analysis);
        });
    }
    else if (t==TNotYetCovered)
    {
        m.addAction(tr("Generate manifest..."), this, [this, analysis]() { newManifest(analysis); });
        m.addAction(tr("Edit reason..."), this, [this, file, line]() { changeNotYetCovered(file, line, false); });
        m.addAction(tr("Remove from NOT_YET_COVERED"), this, [this, file, line]() { changeNotYetCovered(file, line, true); });
    }
    if (!m.isEmpty())
        m.exec(repoTree_->viewport()->mapToGlobal(pos));
}


void IQFeatureManifestWindow::checkAll()
{
    for (int i=0; i<tabs_->count(); ++i)
    {
        if (editor(i)->session().isModified())
        {
            if (QMessageBox::question(this, tr("Check"),
                    tr("The check uses the saved files, but there are unsaved changes. Check anyway?"))!=QMessageBox::Yes)
                return;
            break;
        }
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    ctx_.reload();
    // the editors refer to manifests of the repository
    for (int i=0; i<tabs_->count(); ++i)
        editor(i)->analyzeNow();
    Diagnostics d;
    d.append(ctx_.repoDiag);
    try
    {
        checkRepository(ctx_.repo, ctx_.mi, fs::path(), true, d);
    }
    catch (const std::exception& e)
    {
        d.error(std::string("check failed: ")+e.what());
    }
    QApplication::restoreOverrideCursor();

    fileSeverity_.clear();
    checked_=true;
    checkList_->clear();
    int ne=0, nw=0;
    auto* st=style();
    auto items=d.items;
    std::stable_sort(items.begin(), items.end(),
                     [](const Diagnostics::Item& a, const Diagnostics::Item& b) { return a.severity>b.severity; });
    for (const auto& i: items)
    {
        if (i.severity==Diagnostics::Item::Error) ++ne;
        if (i.severity==Diagnostics::Item::Warning) ++nw;
        if (!i.loc.file.empty())
        {
            auto k=fs::absolute(i.loc.file).lexically_normal().string();
            auto f=fileSeverity_.find(k);
            if (f==fileSeverity_.end()) fileSeverity_[k]=i.severity;
            else f->second=std::max(f->second, int(i.severity));
        }
        if (i.severity==Diagnostics::Item::Info && !ctx_.verbose) continue;
        auto* it=new QTreeWidgetItem(checkList_);
        it->setIcon(0, st->standardIcon(
            i.severity==Diagnostics::Item::Error ? QStyle::SP_MessageBoxCritical
          : i.severity==Diagnostics::Item::Warning ? QStyle::SP_MessageBoxWarning : QStyle::SP_MessageBoxInformation));
        it->setText(0, i.severity==Diagnostics::Item::Error ? tr("error")
                     : i.severity==Diagnostics::Item::Warning ? tr("warning") : tr("info"));
        QString loc;
        if (!i.loc.file.empty())
        {
            loc=qs(i.loc.file.filename().string());
            if (i.loc.line>0) loc+=QString(":%1").arg(i.loc.line);
        }
        it->setText(1, loc);
        it->setToolTip(1, qs(i.loc.file.string()));
        it->setText(2, qs(i.message));
        it->setToolTip(2, qs(i.message));
        it->setData(0, RFile, qs(i.loc.file.string()));
        it->setData(0, RLine, i.loc.line);
        it->setData(0, RAnalysis, qs(i.message));
    }
    // manifests without problems
    for (const auto& m: ctx_.repo.manifests)
    {
        auto k=fs::absolute(m.file).lexically_normal().string();
        if (!fileSeverity_.count(k)) fileSeverity_[k]=-1;
    }
    checkList_->resizeColumnToContents(0);
    checkList_->resizeColumnToContents(1);
    checkInfo_->setText(
        (ne ? tr("<b style='color:#c00000'>feature manifest check FAILED</b>") : tr("<b style='color:green'>feature manifests OK</b>"))
        + tr(" (%1 manifests, %2 errors, %3 warnings)").arg(ctx_.repo.manifests.size()).arg(ne).arg(nw));
    buildRepositoryTree();
}


void IQFeatureManifestWindow::checkItemActivated(QTreeWidgetItem* it)
{
    if (!it) return;
    auto f=fs::path(ss(it->data(0, RFile).toString()));
    int line=it->data(0, RLine).toInt();
    if (f.extension()==".features")
    {
        openManifest(f, line);
        return;
    }
    // analysis without manifest: select it in the tree
    static const QRegularExpression q("analysis \"([^\"]+)\"|^\"([^\"]+)\"");
    auto m=q.match(it->data(0, RAnalysis).toString());
    if (m.hasMatch())
    {
        auto a=m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
        for (QTreeWidgetItemIterator ti(repoTree_); *ti; ++ti)
            if ((*ti)->data(0, RAnalysis).toString()==a)
            {
                repoTree_->setCurrentItem(*ti);
                repoTree_->scrollToItem(*ti);
                return;
            }
    }
}


void IQFeatureManifestWindow::newManifest(const std::string& analysis)
{
    IQNewManifestDialog dlg(ctx_, analysis, this);
    if (dlg.exec()!=QDialog::Accepted) return;

    auto a=dlg.analysis();
    try
    {
        auto text=generateSkeleton(a, dlg.library(), dlg.inherits(), ctx_.repo, ctx_.mi);
        fs::create_directories(dlg.file().parent_path());
        writeText(dlg.file(), text);
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, tr("New manifest"), qs(e.what()));
        return;
    }

    // an entry in NOT_YET_COVERED would be an error now
    for (const auto& n: ctx_.repo.notYetCovered)
    {
        if (n.analysis!=a) continue;
        if (QMessageBox::question(this, tr("New manifest"),
                tr("\"%1\" is listed in %2. Remove the entry?").arg(qs(a), qs(n.loc.file.string())))
            ==QMessageBox::Yes)
        {
            auto f=n.loc.file;
            int line=n.loc.line;
            try
            {
                ManifestText mt(readFile(f));
                mt.removeLine(line);
                writeText(f, mt.text());
            }
            catch (const std::exception& e)
            {
                QMessageBox::warning(this, tr("New manifest"), qs(e.what()));
            }
        }
        break;
    }
    reloadRepository();
    openManifest(dlg.file());
}


fs::path IQFeatureManifestWindow::notYetCoveredFile(const std::string& module) const
{
    auto dir=ctx_.registeredDir(module);
    if (dir.empty())
        throw insight::Exception("module \"%s\" has no registered manifest directory", module.c_str());
    return dir/"NOT_YET_COVERED";
}


void IQFeatureManifestWindow::addNotYetCovered(const std::string& module, const std::string& analysis)
{
    bool ok=false;
    auto reason=QInputDialog::getText(this, tr("NOT_YET_COVERED"),
                                      tr("Reason, why \"%1\" has no manifest yet:").arg(qs(analysis)),
                                      QLineEdit::Normal, tr("manifest pending"), &ok);
    if (!ok) return;
    if (reason.trimmed().isEmpty())
    {
        QMessageBox::warning(this, tr("NOT_YET_COVERED"), tr("A reason is required."));
        return;
    }
    try
    {
        auto f=notYetCoveredFile(module);
        std::vector<std::string> lines;
        if (fs::exists(f))
        {
            ManifestText mt(readFile(f));
            lines=mt.lines;
            while (!lines.empty() && boost::trim_copy(lines.back()).empty()) lines.pop_back();
        }
        else
            lines.push_back("# Analyses of this module without a feature manifest yet: <analysis> <reason>");
        // align with the existing entries
        size_t width=quoteIfNeeded(analysis).size()+2;
        for (const auto& l: lines)
        {
            auto t=tokenize(l);
            if (t.size()>1) width=std::max(width, quoteIfNeeded(t[0]).size()+2);
        }
        auto q=quoteIfNeeded(analysis);
        lines.push_back(q+std::string(width-q.size(), ' ')+ss(reason));
        writeText(f, boost::join(lines, "\n")+"\n");
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, tr("NOT_YET_COVERED"), qs(e.what()));
        return;
    }
    reloadRepository();
}


void IQFeatureManifestWindow::addAllNotYetCovered(const std::string& module)
{
    bool ok=false;
    auto reason=QInputDialog::getText(this, tr("NOT_YET_COVERED"),
                                      tr("Reason for all analyses of \"%1\" without manifest:").arg(qs(module)),
                                      QLineEdit::Normal, tr("manifest pending"), &ok);
    if (!ok || reason.trimmed().isEmpty()) return;
    try
    {
        auto f=notYetCoveredFile(module);
        std::vector<std::string> added;
        auto text=featuremanifest::addNotYetCovered(ctx_.repo, ctx_.mi, module, f, ss(reason), &added);
        if (added.empty())
        {
            QMessageBox::information(this, tr("NOT_YET_COVERED"), tr("All analyses of \"%1\" are covered or listed.").arg(qs(module)));
            return;
        }
        writeText(f, text);
        statusBar()->showMessage(tr("%1 analyses added to %2").arg(added.size()).arg(qs(f.string())), 10000);
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, tr("NOT_YET_COVERED"), qs(e.what()));
        return;
    }
    reloadRepository();
}


void IQFeatureManifestWindow::changeNotYetCovered(const fs::path& file, int line, bool remove)
{
    try
    {
        ManifestText mt(readFile(file));
        if (line<1 || line>int(mt.lines.size()))
            throw insight::Exception("line %d of %s does not exist (reload)", line, file.string().c_str());
        if (remove)
            mt.removeLine(line);
        else
        {
            auto t=tokenize(mt.lines[line-1]);
            if (t.empty()) return;
            std::string old=boost::join(std::vector<std::string>(t.begin()+1, t.end()), " ");
            bool ok=false;
            auto reason=QInputDialog::getText(this, tr("NOT_YET_COVERED"),
                                              tr("Reason for \"%1\":").arg(qs(t[0])),
                                              QLineEdit::Normal, qs(old), &ok);
            if (!ok) return;
            if (reason.trimmed().isEmpty())
            {
                QMessageBox::warning(this, tr("NOT_YET_COVERED"), tr("A reason is required."));
                return;
            }
            // keep the column of the reason
            auto q=quoteIfNeeded(t[0]);
            auto& l=mt.lines[line-1];
            size_t col= t.size()>1 ? l.find(t[1], q.size()) : std::string::npos;
            if (col==std::string::npos || col<q.size()+1) col=q.size()+2;
            l=q+std::string(col-q.size(), ' ')+ss(reason);
        }
        writeText(file, mt.text());
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, tr("NOT_YET_COVERED"), qs(e.what()));
        return;
    }
    reloadRepository();
}


void IQFeatureManifestWindow::closeEvent(QCloseEvent* e)
{
    for (int i=0; i<tabs_->count(); ++i)
    {
        if (!editor(i)->maybeSave())
        {
            e->ignore();
            return;
        }
    }
    e->accept();
}


} // namespace featuremanifest
} // namespace insight
