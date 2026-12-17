#include <QDebug>
#include <exception>

#include "cadparametersetvisualizer.h"
#include "base/exception.h"
#include "base/exceptionhandling.h"
#include "qmodeltree.h"

#include "iqiscadmodelrebuilder.h"
#include "iqcaditemmodel.h"
#include "iqparametersetmodel.h"


namespace insight
{


arma::mat vec3(const QColor &c)
{
    return vec3(c.redF(), c.greenF(), c.blueF());
}




CADParameterSetVisualizerGenerator::CADParameterSetVisualizerGenerator(
    QObject *parent, const boost::filesystem::path &workDir, ProgressDisplayer &progress)
    : IQISCADModelGenerator(parent),
    workDir_(workDir), progress_(progress)
{}


void CADParameterSetVisualizerGenerator::cancelAndDeleteLater()
{
    stopVisualizationComputation();

    // connect before checking: the thread might end in between.
    // Calling deleteLater more than once is safe.
    connect(this, &CADParameterSetVisualizerGenerator::computationThreadEnded,
            this, &QObject::deleteLater );

    if (!isComputationRunning())
    {
        deleteLater();
    }
}




IQParameterSetVisualizer::IQParameterSetVisualizer(
    QObject* parent,
    std::unique_ptr<ParameterSetVisualizer>&& viz )
    : CADParameterSetVisualizerGenerator(
          parent, viz->workDir(), viz->progress() ),
    viz_(std::move(viz))
{}


IQParameterSetVisualizer::~IQParameterSetVisualizer()
{
    if (viz_->isComputationRunning())
    {
        std::cerr
            << "Warning: visualizer deleted while background computation was still running. "
               "Owner should call cancelAndDeleteLater() or stopAndWait() before deletion."
            << std::endl;
    }
    // the thread calls this object (receiver): stop it, before this object is gone
    viz_->stopAndWait();
}


ParameterSetVisualizer& IQParameterSetVisualizer::visualizer() const
{
    return *viz_;
}


void IQParameterSetVisualizer::launch(IQCADItemModel *model)
{
    if (model && !viz_->isCancelled())
    {
        // created in GUI thread: the created* signals get queued into the GUI thread
        rb_=std::make_unique<IQISCADModelRebuilder>(
            model, QList<IQISCADModelGenerator*>{this});
    }
    // else connections to model will set up by caller

    viz_->launch(*this);
}


bool IQParameterSetVisualizer::isFinished() const
{
    return viz_->isFinished();
}


bool IQParameterSetVisualizer::isComputationRunning() const
{
    return viz_->isComputationRunning();
}


void IQParameterSetVisualizer::stopVisualizationComputation()
{
    viz_->stopVisualizationComputation();

    if (rb_)
    {
        // discard all entities of this computation,
        // including those, which are already queued
        rb_->abandon();
        rb_.reset();
    }
}


void IQParameterSetVisualizer::stopAndWait()
{
    stopVisualizationComputation();
    viz_->stopAndWait();
}


void IQParameterSetVisualizer::onComputationThreadEnded()
{
    // executed in GUI thread, after all entities emitted by the thread have been
    // delivered to the rebuilder (queued events are processed in order)
    viz_->joinEndedThread();

    if (rb_)
    {
        if (viz_->isCancelled()) rb_->abandon();
        rb_.reset(); // removes symbols, which were not recreated
    }

    Q_EMIT computationThreadEnded();
}


void IQParameterSetVisualizer::addPoint(
    const std::string& name,
    const arma::mat& p,
    bool initialVisibility )
{
    Q_EMIT createdVariable(
        QString::fromStdString(name),
        cad::matconst(p),
        cad::Point,
        initialVisibility );
}


void IQParameterSetVisualizer::addDatum(
    const std::string& name,
    insight::cad::DatumPtr dat,
    bool initialVisibility )
{
    Q_EMIT createdDatum(QString::fromStdString(name), dat, initialVisibility);
}


void IQParameterSetVisualizer::addFeature(
    const std::string& name,
    insight::cad::FeaturePtr feat,
    const insight::cad::FeatureVisualizationStyle& fvs )
{
    Q_EMIT createdFeature( QString::fromStdString(name), feat, true, fvs );
}


void IQParameterSetVisualizer::addDataset(
    const std::string& name,
    vtkSmartPointer<vtkDataObject> ds )
{
    Q_EMIT createdDataset( QString::fromStdString(name), ds, true );
}


void IQParameterSetVisualizer::addEvaluation(
    const std::string& name,
    insight::cad::PostprocActionPtr ppa,
    bool visible )
{
    Q_EMIT createdEvaluation( QString::fromStdString(name), ppa, visible );
}


void IQParameterSetVisualizer::supplementedInputDataUpdated(
    insight::supplementedInputDataBasePtr sid )
{
    Q_EMIT updateSupplementedInputData( sid );
}


void IQParameterSetVisualizer::computationFinished(
    const InputDataIssueList& issues,
    std::exception_ptr error )
{
    Q_EMIT inputDataIssuesChanged(issues);
    if (error)
        Q_EMIT visualizationComputationError(error);
    else
        Q_EMIT visualizationCalculationFinished(true);
}


void IQParameterSetVisualizer::computationEnded()
{
    // always asynchronous (also, if cancelled before launch),
    // after the queued entities
    QMetaObject::invokeMethod(
        this,
        [this]() { onComputationThreadEnded(); },
        Qt::QueuedConnection );
}




defineStaticFunctionTableAccessFunction2(
    "analysis icons",
    CADParameterSetModelVisualizer, IconFunctions,
    iconForAnalysis);

defineStaticFunctionTableAccessFunction2(
    "OpenFOAM case element icons",
    CADParameterSetModelVisualizer, IconFunctions,
    iconForOpenFOAMCaseElement);

defineStaticFunctionTableAccessFunction2(
    "analysis GUI actions",
    CADParameterSetModelVisualizer, CreateGUIActionsFunctions,
    createGUIActionsForAnalysis);

defineStaticFunctionTableAccessFunction2(
    "OpenFOAM case element GUI actions",
    CADParameterSetModelVisualizer, CreateGUIActionsFunctions,
    createGUIActionsForOpenFOAMCaseElement);

defineStaticFunctionTable2(
    "wizards for analysis",
    CADParameterSetModelVisualizer, GUIWizardFunctions,
    createGUIWizardForAnalysis );




IQParameterSetVisualizer* CADParameterSetModelVisualizer::createVisualizer(
    VisualizerFunctions::Function factory,
    QObject* parent,
    IQParameterSetModel* model,
    const boost::filesystem::path& workDir,
    ProgressDisplayer& progress )
{
    if (!factory || !model)
        return nullptr;

    std::unique_ptr<ParameterSetVisualizer> viz(
        factory(model->parameterSession(), workDir, progress) );
    if (!viz)
        return nullptr;

    return new IQParameterSetVisualizer(parent, std::move(viz));
}




void MultiCADParameterSetVisualizer::allFinished(bool sucess)
{
    rb_.reset();
    Q_EMIT visualizationCalculationFinished(sucess);
}

MultiCADParameterSetVisualizer::MultiCADParameterSetVisualizer(
    QObject* parent,
    const SubVisualizerList& visualizers,
    const boost::filesystem::path& workDir,
    ProgressDisplayer& progress )
 : CADParameterSetVisualizerGenerator(parent, workDir, progress),
    visualizers_(visualizers),
    launched_(false), cancelled_(false), threadsEnded_(false)
{}


MultiCADParameterSetVisualizer::~MultiCADParameterSetVisualizer()
{
    // sub visualizers are children and still intact here
    stopAndWait();
}


void MultiCADParameterSetVisualizer::launch(IQCADItemModel *model)
{
    insight::assertion(
        !launched_,
        "internal error: a visualizer can only be launched once" );
    launched_=true;

    finishedVisualizers_.clear();

    QList<IQISCADModelGenerator*> gens;

    if (!cancelled_)
    {
        for (auto& v: visualizers_)
        {
            auto src=v.first;

            auto vis = CADParameterSetModelVisualizer::createVisualizer(
                v.second.vizLookup,
                this,
                v.second.parameterSource,
                workDir_, progress_ );
            if (!vis)
                continue;

            gens.append(vis);
            subVisualizers_.append(vis);

            connect(
                vis,
                &CADParameterSetVisualizerGenerator::visualizationCalculationFinished,
                this,
                [this,src](bool success)
                { onSubVisualizationCalculationFinished(src, success); }
                );


            connect(
                vis,
                &CADParameterSetVisualizerGenerator::visualizationComputationError,
                this,
                [this,src](std::exception_ptr ex)
                {
                    if (!cancelled_)
                    {
                        Q_EMIT visualizationComputationError(ex);
                        onSubVisualizationCalculationFinished(src, false);
                    }
                }
                );

            connect(
                vis,
                &CADParameterSetVisualizerGenerator::computationThreadEnded,
                this,
                &MultiCADParameterSetVisualizer::onSubComputationThreadEnded );

            connect(vis, QOverload<const QString&,insight::cad::ScalarPtr>::of(&IQISCADModelGenerator::createdVariable),
                    this, QOverload<const QString&,insight::cad::ScalarPtr>::of(&IQISCADModelGenerator::createdVariable) );
            connect(vis, QOverload<const QString&,insight::cad::VectorPtr,insight::cad::VectorVariableType,bool>::of(&IQISCADModelGenerator::createdVariable),
                    this, QOverload<const QString&,insight::cad::VectorPtr,insight::cad::VectorVariableType,bool>::of(&IQISCADModelGenerator::createdVariable) );
            connect(vis, &IQISCADModelGenerator::createdFeature,
                    this, &IQISCADModelGenerator::createdFeature);
            connect(vis, &IQISCADModelGenerator::createdDatum,
                    this, &IQISCADModelGenerator::createdDatum);
            connect(vis, &IQISCADModelGenerator::createdEvaluation,
                    this, &IQISCADModelGenerator::createdEvaluation );
            connect(vis, &IQISCADModelGenerator::createdDataset,
                    this, &IQISCADModelGenerator::createdDataset );

        }

        if (model)
        {
            // receives the entities, which are forwarded by this object in the GUI thread
            rb_=std::make_unique<IQISCADModelRebuilder>(
                model, QList<IQISCADModelGenerator*>{this} );
        }

        for (auto* vis: subVisualizers_)
        {
            vis->launch(nullptr);
        }
    }

    if (subVisualizers_.size()==0)
    {
        if (!cancelled_)
            allFinished(true);

        // no thread involved: report asynchronously, like with threads
        QMetaObject::invokeMethod(
            this,
            [this]()
            {
                threadsEnded_=true;
                Q_EMIT computationThreadEnded();
            },
            Qt::QueuedConnection );
    }
}


bool MultiCADParameterSetVisualizer::isFinished() const
{
    if (!launched_ || cancelled_)
        return false;

    for (auto* vis: subVisualizers_)
    {
        if (!vis->isFinished())
            return false;
    }
    return true;
}


bool MultiCADParameterSetVisualizer::isComputationRunning() const
{
    return launched_ && !threadsEnded_;
}


void MultiCADParameterSetVisualizer::stopVisualizationComputation()
{
    cancelled_=true;

    for (auto* vis: subVisualizers_)
    {
        vis->stopVisualizationComputation();
    }

    if (rb_)
    {
        rb_->abandon();
        rb_.reset();
    }
}


void MultiCADParameterSetVisualizer::stopAndWait()
{
    stopVisualizationComputation();

    for (auto* vis: subVisualizers_)
    {
        vis->stopAndWait();
    }
}


void MultiCADParameterSetVisualizer::onSubVisualizationCalculationFinished(QObject* source, bool s)
{
  if (cancelled_) return;

  finishedVisualizers_.insert({
        source,
        { dynamic_cast<IQParameterSetVisualizer*>(sender()), s} });

  if (finishedVisualizers_.size()==size_t(subVisualizers_.size()))
  {
      bool alls=true;
      for (const auto& fv: finishedVisualizers_)
          alls=alls&&fv.second.second;
      allFinished(alls);
  }
}


void MultiCADParameterSetVisualizer::onSubComputationThreadEnded()
{
    if (threadsEnded_) return;

    for (auto* vis: subVisualizers_)
    {
        if (vis->isComputationRunning())
            return;
    }

    threadsEnded_=true;
    Q_EMIT computationThreadEnded();
}

// Need explicit template instantiation. Otherwise unexpected behaviour:
// https://www.reddit.com/r/cpp_questions/comments/11pnhaq/comment/jixenmc
template class
    insight::StaticFunctionTable<
        QIcon
        >;

template class insight::StaticFunctionTable<
    GUIActionList,
    const std::string&,
    QObject *,
    IQCADModel3DViewer *,
    IQParameterSetModel *
    >;

template class insight::StaticFunctionTable<
    QWidget*,
    IQParameterSetModel *,
    IQCADModel3DViewer *
    >;


void blubb()
{
    // produce some calls to inline functions to trigger static object init
    int s;
    s=insight::CADParameterSetModelVisualizer::visualizerForAnalysis().size();
    s=insight::CADParameterSetModelVisualizer::visualizerForOpenFOAMCaseElement().size();
    s=insight::CADParameterSetModelVisualizer::iconForAnalysis().size();
    s=insight::CADParameterSetModelVisualizer::iconForOpenFOAMCaseElement().size();
}

}
