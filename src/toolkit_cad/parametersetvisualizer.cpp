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
#include "parametersetvisualizer.h"

#include "featurecache.h"
#include "base/exception.h"
#include "base/exceptionhandling.h"
#include "base/warningdispatcher.h"

#include "boost/algorithm/string/join.hpp"
#include "boost/thread/exceptions.hpp"

#include <iostream>


namespace insight
{




std::string visPath(const std::vector<std::string> &path)
{
    return boost::join(path, "/");
}

std::string visPath()
{
    return std::string();
}




CameraState::CameraState(
    arma::mat _focalPosition,
    arma::mat _cameraPosition,
    arma::mat _viewUp,
    double _parallelScale,
    bool _isParallelProjection
    )
   : focalPosition(_focalPosition),
     cameraPosition(_cameraPosition),
     viewUp(_viewUp),
     parallelScale(_parallelScale),
     isParallelProjection(_isParallelProjection)
{}




VisualizationReceiver::~VisualizationReceiver()
{}

void VisualizationReceiver::supplementedInputDataUpdated(
    insight::supplementedInputDataBasePtr )
{}

void VisualizationReceiver::computationFinished(
    const InputDataIssueList&, std::exception_ptr )
{}

void VisualizationReceiver::computationEnded()
{}




namespace {

/**
 * the current exception as exception_ptr.
 * Exceptions, which are not derived from std::exception, are converted.
 */
std::exception_ptr currentExceptionPtr()
{
    try { throw; }
    catch (std::exception&)
    {
        return std::current_exception();
    }
    catch (...)
    {
        auto errdesc = insight::describeCurrentException();

        std::ostringstream os;
        os
            << *(errdesc) << "\n"
            << errdesc->errorDetails_;
        return std::make_exception_ptr(
            insight::Exception("%s", os.str().c_str()));
    }
}

}




defineType(ParameterSetVisualizer);

defineStaticFunctionTableAccessFunction2(
    "analysis visualizers",
    ParameterSetVisualizer, VisualizerFunctions,
    visualizerForAnalysis);

defineStaticFunctionTableAccessFunction2(
    "OpenFOAM case element visualizers",
    ParameterSetVisualizer, VisualizerFunctions,
    visualizerForOpenFOAMCaseElement);

defineStaticFunctionTableAccessFunction2(
    "analysis default camera states",
    ParameterSetVisualizer, DefaultCameraStateFunctions,
    defaultCameraStateForAnalysis);

defineStaticFunctionTableAccessFunction2(
    "OpenFOAM case element default camera states",
    ParameterSetVisualizer, DefaultCameraStateFunctions,
    defaultCameraStateForOpenFOAMCaseElement);




ParameterSetVisualizer::ParameterSetVisualizer(
    ParameterEditSession& session,
    const boost::filesystem::path& workDir,
    ProgressDisplayer& progress )
    : session_(session),
    workDir_(workDir),
    progress_(progress),
    receiver_(nullptr),
    guiContext_(nullptr),
    status_(BeforeLaunch), success_(false),
    cancelled_(false), threadActive_(false)
{}


ParameterSetVisualizer::~ParameterSetVisualizer()
{
    if (threadActive_)
    {
        // derived class is already destroyed at this point but the thread
        // might still execute its virtual functions. Owners have to stop
        // the computation before deletion.
        std::cerr
            << "Warning: visualizer deleted while background computation was still running. "
               "Owner should call stopAndWait() before deletion."
            << std::endl;
    }
    stopAndWait();
}


ParameterEditSession& ParameterSetVisualizer::session() const
{
    return session_;
}

const boost::filesystem::path& ParameterSetVisualizer::workDir() const
{
    return workDir_;
}

ProgressDisplayer& ParameterSetVisualizer::progress() const
{
    return progress_;
}




void ParameterSetVisualizer::recordError(
    const std::string& label, std::exception_ptr ex)
{
    boost::mutex::scoped_lock lck(errorsMutex_);
    errors_.push_back({label, ex});
}


void ParameterSetVisualizer::clearErrors()
{
    boost::mutex::scoped_lock lck(errorsMutex_);
    errors_.clear();
}


ParameterSetVisualizer::ErrorList ParameterSetVisualizer::errors() const
{
    boost::mutex::scoped_lock lck(errorsMutex_);
    return errors_;
}


std::exception_ptr ParameterSetVisualizer::aggregatedError(
    const ErrorList& inputDataErrors ) const
{
    auto visErrors=errors();

    if (inputDataErrors.empty() && visErrors.empty())
        return nullptr;

    std::ostringstream os;
    os << "The visualization is incomplete.\n";

    if (!inputDataErrors.empty())
    {
        os << "\nThe input data could not be processed completely:\n";
        for (const auto& e: inputDataErrors)
            os << " * " << e.first << ": " << describeException(e.second) << "\n";
    }

    if (!visErrors.empty())
    {
        os << "\nThe following parts could not be visualized:\n";
        for (const auto& e: visErrors)
        {
            os << " * " << e.first << ": ";
            try
            {
                std::rethrow_exception(e.second);
            }
            catch (const SupplementedQuantityError& sqe)
            {
                os << "requires \"" << sqe.rootQuantity() << "\", which is unavailable";
            }
            catch (...)
            {
                os << describeException(e.second);
            }
            os << "\n";
        }
    }

    return std::make_exception_ptr(
        insight::Exception("%s", os.str().c_str()) );
}




void ParameterSetVisualizer::step(
    const std::string& label,
    std::function<void()> f )
{
    try
    {
        CurrentExceptionContext ec("visualization step "+label);
        f();
    }
    catch (const boost::thread_interrupted&)
    {
        throw;
    }
    catch (...)
    {
        recordError(label, currentExceptionPtr());
    }
}




void ParameterSetVisualizer::addPoint(
    const std::string& name,
    const arma::mat& p,
    bool initialVisibility)
{
    // cancellation point: visualizers call this frequently from the background thread
    boost::this_thread::interruption_point();
    CurrentExceptionContext ec(GUIEvents, "adding visualizer point "+name);
    if (receiver_)
        receiver_->addPoint(name, p, initialVisibility);
}


void ParameterSetVisualizer::addDatum(
    const std::string& name,
    insight::cad::DatumPtr dat,
    bool initialVisibility )
{
    boost::this_thread::interruption_point();
    CurrentExceptionContext ec(GUIEvents, "adding visualizer datum "+name);
    if (receiver_)
        receiver_->addDatum(name, dat, initialVisibility);
}


void ParameterSetVisualizer::addFeature(
    const std::string& name,
    insight::cad::FeaturePtr feat,
    const insight::cad::FeatureVisualizationStyle& fvs )
{
    boost::this_thread::interruption_point();
    CurrentExceptionContext ec(GUIEvents, "adding visualizer feature "+name);
    try
    {
        // tesselate here in the background thread,
        // not later in the receiver (e.g. the GUI thread)
        if (!feat->hasTriangulation())
        {
            insight::CurrentExceptionContext ex(
                str(boost::format("pre-tesselating feature %s")%name));
            feat->createTriangulation();
        }
    }
    catch (const boost::thread_interrupted&)
    {
        throw;
    }
    catch (...)
    {
        // skip this feature, but continue with the remaining visualization
        recordError(name, currentExceptionPtr());
        return;
    }
    if (receiver_)
        receiver_->addFeature(name, feat, fvs);
}


void ParameterSetVisualizer::addDataset(
    const std::string &name,
    vtkSmartPointer<vtkDataObject> ds )
{
    boost::this_thread::interruption_point();
    CurrentExceptionContext ec(GUIEvents, "adding visualizer dataset "+name);
    if (receiver_)
        receiver_->addDataset(name, ds);
}


void ParameterSetVisualizer::addEvaluation(
    const std::string& name,
    insight::cad::PostprocActionPtr ppa,
    bool visible )
{
    boost::this_thread::interruption_point();
    CurrentExceptionContext ec(GUIEvents, "adding visualizer evaluation "+name);
    if (receiver_)
        receiver_->addEvaluation(name, ppa, visible);
}




void ParameterSetVisualizer::recreateVisualizationElements()
{}


const supplementedInputDataBase& ParameterSetVisualizer::sidBase() const
{
    if (!sid_)
    {
        if (sidError_)
            throw insight::Exception(
                "the supplemented input data is unavailable: %s",
                describeException(sidError_).c_str() );
        else
            throw insight::Exception(
                "the supplemented input data is unavailable" );
    }
    return *sid_;
}


const ParameterSet &ParameterSetVisualizer::parameters() const
{
    if (paramSnapshot_)
        return *paramSnapshot_;

    // before launch (owner thread only)
    return session_.parameterSet();
}


insight::ParameterSetGUIContext* ParameterSetVisualizer::GUIContext()
{
    if (guiContext_)
        return guiContext_;

    // before launch (owner thread only)
    if (session_.hasData())
        return dynamic_cast<ParameterSetGUIContext*>(&session_.dataRef());
    return nullptr;
}




void ParameterSetVisualizer::launch(VisualizationReceiver& receiver)
{
    CurrentExceptionContext ex("launching visualization computation");

    insight::assertion(
        !thread_ && !threadActive_ && (status_==BeforeLaunch || status_==Cancelled),
        "internal error: a visualizer can only be launched once" );

    receiver_ = &receiver;

    if (cancelled_)
    {
        // cancelled before launch: no thread involved
        receiver.computationEnded();
        return;
    }

    // copy the parameters in the owner thread.
    // The background thread must never access the session's parameter set,
    // which may be modified concurrently.
    paramSnapshot_ = std::shared_ptr<ParameterSet>(
        session_.parameterSet().cloneAs<ParameterSet>() );

    // the context data is attached to the live parameter set
    // (protected by a mutex)
    guiContext_ = dynamic_cast<ParameterSetGUIContext*>(&session_.dataRef());

    status_=Running;
    threadActive_=true;

    auto* mainThreadWD = &WarningDispatcher::getCurrent();
    thread_=std::make_unique<boost::thread>(
        [this,mainThreadWD]()
        {
            WarningDispatcher::getCurrent().setSuperDispatcher(mainThreadWD);
            compute();
        });
}




void ParameterSetVisualizer::compute()
{
    CurrentExceptionContext ex("computing visualization of scheduled parameter set");
    clearErrors();

    // warnings of this computation (only accessed from this thread)
    std::vector<std::string> sidConstructionWarnings, visualizationWarnings;

    auto collectIssues = [&]()
    {
        InputDataIssueList issues;
        if (sid_)
        {
            issues=sid_->issues();
        }
        else
        {
            for (const auto& w: sidConstructionWarnings)
                issues.push_back({InputDataIssue::Warning, "input data", w});
            if (sidError_)
                issues.push_back({InputDataIssue::Error, "input data", describeException(sidError_)});
        }
        for (const auto& w: visualizationWarnings)
            issues.push_back({InputDataIssue::Warning, "visualization", w});
        return issues;
    };

    try
    {
        // 1. supplemented input data.
        // Errors in here do not prevent the (partial) visualization.
        std::shared_ptr<supplementedInputDataBase> sid;
        try
        {
            CurrentExceptionContext ex("computing supplemented input data");
            ScopedWarningRecorder rec(
                [&](const insight::Exception& w)
                { sidConstructionWarnings.push_back(w.message()); } );
            sid=computeSupplementedInput();
        }
        catch (const boost::thread_interrupted&)
        {
            throw;
        }
        catch (...)
        {
            if (cancelled_) throw boost::thread_interrupted();
            sidError_=currentExceptionPtr();
        }

        if (sid)
        {
            // the supplemented input data refers to the parameter snapshot
            // by raw pointer: keep the snapshot alive as long as the sid
            auto snap=paramSnapshot_;
            sid_=supplementedInputDataBasePtr(
                sid.get(), [sid,snap](supplementedInputDataBase*) {} );

            for (const auto& w: sidConstructionWarnings)
                sid_->recordWarning("input data", w);

            // compute all deferred quantities in parallel.
            // The visualization waits only for those, which it needs.
            sid_->launchAll(
                progress_.forkNewAction(1, "Computing input data") );

            boost::this_thread::interruption_point();
            if (!cancelled_)
                receiver_->supplementedInputDataUpdated( sid_ );
        }

        // 2. visualization. Parts which fail are skipped.
        boost::this_thread::interruption_point();
        step("visualization", [&]()
        {
            ScopedWarningRecorder rec(
                [&](const insight::Exception& w)
                { visualizationWarnings.push_back(w.message()); } );
            recreateVisualizationElements();
        } );
        boost::this_thread::interruption_point();

        // 3. complete the deferred quantities, which are not needed for the visualization
        ErrorList inputDataErrors;
        if (sid_)
        {
            sid_->computeAll();
            boost::this_thread::interruption_point();

            inputDataErrors=sid_->rootErrors();
            if (inputDataErrors.empty())
                inputDataErrors=sid_->errors();

            // update: now including the results of all quantities
            if (!cancelled_)
                receiver_->supplementedInputDataUpdated( sid_ );
        }
        else if (sidError_)
        {
            inputDataErrors.push_back({"input data", sidError_});
        }

        // the features of the previous input data are released by now:
        // limit the retained ones
        insight::cad::cache.trim();
        insight::cad::cache.printSummary(std::cout);

        auto err=aggregatedError(inputDataErrors);
        success_=!err;
        status_=Finished;
        if (!cancelled_)
        {
            receiver_->computationFinished(collectIssues(), err);
        }
    }
    catch (const boost::thread_interrupted&)
    {
        status_=Cancelled;
    }
    catch (...)
    {
        if (cancelled_)
        {
            // errors of discarded computations are of no interest
            // (might also be a translated thread_interrupted)
            status_=Cancelled;
        }
        else
        {
            status_=Finished;
            receiver_->computationFinished(collectIssues(), currentExceptionPtr());
        }
    }

    // never leave background computations behind:
    // they access the sid, which might be deleted after the thread has ended
    if (sid_)
        sid_->cancelDeferredComputations();

    threadActive_=false;
    receiver_->computationEnded();
}




void ParameterSetVisualizer::stopVisualizationComputation()
{
    cancelled_=true;

    if (status_==BeforeLaunch)
        status_=Cancelled;

    if (thread_)
    {
        thread_->interrupt();
    }
}


void ParameterSetVisualizer::stopAndWait()
{
    stopVisualizationComputation();
    joinEndedThread();
}


void ParameterSetVisualizer::joinEndedThread()
{
    if (thread_)
    {
        dbg(DeepDetail)<<"waiting for visualizer thread to finish..."<<std::endl;
        thread_->join();
        thread_.reset();
    }
}


bool ParameterSetVisualizer::isFinished() const
{
    return status_==Finished;
}


bool ParameterSetVisualizer::isComputationRunning() const
{
    return threadActive_;
}


bool ParameterSetVisualizer::isCancelled() const
{
    return cancelled_;
}


ParameterSetVisualizer::Status ParameterSetVisualizer::status() const
{
    return status_;
}


// explicit template instantiations
template class insight::StaticFunctionTable<
    ParameterSetVisualizer*,
    ParameterEditSession&,
    const boost::filesystem::path&,
    ProgressDisplayer&
    >;

template class insight::StaticFunctionTable<
    CameraState
    >;


} // namespace insight
