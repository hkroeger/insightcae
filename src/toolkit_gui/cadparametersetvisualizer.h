#ifndef PARAMETERSETVISUALIZER_H
#define PARAMETERSETVISUALIZER_H

#include "base/cppextensions.h"
#include "base/factory.h"
#include "toolkit_gui_export.h"


#include <QObject>
#include <QThread>
#include <QIcon>
#include <QTimer>
#include <QColor>

// the GUI-independent visualizer base classes
// (ParameterSetVisualizer, AnalysisVisualizer, newVisualizer, ...)
#include "parametersetvisualizer.h"

#include "boost/atomic.hpp"
#include "iqiscadmodelgenerator.h"
#include "iqiscadmodelrebuilder.h"

#include "AIS_DisplayMode.hxx"


class IQCADItemModel;
class IQParameterSetModel;
class IQCADModel3DViewer;

namespace insight
{


arma::mat vec3(const QColor& s);


struct GUIAction
{
    QIcon icon;
    QString label, tooltip;
    std::function<void(void)> action;
};
typedef std::vector<GUIAction> GUIActionList;




/**
 * @brief The CADParameterSetVisualizerGenerator class
 * Qt interface of a visualization computation:
 * the entities are emitted as signals (IQISCADModelGenerator).
 */
class TOOLKIT_GUI_EXPORT CADParameterSetVisualizerGenerator
    : public IQISCADModelGenerator
{

    Q_OBJECT

protected:
    boost::filesystem::path workDir_;
    ProgressDisplayer& progress_;

public:
    CADParameterSetVisualizerGenerator(
        QObject* parent,
        const boost::filesystem::path& workDir,
        ProgressDisplayer& progress
        );

    /**
     * @brief launch
     * starts the visualization computation immediately.
     * Must be called from the GUI thread and only once per object.
     * @param model
     * the model, into which the visualization entities are inserted.
     * If null, the caller has to connect to the created* signals.
     */
    virtual void launch(IQCADItemModel *model) =0;

    /**
     * @brief stopVisualizationComputation
     * request cancellation of a running computation and return immediately.
     * All output of the cancelled computation is discarded.
     * computationThreadEnded() is emitted, once the background thread has actually ended.
     */
    virtual void stopVisualizationComputation() =0;

    /**
     * @brief stopAndWait
     * cancel and block until the background thread has ended.
     * Intended for use in destructors of owning objects.
     */
    virtual void stopAndWait() =0;

    /**
     * @brief isComputationRunning
     * true between launch and the end of the background thread
     */
    virtual bool isComputationRunning() const =0;

    virtual bool isFinished() const =0;

    /**
     * @brief cancelAndDeleteLater
     * cancel without blocking and delete this object, once the background thread has ended
     */
    void cancelAndDeleteLater();


Q_SIGNALS:
    void visualizationCalculationFinished(bool success);
    void updateSupplementedInputData(insight::supplementedInputDataBasePtr sid);
    void visualizationComputationError(std::exception_ptr ex);

    /**
     * @brief inputDataIssuesChanged
     * emitted once at the end of a (not cancelled) computation:
     * all warnings and errors, which occurred while processing the input data
     * (and warnings of the visualization itself).
     */
    void inputDataIssuesChanged(insight::InputDataIssueList issues);

    /**
     * @brief computationThreadEnded
     * emitted in any case (success, error, cancellation),
     * when the background computation has ended
     */
    void computationThreadEnded();
};




/**
 * @brief The IQParameterSetVisualizer class
 * Qt adapter of a (GUI-independent) ParameterSetVisualizer:
 * receives its output in the background thread and emits it as signals.
 */
class TOOLKIT_GUI_EXPORT IQParameterSetVisualizer
    : public CADParameterSetVisualizerGenerator,
      public VisualizationReceiver
{
    Q_OBJECT

    std::unique_ptr<ParameterSetVisualizer> viz_;

    /**
     * @brief rb_
     * lives in the GUI thread. Receives the created entities through queued connections.
     * Is deleted on cancellation, which also drops all pending (stale) entities.
     */
    std::unique_ptr<IQISCADModelRebuilder> rb_;

    void onComputationThreadEnded();

public:
    /**
     * @param viz
     * the visualizer (ownership is taken)
     */
    IQParameterSetVisualizer(
        QObject* parent,
        std::unique_ptr<ParameterSetVisualizer>&& viz );

    /**
     * Owners should have stopped the computation before (cancelAndDeleteLater or stopAndWait).
     * If the thread is still running here, it is joined as a last resort.
     */
    ~IQParameterSetVisualizer();

    ParameterSetVisualizer& visualizer() const;

    void launch(IQCADItemModel *model) override;
    bool isFinished() const override;
    bool isComputationRunning() const override;
    void stopVisualizationComputation() override;
    void stopAndWait() override;

    // VisualizationReceiver (called from the background thread)
    void addPoint(
        const std::string& name,
        const arma::mat& p,
        bool initialVisibility ) override;
    void addDatum(
        const std::string& name,
        insight::cad::DatumPtr dat,
        bool initialVisibility ) override;
    void addFeature(
        const std::string& name,
        insight::cad::FeaturePtr feat,
        const insight::cad::FeatureVisualizationStyle& fvs ) override;
    void addDataset(
        const std::string& name,
        vtkSmartPointer<vtkDataObject> ds ) override;
    void addEvaluation(
        const std::string& name,
        insight::cad::PostprocActionPtr ppa,
        bool visible ) override;
    void supplementedInputDataUpdated(
        insight::supplementedInputDataBasePtr sid ) override;
    void computationFinished(
        const InputDataIssueList& issues,
        std::exception_ptr error ) override;
    void computationEnded() override;
};




/**
 * @brief The CADParameterSetModelVisualizer class
 * registry of the visualizer related functions per analysis
 * or OpenFOAM case element type.
 * The visualizer factories and default camera states are GUI-independent
 * (forwarded to ParameterSetVisualizer), the others are Qt specific.
 *
 * Visualizers derive from ParameterSetVisualizer (or AnalysisVisualizer).
 */
class TOOLKIT_GUI_EXPORT CADParameterSetModelVisualizer
{
public:

  typedef ParameterSetVisualizer::VisualizerFunctions VisualizerFunctions;

  static VisualizerFunctions& visualizerForAnalysis()
  { return ParameterSetVisualizer::visualizerForAnalysis(); }

  static VisualizerFunctions& visualizerForOpenFOAMCaseElement()
  { return ParameterSetVisualizer::visualizerForOpenFOAMCaseElement(); }


  typedef ParameterSetVisualizer::DefaultCameraStateFunctions DefaultCameraStateFunctions;

  static DefaultCameraStateFunctions& defaultCameraStateForAnalysis()
  { return ParameterSetVisualizer::defaultCameraStateForAnalysis(); }

  static DefaultCameraStateFunctions& defaultCameraStateForOpenFOAMCaseElement()
  { return ParameterSetVisualizer::defaultCameraStateForOpenFOAMCaseElement(); }


  typedef
      insight::StaticFunctionTable<
          QIcon
          >
          IconFunctions;

  declareStaticFunctionTableAccessFunction2(
      IconFunctions, iconForAnalysis);

  declareStaticFunctionTableAccessFunction2(
      IconFunctions, iconForOpenFOAMCaseElement);


  /**
   * actions, which are offered for a parameter in the parameter editor.
   * Arguments: path of the selected parameter, parent object,
   * the 3D viewer (may be null), the parameter set model under edit.
   */
  typedef insight::StaticFunctionTable<
      GUIActionList,
      const std::string&,
      QObject *,
      IQCADModel3DViewer *,
      IQParameterSetModel *
      > CreateGUIActionsFunctions;

  declareStaticFunctionTableAccessFunction2(
      CreateGUIActionsFunctions, createGUIActionsForAnalysis);

  declareStaticFunctionTableAccessFunction2(
      CreateGUIActionsFunctions, createGUIActionsForOpenFOAMCaseElement);


  /**
   * wizards, which provide an organized view on a subset of the analysis parameters.
   * Arguments: the parameter set model under edit and the 3D viewer (may be null).
   * See IQParameterSetWizard for a base class.
   */
  declareStaticFunctionTable2(
      GUIWizardFunctions, createGUIWizardForAnalysis,
      QWidget*,
      IQParameterSetModel *,
      IQCADModel3DViewer * );


  /**
   * @brief createVisualizer
   * create a Qt visualizer for the parameter set model using the given factory
   * @return
   * null, if no factory function is given or it returns no visualizer
   */
  static IQParameterSetVisualizer* createVisualizer(
      VisualizerFunctions::Function factory,
      QObject* parent,
      IQParameterSetModel* model,
      const boost::filesystem::path& workDir,
      ProgressDisplayer& progress );
};




class TOOLKIT_GUI_EXPORT MultiCADParameterSetVisualizer
: public CADParameterSetVisualizerGenerator
{
public:
    struct IndividualVisualizer {
        IQParameterSetModel* parameterSource;
        CADParameterSetModelVisualizer::VisualizerFunctions::Function vizLookup; // individual visualizer dynamicLookup
    };
    typedef std::map<
        QObject*, // source
        IndividualVisualizer
        > SubVisualizerList;

private:
  Q_OBJECT

  SubVisualizerList visualizers_;
  mutable
      std::map<QObject*, std::pair<IQParameterSetVisualizer*,bool> >
      finishedVisualizers_;

  std::unique_ptr<IQISCADModelRebuilder> rb_;
  QList<IQParameterSetVisualizer*> subVisualizers_;
  bool launched_, cancelled_, threadsEnded_;

  void allFinished(bool success);

public:
  MultiCADParameterSetVisualizer(
      QObject* parent,
      const SubVisualizerList& visualizers,
      const boost::filesystem::path& workDir,
      ProgressDisplayer& progress );

  ~MultiCADParameterSetVisualizer();

  void launch(IQCADItemModel *model) override;
  bool isFinished() const override;
  bool isComputationRunning() const override;
  void stopVisualizationComputation() override;
  void stopAndWait() override;

public Q_SLOTS:
  void onSubVisualizationCalculationFinished(QObject* source, bool success);
  void onSubComputationThreadEnded();

};


}

#endif // PARAMETERSETVISUALIZER_H
