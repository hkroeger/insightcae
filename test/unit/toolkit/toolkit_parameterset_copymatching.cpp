#include "base/exception.h"
#include "base/parameterset.h"
#include "base/parameters/simpleparameter.h"
#include "base/parameters/arrayparameter.h"
#include "base/parameters/selectablesubsetparameter.h"

#include <iostream>
#include <algorithm>

using namespace std;
using namespace insight;


// test of ParameterSet::copyMatching with report of the parameters
// in the source set, which have no counterpart in the target
// (used by "merge other parameter set into current" in the workbench)


std::unique_ptr<ParameterSet> createSet(bool other)
{
    auto ps = ParameterSet::create();

    ps->insert<DoubleParameter>("dbl", other ? 10.0 : 1.0, "a double");
    if (other)
    {
        ps->insert<DoubleParameter>("extra", 1.0, "only in other");
        // same name, different type
        ps->insert("typed", StringParameter(std::string("abc"), std::string("a string")));
    }
    else
    {
        ps->insert<DoubleParameter>("typed", 2.0, "a double");
    }

    {
        auto& grp = dynamic_cast<ParameterSet&>(
            ps->insert("grp", *ParameterSet::create("a group")) );
        grp.insert<DoubleParameter>("inner", other ? 20.0 : 2.0, "a double in a group");
        if (other)
            grp.insert<DoubleParameter>("innerExtra", 2.5, "only in other");
    }

    for (const std::string sn: {"sel", "selUnknown"})
    {
        auto& ssp = ps->insert<SelectableSubsetParameter>(
            sn, "a selectable subset");

        auto a = ParameterSet::create("alternative A");
        a->insert<DoubleParameter>("p", 3.0, "p in A");
        ssp.addItem("A", std::move(a));

        auto b = ParameterSet::create("alternative B");
        b->insert<DoubleParameter>("q", other ? 30.0 : 3.0, "q in B");
        if (other)
            b->insert<DoubleParameter>("qExtra", 3.5, "only in other");
        ssp.addItem("B", std::move(b));

        if (other && sn=="selUnknown")
        {
            auto c = ParameterSet::create("alternative C");
            ssp.addItem("C", std::move(c));
            ssp.setSelection("C");
        }
        else
        {
            ssp.setSelection(other ? "B" : "A");
        }
    }

    {
        auto proto = ParameterSet::create("element");
        proto->insert<DoubleParameter>("v", 0.0, "value");
        if (other)
            proto->insert<DoubleParameter>("vExtra", 0.0, "only in other");
        auto& arr = ps->insert<ArrayParameter>(
            "arr", *proto, other ? 2 : 1, "an array");
        if (other)
        {
            dynamic_cast<DoubleParameter&>(
                arr.elementRef(1).getByPath("v")).set(5.0);
        }
    }

    return ps;
}


int main()
{
    try
    {
        auto target = createSet(false);
        auto source = createSet(true);

        hierarchicalData::Element::IgnoredPaths ignored;
        target->copyMatching(*source, &ignored);

        std::cout<<"ignored:"<<std::endl;
        for (const auto& p: ignored)
            std::cout<<"  "<<p<<std::endl;

        auto has = [&](const std::string& prefix)
        {
            return std::count_if(
                ignored.begin(), ignored.end(),
                [&](const std::string& p) { return p.rfind(prefix, 0)==0; } );
        };

        std::vector<std::string> expected = {
            "extra", "typed (type", "grp/innerExtra",
            "sel/qExtra", "selUnknown (selection \"C\"",
            "arr/0/vExtra", "arr/1/vExtra" };
        for (const auto& e: expected)
        {
            insight::assertion(has(e)==1,
                "expected exactly one ignored entry starting with \"%s\"", e.c_str());
        }
        insight::assertion(ignored.size()==expected.size(),
            "expected %d ignored entries, got %d",
            int(expected.size()), int(ignored.size()) );

        // matching values were copied
        insight::assertion(target->getDouble("dbl")==10.0, "dbl not copied");
        insight::assertion(target->getDouble("grp/inner")==20.0, "grp/inner not copied");
        insight::assertion(target->getDouble("typed")==2.0, "typed must be untouched");
        insight::assertion(
            target->get<SelectableSubsetParameter>("sel").selection()=="B",
            "sel selection not copied");
        insight::assertion(target->getDouble("sel/q")==30.0, "sel/q not copied");
        insight::assertion(
            target->get<SelectableSubsetParameter>("selUnknown").selection()=="A",
            "selUnknown selection must be kept");
        insight::assertion(
            target->get<ArrayParameter>("arr").size()==2, "array not resized");
        insight::assertion(target->getDouble("arr/1/v")==5.0, "arr/1/v not copied");

        // without collector: no exception, same result
        {
            auto t2 = createSet(false);
            t2->copyMatching(*source);
            insight::assertion(t2->getDouble("dbl")==10.0, "dbl not copied (no collector)");
        }

        // identical sets: nothing ignored
        {
            auto t3 = createSet(false);
            hierarchicalData::Element::IgnoredPaths ign3;
            t3->copyMatching(*createSet(false), &ign3);
            insight::assertion(ign3.empty(), "nothing must be ignored for identical sets");
        }
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
