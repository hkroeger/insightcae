#ifndef IQFEATUREMANIFESTWINDOW_H
#define IQFEATUREMANIFESTWINDOW_H

#include "manifestsession.h"

#include <QMainWindow>

class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QDockWidget;

namespace insight {
namespace featuremanifest {

class IQManifestEditor;


class IQFeatureManifestWindow : public QMainWindow
{
    Q_OBJECT

    ManifestContext& ctx_;
    QTabWidget* tabs_;
    QTreeWidget* repoTree_;
    QTreeWidget* checkList_;
    QLabel* checkInfo_;
    QDockWidget *repoDock_, *checkDock_;
    std::map<std::string, int> fileSeverity_; // file -> worst severity of the last check
    bool checked_ = false;

    void buildRepositoryTree();
    void repositoryContextMenu(const QPoint& p);
    void repositoryActivated(QTreeWidgetItem* it);
    void checkItemActivated(QTreeWidgetItem* it);
    void updateTabTitle(IQManifestEditor* ed);

    boost::filesystem::path notYetCoveredFile(const std::string& module) const;
    void addNotYetCovered(const std::string& module, const std::string& analysis);
    void addAllNotYetCovered(const std::string& module);
    void changeNotYetCovered(const boost::filesystem::path& file, int line, bool remove);

public:
    IQFeatureManifestWindow(ManifestContext& ctx);

    IQManifestEditor* openManifest(const boost::filesystem::path& file, int line=0);
    IQManifestEditor* editor(int i) const;
    int editorCount() const;

    /**
     * reload the manifests from disk and reanalyze the open editors
     * (after files were written)
     */
    void reloadRepository();
    void checkAll();
    void newManifest(const std::string& analysis=std::string());

protected:
    void closeEvent(QCloseEvent* e) override;
};


} // namespace featuremanifest
} // namespace insight

#endif // IQFEATUREMANIFESTWINDOW_H
