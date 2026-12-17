// test of the GUI-independent parameter set visualizer
// (background computation, receiver interface, cancellation,
// error collection, parameter snapshot, GUI context)

#include "parametersetvisualizer.h"

#include "base/exception.h"
#include "base/parameters/simpleparameter.h"
#include "base/progressdisplayer/textprogressdisplayer.h"

#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>
#include <thread>

using namespace insight;


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}


// parameter set with GUI context (the constructors of ParameterSet are protected)
struct TestParameterSet
    : public ParameterSetWithGUIContext<ParameterSet>
{
    TestParameterSet() {}

    static std::unique_ptr<TestParameterSet> create()
    {
        auto ps = std::make_unique<TestParameterSet>();
        ps->initializeHierarchy();
        return ps;
    }
};

std::unique_ptr<ParameterSet> createSet()
{
    auto ps = TestParameterSet::create();
    ps->insert<DoubleParameter>("a", 1.0, "a");
    ps->insert<VectorParameter>("v", vec3(1,2,3), "v");
    return ps;
}


class Receiver
    : public VisualizationReceiver
{
public:
    std::mutex m;
    std::vector<std::string> points;
    int nFinished=0, nEnded=0, nSid=0;
    std::exception_ptr error;
    InputDataIssueList issues;
    std::atomic<bool> ended{false};

    void addPoint(const std::string& name, const arma::mat&, bool) override
    {
        std::lock_guard<std::mutex> l(m);
        points.push_back(name);
    }
    void addDatum(const std::string&, cad::DatumPtr, bool) override {}
    void addFeature(const std::string&, cad::FeaturePtr, const cad::FeatureVisualizationStyle&) override {}
    void addDataset(const std::string&, vtkSmartPointer<vtkDataObject>) override {}
    void addEvaluation(const std::string&, cad::PostprocActionPtr, bool) override {}

    void supplementedInputDataUpdated(supplementedInputDataBasePtr) override { nSid++; }
    void computationFinished(const InputDataIssueList& i, std::exception_ptr e) override
    {
        nFinished++; issues=i; error=e;
    }
    void computationEnded() override { nEnded++; ended=true; }

    void waitForEnd()
    {
        for (int i=0; i<1000 && !ended; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (!ended)
            throw insight::Exception("computation did not end");
    }
};


// visualizer without supplemented input data
class TestVisualizer
    : public ParameterSetVisualizer
{
public:
    using ParameterSetVisualizer::ParameterSetVisualizer;

    bool failStep=false, throwInSID=false, endless=false;
    double seenA=-1;

    std::shared_ptr<supplementedInputDataBase> computeSupplementedInput() override
    {
        if (throwInSID)
            throw insight::Exception("no input data");
        return nullptr;
    }

    void recreateVisualizationElements() override
    {
        seenA = parameters().get<DoubleParameter>("a")();

        addPoint("p1", vec3(0,0,0));

        step("failing part", [&]()
        {
            if (failStep)
                throw insight::Exception("this part fails");
            addPoint("p2", vec3(1,0,0));
        });

        if (auto *gc = GUIContext())
            gc->addData<VectorParameter>("v", vec3(9,9,9));

        while (endless)
        {
            addPoint("loop", vec3(0,0,0)); // cancellation point
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};


ProgressDisplayer& progress()
{
    return consoleProgressDisplayer;
}



void testSuccess()
{
    ParameterEditSession s(createSet());
    Receiver r;
    TestVisualizer v(s, "", progress());

    v.launch(r);
    // changes after launch do not reach the computation
    s.dataRef().get<DoubleParameter>("a").set(2.0);
    r.waitForEnd();
    v.joinEndedThread();

    check(r.points==std::vector<std::string>({"p1","p2"}), "entities received in order");
    check(r.nFinished==1 && !r.error && r.nEnded==1, "finished without error");
    check(v.isFinished() && !v.isComputationRunning(), "status finished");
    check(v.seenA==1.0, "computation uses the snapshot taken at launch");

    auto *gc = dynamic_cast<ParameterSetGUIContext*>(&s.dataRef());
    auto d = gc->getData<VectorParameter>("v");
    check(bool(d) && d->basePoint(0)==9, "GUI context data attached to the live parameter set");
}



void testPartialFailure()
{
    ParameterEditSession s(createSet());
    Receiver r;
    TestVisualizer v(s, "", progress());
    v.failStep=true;
    v.throwInSID=true;

    v.launch(r);
    r.waitForEnd();
    v.joinEndedThread();

    check(r.points==std::vector<std::string>({"p1"}), "remaining parts visualized");
    check(r.nFinished==1 && bool(r.error), "error reported");
    auto msg = describeException(r.error);
    check(msg.find("failing part")!=std::string::npos
          && msg.find("input data")!=std::string::npos,
          "aggregated error names the failed step and the input data");
    bool hasInputIssue=false;
    for (const auto& i: r.issues)
        if (i.severity==InputDataIssue::Error) hasInputIssue=true;
    check(hasInputIssue, "input data error in issue list");
}



void testCancellation()
{
    ParameterEditSession s(createSet());
    Receiver r;
    TestVisualizer v(s, "", progress());
    v.endless=true;

    v.launch(r);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    check(v.isComputationRunning(), "running");
    v.stopAndWait();

    check(r.nEnded==1 && r.nFinished==0, "cancelled: ended, but not finished");
    check(v.isCancelled() && v.status()==ParameterSetVisualizer::Cancelled
          && !v.isComputationRunning(), "status cancelled");

    // cancelled before launch
    Receiver r2;
    TestVisualizer v2(s, "", progress());
    v2.stopVisualizationComputation();
    v2.launch(r2);
    check(r2.nEnded==1 && r2.nFinished==0 && r2.points.empty(),
          "cancelled before launch: only ended");
}



int main()
{
    try
    {
        testSuccess();
        testPartialFailure();
        testCancellation();
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
