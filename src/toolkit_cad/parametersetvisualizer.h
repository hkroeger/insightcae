/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2026  Hannes Kroeger <hannes@kroegeronline.net>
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
#ifndef INSIGHT_PARAMETERSETVISUALIZER_H
#define INSIGHT_PARAMETERSETVISUALIZER_H

#include "toolkit_cad_export.h"

#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <boost/atomic.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/thread.hpp>

#include <vtkSmartPointer.h>
#include <vtkDataObject.h>

#include "base/factory.h"
#include "base/analysis.h"
#include "base/parametereditsession.h"
#include "base/supplementedinputdata.h"
#include "openfoam/caseelements/openfoamcaseelement.h"

#include "cadtypes.h"
#include "datum.h"
#include "cadfeature.h"
#include "parametersetwithguicontext.h"


namespace insight
{


std::string TOOLKIT_CAD_EXPORT visPath(const std::vector<std::string>& path);

std::string TOOLKIT_CAD_EXPORT visPath();

template<typename T, typename... Args>
std::string visPath(T t, Args... args) // recursive variadic function
{
    std::string head = t;
    std::string tail = visPath(args...);
    return head + ((head.size()&&tail.size())?"/":"") + tail;
}




struct TOOLKIT_CAD_EXPORT CameraState
{
    arma::mat focalPosition;
    arma::mat cameraPosition;
    arma::mat viewUp;
    double parallelScale;
    bool isParallelProjection;


    CameraState(
        arma::mat focalPosition = insight::vec3Zero(),
        arma::mat cameraPosition = insight::vec3(1,1,1),
        arma::mat viewUp = insight::vec3Z(1),
        double parallelScale = 1.,
        bool isParallelProjection = true
        );
};




/**
 * @brief The VisualizationReceiver class
 * receives the output of a ParameterSetVisualizer.
 * All functions are called from the background thread of the visualizer.
 * Implemented by the frontends (Qt: emits signals into the GUI thread).
 */
class TOOLKIT_CAD_EXPORT VisualizationReceiver
{
public:
    virtual ~VisualizationReceiver();

    // ========== entities

    virtual void addPoint(
        const std::string& name,
        const arma::mat& p,
        bool initialVisibility ) =0;

    virtual void addDatum(
        const std::string& name,
        insight::cad::DatumPtr dat,
        bool initialVisibility ) =0;

    /**
     * the feature is already tesselated
     */
    virtual void addFeature(
        const std::string& name,
        insight::cad::FeaturePtr feat,
        const insight::cad::FeatureVisualizationStyle& fvs ) =0;

    virtual void addDataset(
        const std::string& name,
        vtkSmartPointer<vtkDataObject> ds ) =0;

    virtual void addEvaluation(
        const std::string& name,
        insight::cad::PostprocActionPtr ppa,
        bool visible ) =0;


    // ========== events (not delivered after cancellation, except computationEnded)

    /**
     * the supplemented input data was created or completed
     */
    virtual void supplementedInputDataUpdated(
        insight::supplementedInputDataBasePtr sid );

    /**
     * @brief computationFinished
     * the computation has ended (not cancelled).
     * @param issues
     * all warnings and errors from processing the input data and from the visualization
     * @param error
     * null, if everything was visualized.
     * Otherwise an exception describing the missing parts or the cause of the failure.
     */
    virtual void computationFinished(
        const InputDataIssueList& issues,
        std::exception_ptr error );

    /**
     * @brief computationEnded
     * the last call from the background thread (in any case: success, error, cancellation)
     */
    virtual void computationEnded();
};




/**
 * @brief The ParameterSetVisualizer class
 * GUI-independent base class of the visualizers of analysis and case element parameter sets.
 *
 * Derived classes implement computeSupplementedInput() and recreateVisualizationElements(),
 * in which they produce entities through addFeature(), addPoint() etc.
 * The computation runs in a background thread, the output is sent to a VisualizationReceiver.
 */
class TOOLKIT_CAD_EXPORT ParameterSetVisualizer
{
public:
    declareType("ParameterSetVisualizer");

    enum Status { BeforeLaunch, Running, Finished, Cancelled };

    typedef
        insight::StaticFunctionTable<
            ParameterSetVisualizer*,
            ParameterEditSession&,
            const boost::filesystem::path&,
            ProgressDisplayer&
            >
            VisualizerFunctions;

    declareStaticFunctionTableAccessFunction2(
        VisualizerFunctions, visualizerForAnalysis);

    declareStaticFunctionTableAccessFunction2(
        VisualizerFunctions, visualizerForOpenFOAMCaseElement);


    typedef
        insight::StaticFunctionTable<
            CameraState
            >
            DefaultCameraStateFunctions;

    declareStaticFunctionTableAccessFunction2(
        DefaultCameraStateFunctions, defaultCameraStateForAnalysis);

    declareStaticFunctionTableAccessFunction2(
        DefaultCameraStateFunctions, defaultCameraStateForOpenFOAMCaseElement);


protected:
    typedef std::vector<std::pair<std::string,std::exception_ptr> > ErrorList;

    ParameterEditSession& session_;
    boost::filesystem::path workDir_;
    ProgressDisplayer& progress_;

private:
    mutable boost::mutex errorsMutex_;
    /**
     * @brief errors_
     * errors in individual visualization steps or entities,
     * which did not stop the remaining visualization
     */
    ErrorList errors_;

    std::unique_ptr<boost::thread> thread_;
    VisualizationReceiver* receiver_;

    /**
     * @brief guiContext_
     * captured at launch, may be null
     */
    ParameterSetGUIContext* guiContext_;

    void compute();

protected:
    void recordError(const std::string& label, std::exception_ptr ex);
    void clearErrors();
    ErrorList errors() const;

    /**
     * @brief aggregatedError
     * @return
     * a single exception, which describes all recorded errors.
     * Null, if there were no errors.
     */
    std::exception_ptr aggregatedError(
        const ErrorList& inputDataErrors = ErrorList() ) const;

    /**
     * @brief paramSnapshot_
     * copy of the parameter set, taken at launch.
     * The background thread reads only from this copy,
     * never from the (concurrently edited) parameter set of the session.
     */
    std::shared_ptr<ParameterSet> paramSnapshot_;

    std::shared_ptr<supplementedInputDataBase> sid_;

    /**
     * @brief sidError_
     * the error, which prevented the creation of the supplemented input data, if any
     */
    std::exception_ptr sidError_;

    /**
     * @brief sidBase
     * access the supplemented input data.
     * Throws, if the supplemented input data could not be created.
     */
    const supplementedInputDataBase& sidBase() const;

    mutable boost::mutex typedParametersMutex_;
    mutable std::unique_ptr<ParametersBase> typedParameters_;

    mutable boost::atomic<Status> status_;
    mutable boost::atomic<bool> success_;
    boost::atomic<bool> cancelled_;
    boost::atomic<bool> threadActive_;

    virtual const ParameterSet& parameters() const;

public:
    ParameterSetVisualizer(
        ParameterEditSession& session,
        const boost::filesystem::path& workDir,
        ProgressDisplayer& progress );

    /**
     * Owners must stop the computation before (stopAndWait).
     * If the thread is still running here, it is joined as a last resort.
     */
    virtual ~ParameterSetVisualizer();

    ParameterEditSession& session() const;
    const boost::filesystem::path& workDir() const;
    ProgressDisplayer& progress() const;

    /**
     * @brief launch
     * takes a snapshot of the parameters and starts the computation in a background thread.
     * Must be called from the thread, which owns the session, and only once per object.
     * @param receiver
     * receives the output. Has to exist, until computationEnded was called.
     */
    void launch(VisualizationReceiver& receiver);

    /**
     * @brief stopVisualizationComputation
     * request cancellation and return immediately.
     * computationEnded() is delivered, once the background thread ends.
     */
    void stopVisualizationComputation();

    /**
     * @brief stopAndWait
     * cancel and block until the background thread has ended.
     */
    void stopAndWait();

    /**
     * @brief joinEndedThread
     * release the resources of an ended background thread
     * (call after computationEnded was received)
     */
    void joinEndedThread();

    bool isFinished() const;
    bool isComputationRunning() const;
    bool isCancelled() const;
    Status status() const;

    /**
     * @brief GUIContext
     * context data of the parameters (e.g. base points of vectors),
     * which visualizers can provide for the parameter editors.
     * Null, if the edited parameter set does not support it.
     */
    insight::ParameterSetGUIContext* GUIContext();

    virtual std::shared_ptr<supplementedInputDataBase> computeSupplementedInput() = 0;

    /**
     * @brief recreateVisualizationElements
     * produce the visualization entities (in the background thread)
     */
    virtual void recreateVisualizationElements();

    /**
     * @brief parametersAs
     * the parameters in their typed (PDL generated) form.
     * Taken from the supplemented input data, if available.
     * Otherwise created from the parameter snapshot.
     * Hence also available, if the supplemented input data could not be computed.
     */
    template<class P>
    const P& parametersAs() const
    {
        if (auto *sidp = dynamic_cast<const supplementedInputDataFromParameters*>(sid_.get()))
        {
            if (auto *pp = dynamic_cast<const P*>(sidp->baseParametersPtr()))
                return *pp;
        }
        boost::mutex::scoped_lock lck(typedParametersMutex_);
        if (!typedParameters_)
            typedParameters_ = std::make_unique<P>(parameters());
        return dynamic_cast<const P&>(*typedParameters_);
    }


    // ========== output, to be used in recreateVisualizationElements

    void addPoint(
        const std::string& name,
        const arma::mat& p,
        bool initialVisibility=true);

    void addDatum(
        const std::string& name,
        insight::cad::DatumPtr dat,
        bool initialVisibility=false);

    /**
     * tesselates the feature, if needed.
     * If that fails, the error is recorded and the feature is skipped.
     */
    void addFeature(
        const std::string& name,
        insight::cad::FeaturePtr feat,
        const insight::cad::FeatureVisualizationStyle& fvs =
        insight::cad::FeatureVisualizationStyle::componentStyle() );

    void addDataset(
        const std::string& name,
        vtkSmartPointer<vtkDataObject> ds );

    void addEvaluation(
        const std::string& name,
        insight::cad::PostprocActionPtr ppa,
        bool visible = true );

    /**
     * @brief step
     * executes a part of the visualization.
     * If it fails, the error is recorded and reported at the end of the visualization,
     * but the visualization continues with the next step.
     * Should be used in recreateVisualizationElements to separate independent parts, e.g.
     *
     *   step("domain", [&]() { ... addFeature(...); } );
     *
     * @param label
     * name of the step for error reporting
     */
    void step(const std::string& label, std::function<void()> f);
};




template<class VisualizerClass>
ParameterSetVisualizer *newVisualizer(
    ParameterEditSession& session,
    const boost::filesystem::path& workDir,
    ProgressDisplayer& progress )
{
    return new VisualizerClass(
        session, workDir, progress );
}




/**
 * @brief The IncompleteAnalysisVisualizer class
 * is intended to be used as intermediate stage in inheritance hierarchy.
 * Skips the instantiation of the supplementedInputData object.
 * This needs to be done further down in the hierarchy by some class that inherits this.
 */
template<
    class AnalysisInstance,
    class BaseVisualizer = ParameterSetVisualizer >
class IncompleteAnalysisVisualizer
    : public BaseVisualizer
{
public:
    typedef typename AnalysisInstance::Parameters Parameters;

    using BaseVisualizer::BaseVisualizer;

    const typename AnalysisInstance::supplementedInputData& sp() const
    {
        return dynamic_cast<
            const typename AnalysisInstance::supplementedInputData&>(
            this->sidBase() );
    }

    const Parameters& p() const
    {
        return this->template parametersAs<Parameters>();
    }
};




template<
    class AnalysisInstance,
    class BaseVisualizer = ParameterSetVisualizer >
class AnalysisVisualizer
: public BaseVisualizer
{
public:
    typedef typename AnalysisInstance::Parameters Parameters;

    using BaseVisualizer::BaseVisualizer;

    virtual std::shared_ptr<supplementedInputDataBase>
    computeSupplementedInput() override
    {
        return std::make_shared<typename AnalysisInstance::supplementedInputData>(
            ParameterSetInput(this->parameters()), this->workDir_,
            *this->progress_.forkNewAction(99, "Processing input data"));
    }

    const typename AnalysisInstance::supplementedInputData& sp() const
    {
        return dynamic_cast<
            const typename AnalysisInstance::supplementedInputData&>(
                this->sidBase() );
    }

    /**
     * @brief p
     * the parameters. Available also, if the supplemented input data could not be created.
     */
    const Parameters& p() const
    {
        return this->template parametersAs<Parameters>();
    }
};


} // namespace insight

#endif // INSIGHT_PARAMETERSETVISUALIZER_H
