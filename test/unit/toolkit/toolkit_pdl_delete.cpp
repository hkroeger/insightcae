#include "test_pdl_delete.h"

#include "base/exception.h"
#include "base/progressdisplayer/textprogressdisplayer.h"
#include "base/warningdispatcher.h"

#include <iostream>
#include <algorithm>

using namespace std;
using namespace insight;


// test of the PDL statements "path = delete" (hidden parameters) and "path = default ..."
// and of ParameterSetInput::forward with a modification function


int main(int, char*[])
{
    try
    {
        typedef PDLDeleteDerived::Parameters P;

        // ===== untyped values: conversion errors
        {
            auto bps = PDLDeleteBase::Parameters::makeDefault();
            for (auto c: std::vector<std::pair<std::string,std::string> >{
                     {"flag", "maybe"}, {"choice", "four"}, {"keep", "abc"} })
            {
                bool thrown=false;
                try { bps->get<Parameter>(c.first).setValueFromString(c.second); }
                catch (const insight::Exception& e) { cout<<"expected error: "<<e.what()<<endl; thrown=true; }
                insight::assertion(thrown, "invalid value \"%s\" for %s has to be rejected", c.second.c_str(), c.first.c_str());
            }
        }

        auto defaults = P::makeDefault();
        auto& ps = *defaults;

        // ===== hidden attribute
        for (const std::string p: {"mesh/nlayer", "mesh/tlayer", "L"})
        {
            insight::assertion(
                ps.get<Parameter>(p).isHidden(),
                "parameter %s is expected to be hidden", p.c_str() );
        }
        for (const std::string p: {"mesh", "mesh/lmin", "keep", "own"})
        {
            insight::assertion(
                !ps.get<Parameter>(p).isHidden(),
                "parameter %s is not expected to be hidden", p.c_str() );
        }
        insight::assertion(
            ps.get<Parameter>("mesh/tlayer").description().simpleLatex()=="layer thickness",
            "description of a deleted parameter with constant value has to be preserved" );

        // ===== values: default of the base class or the constant from the PDL
        insight::assertion(ps.getInt("mesh/nlayer")==4, "expected base default for nlayer");
        insight::assertion(ps.getDouble("mesh/tlayer")==0.4, "expected constant from PDL for tlayer");
        insight::assertion(ps.getDouble("L")==1.0, "expected base default for L");
        insight::assertion(ps.getDouble("keep")==5.0, "expected changed default for keep");
        insight::assertion(ps.getBool("flag")==true, "expected changed default for flag");
        insight::assertion(ps.get<SelectionParameter>("choice").selection()=="two", "expected changed default for choice");
        insight::assertion(arma::norm(ps.getVector("dir")-vec3(0,1,0))<1e-12, "expected changed default for dir");
        insight::assertion(ps.getString("label")=="b c", "expected changed default for label");
        insight::assertion(ps.getInt("mesh/lmin")==6, "expected addTo_makeDefault to override the changed default of lmin");
        insight::assertion(
            ps.get<Parameter>("keep").description().simpleLatex()=="a parameter, which is not deleted",
            "description of a parameter with changed default has to be preserved" );
        insight::assertion(
            PDLDeleteBase::Parameters::makeDefault()->getDouble("keep")==2.0,
            "default of the base class must not be changed" );
        {
            P p;
            insight::assertion(p.mesh.nlayer==4, "static nlayer");
            insight::assertion(p.mesh.tlayer==0.4, "static tlayer");
            insight::assertion(p.L==1.0, "static L");
            insight::assertion(p.own==3.0, "static own");
            insight::assertion(p.keep==5.0, "static keep");
            insight::assertion(p.mesh.lmin==6, "static lmin");
        }

        // ===== write: hidden parameters are omitted
        std::string xml;
        ps.saveToString(xml);
        cout<<xml<<endl;
        insight::assertion(xml.find("\"nlayer\"")==std::string::npos, "nlayer must not be written");
        insight::assertion(xml.find("\"tlayer\"")==std::string::npos, "tlayer must not be written");
        insight::assertion(xml.find("name=\"L\"")==std::string::npos, "L must not be written");
        insight::assertion(xml.find("\"lmin\"")!=std::string::npos, "lmin has to be written");
        insight::assertion(xml.find("\"keep\"")!=std::string::npos, "keep has to be written");

        // ===== read a file of the base class, which contains the deleted parameters
        {
            auto bps = PDLDeleteBase::Parameters::makeDefault();
            bps->setInt("mesh/nlayer", 7);
            bps->setDouble("mesh/tlayer", 0.9);
            bps->setDouble("L", 5.0);
            bps->setDouble("keep", 9.0);
            std::string bxml;
            bps->saveToString(bxml);

            auto rps = P::makeDefault();
            Parameter::MissingNodesExpected mne; // "own" is not in the file
            rps->readFromString(bxml);
            insight::assertion(rps->getInt("mesh/nlayer")==4, "hidden nlayer must not be read");
            insight::assertion(rps->getDouble("mesh/tlayer")==0.4, "hidden tlayer must not be read");
            insight::assertion(rps->getDouble("L")==1.0, "hidden L must not be read");
            insight::assertion(rps->getDouble("keep")==9.0, "keep has to be read");
            insight::assertion(rps->get<Parameter>("L").isHidden(), "L has to stay hidden after reading");

            // round trip of the derived set
            auto rps2 = P::makeDefault();
            rps2->readFromString(xml);
            insight::assertion(rps2->getInt("mesh/nlayer")==4, "round trip nlayer");

            // ===== copyMatching keeps hidden values and reports them
            auto cps = P::makeDefault();
            hierarchicalData::Element::IgnoredPaths ignored;
            cps->copyMatching(*bps, &ignored);
            for (auto& i: ignored) cout<<"ignored: "<<i<<endl;
            insight::assertion(cps->getInt("mesh/nlayer")==4, "copyMatching must not change hidden nlayer");
            insight::assertion(cps->getDouble("keep")==9.0, "copyMatching has to copy keep");
            insight::assertion(
                std::find(ignored.begin(), ignored.end(), "mesh/nlayer (hidden)")!=ignored.end(),
                "hidden nlayer has to be reported by copyMatching" );
            insight::assertion(cps->get<Parameter>("mesh/nlayer").isHidden(), "nlayer has to stay hidden after copyMatching");
        }

        // ===== deletions are inherited by further derived sets
        {
            auto d2 = PDLDeleteDerived2::Parameters::makeDefault();
            insight::assertion(d2->get<Parameter>("mesh/nlayer").isHidden(), "Derived2: nlayer hidden");
            insight::assertion(d2->getDouble("mesh/tlayer")==0.4, "Derived2: tlayer constant");
            insight::assertion(!d2->get<Parameter>("mesh/extra").isHidden(), "Derived2: extra not hidden");
        }

        // ===== modification on the way down the constructor chain
        {
            int nWarnings=0;
            ScopedWarningRecorder rec(
                [&nWarnings](const insight::Exception& w)
                { cout<<"recorded warning: "<<w.what()<<endl; ++nWarnings; } );

            ParameterSetInput ip3;
            {
                ParameterSetInput ip(ps);
                auto ip2 = ip.forward<P>(
                    [](P& p) { p.mesh.nlayer = 2*p.mesh.lmin+7; } );

                insight::assertion(nWarnings==0, "modifying a hidden parameter must not warn");
                insight::assertion(ip2.pAs<P>().mesh.nlayer==19, "static parameters have to be modified");
                insight::assertion(ip2.parameterSet().getInt("mesh/nlayer")==19, "parameter set has to be updated");
                insight::assertion(ip2.parameterSet().get<Parameter>("mesh/nlayer").isHidden(), "nlayer has to stay hidden");
                insight::assertion(ps.getInt("mesh/nlayer")==4, "source parameter set must not be modified");

                // modification of a presented parameter
                auto ipw = ip2.clone().forward<P>( [](P& p) { p.keep = 0.; } );
                insight::assertion(nWarnings==1, "modifying a presented parameter has to warn");

                // the owned copy has to survive further forwarding
                ip3 = ip2.forward<P>();
            }
            insight::assertion(ip3.parameterSet().getInt("mesh/nlayer")==19, "forwarded parameter set");

            // ... and has to be kept alive by a supplementedInputData
            auto sid = std::make_unique<supplementedInputDataDerived<P> >(
                ParameterSetInput(ps).forward<P>( [](P& p) { p.L = 42.; } ),
                boost::filesystem::path("."),
                *consoleProgressDisplayer.forkNewAction(1, "test") );
            insight::assertion(sid->p().L==42., "sid static parameters");
            insight::assertion(sid->parameters().getDouble("L")==42., "sid parameter set");
        }

        cout<<"all tests passed"<<endl;
    }
    catch (const std::exception& e)
    {
        cerr<<e.what()<<endl;
        return -1;
    }
    return 0;
}
