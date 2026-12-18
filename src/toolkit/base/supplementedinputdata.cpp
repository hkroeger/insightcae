#include "supplementedinputdata.h"
#include "base/cppextensions.h"
#include "base/exception.h"
#include "base/parameterset.h"
#include "base/warningdispatcher.h"
#include <string>

namespace insight {







supplementedInputDataBase::supplementedInputDataBase(
    const boost::filesystem::path &exePath )
    : executionPath_(exePath),
    progressMutex_(std::make_shared<boost::mutex>())
{}

supplementedInputDataBase::supplementedInputDataBase(
    ParameterSetInput&& ip,
    const boost::filesystem::path& exePath,
    ActionProgress& )
  : executionPath_(exePath),
    progressMutex_(std::make_shared<boost::mutex>())
{
#warning check, if can be avoided
    if (ip.hasParameterSet())
    {
        parameters_ = &ip.parameterSet();
        ownedParameters_ = ip.sharedParameterSet();
    }
}

supplementedInputDataBase::~supplementedInputDataBase()
{
    bool running=false;
    {
        boost::mutex::scoped_lock lck(deferredMutex_);
        running=!deferredWorkers_.empty();
    }
    if (running)
    {
        // derived class is already destroyed at this point but the workers
        // might still access its members. Owners have to call
        // computeAll() or cancelDeferredComputations() before.
        std::cerr
            << "Internal error: supplemented input data destroyed"
               " while deferred computations are running!"
            << std::endl;
        cancelDeferredComputations();
    }
}




void supplementedInputDataBase::registerDeferred(SupplementedQuantityBasePtr q)
{
    boost::mutex::scoped_lock lck(deferredMutex_);
    deferred_.push_back(q);
}




SupplementedQuantityBase::ProgressSource
supplementedInputDataBase::progressSource()
{
    auto mtx=progressMutex_;
    return [this,mtx](const std::string& name) -> ActionProgressPtr
    {
        ActionProgressPtr parent;
        {
            boost::mutex::scoped_lock lck(*mtx);
            parent=deferredProgress_;
        }
        if (!parent)
            return nullptr;

        // lazy: displayed only, when the computation reports progress itself.
        // Quantities, which only wait for their dependencies
        // or which are computed quickly, do not show up.
        auto child=parent->forkNewLazyAction(1, name);
        return ActionProgressPtr(
            child.get(),
            [child,parent,mtx,name](ActionProgress*) mutable
            {
                child.reset();

                // computation of this quantity has ended: advance the overall progress
                boost::mutex::scoped_lock lck(*mtx);
                parent->stepUp(name+" finished");
            } );
    };
}




SupplementedQuantityBase::IssueSink
supplementedInputDataBase::issueSink()
{
    return [this](const std::string& quantity, const std::string& message)
    {
        recordWarning(quantity, message);
    };
}




void supplementedInputDataBase::recordWarning(
    const std::string& source, const std::string& message )
{
    boost::mutex::scoped_lock lck(warningsMutex_);
    warnings_.push_back({source, message});
}




ConstraintViolation::ConstraintViolation(
    const std::string& id,
    const std::string& message,
    const std::vector<std::string>& blame,
    Kind kind )
  : Exception("%s", ("["+id+"] "+message).c_str())
{
    InputDataIssue i{InputDataIssue::Error, id, message};
    i.id=id;
    i.blame=blame;
    i.semantic= kind==Semantic;
    violations_.push_back(i);
}


namespace {
std::string violationsText(const InputDataIssueList& vs)
{
    if (vs.size()==1)
        return "["+vs.front().id+"] "+vs.front().message;
    std::string t="The input data violates the following constraints:";
    for (const auto& v: vs)
        t+="\n * ["+v.id+"] "+v.message;
    return t;
}
}


ConstraintViolation::ConstraintViolation(const InputDataIssueList& violations)
  : Exception("%s", violationsText(violations).c_str()),
    violations_(violations)
{}


const InputDataIssueList& ConstraintViolation::violations() const
{
    return violations_;
}


bool ConstraintViolation::violates(const std::string& id) const
{
    for (const auto& v: violations_)
        if (v.id==id) return true;
    return false;
}


bool inputValidationBypassed()
{
    const char* e=getenv("INSIGHT_SKIP_INPUT_VALIDATION");
    return e && std::string(e)=="1";
}




bool supplementedInputDataBase::require(
    bool ok,
    const std::string& id,
    const std::string& message,
    const std::vector<std::string>& blame,
    ConstraintViolation::Kind kind )
{
    if (!ok)
    {
        InputDataIssue i{InputDataIssue::Error, id, message};
        i.id=id;
        i.blame=blame;
        i.semantic= kind==ConstraintViolation::Semantic;
        boost::mutex::scoped_lock lck(warningsMutex_);
        violations_.push_back(i);
    }
    return ok;
}


void supplementedInputDataBase::waive(const std::string& id)
{
    boost::mutex::scoped_lock lck(warningsMutex_);
    waived_.insert(id);
}


namespace {

/**
 * the violations, if e is a ConstraintViolation
 */
const ConstraintViolation* asConstraintViolation(const std::exception_ptr& e)
{
    try
    {
        std::rethrow_exception(e);
    }
    catch (const ConstraintViolation& cv)
    {
        return &cv; // the exception object is kept alive by e
    }
    catch (...)
    {}
    return nullptr;
}

}


InputDataIssueList supplementedInputDataBase::constraintViolations() const
{
    InputDataIssueList r;
    std::set<std::string> waived;
    {
        boost::mutex::scoped_lock lck(warningsMutex_);
        waived=waived_;
        for (const auto& v: violations_)
            if (!waived.count(v.id)) r.push_back(v);
    }
    for (const auto& e: rootErrors())
    {
        if (auto* cv=asConstraintViolation(e.second))
        {
            for (auto v: cv->violations())
            {
                if (waived.count(v.id)) continue;
                v.source=e.first;
                r.push_back(v);
            }
        }
    }
    return r;
}


void supplementedInputDataBase::throwIfConstraintsViolated(ActionProgressPtr progress)
{
    computeAll(progress);
    auto vs=constraintViolations();
    if (!vs.empty())
        throw ConstraintViolation(vs);
}




InputDataIssueList supplementedInputDataBase::issues() const
{
    InputDataIssueList r;
    {
        boost::mutex::scoped_lock lck(warningsMutex_);
        for (const auto& w: warnings_)
            r.push_back({InputDataIssue::Warning, w.first, w.second});
        for (const auto& v: violations_)
            if (!waived_.count(v.id)) r.push_back(v);
    }

    auto errs=rootErrors();
    if (errs.empty()) errs=errors(); // root cause outside of this object
    for (const auto& e: errs)
    {
        if (auto* cv=asConstraintViolation(e.second))
        {
            for (auto v: cv->violations())
            {
                v.source=e.first;
                r.push_back(v);
            }
        }
        else
            r.push_back({InputDataIssue::Error, e.first, describeException(e.second)});
    }

    return r;
}




void supplementedInputDataBase::launchAll(ActionProgressPtr progress)
{
    boost::mutex::scoped_lock lck(deferredMutex_);

    if (!deferredWorkers_.empty())
        return; // already launched

    std::vector<SupplementedQuantityBasePtr> pending;
    std::copy_if(
        deferred_.begin(), deferred_.end(),
        std::back_inserter(pending),
        [](const SupplementedQuantityBasePtr& q)
        { return q->status()==SupplementedQuantityBase::Pending; } );

    if (pending.empty())
        return;

    {
        boost::mutex::scoped_lock plck(*progressMutex_);
        if (progress)
        {
            deferredProgress_=progress;
            // overall progress: one step per quantity
            deferredProgress_->setNSteps(pending.size());
        }
    }

    auto* mainThreadWD = &WarningDispatcher::getCurrent();
    int nThreads = std::min<int>(
        std::max<int>(1, boost::thread::hardware_concurrency()),
        pending.size() );

    for (int i=0; i<nThreads; ++i)
    {
        deferredWorkers_.push_back(
            std::make_unique<boost::thread>(
                [pending,mainThreadWD]()
                {
                    WarningDispatcher::getCurrent().setSuperDispatcher(mainThreadWD);
                    try
                    {
                        // each worker visits all quantities:
                        // whatever is not yet claimed by another thread is computed here
                        for (auto& q: pending)
                            q->tryRun();
                    }
                    catch (...)
                    {
                        // interrupted (or unexpected error, which is stored in the quantity anyway)
                    }
                } ) );
    }
}




void supplementedInputDataBase::computeAll(ActionProgressPtr progress)
{
    launchAll(progress);

    // the workers remain owned by this object until they are joined:
    // if the calling thread is interrupted while waiting,
    // cancelDeferredComputations() still finds them
    std::vector<boost::thread*> workers;
    {
        boost::mutex::scoped_lock lck(deferredMutex_);
        for (auto& w: deferredWorkers_)
            workers.push_back(w.get());
    }
    for (auto* w: workers)
    {
        if (w->joinable())
            w->join(); // interruption point
    }
    {
        boost::mutex::scoped_lock lck(deferredMutex_);
        deferredWorkers_.clear();
    }

    // compute also quantities, which were added after launch
    decltype(deferred_) all;
    {
        boost::mutex::scoped_lock lck(deferredMutex_);
        all=deferred_;
    }
    for (auto& q: all)
        q->wait();

    releaseDeferredProgress();
}




void supplementedInputDataBase::cancelDeferredComputations()
{
    // has to complete, even if the calling thread is interrupted
    boost::this_thread::disable_interruption di;

    decltype(deferredWorkers_) workers;
    {
        boost::mutex::scoped_lock lck(deferredMutex_);
        workers.swap(deferredWorkers_);
    }
    for (auto& w: workers)
        w->interrupt();
    for (auto& w: workers)
    {
        if (w->joinable())
            w->join();
    }

    releaseDeferredProgress();
}




void supplementedInputDataBase::releaseDeferredProgress()
{
    // the progress display of the parent action ends.
    // Later on-demand computations are not displayed.
    boost::mutex::scoped_lock plck(*progressMutex_);
    if (deferredProgress_)
        deferredProgress_->completed();
    deferredProgress_.reset();
}




bool supplementedInputDataBase::complete() const
{
    boost::mutex::scoped_lock lck(deferredMutex_);
    return std::all_of(
        deferred_.begin(), deferred_.end(),
        [](const SupplementedQuantityBasePtr& q)
        { return q->status()==SupplementedQuantityBase::Done; } );
}




supplementedInputDataBase::ErrorList
supplementedInputDataBase::errors() const
{
    ErrorList errs;
    boost::mutex::scoped_lock lck(deferredMutex_);
    for (auto& q: deferred_)
    {
        if (q->status()==SupplementedQuantityBase::Failed)
            errs.push_back({q->name(), q->error()});
    }
    return errs;
}




supplementedInputDataBase::ErrorList
supplementedInputDataBase::rootErrors() const
{
    ErrorList errs;
    for (auto& e: errors())
    {
        try
        {
            std::rethrow_exception(e.second);
        }
        catch (const SupplementedQuantityError&)
        {
            // caused by a dependency
        }
        catch (...)
        {
            errs.push_back(e);
        }
    }
    return errs;
}




void supplementedInputDataBase::throwIfIncomplete(ActionProgressPtr progress)
{
    computeAll(progress);

    auto errs=errors();
    if (!errs.empty())
    {
        auto rerrs=rootErrors();
        if (rerrs.empty()) rerrs=errs; // root cause outside of this object

        std::ostringstream os;
        os << "The input data could not be processed."
              " The following errors occurred:\n";
        for (auto& e: rerrs)
            os << " * " << e.first << ": " << describeException(e.second) << "\n";

        if (errs.size()>rerrs.size())
        {
            os << "Consequently, the following quantities are unavailable:";
            for (auto& e: errs)
            {
                if (std::find_if(rerrs.begin(), rerrs.end(),
                                 [&](const ErrorList::value_type& r) { return r.first==e.first; } )
                    == rerrs.end())
                {
                    os << " " << e.first;
                }
            }
        }

        throw insight::Exception("%s", os.str().c_str());
    }
}




void supplementedInputDataBase::reportSupplementQuantity(
    const std::string &name,
    ReportedSupplementQuantityValue value,
    const std::string &description,
    const std::string &unit )
{
  boost::mutex::scoped_lock lck(reportedSupplementQuantitiesMutex_);
  reportedSupplementQuantities_.insert( std::make_pair(
        name,
        ReportedSupplementQuantity{ value, description, unit }
    ) );
}


void supplementedInputDataBase::insertSupplementQuantities(
    const std::string &prefix,
    const ReportedSupplementQuantitiesTable &rsqt)
{
    boost::mutex::scoped_lock lck(reportedSupplementQuantitiesMutex_);
    std::transform(
        rsqt.begin(), rsqt.end(),
        std::inserter(reportedSupplementQuantities_, reportedSupplementQuantities_.end()),
        [&](const ReportedSupplementQuantitiesTable::value_type& o)
        {
            auto newname=o.first;
            if (!prefix.empty()) newname=prefix+"/"+newname;
            return ReportedSupplementQuantitiesTable::value_type{
                newname, o.second };
        }
        );
}

const ParameterSet& supplementedInputDataBase::parameters() const
{
    return *parameters_;
}




supplementedInputDataFromParameters::supplementedInputDataFromParameters(
    ParameterSetInput ip,
    const boost::filesystem::path& exePath,
    ActionProgress& ap)
: std::unique_ptr<ParametersBase>(ip.moveParameters()),
    supplementedInputDataBase(std::move(ip), exePath, ap)
{}




const boost::filesystem::path &supplementedInputDataBase::executionPath() const
{
    return executionPath_;
}



supplementedInputDataBase::ReportedSupplementQuantitiesTable
supplementedInputDataBase::reportedSupplementQuantities() const
{
  boost::mutex::scoped_lock lck(reportedSupplementQuantitiesMutex_);
  auto t=reportedSupplementQuantities_;
  for (auto& r: deferredReports_)
      r(t);
  return t;
}



} // namespace insight
