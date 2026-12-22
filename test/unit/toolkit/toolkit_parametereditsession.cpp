#include "base/exception.h"
#include "base/parametereditsession.h"
#include "base/parameterset.h"
#include "base/parameters/simpleparameter.h"
#include "base/parameters/arrayparameter.h"
#include "base/parameters/spatialtransformationparameter.h"
#include "base/spatialtransformation.h"

#include <iostream>

using namespace std;
using namespace insight;


// test of the GUI-independent parameter edit session
// (defaults, modification state cache, display hints, summary texts,
// propositions), which is shared by the Qt workbench and the web frontend


typedef ParameterEditSession S;


std::unique_ptr<ParameterSet> createSet()
{
    auto ps = ParameterSet::create();
    ps->insert<DoubleParameter>("a", 1.0, "a");
    ps->insert<BoolParameter>("flag", true, "a flag");
    ps->insert<DoubleParameter>("necessary", 0.0, "necessary", false, false, true);
    ps->insert<DoubleParameter>("hidden", 0.0, "hidden", true, false, false);
    ps->insert<DoubleParameter>("expert", 0.0, "expert", false, true, false);
    ps->insert<SpatialTransformationParameter>("trsf", "a transformation");
    {
        auto& grp = dynamic_cast<ParameterSet&>(
            ps->insert("grp", *ParameterSet::create("a group")) );
        grp.insert<DoubleParameter>("x", 10.0, "x");
        grp.insert<DoubleParameter>("y", 20.0, "y");
    }
    {
        auto proto = ParameterSet::create("element");
        proto->insert<DoubleParameter>("v", 0.0, "value");
        ps->insert<ArrayParameter>("arr", *proto, 2, "an array");
    }
    return ps;
}


DoubleParameter& dp(S& s, const std::string& path)
{
    return s.dataRef().get<DoubleParameter>(path);
}

const hierarchicalData::Element& el(S& s, const std::string& path)
{
    return s.parameterSet().get<Parameter>(path);
}

bool modified(S& s, const std::string& path)
{
    return s.isModified(el(s, path));
}


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}



void testSummaryTexts()
{
    S s(createSet());

    check(s.displayHints(el(s, "a")).summaryText=="1", "double summary");
    check(s.displayHints(el(s, "flag")).summaryText=="true", "bool summary true");
    s.dataRef().get<BoolParameter>("flag").set(false);
    check(s.displayHints(el(s, "flag")).summaryText=="false", "bool summary false");
    check(s.displayHints(el(s, "arr")).summaryText=="array[2]", "array summary");
    check(s.displayHints(el(s, "grp")).summaryText.empty(), "subset summary empty");
    check(s.displayHints(el(s, "trsf")).summaryText=="identity", "identity transform summary");

    s.dataRef().get<SpatialTransformationParameter>("trsf")
        .set(SpatialTransformation(vec3(1,2,3)));
    auto st=s.displayHints(el(s, "trsf")).summaryText;
    check(st=="+[1 2 3]", "translation summary ("+st+")");
}



void testDisplayFlags()
{
    S s(createSet());

    auto n=s.displayHints(el(s, "necessary"));
    check(n.necessary && !n.hidden && !n.expert, "necessary flag");
    auto h=s.displayHints(el(s, "hidden"));
    check(!h.necessary && h.hidden && !h.expert, "hidden flag");
    auto e=s.displayHints(el(s, "expert"));
    check(!e.necessary && !e.hidden && e.expert, "expert flag");
    auto a=s.displayHints(el(s, "a"));
    check(!a.necessary && !a.hidden && !a.expert && !a.modified, "plain parameter");
    check(a.iconPath.empty(), "no icon");
}



void testModificationCache()
{
    S s(createSet());

    check(s.hasDefaultParameterSet(), "initial values are the defaults");
    check(!modified(s, "a") && !modified(s, "grp") && !modified(s, "grp/x"),
          "initially unmodified");

    dp(s, "a").set(2.0);
    check(modified(s, "a"), "modified after change");
    check(s.displayHints(el(s, "a")).modified, "display hint modified");
    check(!modified(s, "grp"), "sibling unaffected");

    // cache parent state first, then change child
    check(!modified(s, "grp"), "group unmodified (cached)");
    dp(s, "grp/x").set(11.0);
    check(modified(s, "grp/x") && modified(s, "grp"),
          "child change invalidates parent state");

    dp(s, "grp/x").set(10.0);
    check(!modified(s, "grp/x") && !modified(s, "grp"), "reverted");

    check(!modified(s, "arr"), "array unmodified");
    s.dataRef().get<ArrayParameter>("arr").appendEmpty();
    check(modified(s, "arr"), "array modified after append");
    // new array elements are compared with the array's default element
    check(!modified(s, "arr/2"), "appended element with default value is unmodified");
    dp(s, "arr/2/v").set(1.0);
    check(modified(s, "arr/2"), "appended element modified after change");
    s.dataRef().get<ArrayParameter>("arr").eraseValue(2);
    check(!modified(s, "arr"), "array unmodified after removal");
}



void testDefaults()
{
    auto defaults = createSet();
    auto values = createSet();
    values->get<DoubleParameter>("a").set(5.0);

    S s(std::move(values), *defaults);
    check(modified(s, "a"), "explicit defaults: a modified");

    // assign new values, keep defaults
    auto v2 = createSet();
    v2->get<DoubleParameter>("grp/y").set(21.0);
    s.assignParameterValues(*v2);
    check(!modified(s, "a") && modified(s, "grp/y"),
          "assign values keeps defaults");

    // new values become the defaults
    auto v3 = createSet();
    v3->get<DoubleParameter>("a").set(7.0);
    s.resetParameterValues(*v3);
    check(dp(s, "a")()==7.0 && !modified(s, "a"),
          "reset values without defaults: values are the defaults");

    // reset with separate defaults
    s.resetParameterValues(*v3, *defaults);
    check(modified(s, "a"), "reset values with defaults");
}



void testUndoAndReset()
{
    S s(createSet());

    dp(s, "a").set(2.0);
    s.recordUndoState("set a");
    check(modified(s, "a"), "modified before undo");
    s.undo();
    check(dp(s, "a")()==1.0 && !modified(s, "a"), "undo: unmodified");
    s.redo();
    check(modified(s, "a"), "redo: modified");

    // replace the data: cache must follow the new structure
    s.resetData(createSet());
    check(!modified(s, "a"), "new data unmodified");
    dp(s, "a").set(3.0);
    check(modified(s, "a"), "change after resetData is tracked");
}



void testAnalysisNameAndPropositions()
{
    S s(createSet());
    check(s.analysisName().empty(), "no analysis name for plain set");
    check(s.propositions("a")->size()==0, "no propositions without analysis");

    auto props = ParameterSet::create();
    props->insert<DoubleParameter>("small", 0.5, "small");
    props->insert<BoolParameter>("wrongType", false, "wrong type");

    s.applyProposition("a", *props, "small");
    check(dp(s, "a")()==0.5, "proposition applied");

    bool thrown=false;
    try { s.applyProposition("a", *props, "wrongType"); }
    catch (const insight::Exception&) { thrown=true; }
    check(thrown && dp(s, "a")()==0.5, "proposition of wrong type rejected");

    {
        auto lock=s.disableEditing();
        props->get<DoubleParameter>("small").set(0.25);
        s.applyProposition("a", *props, "small");
        check(dp(s, "a")()==0.5, "no proposition applied while editing disabled");
    }

    // (the analysis name of an AnalysisParameterSet requires
    // a registered analysis, not tested here)
}



int main()
{
    try
    {
        testSummaryTexts();
        testDisplayFlags();
        testModificationCache();
        testDefaults();
        testUndoAndReset();
        testAnalysisNameAndPropositions();
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
