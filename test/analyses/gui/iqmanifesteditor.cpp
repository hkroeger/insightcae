#include "iqmanifesteditor.h"
#include "iqconfigurationspanel.h"

#include "base/exception.h"

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"

#include <QTreeWidget>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QLineEdit>
#include <QComboBox>
#include <QTabWidget>
#include <QTimer>
#include <QLabel>
#include <QToolBar>
#include <QToolButton>
#include <QSplitter>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QMenu>
#include <QMessageBox>
#include <QFileDialog>
#include <QScrollBar>
#include <QTextBlock>
#include <QProcess>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QApplication>
#include <QStyle>
#include <QFontDatabase>
#include <QKeySequence>
#include <QScrollArea>

namespace fs = boost::filesystem;

namespace insight {
namespace featuremanifest {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string ss(const QString& s) { return s.toStdString(); }

enum FeatureColumns { FPath, FValues, FStatus, FKind, FDefault, FAttributes, FLine, NFColumns };

QColor statusColor(const FeatureRow& r)
{
    switch (r.status)
    {
    case FeatureRow::Unclassified: return QColor(200, 0, 0);
    case FeatureRow::Stale: return QColor(200, 90, 0);
    case FeatureRow::Inherited: return QColor(40, 70, 160);
    case FeatureRow::Ignored: return QColor(120, 120, 120);
    case FeatureRow::Unreachable: return QColor(150, 150, 150);
    case FeatureRow::NotVaried: return QColor(110, 110, 110);
    case FeatureRow::Classified: return QColor();
    }
    return QColor();
}

bool needsAttention(const FeatureRow& r)
{
    return r.status==FeatureRow::Unclassified || r.status==FeatureRow::Stale || r.marked;
}

std::string relativeTo(const fs::path& f, const fs::path& dir)
{
    auto r=fs::absolute(f).lexically_normal().lexically_relative(fs::absolute(dir).lexically_normal());
    return r.empty() ? f.string() : r.string();
}

} // anonymous namespace




// ============================================================
// highlighter
// ============================================================

IQManifestHighlighter::IQManifestHighlighter(QTextDocument* doc)
    : QSyntaxHighlighter(doc)
{
    QTextCharFormat directive;
    directive.setForeground(QColor(0, 0, 160));
    directive.setFontWeight(QFont::Bold);
    rules_.push_back({QRegularExpression(
        "^\\s*(analysis|abstract|extend|library|inherits|base|alternatives|requires|seed"
        "|feature|value|ignore|exclude|interact|regression|check|smoke|reference|expect)\\b"), directive});

    QTextCharFormat attr;
    attr.setForeground(QColor(130, 0, 130));
    rules_.push_back({QRegularExpression("\\b(scope|restrict|reason|script|base|tol|abs)=|\\bopen\\b"), attr});

    QTextCharFormat card;
    card.setForeground(QColor(0, 120, 120));
    rules_.push_back({QRegularExpression("(?<=\\s|=|\\||\")#[0-9]+\\b"), card});

    QTextCharFormat str;
    str.setForeground(QColor(160, 80, 0));
    rules_.push_back({QRegularExpression("\"(?:[^\"\\\\]|\\\\.)*\""), str});

    comment_.setForeground(QColor(0, 130, 0));
    comment_.setFontItalic(true);
    marker_.setForeground(QColor(255, 255, 255));
    marker_.setBackground(QColor(200, 60, 0));
    marker_.setFontWeight(QFont::Bold);
}


void IQManifestHighlighter::highlightBlock(const QString& text)
{
    std::string d, c;
    ManifestText::splitComment(ss(text), d, c);
    int dlen=int(QString::fromStdString(d).length());

    for (const auto& r: rules_)
    {
        auto it=r.re.globalMatch(text);
        while (it.hasNext())
        {
            auto m=it.next();
            if (m.capturedStart()<dlen)
                setFormat(int(m.capturedStart()), std::min(int(m.capturedLength()), dlen-int(m.capturedStart())), r.fmt);
        }
    }
    if (!c.empty() || text.indexOf('#', dlen)>=0)
    {
        int cs=text.indexOf('#', dlen);
        if (cs>=0)
        {
            setFormat(cs, text.length()-cs, comment_);
            static const QRegularExpression mk("#\\s*(NEW|STALE)\\b|(?<=#\\s)(NEW|STALE)\\b");
            auto it=mk.globalMatch(text, cs);
            while (it.hasNext())
            {
                auto m=it.next();
                int s=m.capturedStart(1)>=0 ? m.capturedStart(1) : m.capturedStart(2);
                int l=m.capturedStart(1)>=0 ? m.capturedLength(1) : m.capturedLength(2);
                setFormat(s, l, marker_);
            }
        }
    }
}




// ============================================================
// editor
// ============================================================

IQManifestEditor::IQManifestEditor(ManifestContext& ctx, const fs::path& file, QWidget* parent)
    : QWidget(parent),
      session_(std::make_unique<ManifestSession>(ctx, file))
{
    auto* l=new QVBoxLayout(this);
    l->setContentsMargins(2,2,2,2);

    toolbar_=new QToolBar;
    l->addWidget(toolbar_);
    header_=new QLabel;
    header_->setWordWrap(true);
    header_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->addWidget(header_);

    auto* outer=new QSplitter(Qt::Vertical);
    l->addWidget(outer, 1);
    auto* main=new QSplitter(Qt::Horizontal);
    outer->addWidget(main);

    // left: features + rules/directives
    auto* left=new QSplitter(Qt::Vertical);
    main->addWidget(left);
    {
        auto* w=new QWidget;
        auto* vl=new QVBoxLayout(w);
        vl->setContentsMargins(0,0,0,0);
        auto* fb=new QHBoxLayout;
        filter_=new QLineEdit;
        filter_->setPlaceholderText(tr("filter paths"));
        filter_->setClearButtonEnabled(true);
        show_=new QComboBox;
        show_->addItem(tr("Switches"));
        show_->addItem(tr("Needs attention"));
        show_->addItem(tr("Classified in this manifest"));
        show_->addItem(tr("Switches and parameters"));
        fb->addWidget(filter_, 1);
        fb->addWidget(show_);
        vl->addLayout(fb);

        features_=new QTreeWidget;
        features_->setColumnCount(NFColumns);
        features_->setHeaderLabels({tr("Path"), tr("Tested values"), tr("Status"), tr("Kind"),
                                    tr("Base"), tr("Attributes"), tr("Line")});
        features_->setContextMenuPolicy(Qt::CustomContextMenu);
        features_->setUniformRowHeights(true);
        features_->setSelectionMode(QAbstractItemView::SingleSelection);
        vl->addWidget(features_);
        left->addWidget(w);

        connect(filter_, &QLineEdit::textChanged, this, &IQManifestEditor::applyFilter);
        connect(show_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &IQManifestEditor::applyFilter);
        connect(features_, &QTreeWidget::customContextMenuRequested, this, &IQManifestEditor::featureContextMenu);
        connect(features_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it, int)
        {
            auto p=ss(it->data(0, Qt::UserRole).toString());
            auto* r=session_->row(p);
            if (!r) return;
            if (r->status==FeatureRow::Stale) { goToLine(r->line); return; }
            editClassification(p, r->isSwitch ? IQFeatureEntryDialog::AsFeature : IQFeatureEntryDialog::AsValue);
        });
        connect(features_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it, QTreeWidgetItem*)
        {
            if (!it) return;
            int line=it->data(FLine, Qt::UserRole).toInt();
            if (line>0)
            {
                // show the line, but keep the focus in the table
                QTextCursor c(text_->document()->findBlockByNumber(line-1));
                text_->setTextCursor(c);
                text_->centerCursor();
            }
        });
    }
    {
        auto* tabs=new QTabWidget;
        // rules
        {
            auto* w=new QWidget;
            auto* vl=new QVBoxLayout(w);
            vl->setContentsMargins(0,0,0,0);
            rules_=new QTreeWidget;
            rules_->setHeaderLabels({tr("Kind"), tr("Rule"), tr("Line")});
            rules_->setRootIsDecorated(false);
            rules_->setContextMenuPolicy(Qt::CustomContextMenu);
            vl->addWidget(rules_);
            auto* bl=new QHBoxLayout;
            auto* ex=new QPushButton(tr("+ exclude"));
            ex->setToolTip(tr("invalid combination: never generated, a negative test checks that it is rejected"));
            auto* ia=new QPushButton(tr("+ interact"));
            ia->setToolTip(tr("coupled features: all their combinations are covered"));
            auto* rg=new QPushButton(tr("+ regression"));
            rg->setToolTip(tr("fixed configuration, always tested"));
            auto* ed=new QPushButton(tr("Edit"));
            auto* rm=new QPushButton(tr("Remove"));
            for (auto* b: {ex, ia, rg, ed, rm}) bl->addWidget(b);
            bl->addStretch();
            vl->addLayout(bl);
            tabs->addTab(w, tr("Rules"));
            connect(ex, &QPushButton::clicked, this, [this]() { addRule(Rule::Exclude); });
            connect(ia, &QPushButton::clicked, this, [this]() { addRule(Rule::Interact); });
            connect(rg, &QPushButton::clicked, this, [this]() { addRule(Rule::Regression); });
            connect(ed, &QPushButton::clicked, this, [this]() { if (int l=currentRuleLine()) editRule(l); });
            connect(rm, &QPushButton::clicked, this, [this]()
            {
                if (int l=currentRuleLine()) modify([l](ManifestText& mt) { mt.removeLine(l); });
            });
            connect(rules_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem*, int)
            {
                if (int l=currentRuleLine()) editRule(l);
            });
            connect(rules_, &QTreeWidget::customContextMenuRequested, this, &IQManifestEditor::ruleContextMenu);
        }
        // other directives
        {
            auto* w=new QWidget;
            auto* vl=new QVBoxLayout(w);
            vl->setContentsMargins(0,0,0,0);
            directives_=new QTreeWidget;
            directives_->setHeaderLabels({tr("Directive"), tr("Arguments"), tr("Line")});
            directives_->setRootIsDecorated(false);
            directives_->setContextMenuPolicy(Qt::CustomContextMenu);
            vl->addWidget(directives_);
            auto* bl=new QHBoxLayout;
            auto* add=new QToolButton;
            add->setText(tr("Add"));
            add->setPopupMode(QToolButton::InstantPopup);
            auto* am=new QMenu(add);
            am->addAction(tr("base parameter set..."), this, &IQManifestEditor::chooseBase);
            am->addAction(tr("alternatives parameter sets..."), this, &IQManifestEditor::addAlternatives);
            am->addAction(tr("requires"), this, [this]()
            {
                addDirective("requires ofversion>=2112",
                             tr("Precondition; the test is skipped, if it is not met:\n"
                                "ofversion>=<n> (also <=, <, >, =), exe=<program>, module=<module>"));
            });
            am->addAction(tr("seed"), this, [this]()
            {
                addDirective("seed 2", tr("seed of the covering array generator (default 1)"));
            });
            am->addAction(tr("smoke override"), this, [this]()
            {
                addDirective("smoke   run/limitTimeSteps=20",
                             tr("assignments applied in the smoke and eval runs, to keep them short"));
            });
            am->addAction(tr("check script"), this, [this]()
            {
                auto f=QFileDialog::getOpenFileName(this, tr("Check script"),
                                                    qs(session_->file().parent_path().string()),
                                                    tr("Scripts (*.sh);;All files (*)"));
                if (f.isEmpty()) return;
                Check c;
                c.script=fs::path(ss(f));
                auto line=checkLine(c, session_->file().parent_path());
                addDirective(line, tr("bash <script> <workdir> \"<assignments>\": 0 = ok, 77 = skip.\n"
                                      "scope=case: after the case setup, scope=eval: after full runs"));
            });
            am->addAction(tr("reference"), this, [this]()
            {
                addDirective("reference \"name\" path=value",
                             tr("validated configuration (reference test): reference \"<name>\" [base=<file>.ist] [<path=value>...]"));
            });
            am->addAction(tr("expect"), this, [this]()
            {
                addDirective("expect    \"name\" result/path 1.0 tol=0.05",
                             tr("expected scalar result of a reference: expect \"<reference>\" <result path> <value> [tol=<rel>] [abs=<abs>]"));
            });
            am->addAction(tr("inherits"), this, [this]()
            {
                addDirective("inherits OpenFOAMAnalysis", tr("abstract manifests, whose lines are merged"));
            });
            add->setMenu(am);
            auto* ed=new QPushButton(tr("Edit"));
            auto* rm=new QPushButton(tr("Remove"));
            auto* wb=new QToolButton;
            wb->setText(tr("Open in workbench"));
            wb->setToolTip(tr("the base and alternatives parameter sets of this manifest"));
            wb->setPopupMode(QToolButton::InstantPopup);
            auto* wm=new QMenu(wb);
            connect(wm, &QMenu::aboutToShow, this, [this, wm]() { fillWorkbenchMenu(wm); });
            wb->setMenu(wm);
            bl->addWidget(add);
            bl->addWidget(ed);
            bl->addWidget(rm);
            bl->addStretch();
            bl->addWidget(wb);
            vl->addLayout(bl);
            tabs->addTab(w, tr("Setup && references"));
            connect(ed, &QPushButton::clicked, this, [this]() { if (int l=currentDirectiveLine()) editDirective(l); });
            connect(rm, &QPushButton::clicked, this, [this]()
            {
                if (int l=currentDirectiveLine()) modify([l](ManifestText& mt) { mt.removeLine(l); });
            });
            connect(directives_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem*, int)
            {
                if (int l=currentDirectiveLine()) editDirective(l);
            });
            connect(directives_, &QTreeWidget::customContextMenuRequested, this, &IQManifestEditor::directiveContextMenu);
        }
        left->addWidget(tabs);
        left->setStretchFactor(0, 4);
        left->setStretchFactor(1, 1);
    }

    // right: text
    text_=new QPlainTextEdit;
    text_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    text_->setLineWrapMode(QPlainTextEdit::NoWrap);
    new IQManifestHighlighter(text_->document());
    main->addWidget(text_);
    main->setStretchFactor(0, 3);
    main->setStretchFactor(1, 2);

    // bottom: diagnostics, configurations
    bottom_=new QTabWidget;
    diagnostics_=new QTreeWidget;
    diagnostics_->setHeaderLabels({tr("Severity"), tr("Location"), tr("Message")});
    diagnostics_->setRootIsDecorated(false);
    diagnostics_->setWordWrap(true);
    bottom_->addTab(diagnostics_, tr("Diagnostics"));
    configs_=new IQConfigurationsPanel(session_.get());
    {
        // the controls must not dictate the height of the lower area
        auto* sa=new QScrollArea;
        sa->setWidget(configs_);
        sa->setWidgetResizable(true);
        sa->setFrameShape(QFrame::NoFrame);
        sa->setMinimumHeight(60);
        bottom_->addTab(sa, tr("Configurations && runs"));
    }
    outer->addWidget(bottom_);
    outer->setStretchFactor(0, 6);
    outer->setStretchFactor(1, 1);
    diagnostics_->setMinimumHeight(40);
    outer->setSizes({700, 180});
    main->setSizes({760, 440});
    left->setSizes({460, 160});

    connect(diagnostics_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* it, int) { diagnosticActivated(it); });
    connect(diagnostics_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it, int) { diagnosticActivated(it); });
    connect(configs_, &IQConfigurationsPanel::saveRequested, this, [this](bool* ok) { *ok=save(); });
    connect(configs_, &IQConfigurationsPanel::filesWritten, this, &IQManifestEditor::filesWritten);
    connect(configs_, &IQConfigurationsPanel::excludeRequested, this,
            [this](const Assignments& a, const QString& reason)
    {
        excludeCombination(a, reason.toStdString());
    });

    // toolbar
    auto* st=style();
    auto* sv=toolbar_->addAction(st->standardIcon(QStyle::SP_DialogSaveButton), tr("Save"), this, &IQManifestEditor::save);
    sv->setShortcut(QKeySequence::Save);
    sv->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    toolbar_->addAction(st->standardIcon(QStyle::SP_BrowserReload), tr("Revert"), this, [this]()
    {
        if (QMessageBox::question(this, tr("Revert"), tr("Discard the changes?"))==QMessageBox::Yes)
            revert();
    });
    toolbar_->addSeparator();
    toolbar_->addAction(tr("Classify all unclassified"), this, &IQManifestEditor::classifyAllUnclassified)
        ->setToolTip(tr("add a feature line with all values for every unclassified switch"));
    toolbar_->addAction(tr("Update (NEW/STALE markers)"), this, &IQManifestEditor::updateAsCommandLine)
        ->setToolTip(tr("as \"isAnalysisFeatureManifest update\": adds unclassified switches with NEW markers,"
                        " marks lines of unknown paths STALE"));
    toolbar_->addAction(tr("Remove markers"), this, &IQManifestEditor::removeAllMarkers)
        ->setToolTip(tr("remove all NEW/STALE markers (after reviewing the lines)"));
    toolbar_->addSeparator();
    {
        auto* wb=new QToolButton;
        wb->setText(tr("Parameter sets"));
        wb->setToolTip(tr("open the base and alternatives parameter sets in the workbench"));
        wb->setPopupMode(QToolButton::InstantPopup);
        auto* wm=new QMenu(wb);
        connect(wm, &QMenu::aboutToShow, this, [this, wm]() { fillWorkbenchMenu(wm); });
        wb->setMenu(wm);
        toolbar_->addWidget(wb);
    }
    toolbar_->addAction(tr("Write .configs"), this, [this]()
    {
        bottom_->setCurrentIndex(1);
        configs_->writeConfigs();
    });

    analyzeTimer_=new QTimer(this);
    analyzeTimer_->setSingleShot(true);
    analyzeTimer_->setInterval(600);
    connect(analyzeTimer_, &QTimer::timeout, this, &IQManifestEditor::analyzeNow);
    connect(text_, &QPlainTextEdit::textChanged, this, [this]()
    {
        if (settingText_) return;
        analyzeTimer_->start();
        updateTitle();
    });

    settingText_=true;
    text_->setPlainText(qs(session_->text()));
    settingText_=false;
    analyzeNow();
}


IQManifestEditor::~IQManifestEditor()
{
    configs_->stopAll();
}


QString IQManifestEditor::title() const
{
    QString t=qs(session_->file().filename().string());
    if (session_->isModified()) t+=" *";
    return t;
}


void IQManifestEditor::updateTitle()
{
    session_->setText(ss(text_->toPlainText()));
    Q_EMIT titleChanged();
}


void IQManifestEditor::setText(const std::string& t)
{
    analyzeTimer_->stop();
    settingText_=true;
    int v=text_->verticalScrollBar()->value();
    int pos=text_->textCursor().position();
    QTextCursor c(text_->document());
    c.beginEditBlock();
    c.select(QTextCursor::Document);
    c.insertText(qs(t));
    c.endEditBlock();
    QTextCursor nc(text_->document());
    nc.setPosition(std::min(pos, text_->document()->characterCount()-1));
    text_->setTextCursor(nc);
    text_->verticalScrollBar()->setValue(v);
    settingText_=false;
    analyzeNow();
}


void IQManifestEditor::modify(const std::function<void(ManifestText&)>& f)
{
    analyzeTimer_->stop();
    session_->setText(ss(text_->toPlainText()));
    std::string t;
    try
    {
        t=session_->edited(f);
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, tr("Edit"), qs(e.what()));
        return;
    }
    setText(t);
}


void IQManifestEditor::analyzeNow()
{
    analyzeTimer_->stop();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    session_->setText(ss(text_->toPlainText()));
    try
    {
        session_->analyze();
    }
    catch (...) {}
    QApplication::restoreOverrideCursor();

    // header
    auto* m=session_->manifest();
    QString h;
    if (m)
    {
        QString kind = m->kind==Manifest::Analysis ? tr("analysis")
                     : m->kind==Manifest::Abstract ? tr("abstract manifest") : tr("fragment of");
        h=QString("<b>%1 %2</b>").arg(kind, qs(m->name).toHtmlEscaped());
        if (!m->library.empty()) h+=tr(" &nbsp; library: %1").arg(qs(m->library).toHtmlEscaped());
        if (!m->module.empty() && m->module!=m->library)
            h+=tr(" &nbsp; <span style='color:#c00000'>registered for module %1</span>").arg(qs(m->module).toHtmlEscaped());
        if (!m->inherits.empty()) h+=tr(" &nbsp; inherits: %1").arg(qs(boost::join(m->inherits, ", ")).toHtmlEscaped());
        if (m->kind!=Manifest::Abstract)
        {
            if (m->base.empty())
                h+=tr(" &nbsp; base: <i>none (defaults)</i>");
            else
                h+=tr(" &nbsp; base: %1%2").arg(qs(m->base.filename().string()).toHtmlEscaped(),
                                              fs::exists(m->base) ? QString() : tr(" <span style='color:#c00000'>(missing)</span>"));
        }
        int ne=0, nw=0;
        for (const auto& i: session_->diagnostics().items)
        {
            if (i.severity==Diagnostics::Item::Error) ++ne;
            if (i.severity==Diagnostics::Item::Warning) ++nw;
        }
        h+=tr(" &nbsp; &mdash; <span style='color:%1'>%2 errors</span>, %3 warnings, %4 unclassified")
               .arg(ne ? "#c00000" : "green").arg(ne).arg(nw).arg(session_->unclassified().size());
    }
    header_->setText(h);

    buildFeatureTree();
    buildDirectiveLists();
    buildDiagnostics();
    configs_->setOutdated();
    Q_EMIT titleChanged();
}


void IQManifestEditor::buildFeatureTree()
{
    // keep expansion, selection and scroll position
    std::set<QString> expanded;
    for (QTreeWidgetItemIterator it(features_); *it; ++it)
        if ((*it)->isExpanded()) expanded.insert((*it)->data(0, Qt::UserRole).toString());
    bool first = features_->topLevelItemCount()==0;
    QString current = features_->currentItem() ? features_->currentItem()->data(0, Qt::UserRole).toString() : QString();
    int scroll=features_->verticalScrollBar()->value();

    features_->blockSignals(true);
    features_->clear();
    std::map<std::string, QTreeWidgetItem*> items;
    const auto* em=session_->effective();

    for (const auto& r: session_->rows())
    {
        auto* it=new QTreeWidgetItem;
        it->setData(0, Qt::UserRole, qs(r.path));
        it->setText(FPath, qs(r.path));
        it->setToolTip(FPath, qs(r.path));

        QString status=qs(FeatureRow::statusName(r.status));
        if (r.status==FeatureRow::Inherited && r.entry)
            status=tr("inherited (%1)").arg(qs(r.entry->loc.file.stem().string()));
        if (r.status==FeatureRow::Ignored && r.ignoredBy)
        {
            status=tr("ignored");
            if (!r.ownIgnore) status+=tr(" (%1)").arg(qs(r.ignoredBy->loc.file.stem().string()));
            if (r.ignoredBy->pattern!=r.path) status+=tr(" by %1").arg(qs(r.ignoredBy->pattern));
        }
        if (r.status==FeatureRow::Classified && r.entry)
            status = r.entry->type==Entry::Feature ? tr("feature") : tr("value");
        if (r.marked) status+=tr(" [marker]");
        it->setText(FStatus, status);

        QString values;
        QStringList attrs;
        if (r.entry)
        {
            values=qs(boost::join(r.entry->values, " "));
            if (r.entry->open) attrs<<"open";
            if (r.entry->scope!="case") attrs<<"scope="+qs(r.entry->scope);
            if (!r.entry->restrictReason.empty()) attrs<<"restrict: "+qs(r.entry->restrictReason);
            if (!r.entry->reason.empty()) attrs<<"reason: "+qs(r.entry->reason);
            // fragment values
            if (em)
            {
                auto fi=em->fragmentValues.find(r.path);
                if (fi!=em->fragmentValues.end())
                    attrs<<tr("added by fragment: %1").arg(qs(boost::join(fi->second, " ")));
            }
        }
        else if (r.ignoredBy)
        {
            if (!r.ignoredBy->reason.empty()) attrs<<"reason: "+qs(r.ignoredBy->reason);
        }
        it->setText(FValues, values);
        if (r.isSwitch)
            it->setToolTip(FValues, tr("available: %1").arg(qs(boost::join(r.availableValues, " "))));
        it->setText(FKind, qs(r.kind)+(r.hidden ? tr(" (hidden)") : QString()));
        it->setText(FDefault, qs(r.defaultValue));
        it->setText(FAttributes, attrs.join(", "));
        it->setToolTip(FAttributes, attrs.join("\n"));
        it->setText(FLine, r.line>0 ? QString::number(r.line) : QString());
        it->setData(FLine, Qt::UserRole, r.line);

        auto col=statusColor(r);
        if (col.isValid())
            for (int c=0; c<NFColumns; ++c) it->setForeground(c, col);
        if (needsAttention(r))
        {
            auto f=it->font(FStatus);
            f.setBold(true);
            it->setFont(FStatus, f);
            it->setFont(FPath, f);
        }

        auto pi = r.status==FeatureRow::Stale ? items.end() : items.find(r.parent);
        if (pi!=items.end()) pi->second->addChild(it);
        else features_->addTopLevelItem(it);
        if (r.status!=FeatureRow::Stale) items[r.path]=it;
    }

    for (QTreeWidgetItemIterator it(features_); *it; ++it)
    {
        auto p=(*it)->data(0, Qt::UserRole).toString();
        if (first || expanded.count(p)) (*it)->setExpanded(true);
        if (p==current) features_->setCurrentItem(*it);
    }
    features_->blockSignals(false);
    if (first)
    {
        features_->resizeColumnToContents(FPath);
        features_->resizeColumnToContents(FValues);
        features_->resizeColumnToContents(FStatus);
        features_->setColumnWidth(FPath, std::min(features_->columnWidth(FPath), 380));
        features_->setColumnWidth(FValues, std::min(features_->columnWidth(FValues), 260));
        features_->setColumnWidth(FStatus, std::min(features_->columnWidth(FStatus), 200));
    }
    applyFilter();
    features_->verticalScrollBar()->setValue(scroll);
}


void IQManifestEditor::applyFilter()
{
    auto txt=filter_->text().trimmed();
    int mode=show_->currentIndex();

    std::function<bool(QTreeWidgetItem*)> apply = [&](QTreeWidgetItem* it) -> bool
    {
        bool anyChild=false;
        for (int i=0; i<it->childCount(); ++i)
            if (apply(it->child(i))) anyChild=true;

        auto* r=session_->row(ss(it->data(0, Qt::UserRole).toString()));
        bool show=true;
        if (r)
        {
            switch (mode)
            {
            case 0: show = r->isSwitch || r->status==FeatureRow::Stale || (r->entry && r->ownEntry); break;
            case 1: show = needsAttention(*r); break;
            case 2: show = r->line>0; break;
            default: show=true;
            }
        }
        if (!txt.isEmpty() && !it->text(FPath).contains(txt, Qt::CaseInsensitive)) show=false;
        it->setHidden(!(show || anyChild));
        return show || anyChild;
    };
    for (int i=0; i<features_->topLevelItemCount(); ++i)
        apply(features_->topLevelItem(i));
}


void IQManifestEditor::buildDirectiveLists()
{
    rules_->clear();
    directives_->clear();
    auto* m=session_->manifest();
    if (!m) return;

    // own rules (with line) and inherited ones (grey)
    std::vector<const Rule*> rules;
    if (auto* em=session_->effective())
        for (const auto& r: em->rules) rules.push_back(&r);
    else
        for (const auto& r: m->rules) rules.push_back(&r);
    for (const auto* r: rules)
    {
        bool own = r->loc.file==session_->file();
        auto* it=new QTreeWidgetItem(rules_);
        it->setText(0, r->kind==Rule::Exclude ? "exclude" : r->kind==Rule::Interact ? "interact" : "regression");
        std::string d, c;
        ManifestText::splitComment(ruleLine(*r), d, c);
        auto t=qs(boost::trim_copy(d.substr(d.find(' '))));
        it->setText(1, t);
        it->setToolTip(1, t);
        it->setText(2, own ? QString::number(r->loc.line) : qs(r->loc.file.filename().string()));
        it->setData(0, Qt::UserRole, own ? r->loc.line : 0);
        if (!own)
            for (int col=0; col<3; ++col) it->setForeground(col, Qt::gray);
    }
    rules_->resizeColumnToContents(0);

    for (int i=0; i<int(m->rawLines.size()); ++i)
    {
        std::vector<std::string> t;
        try { t=tokenize(m->rawLines[i]); } catch (...) { continue; }
        if (t.empty()) continue;
        auto sec=ManifestText::sectionOf(t[0]);
        if (sec==ManifestText::Classification || sec==ManifestText::Rules) continue;
        std::string d, c;
        ManifestText::splitComment(m->rawLines[i], d, c);
        auto* it=new QTreeWidgetItem(directives_);
        it->setText(0, qs(t[0]));
        auto a=boost::trim_copy(d.substr(std::min(d.size(), d.find(t[0])+t[0].size())));
        it->setText(1, qs(a));
        it->setToolTip(1, qs(a+(c.empty() ? std::string() : "\n# "+c)));
        it->setText(2, QString::number(i+1));
        it->setData(0, Qt::UserRole, i+1);
    }
    directives_->resizeColumnToContents(0);
}


void IQManifestEditor::buildDiagnostics()
{
    diagnostics_->clear();
    auto items=session_->diagnostics().items;
    std::stable_sort(items.begin(), items.end(),
                     [](const Diagnostics::Item& a, const Diagnostics::Item& b) { return a.severity>b.severity; });
    auto* st=style();
    for (const auto& i: items)
    {
        if (i.severity==Diagnostics::Item::Info && !session_->context().verbose
            && i.message.find("abstract manifest")==std::string::npos)
            continue;
        auto* it=new QTreeWidgetItem(diagnostics_);
        switch (i.severity)
        {
        case Diagnostics::Item::Error:
            it->setIcon(0, st->standardIcon(QStyle::SP_MessageBoxCritical));
            it->setText(0, tr("error"));
            break;
        case Diagnostics::Item::Warning:
            it->setIcon(0, st->standardIcon(QStyle::SP_MessageBoxWarning));
            it->setText(0, tr("warning"));
            break;
        case Diagnostics::Item::Info:
            it->setIcon(0, st->standardIcon(QStyle::SP_MessageBoxInformation));
            it->setText(0, tr("info"));
            break;
        }
        QString loc;
        bool own = i.loc.file==session_->file();
        if (!i.loc.file.empty())
        {
            if (!own) loc=qs(i.loc.file.filename().string());
            if (i.loc.line>0) loc+=(own ? tr("line %1") : tr(":%1")).arg(i.loc.line);
        }
        it->setText(1, loc);
        it->setText(2, qs(i.message));
        it->setToolTip(2, qs(i.message));
        it->setData(0, Qt::UserRole, own ? i.loc.line : 0);
        it->setData(2, Qt::UserRole, qs(i.message));
    }
    diagnostics_->resizeColumnToContents(0);
    diagnostics_->resizeColumnToContents(1);
    int n=diagnostics_->topLevelItemCount();
    bottom_->setTabText(0, n ? tr("Diagnostics (%1)").arg(n) : tr("Diagnostics"));
}


void IQManifestEditor::diagnosticActivated(QTreeWidgetItem* it)
{
    if (!it) return;
    int line=it->data(0, Qt::UserRole).toInt();
    if (line>0)
    {
        goToLine(line);
        return;
    }
    // no line: select the feature, which is mentioned
    static const QRegularExpression q("\"([^\"]+)\"");
    auto i=q.globalMatch(it->data(2, Qt::UserRole).toString());
    while (i.hasNext())
    {
        auto p=i.next().captured(1);
        if (session_->row(ss(p)))
        {
            if (show_->currentIndex()==2) show_->setCurrentIndex(0);
            filter_->clear();
            for (QTreeWidgetItemIterator ti(features_); *ti; ++ti)
                if ((*ti)->data(0, Qt::UserRole).toString()==p)
                {
                    features_->setCurrentItem(*ti);
                    features_->scrollToItem(*ti);
                    return;
                }
        }
    }
}


void IQManifestEditor::showConfigurations()
{
    bottom_->setCurrentIndex(1);
}


void IQManifestEditor::goToLine(int line)
{
    if (line<1) return;
    QTextCursor c(text_->document()->findBlockByNumber(line-1));
    c.select(QTextCursor::LineUnderCursor);
    text_->setTextCursor(c);
    text_->centerCursor();
    text_->setFocus();
}


bool IQManifestEditor::save()
{
    session_->setText(ss(text_->toPlainText()));
    try
    {
        session_->save();
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, tr("Save"), qs(e.what()));
        return false;
    }
    Q_EMIT titleChanged();
    Q_EMIT saved(session_->file());
    return true;
}


void IQManifestEditor::revert()
{
    session_->revert();
    settingText_=true;
    text_->setPlainText(qs(session_->text()));
    settingText_=false;
    analyzeNow();
}


bool IQManifestEditor::maybeSave()
{
    session_->setText(ss(text_->toPlainText()));
    if (configs_->isRunning())
    {
        if (QMessageBox::question(this, tr("Close"),
                tr("Configurations of %1 are running. Stop them?").arg(qs(session_->file().filename().string())))
            !=QMessageBox::Yes)
            return false;
        configs_->stopAll();
    }
    if (!session_->isModified()) return true;
    auto r=QMessageBox::question(this, tr("Close"),
                                 tr("%1 has been modified. Save it?").arg(qs(session_->file().filename().string())),
                                 QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel);
    if (r==QMessageBox::Save) return save();
    return r==QMessageBox::Discard;
}




const FeatureRow* IQManifestEditor::currentRow() const
{
    auto* it=features_->currentItem();
    if (!it) return nullptr;
    return session_->row(ss(it->data(0, Qt::UserRole).toString()));
}


int IQManifestEditor::currentRuleLine() const
{
    auto* it=rules_->currentItem();
    return it ? it->data(0, Qt::UserRole).toInt() : 0;
}


int IQManifestEditor::currentDirectiveLine() const
{
    auto* it=directives_->currentItem();
    return it ? it->data(0, Qt::UserRole).toInt() : 0;
}




void IQManifestEditor::editClassification(const std::string& path, IQFeatureEntryDialog::Mode mode)
{
    const auto* rp=session_->row(path);
    if (!rp) return;
    FeatureRow r=*rp; // the pointers stay valid until the next analysis

    IQFeatureEntryDialog dlg(r, mode, this);
    if (dlg.exec()!=QDialog::Accepted) return;

    auto m=dlg.mode();
    if (m==IQFeatureEntryDialog::NoLine)
    {
        removeLineOf(path);
        return;
    }
    auto line=dlg.directive();
    auto pattern=dlg.ignorePattern();
    modify([&](ManifestText& mt)
    {
        if (m==IQFeatureEntryDialog::AsIgnore && pattern!=r.path)
        {
            // a broader pattern: remove the own classification of this path
            if (r.ownEntry && r.line>0) mt.removeLine(r.line);
            else if (r.ownIgnore && r.ignoredBy && r.ignoredBy->pattern==r.path)
                session_->removeIgnorePattern(mt, *r.ignoredBy);
            mt.addDirective(line);
        }
        else
            session_->setEntry(mt, r, line);
    });
}


void IQManifestEditor::classifyAsFeature(const std::string& path)
{
    const auto* rp=session_->row(path);
    const auto* em=session_->effective();
    if (!rp || !em) return;
    FeatureRow r=*rp;
    auto* f=em->extraction.feature(path);
    if (!f) return;
    auto line=featureLine(*f, "");
    modify([&](ManifestText& mt)
    {
        if (r.ownEntry || (r.ownIgnore && r.ignoredBy && r.ignoredBy->pattern==r.path))
        {
            std::string d, c;
            ManifestText::splitComment(line, d, c);
            session_->setEntry(mt, r, d);
        }
        else
            mt.addDirective(line);
    });
}


void IQManifestEditor::classifyAllUnclassified()
{
    if (!session_->effective())
    {
        QMessageBox::information(this, tr("Classify"), tr("The manifest could not be resolved."));
        return;
    }
    // classifying a switch can make the switches below it reachable
    int n=0;
    for (int iter=0; iter<20 && !session_->unclassified().empty(); ++iter)
    {
        auto todo=session_->unclassified();
        const auto* em=session_->effective();
        std::vector<std::string> lines;
        for (const auto& p: todo)
            if (auto* f=em->extraction.feature(p))
                lines.push_back(featureLine(*f, ""));
        if (lines.empty()) break;
        n+=int(lines.size());
        modify([&](ManifestText& mt)
        {
            for (const auto& l: lines) mt.addDirective(l);
        });
    }
    if (n==0)
        QMessageBox::information(this, tr("Classify"), tr("There are no unclassified switches."));
}


void IQManifestEditor::removeLineOf(const std::string& path)
{
    const auto* rp=session_->row(path);
    if (!rp) return;
    FeatureRow r=*rp;
    modify([&](ManifestText& mt)
    {
        if (r.ownEntry && r.line>0)
            mt.removeLine(r.line);
        else if (r.ownIgnore && r.ignoredBy)
            session_->removeIgnorePattern(mt, *r.ignoredBy);
    });
}


void IQManifestEditor::updateAsCommandLine()
{
    session_->setText(ss(text_->toPlainText()));
    Diagnostics d;
    try
    {
        auto t=session_->updatedText(d);
        if (t==session_->text())
        {
            QMessageBox::information(this, tr("Update"), tr("Nothing to add or mark."));
            return;
        }
        setText(t);
    }
    catch (const std::exception& e)
    {
        QMessageBox::warning(this, tr("Update"), qs(e.what()));
    }
}


void IQManifestEditor::removeAllMarkers()
{
    int n=0;
    modify([&](ManifestText& mt) { n=mt.removeAllMarkers(); });
    if (n==0)
        QMessageBox::information(this, tr("Markers"), tr("There are no NEW/STALE markers."));
}




void IQManifestEditor::featureContextMenu(const QPoint& pos)
{
    const auto* r=currentRow();
    if (!r) return;
    std::string path=r->path;
    QMenu m;

    if (r->status==FeatureRow::Stale)
    {
        m.addAction(tr("Remove line %1").arg(r->line), this, [this, path]() { removeLineOf(path); });
    }
    else
    {
        m.addAction(tr("Edit classification..."), this, [this, path, r]()
        {
            editClassification(path, r->isSwitch ? IQFeatureEntryDialog::AsFeature : IQFeatureEntryDialog::AsValue);
        });
        if (r->isSwitch)
        {
            if (!(r->entry && r->ownEntry && r->entry->values.size()==r->availableValues.size()))
                m.addAction(r->status==FeatureRow::Inherited ? tr("Override: vary all values here")
                                                            : tr("Classify as feature (all values)"),
                            this, [this, path]() { classifyAsFeature(path); });
        }
        else
        {
            m.addAction(tr("Vary as value..."), this, [this, path]()
            {
                editClassification(path, IQFeatureEntryDialog::AsValue);
            });
        }
        m.addAction(tr("Ignore..."), this, [this, path]()
        {
            editClassification(path, IQFeatureEntryDialog::AsIgnore);
        });
        if (r->line>0)
            m.addAction(tr("Remove line %1").arg(r->line), this, [this, path]() { removeLineOf(path); });
    }
    if (r->marked)
    {
        int line=r->line;
        m.addAction(tr("Remove marker (reviewed)"), this, [this, line]()
        {
            modify([line](ManifestText& mt) { mt.removeMarker(line); });
        });
    }
    if (r->entry && r->entry->type==Entry::Feature && session_->effective())
    {
        m.addSeparator();
        m.addAction(tr("Exclude a combination with this feature..."), this, [this, path]()
        {
            Rule pre;
            pre.kind=Rule::Exclude;
            Condition c;
            c.path=path;
            pre.conditions.push_back(c);
            IQRuleDialog dlg(Rule::Exclude, *session_->effective(), &pre, this);
            if (dlg.exec()==QDialog::Accepted)
            {
                auto l=ruleLine(dlg.rule());
                modify([&](ManifestText& mt) { mt.addDirective(l); });
            }
        });
    }
    if (r->line>0)
    {
        m.addSeparator();
        int line=r->line;
        m.addAction(tr("Go to line %1").arg(line), this, [this, line]() { goToLine(line); });
    }
    m.exec(features_->viewport()->mapToGlobal(pos));
}


void IQManifestEditor::ruleContextMenu(const QPoint& pos)
{
    int line=currentRuleLine();
    QMenu m;
    m.addAction(tr("Add exclude..."), this, [this]() { addRule(Rule::Exclude); });
    m.addAction(tr("Add interact..."), this, [this]() { addRule(Rule::Interact); });
    m.addAction(tr("Add regression..."), this, [this]() { addRule(Rule::Regression); });
    if (line>0)
    {
        m.addSeparator();
        m.addAction(tr("Edit..."), this, [this, line]() { editRule(line); });
        m.addAction(tr("Remove"), this, [this, line]() { modify([line](ManifestText& mt) { mt.removeLine(line); }); });
        m.addAction(tr("Go to line %1").arg(line), this, [this, line]() { goToLine(line); });
    }
    m.exec(rules_->viewport()->mapToGlobal(pos));
}


void IQManifestEditor::directiveContextMenu(const QPoint& pos)
{
    int line=currentDirectiveLine();
    if (line<=0) return;
    QMenu m;
    bool any=false;
    for (const auto& f: parameterSetFiles())
    {
        if (f.line!=line || !f.own) continue;
        auto file=f.file;
        auto* a=m.addAction(tr("Open %1 in workbench").arg(qs(file.filename().string())), this,
                            [this, file]() { openInWorkbench(file); });
        a->setEnabled(fs::exists(file));
        any=true;
    }
    if (any) m.addSeparator();
    m.addAction(tr("Edit..."), this, [this, line]() { editDirective(line); });
    m.addAction(tr("Remove"), this, [this, line]() { modify([line](ManifestText& mt) { mt.removeLine(line); }); });
    m.addAction(tr("Go to line %1").arg(line), this, [this, line]() { goToLine(line); });
    m.exec(directives_->viewport()->mapToGlobal(pos));
}


bool IQManifestEditor::excludeCombination(const Assignments& a, const std::string& reason, bool interactive)
{
    if (!session_->effective()) return false;
    Rule pre;
    pre.kind=Rule::Exclude;
    pre.label=reason;
    for (const auto& x: a)
    {
        Condition c;
        c.path=x.first;
        c.values.insert(x.second);
        pre.conditions.push_back(c);
    }
    std::string line;
    if (interactive)
    {
        IQRuleDialog dlg(Rule::Exclude, *session_->effective(), &pre, this);
        dlg.setWindowTitle(tr("Declare as invalid combination: remove the conditions,"
                              " which are not part of it, and give a reason"));
        if (dlg.exec()!=QDialog::Accepted) return false;
        line=ruleLine(dlg.rule());
    }
    else
        line=ruleLine(pre);
    modify([&](ManifestText& mt) { mt.addDirective(line); });
    return true;
}


void IQManifestEditor::addRule(Rule::Kind k)
{
    const auto* em=session_->effective();
    if (!em)
    {
        QMessageBox::information(this, tr("Rule"), tr("The manifest could not be resolved."));
        return;
    }
    IQRuleDialog dlg(k, *em, nullptr, this);
    if (dlg.exec()!=QDialog::Accepted) return;
    auto l=ruleLine(dlg.rule());
    modify([&](ManifestText& mt) { mt.addDirective(l); });
}


void IQManifestEditor::editRule(int line)
{
    const auto* em=session_->effective();
    const auto* m=session_->manifest();
    if (!m) return;
    const Rule* rule=nullptr;
    for (const auto& r: m->rules)
        if (r.loc.line==line) rule=&r;
    if (!rule || !em)
    {
        editDirective(line);
        return;
    }
    IQRuleDialog dlg(rule->kind, *em, rule, this);
    if (dlg.exec()!=QDialog::Accepted) return;
    auto l=ruleLine(dlg.rule());
    modify([&](ManifestText& mt) { mt.replaceDirective(line, l); });
}


void IQManifestEditor::editDirective(int line)
{
    ManifestText mt(session_->text());
    if (line<1 || line>int(mt.lines.size())) return;
    std::string d, c;
    ManifestText::splitComment(mt.lines[line-1], d, c);
    IQDirectiveDialog dlg(tr("Line %1").arg(line), d, session_->file(), QString(), this);
    if (dlg.exec()!=QDialog::Accepted) return;
    auto nd=dlg.directive();
    modify([&](ManifestText& t) { t.replaceDirective(line, nd); });
}


void IQManifestEditor::addDirective(const std::string& templ, const QString& help)
{
    IQDirectiveDialog dlg(tr("Add directive"), templ, session_->file(), help, this);
    if (dlg.exec()!=QDialog::Accepted) return;
    auto d=dlg.directive();
    modify([&](ManifestText& mt) { mt.addDirective(d); });
}


void IQManifestEditor::chooseBase()
{
    auto dir=session_->file().parent_path();
    auto* m=session_->manifest();
    QString start = m && !m->base.empty() ? qs(m->base.string()) : qs(dir.string());
    auto f=QFileDialog::getOpenFileName(this, tr("Base parameter set"), start, tr("Parameter sets (*.ist)"));
    if (f.isEmpty()) return;
    auto line="base     "+quoteIfNeeded(relativeTo(fs::path(ss(f)), dir));
    int existing = m && !m->base.empty() ? m->baseLoc.line : 0;
    modify([&](ManifestText& mt)
    {
        if (existing>0) mt.replaceDirective(existing, line);
        else mt.addDirective(line);
    });
}


void IQManifestEditor::addAlternatives()
{
    auto dir=session_->file().parent_path();
    auto files=QFileDialog::getOpenFileNames(this, tr("Alternatives parameter sets"), qs(dir.string()),
                                             tr("Parameter sets (*.ist)"));
    if (files.isEmpty()) return;
    std::string line="alternatives";
    for (const auto& f: files)
        line+=" "+quoteIfNeeded(relativeTo(fs::path(ss(f)), dir));
    modify([&](ManifestText& mt) { mt.addDirective(line); });
}


std::vector<IQManifestEditor::ParameterSetFile> IQManifestEditor::parameterSetFiles() const
{
    std::vector<ParameterSetFile> r;
    const auto* m=session_->manifest();
    if (!m) return r;
    const auto* em=session_->effective();
    const auto& own=session_->file();

    // base: of the analysis manifest (fragments use the one of the extended analysis)
    if (em && em->analysisManifest && !em->base.empty())
    {
        bool isOwn= em->analysisManifest->file==own;
        r.push_back({tr("base"), em->base, isOwn ? em->analysisManifest->baseLoc.line : 0, isOwn,
                     isOwn ? QString() : qs(em->analysisManifest->file.filename().string())});
    }
    else if (!m->base.empty())
        r.push_back({tr("base"), m->base, m->baseLoc.line, true, QString()});

    // alternatives along the inheritance chain
    const auto& alts = em ? em->alternatives : m->alternatives;
    for (const auto& a: alts)
    {
        bool isOwn= a.loc.file==own;
        r.push_back({tr("alternatives"), a.file, isOwn ? a.loc.line : 0, isOwn,
                     isOwn ? QString() : qs(a.loc.file.filename().string())});
    }

    // references with their own base
    for (const auto& ref: m->references)
        if (!ref.base.empty())
            r.push_back({tr("reference \"%1\"").arg(qs(ref.name)), ref.base, ref.loc.line, true, QString()});
    return r;
}


void IQManifestEditor::fillWorkbenchMenu(QMenu* menu)
{
    menu->clear();
    auto files=parameterSetFiles();
    if (files.empty())
    {
        menu->addAction(tr("(no base or alternatives parameter set)"))->setEnabled(false);
        return;
    }
    std::vector<fs::path> existing;
    for (const auto& f: files)
    {
        QString t=QString("%1: %2").arg(f.role, qs(f.file.filename().string()));
        if (!f.from.isEmpty()) t+=tr("  (from %1)").arg(f.from);
        bool ex=fs::exists(f.file);
        if (!ex) t+=tr("  (missing)");
        auto file=f.file;
        auto* a=menu->addAction(t, this, [this, file]() { openInWorkbench(file); });
        a->setToolTip(qs(f.file.string()));
        a->setEnabled(ex);
        if (ex && std::find(existing.begin(), existing.end(), f.file)==existing.end())
            existing.push_back(f.file);
    }
    if (existing.size()>1)
    {
        menu->addSeparator();
        menu->addAction(tr("Open all (%1 workbench windows)").arg(existing.size()), this, [this, existing]()
        {
            for (const auto& f: existing) openInWorkbench(f);
        });
    }
    menu->setToolTipsVisible(true);
}


void IQManifestEditor::openInWorkbench(const fs::path& f)
{
    if (!fs::exists(f))
    {
        QMessageBox::warning(this, tr("Workbench"), tr("%1 does not exist.").arg(qs(f.string())));
        return;
    }
    QString wb=QDir(QCoreApplication::applicationDirPath()).filePath("workbench");
    if (!QFileInfo(wb).isExecutable()) wb="workbench";
    if (!QProcess::startDetached(wb, {qs(f.string())}, qs(f.parent_path().string())))
        QMessageBox::warning(this, tr("Workbench"), tr("Could not start the workbench."));
}


} // namespace featuremanifest
} // namespace insight
