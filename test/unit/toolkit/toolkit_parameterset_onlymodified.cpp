#include "base/exception.h"
#include "base/parameterset.h"
#include "base/parameters/simpleparameter.h"
#include "base/parameters/arrayparameter.h"
#include "base/parameters/selectablesubsetparameter.h"
#include "base/warningdispatcher.h"

#include <iostream>
#include <sstream>

using namespace std;
using namespace insight;


// test of saving only the parameters which differ from the defaults
// (unmodifiedParametersFilter) and of reading such sparse files
// without warnings (Parameter::MissingNodesExpected)

std::unique_ptr<ParameterSet> createTestSet()
{
    auto ps = ParameterSet::create();

    ps->insert<DoubleParameter>("dbl", 1.0, "a double");
    ps->insert<DoubleParameter>("dbl2", 1.5, "another double");

    {
        auto& grp = dynamic_cast<ParameterSet&>(
            ps->insert("grp", *ParameterSet::create("a group")) );
        grp.insert<DoubleParameter>("inner", 2.0, "a double in a group");
        grp.insert<DoubleParameter>("inner2", 2.5, "another double in a group");
    }

    {
        auto& grp = dynamic_cast<ParameterSet&>(
            ps->insert("untouched", *ParameterSet::create("an unmodified group")) );
        grp.insert<DoubleParameter>("x", 4.0, "a double");
    }

    {
        auto& ssp = ps->insert<SelectableSubsetParameter>(
            "sel", "a selectable subset");

        auto a = ParameterSet::create("alternative A");
        a->insert<DoubleParameter>("p", 3.0, "p in A");
        ssp.addItem("A", std::move(a));

        auto b = ParameterSet::create("alternative B");
        b->insert<DoubleParameter>("q", 3.0, "q in B");
        ssp.addItem("B", std::move(b));

        ssp.setSelection("A");
    }

    {
        auto& arr = ps->insert<ArrayParameter>(
            "arr", DoubleParameter(0.0, "prototype"), 0, "an array");
        arr.appendValue(std::make_unique<DoubleParameter>(5.0, "element"));
    }

    return ps;
}


std::string toXML(const ParameterSet& ps, const hierarchicalData::Filter& f)
{
    std::ostringstream os;
    ps.saveToStream(os, hierarchicalData::Element::OutputProperties(f));
    return os.str();
}


bool contains(const std::string& xml, const std::string& name)
{
    return xml.find("name=\""+name+"\"")!=std::string::npos;
}


int readBack(ParameterSet& target, const std::string& xml)
{
    int nWarnings=0;
    ScopedWarningRecorder rec(
        [&nWarnings](const insight::Exception& w)
        {
            std::cout<<"warning: "<<w.message()<<std::endl;
            ++nWarnings;
        } );
    std::istringstream is(xml);
    target.readFromStream(is);
    return nWarnings;
}


int main()
{
    try
    {
        auto defaults = createTestSet();

        // nothing modified: nothing to write
        {
            auto ps = defaults->cloneAs<ParameterSet>();
            auto f = unmodifiedParametersFilter(*ps, *defaults);
            auto xml = toXML(*ps, f);
            std::cout<<xml<<std::endl;
            for (const auto& n: {"dbl", "dbl2", "grp", "untouched", "sel", "arr"})
            {
                insight::assertion(!contains(xml, n),
                    "unmodified parameter %s must not be written", n);
            }
        }

        // some modifications
        auto ps = defaults->cloneAs<ParameterSet>();
        ps->setDouble("dbl", 10.);
        ps->setDouble("grp/inner", 20.);
        ps->get<SelectableSubsetParameter>("sel").setSelection("B");
        ps->get<ArrayParameter>("arr").appendValue(
            std::make_unique<DoubleParameter>(6.0, "element"));

        auto f = unmodifiedParametersFilter(*ps, *defaults);
        auto xml = toXML(*ps, f);
        std::cout<<xml<<std::endl;

        for (const auto& n: {"dbl", "grp", "inner", "sel", "q", "arr"})
        {
            insight::assertion(contains(xml, n),
                "modified parameter %s must be written", n);
        }
        for (const auto& n: {"dbl2", "inner2", "untouched", "x"})
        {
            insight::assertion(!contains(xml, n),
                "unmodified parameter %s must not be written", n);
        }

        // read back into the defaults: complete parameter set restored
        {
            auto r = defaults->cloneAs<ParameterSet>();
            int nw;
            {
                Parameter::MissingNodesExpected mne;
                nw = readBack(*r, xml);
            }
            insight::assertion(nw==0,
                "expected no warnings while reading sparse file, got %d", nw);
            insight::assertion(!r->isDifferent(*ps),
                "read back parameter set differs from the saved one");
            insight::assertion(
                r->getDouble("dbl2")==1.5 && r->getDouble("grp/inner2")==2.5,
                "unmodified parameters must keep their default values");
        }

        // without the scope, missing nodes are reported
        {
            auto r = defaults->cloneAs<ParameterSet>();
            int nw = readBack(*r, xml);
            insight::assertion(nw>0,
                "expected warnings about missing nodes outside MissingNodesExpected scope");
        }
        insight::assertion(Parameter::warnAboutMissingNodes(),
            "MissingNodesExpected scope must end with its lifetime");
    }
    catch (const std::exception& e)
    {
        cerr<<e.what()<<endl;
        return -1;
    }
    return 0;
}
