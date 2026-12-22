#include "base/exception.h"
#include "base/parametereditsession.h"
#include "base/parameterset.h"
#include "base/parameters/simpleparameter.h"
#include "base/parameters/arrayparameter.h"
#include "base/parameters/labeledarrayparameter.h"
#include "base/parameters/selectablesubsetparameter.h"

#include <iostream>

using namespace std;
using namespace insight;


// test of the GUI-independent drag/drop rules and structure edits
// of the parameter edit session


typedef ParameterEditSession S;
typedef ParameterEditSession::DropKind DK;


std::unique_ptr<ParameterSet> createSet()
{
    auto ps = ParameterSet::create();
    ps->insert<DoubleParameter>("a", 1.0, "a");
    ps->insert<DoubleParameter>("b", 2.0, "b");
    ps->insert<IntParameter>("i", 3, "i");
    {
        auto& grp = dynamic_cast<ParameterSet&>(
            ps->insert("grp", *ParameterSet::create("a group")) );
        grp.insert<DoubleParameter>("x", 10.0, "x");
        grp.insert<DoubleParameter>("y", 20.0, "y");
    }
    {
        auto& grp2 = dynamic_cast<ParameterSet&>(
            ps->insert("grp2", *ParameterSet::create("another group")) );
        grp2.insert<DoubleParameter>("x", 11.0, "x");
        grp2.insert<DoubleParameter>("z", 30.0, "z");
    }
    {
        auto& arr = ps->insert<ArrayParameter>(
            "arr", DoubleParameter(0.0, "prototype"), 0, "an array");
        for (double v: {100., 101., 102.})
            arr.appendValue(std::make_unique<DoubleParameter>(v, "element"));
    }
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

double dv(S& s, const std::string& path)
{
    return s.parameterSet().get<DoubleParameter>(path)();
}

const ArrayParameter& arr(S& s)
{
    return s.parameterSet().get<ArrayParameter>("arr");
}

std::vector<double> arrValues(S& s)
{
    std::vector<double> r;
    for (int i=0; i<arr(s).size(); ++i)
        r.push_back(dv(s, "arr/"+std::to_string(i)));
    return r;
}



void testDropKinds()
{
    S s(createSet());

    auto dbl = s.serializeElements({"a"});
    auto grp = s.serializeElements({"grp"});
    auto two = s.serializeElements({"a", "b"});
    auto mixed = s.serializeElements({"a", "i"});

    check(s.dropKind("arr", dbl)==DK::IntoContainer, "double into array");
    check(s.dropKind("arr", two)==DK::IntoContainer, "two doubles into array");
    check(s.dropKind("arr", mixed)==DK::Incompatible, "mixed types into array");
    check(s.dropKind("larr", dbl)==DK::IntoContainer, "double into labeled array");
    check(s.dropKind("b", dbl)==DK::SetValue, "double onto double");
    check(s.dropKind("i", dbl)==DK::Incompatible, "double onto int");
    check(s.dropKind("grp2", grp)==DK::IntoSubset, "subset onto subset");
    check(s.dropKind("grp2", dbl)==DK::Incompatible, "double onto subset");
    check(s.dropKind("a", "no xml")==DK::Incompatible, "invalid data");
    check(s.dropKind("does/not/exist", dbl)==DK::Incompatible, "invalid target");
}



void testDrops()
{
    S s(createSet());

    auto r = s.drop("b", s.serializeElements({"a"}));
    check(r.kind==DK::SetValue && !r.sourcesMayBeRemoved && r.errors.empty()
          && dv(s, "b")==1.0, "set value");

    r = s.drop("i", s.serializeElements({"a"}));
    check(r.kind==DK::Incompatible && r.errors.size()==1
          && r.errors[0].first=="i", "incompatible drop reports error");

    r = s.drop("grp2", s.serializeElements({"grp"}));
    check(r.kind==DK::IntoSubset && dv(s, "grp2/x")==10.0
          && dv(s, "grp2/z")==30.0, "matching subset entries assigned");

    r = s.drop("arr", s.serializeElements({"a", "grp/y"}));
    check(r.kind==DK::IntoContainer && r.sourcesMayBeRemoved, "append into array");
    check(arrValues(s)==std::vector<double>({100,101,102,1,20}), "appended in order");

    r = s.drop("arr", s.serializeElements({"grp/x", "grp/y"}), 1);
    check(arrValues(s)==std::vector<double>({100,10,20,101,102,1,20}),
          "inserted at row, in order");

    auto& la = s.parameterSet().get<LabeledArrayParameter>("larr");
    r = s.drop("larr", s.serializeElements({"a"}));
    check(r.kind==DK::IntoContainer && la.size()==3, "append into labeled array");
    r = s.drop("larr", s.serializeElements({"a"}), 0);
    check(la.size()==4, "insert into labeled array with unique label");

    {
        auto lock = s.disableEditing();
        auto n=arr(s).size();
        r = s.drop("arr", s.serializeElements({"a"}));
        check(arr(s).size()==n && !r.sourcesMayBeRemoved, "no drop while editing disabled");
    }
}



void testMove()
{
    S s(createSet());

    // move within the array: last element to the front
    auto r = s.moveElement("arr/2", "arr", 0);
    check(r.sourcesMayBeRemoved && arrValues(s)==std::vector<double>({102,100,101}),
          "move within array");

    // move to the end
    s.moveElement("arr/0", "arr", -1);
    check(arrValues(s)==std::vector<double>({100,101,102}), "move to end");

    // non-removable source: copied
    s.moveElement("a", "arr", -1);
    check(arrValues(s)==std::vector<double>({100,101,102,1}) && dv(s, "a")==1.0,
          "non-removable source is copied");

    // array element into labeled array: removed from the array
    auto& la = s.parameterSet().get<LabeledArrayParameter>("larr");
    s.moveElement("arr/3", "larr", -1);
    check(la.size()==3 && arr(s).size()==3, "move between containers");
}



void testStructureEdits()
{
    S s(createSet());

    check(s.canRemoveElement("arr/1"), "array element removable");
    check(!s.canRemoveElement("a") && !s.canRemoveElement("arr")
          && !s.canRemoveElement("nothing"), "other elements not removable");

    s.removeElement("arr/1");
    check(arrValues(s)==std::vector<double>({100,102}), "remove array element");

    s.insertArrayElement("arr", DoubleParameter(5.0, "new"));
    check(arrValues(s)==std::vector<double>({100,102,5}), "append via array path");
    s.insertArrayElement("arr/1", DoubleParameter(6.0, "new"));
    check(arrValues(s)==std::vector<double>({100,6,102,5}), "insert before element");

    auto& la = s.parameterSet().get<LabeledArrayParameter>("larr");
    auto l0 = la.childElementName(0);
    check(s.isLabelEditable("larr/"+l0) && !s.isLabelEditable("arr/0")
          && !s.isLabelEditable("a"), "label editable only in labeled arrays");
    s.changeLabel("larr/"+l0, "new_label");
    check(la.hasKey("new_label") && !la.hasKey(l0), "label changed");
    check(s.canRemoveElement("larr/new_label"), "labeled array element removable");
    s.removeElement("larr/new_label");
    check(la.size()==1, "labeled array element removed");
}



int main()
{
    try
    {
        testDropKinds();
        testDrops();
        testMove();
        testStructureEdits();
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
