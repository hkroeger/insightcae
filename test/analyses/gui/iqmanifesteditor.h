#ifndef IQMANIFESTEDITOR_H
#define IQMANIFESTEDITOR_H

#include "manifestsession.h"
#include "iqmanifestdialogs.h"

#include <QWidget>
#include <QSyntaxHighlighter>
#include <QRegularExpression>

class QTreeWidget;
class QTreeWidgetItem;
class QPlainTextEdit;
class QLineEdit;
class QComboBox;
class QTabWidget;
class QTimer;
class QLabel;
class QToolBar;
class QMenu;

namespace insight {
namespace featuremanifest {

class IQConfigurationsPanel;


class IQManifestHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT

    struct Rule
    {
        QRegularExpression re;
        QTextCharFormat fmt;
    };
    std::vector<Rule> rules_;
    QTextCharFormat comment_, marker_;

public:
    IQManifestHighlighter(QTextDocument* doc);

protected:
    void highlightBlock(const QString& text) override;
};




/**
 * editor of one manifest: feature table, rules and other directives,
 * text, diagnostics, configurations and runs
 */
class IQManifestEditor : public QWidget
{
    Q_OBJECT

    std::unique_ptr<ManifestSession> session_;

    QToolBar* toolbar_;
    QLabel* header_;
    QLineEdit* filter_;
    QComboBox* show_;
    QTreeWidget* features_;
    QTreeWidget* rules_;
    QTreeWidget* directives_;
    QPlainTextEdit* text_;
    QTreeWidget* diagnostics_;
    QTabWidget* bottom_;
    IQConfigurationsPanel* configs_;
    QTimer* analyzeTimer_;
    bool settingText_ = false;

    void buildFeatureTree();
    void applyFilter();
    void buildDirectiveLists();
    void buildDiagnostics();
    void updateTitle();

    const FeatureRow* currentRow() const;
    int currentRuleLine() const;
    int currentDirectiveLine() const;

    void featureContextMenu(const QPoint& p);
    void ruleContextMenu(const QPoint& p);
    void directiveContextMenu(const QPoint& p);
    void diagnosticActivated(QTreeWidgetItem* it);

    void editRule(int line);
    void addRule(Rule::Kind k);
    void editDirective(int line);
    void addDirective(const std::string& templ, const QString& help);
    void chooseBase();
    void addAlternatives();
    void openInWorkbench(const boost::filesystem::path& f);


public:
    IQManifestEditor(ManifestContext& ctx, const boost::filesystem::path& file, QWidget* parent=nullptr);
    ~IQManifestEditor();

    ManifestSession& session() { return *session_; }
    IQConfigurationsPanel* configurationsPanel() { return configs_; }
    QString title() const;

    /**
     * replace the text by the result of an edit (undoable) and analyze it
     */
    void modify(const std::function<void(ManifestText&)>& f);
    void setText(const std::string& t);

    void analyzeNow();
    bool save();
    void revert();
    bool maybeSave();
    void goToLine(int line);
    void showConfigurations();

    struct ParameterSetFile
    {
        QString role;                  // base, alternatives, reference "<name>"
        boost::filesystem::path file;  // absolute
        int line = 0;                  // line in this manifest (0: inherited)
        bool own = true;
        QString from;                  // manifest, which lists it, if not this one
    };
    /**
     * the parameter sets used by the configurations of this manifest
     */
    std::vector<ParameterSetFile> parameterSetFiles() const;
    void fillWorkbenchMenu(QMenu* menu);

    // curation actions (also used by the self test)
    void editClassification(const std::string& path, IQFeatureEntryDialog::Mode mode);
    void classifyAsFeature(const std::string& path);
    void classifyAllUnclassified();
    void removeLineOf(const std::string& path);
    void updateAsCommandLine();
    void removeAllMarkers();
    /**
     * adds an exclude rule for (a subset of) the assignments;
     * interactive: the rule dialog is shown for the selection of the conditions
     */
    bool excludeCombination(const Assignments& a, const std::string& reason, bool interactive=true);

Q_SIGNALS:
    void titleChanged();
    void saved(const boost::filesystem::path& file);
    void filesWritten();
};


} // namespace featuremanifest
} // namespace insight

#endif // IQMANIFESTEDITOR_H
