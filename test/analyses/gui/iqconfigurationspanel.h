#ifndef IQCONFIGURATIONSPANEL_H
#define IQCONFIGURATIONSPANEL_H

#include "manifestsession.h"

#include <QWidget>
#include <QProcess>
#include <QElapsedTimer>
#include <QPointer>

class QLabel;
class QTableWidget;
class QPlainTextEdit;
class QComboBox;
class QSpinBox;
class QLineEdit;
class QCheckBox;
class QPushButton;
class QTimer;

namespace insight {
namespace featuremanifest {


/**
 * test configurations of a manifest ("configs") and their execution ("run")
 */
class IQConfigurationsPanel : public QWidget
{
    Q_OBJECT

public:
    struct Job
    {
        enum State { Idle, Queued, Running, Passed, Skipped, Failed, Stopped };

        Configuration cfg;
        int np = 1;
        State state = Idle;
        QString output;
        QPointer<QProcess> proc;
        QElapsedTimer timer;
        qint64 elapsedMs = -1;
        QString workdir;
        QString ofe;
        QString note; // e.g. "validation gap", "unconfirmed"
    };

private:
    ManifestSession* session_;
    bool outdated_ = true;
    ConfigurationSet cs_;
    std::map<std::string, std::string> onDisk_; // id -> config line
    std::vector<std::string> removedOnDisk_;
    std::map<std::string, Job> jobs_; // by id
    std::vector<std::string> queue_;

    QLabel* info_;
    QPushButton *generate_, *validate_, *accept_, *write_, *run_, *runAll_, *stop_;
    QCheckBox *runSetup_, *runSmoke_, *runReference_;
    QComboBox* ofe_;
    QSpinBox* nJobs_;
    QLineEdit* workRoot_;
    QTableWidget* table_;
    QPlainTextEdit* output_;
    QTimer* tick_;

    QString manifestStem() const;
    QString workdirOf(const std::string& id, const QString& ofe) const;
    /**
     * name of the ctest of a configuration (with the selected OpenFOAM version)
     */
    QString ctestName(const std::string& id) const;
    void updateTestNames();
    void copyTestNames();
    QStringList dirArgs() const;
    std::string currentId() const;
    std::vector<std::string> selectedIds() const;
    void updateRow(int row);
    int rowOf(const std::string& id) const;
    bool prepareRun();
    void enqueue(const std::vector<std::string>& ids);
    void schedule();
    void start(Job& j);
    void finished(const std::string& id, int exitCode, QProcess::ExitStatus st);
    void showOutput();
    void contextMenu(const QPoint& p);
    void openParametersInWorkbench(const Configuration& c);
    const Configuration* configuration(const std::string& id) const;
    /**
     * the constraint of a learned negative configuration (null otherwise)
     */
    const LearnedConstraint* learnedOf(const Configuration& c) const;

public:
    IQConfigurationsPanel(ManifestSession* session, QWidget* parent=nullptr);
    ~IQConfigurationsPanel();

    /**
     * the manifest changed: the configurations are regenerated when the
     * panel is shown (or now, if it is visible)
     */
    void setOutdated();
    void regenerate();
    /**
     * regenerate with the input data validation of the analysis
     * (learns the rejected combinations)
     */
    void validateInputData();
    void acceptConstraints();
    bool writeConfigs();
    bool isRunning() const;
    void stopAll();

    const ConfigurationSet& configurations() const { return cs_; }

    /**
     * runs the given configurations and returns when they are finished
     * (used by the self test); returns the ids, which did not pass or skip
     */
    std::vector<std::string> runAndWait(const std::vector<std::string>& ids, int timeoutSeconds);

    static QString stateName(Job::State s);

Q_SIGNALS:
    void filesWritten();
    void saveRequested(bool* ok);
    /**
     * the user declares the combination of a configuration as invalid:
     * an exclude rule is to be added to the manifest (the editor opens the
     * rule dialog with these assignments)
     */
    void excludeRequested(const insight::featuremanifest::Assignments& assignments, const QString& reason);

protected:
    void showEvent(QShowEvent* e) override;
};


} // namespace featuremanifest
} // namespace insight

#endif // IQCONFIGURATIONSPANEL_H
