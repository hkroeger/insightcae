/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering 
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */

#ifndef ANALYSISFORM_H
#define ANALYSISFORM_H

#ifndef Q_MOC_RUN
#include "base/analysis.h"
#include "base/resultset.h"

#include "parametereditorwidget.h"
#endif

#include <QMdiSubWindow>
#include <QThread>
#include <QMetaType>
#include <QTreeWidget>
#include <QPushButton>
#include <QToolButton>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPointer>
#include <QTableView>
#include <QDialog>
#include <QListWidget>
#include <QStringList>


#include "base/progressdisplayer/combinedprogressdisplayer.h"
#include "workbenchwindow.h"
#include "iqgraphprogressdisplayer.h"
#include "iqsimulationtimedisplay.h"

#include "iqdebugstream.h"
#include "logviewerwidget.h"
#include "remotedirselector.h"

#include "localrun.h"
#ifdef HAVE_WT
#include "remoterun.h"
#endif

#include "iqresultsetmodel.h"
#include "qactionprogressdisplayerwidget.h"


#include "iqsupplementedinputdatamodel.h"
#include "iqtrafficlight.h"
#include "iqremoteparaviewdialog.h"
#include "iqparaviewdialog.h"
#include "iqexecutionworkspace.h"
#include "iqresultsetfiltermodel.h"
#include "iqresultsetdisplayerwidget.h"
#include "editorwithsavablestate.h"


#include <set>

#ifdef WIN32
#define WSL_DEFAULT
#endif

namespace Ui
{
class AnalysisForm;
}


namespace insight
{
class TaskSpoolerInterface;
class SolverOutputAnalyzer;
}






class AnalysisForm
: public QWidget, //QMdiSubWindow,
  public IQExecutionWorkspace,
  public AutosavableEditor
{
  Q_OBJECT

  friend class WorkbenchAction;
  friend class LocalRun;
  friend class RemoteRun;
  friend class WSLRun;
  friend class IQCaseDirectoryState;
  friend class IQWorkbenchRemoteExecutionState;

protected:

  // ====================================================================================
  // ======== Analysis-related members

  std::string analysisName_;
  bool isOpenFOAMAnalysis_;
  insight::supplementedInputDataBasePtr sid_;


  IQResultSetDisplayerWidget* resultsViewer_;

  /**
   * the parameter file, under which the reference results
   * for comparison are stored in the settings (empty: not stored yet)
   */
  boost::filesystem::path referenceResultsSettingsFile_;

  static QString referenceResultsSettingsGroup(const boost::filesystem::path& istFile);

  /**
   * write the reference results list into the settings
   * (under referenceResultsSettingsFile_)
   */
  void storeReferenceResults() const;

  /**
   * read the reference results list for the given parameter file from the settings
   * @return false, if there is no entry for that file
   */
  bool restoreReferenceResults(const boost::filesystem::path& istFile);
  IQSupplementedInputDataModel supplementedInputDataModel_;
  
  // ====================================================================================
  // ======== GUI widgets
  IQParameterSetModel *psmodel_;
  ParameterEditorWidget *peditor_;
  QTableView *sidtab_;
  IQDebugStream *cout_log_, *cerr_log_;
  LogViewerWidget *log_;

  QProgressBar* progressbar_;

  // ====================================================================================
  // ======== indication of warnings and errors

  IQTrafficLight* trafficLight_ = nullptr;
  QToolButton* btnReview_ = nullptr;
  QPointer<QAction> act_run_;

  /**
   * @brief inputDataPending_
   * true, while the input data is (re-)computed after a parameter change
   */
  bool inputDataPending_ = true;

  /**
   * @brief inputDataIssues_
   * warnings and errors of the input data computed from the current parameters
   */
  insight::InputDataIssueList inputDataIssues_;

  /**
   * @brief otherIssues_
   * warnings, which occurred outside of the input data processing (e.g. during runs)
   */
  insight::InputDataIssueList otherIssues_;

  QPointer<QDialog> issueDialog_;
  QListWidget* issueListWidget_ = nullptr;
  int warningCallbackId_ = -1;

  bool inputDataHasErrors() const;
  insight::InputDataIssueList allIssues() const;

  /**
   * @brief updateIssueIndication
   * update traffic light, review button, issue dialog and run availability
   */
  void updateIssueIndication();

  /**
   * @brief updateRunAvailability
   * run is possible, if no action is running and the input data has no errors
   */
  void updateRunAvailability();

  /**
   * @brief updateRemoteActionAvailability
   * enable the remote action buttons (connect/disconnect, up, down, remove),
   * if they can be used in the current state
   * @param rs
   * the remote execution state to consider (nullptr: no remote location)
   */
  void updateRemoteActionAvailability(const IQRemoteExecutionState* rs);
  void updateRemoteActionAvailability();

  /**
   * @brief setCurrentWorkbenchAction
   * set the running action and update the GUI accordingly
   */
  void setCurrentWorkbenchAction(WorkbenchAction* a);

  IQGraphProgressDisplayer *graphProgress_;
  IQSimulationTimeDisplay *simulationTime_;
  insight::IQActionProgressDisplayManager* actionProgress_;
  insight::CombinedProgressDisplayer progressDisplayer_;

  // ====================================================================================
  // ======== control elements
  QPushButton *save_log_btn_, *send_log_btn_, *clear_log_btn_, *auto_scroll_down_btn_;

  QPointer<QAction> act_save_, act_pack_, act_only_modified_;

  /**
   * @brief pack_parameterset_
   * store preference for pack/not packing the parameter set during saving
   */
  bool pack_parameterset_;

  /**
   * @brief save_only_modified_
   * store preference for writing only parameters,
   * which differ from their default values
   */
  bool save_only_modified_;

  std::set<insight::JobPtr> externalProcesses_;

  // ====================================================================================
  // ======== current action objects

  QScopedPointer<WorkbenchAction> currentWorkbenchAction_;

  /**
   * @brief waitingForInputPreprocessing_
   * a local run was requested but waits for the visualizer
   * to finish computing the supplemented input data of the current parameters
   */
  bool waitingForInputPreprocessing_ = false;

  /**
   * @brief autosaveMaxWaitInterval
   * maximum time between first modification trigger and autosave
   */
  const int autosaveMaxWaitInterval=30000;

  /**
   * @brief autosaveMinInterval
   * minimum wait time between autosavings (defining maximum autosave frequency)
   */
  const int autosaveMinInterval=5000;

  mutable QTimer autosaveMinIntervalTimer_, autosaveLastWriteTimer_;



  void cleanFinishedExternalProcesses();

  void connectLocalActions();
  void connectRemoteActions();

  void updateSaveMenuLabel();

  bool checkAnalysisExecutionPreconditions();


  // ================================================================================
  // ================================================================================
  // ===== Status queries

  inline bool isRunningLocally() const
  {
    if (currentWorkbenchAction_)
      return (dynamic_cast<LocalRun*>(currentWorkbenchAction_.get()) != nullptr);
    return false;
  }

  inline bool isRunningRemotely() const
  {
#ifdef HAVE_WT
    if (currentWorkbenchAction_)
      return (dynamic_cast<RemoteRun*>(currentWorkbenchAction_.get()) != nullptr);
#endif
    return false;
  }

  inline bool isRunning() const
  {
    return isRunningLocally() || isRunningRemotely();
  }

  void downloadFromRemote( std::function<void()> completionCallback = [](){} );


public:
  AnalysisForm(
      QWidget* parent,
      insight::IQActionProgressDisplayManager* actionProgress,
      const std::string& analysisName,
      bool logToConsole=false
      );
  ~AnalysisForm();
  
  const insight::ParameterSet& parameters() const;
  
  // ================================================================================
  // ================================================================================
  // ===== general logic

  WidgetWithDynamicMenuEntries* createMenus(WorkbenchMainWindow* mw);
  void updateWindowTitle();

//  void insertMenu(QMenuBar* mainMenu) override;
//  void removeMenu() override;


  // ================================================================================
  // ================================================================================
  // ===== Remote run logic


  void startRemoteRun();

  /**
   * @brief launchRemoteServerIfRequired
   * if the remote server is not connected, not running and can be created:
   * launch it, displaying the output of the launch command.
   * @return
   * false, if the launch failed (the error was displayed)
   */
  bool launchRemoteServerIfRequired();
//  void disconnectFromRemoteRun();

  // ================================================================================
  // ================================================================================
  // ===== Local run logic

  void startLocalRun();

  bool isOpenFOAMAnalysis() const;
  insight::OperatingSystemSet compatibleOperatingSystems() const;

  /**
   * settings key for the splitter state of the parameter editor.
   * Differs, since the layout depends on the presence of a visualizer and a wizard.
   */
  QString parameterEditorStateKey() const;

  void onEditReferenceResults();

  void saveState(
      rapidxml::xml_document<>& doc,
      rapidxml::xml_node<>& rootNode,
      const boost::filesystem::path& parentPath ) const override;

  void restoreState(
      const rapidxml::xml_node<>& rootNode,
      const boost::filesystem::path& parentPath ) override;

  void scheduleAutosave() const override;

  void loadParameters(
      boost::optional<boost::filesystem::path> fn =
        boost::optional<boost::filesystem::path>() );

  bool checkForSaveIfModified();

protected:
  void	closeEvent ( QCloseEvent * event ) override;

private Q_SLOTS:
  void onSaveParameters();
  void onSaveParametersAs();
  void onLoadParameters();
  void onMergeParameters();

  void onRunAnalysis();
  void onKillAnalysis();

  // ================================================================================
  // ================================================================================
  // ===== error handling
  void onResultReady();
  void onAnalysisError(std::exception_ptr e);
  void onAnalysisCancelled();

  void onStartPV();
  void onStartPVLocal();
  void onStartPVRemote();

  void onCleanOFC();
  void onReviewIssues();

  void clearOtherIssues();
  void onInputDataPending();
  void onInputDataIssuesChanged(insight::InputDataIssueList issues);
  void onWnow();
  void onWnowAndStop();
  void onShell();

  void upload();
  void download();
  void resumeRemoteRun();

  void onShowParameterXML();

  void onUpdateSupplementedInputData(insight::supplementedInputDataBasePtr sid);


Q_SIGNALS:
  void update();
  void statusMessage(const QString& message, int timeout=0);
  
private:

  QString lastWorkingDirectory_ = "", lastRemoteDirectory_ = "";
  Ui::AnalysisForm* ui;

};

#endif // ANALYSISFORM_H
