#include "base/exception.h"
#include "base/elementaction.h"
#include "base/parametereditsession.h"
#include "base/parameterset.h"
#include "base/parameters/simpleparameter.h"
#include "base/parameters/arrayparameter.h"
#include "base/parameters/labeledarrayparameter.h"
#include "base/parameters/selectablesubsetparameter.h"

#include <boost/filesystem.hpp>
#include <iostream>
#include <algorithm>

using namespace std;
using namespace insight;
namespace fs = boost::filesystem;


// test of the GUI-independent element actions
// (formerly context menus and buttons of the Qt parameter wrappers)


typedef ParameterEditSession S;


std::unique_ptr<ParameterSet> createSet()
{
    auto ps = ParameterSet::create();
    ps->insert<DoubleParameter>("a", 1.0, "a");
    {
        auto& grp = dynamic_cast<ParameterSet&>(
            ps->insert("grp", *ParameterSet::create("a group")) );
        grp.insert<DoubleParameter>("x", 10.0, "x");
    }
    ps->insert<ArrayParameter>(
        "arr", DoubleParameter(0.0, "prototype"), 2, "an array");
    ps->insert<LabeledArrayParameter>(
        "larr", DoubleParameter(0.0, "prototype"), 2, "a labeled array");
    return ps;
}


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}


std::vector<std::string> ids(const ElementActions& acts)
{
    std::vector<std::string> r;
    for (const auto& a: acts) r.push_back(a.id);
    return r;
}

bool has(const ElementActions& acts, const std::string& id)
{
    auto i=ids(acts);
    return std::find(i.begin(), i.end(), id)!=i.end();
}

const ElementAction& find(const ElementActions& acts, const std::string& id)
{
    for (const auto& a: acts)
        if (a.id==id) return a;
    throw insight::Exception("action not found: "+id);
}

void run(S& s, const std::string& path, const std::string& id,
         const ElementAction::Input& in = ElementAction::Input())
{
    auto acts = s.actions(path);
    auto& a = find(acts, id);
    insight::assertion(a.enabled, "action %s disabled", id.c_str());
    a.execute(in);
}


int arraySize(S& s)
{
    return s.parameterSet().get<ArrayParameter>("arr").size();
}



void testArray()
{
    S s(createSet());

    auto acts = s.actions("arr");
    check(has(acts, "array.append") && has(acts, "array.clear"), "array actions");
    check(find(acts, "array.append").showInEditControls()
          && find(acts, "array.append").showInContextMenu(),
          "array actions in menu and edit controls");

    run(s, "arr", "array.append");
    check(arraySize(s)==3, "append");

    auto eacts = s.actions("arr/1");
    check(has(eacts, "array.element.remove"), "array element action");
    check(!find(eacts, "array.element.remove").showInEditControls(),
          "element removal in context menu only");

    s.dataRef().get<DoubleParameter>("arr/2").set(2.0);
    run(s, "arr/1", "array.element.remove");
    check(arraySize(s)==2
          && s.parameterSet().get<DoubleParameter>("arr/1")()==2.0,
          "remove element");

    run(s, "arr", "array.clear");
    check(arraySize(s)==0, "clear");
    check(!find(s.actions("arr"), "array.clear").enabled, "clear disabled if empty");

    check(s.actions("a").empty(), "no actions for double");
    check(s.actions("does/not/exist").empty(), "no actions for invalid path");
}



void testLabeledArray()
{
    S s(createSet());
    auto& la = s.parameterSet().get<LabeledArrayParameter>("larr");

    check(has(s.actions("larr"), "labeledarray.append"), "labeled array actions");
    run(s, "larr", "labeledarray.append");
    check(la.size()==3, "labeled array append");

    auto label0 = la.childElementName(0);
    auto eacts = s.actions("larr/"+label0);
    check(has(eacts, "labeledarray.element.remove")
          && has(eacts, "labeledarray.element.rename"), "labeled array element actions");

    auto& rename = find(eacts, "labeledarray.element.rename");
    check(rename.inputNeed==ElementAction::InputNeed::Text
          && rename.defaultText==label0, "rename asks for text, default = label");

    ElementAction::Input in;
    in.text = "renamed";
    rename.execute(in);
    auto keys = la.keys();
    check(keys.count("renamed")==1 && keys.count(label0)==0, "rename");

    run(s, "larr/renamed", "labeledarray.element.remove");
    check(la.size()==2 && la.keys().count("renamed")==0, "labeled array element removed");

    run(s, "larr", "labeledarray.clear");
    check(la.size()==0, "labeled array cleared");
}



void testSubsetSaveLoad()
{
    S s(createSet());

    auto acts = s.actions("grp");
    auto& save = find(acts, "subset.save");
    check(save.inputNeed==ElementAction::InputNeed::SaveFile
          && save.readOnly && save.fileFilters.size()==1
          && save.fileFilters[0].extension=="isp", "subset save action");
    check(find(acts, "subset.load").inputNeed==ElementAction::InputNeed::OpenFile,
          "subset load action");

    auto f = fs::temp_directory_path()/fs::unique_path("elementactions-%%%%%%.isp");

    ElementAction::Input in;
    in.file = f;
    run(s, "grp", "subset.save", in);
    check(fs::exists(f), "subset saved");

    s.dataRef().get<DoubleParameter>("grp/x").set(99.0);
    run(s, "grp", "subset.load", in);
    check(s.parameterSet().get<DoubleParameter>("grp/x")()==10.0, "subset loaded");

    fs::remove(f);
}



void testEditingLock()
{
    S s(createSet());
    {
        auto lock = s.disableEditing();
        auto acts = s.actions("grp");
        check(find(acts, "subset.save").enabled, "read-only action enabled while locked");
        check(!find(acts, "subset.load").enabled, "modifying action disabled while locked");
        check(!find(s.actions("arr"), "array.append").enabled, "append disabled while locked");
    }
    check(find(s.actions("arr"), "array.append").enabled, "enabled again after unlock");
}



void testCustomProvider()
{
    int executed=0;
    ElementActionRegistry::addProvider(
        DoubleParameter::typeName_(),
        [&executed](HierarchicalDataEditSession&, const std::string& path, ElementActions& acts)
        {
            ElementAction a;
            a.id = "test.double";
            a.label = "Test "+path;
            a.execute = [&executed](const ElementAction::Input&) { executed++; };
            acts.push_back(a);
        } );

    S s(createSet());
    auto acts = s.actions("grp/x");
    check(acts.size()==1 && acts[0].label=="Test grp/x", "custom provider");
    acts[0].execute(ElementAction::Input());
    check(executed==1, "custom action executed");

    // array elements get the child actions of the array plus those of their type
    auto eacts = s.actions("arr/0");
    check(eacts.size()==2 && eacts[0].id=="array.element.remove"
          && eacts[1].id=="test.double", "child actions first, then type actions");
}



int main()
{
    try
    {
        testArray();
        testLabeledArray();
        testSubsetSaveLoad();
        testEditingLock();
        testCustomProvider();
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
