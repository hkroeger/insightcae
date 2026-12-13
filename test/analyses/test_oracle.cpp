/*
 * unit test of the learning of constraints from the input data validation
 * (oracle) during the generation of the test configurations.
 *
 * Uses the factors of the manifest of "Dummy Analysis" (add-on insight-dummies,
 * module "dummies" has to be loaded) with synthetic oracles, i.e. independent
 * of the real constraints of the analysis.
 *
 * usage: test_oracle <dir of DummyAnalysis.features>
 */

#include "featuremanifest.h"

#include "base/exception.h"

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"

#include <iostream>
#include <fstream>

#include "base/parameterset.h"

using namespace insight::featuremanifest;
namespace fs = boost::filesystem;

namespace {

int failures=0;

void expect(bool ok, const std::string& what)
{
    if (!ok)
    {
        std::cerr << "FAILED: " << what << std::endl;
        ++failures;
    }
    else
        std::cout << "ok: " << what << std::endl;
}

std::string value(const Assignments& a, const std::string& path)
{
    for (const auto& p: a)
        if (p.first==path) return p.second;
    return std::string();
}

/**
 * value of a path in a (partial) assignment, else the base value
 */
struct Values
{
    const Assignments& a;
    std::map<std::string, std::string> base;
    std::string operator()(const std::string& p) const
    {
        auto v=value(a, p);
        if (!v.empty()) return v;
        auto i=base.find(p);
        return i==base.end() ? std::string() : i->second;
    }
};

std::map<std::string, std::string> baseValues()
{
    // DummyAnalysis.base.ist
    return {
        {"anArray", "#2"}, {"anArray2", "#2"}, {"anotherArray", "#2"},
        {"selsubset", "one"}, {"emitError", "false"},
        {"emitThreshold", "thresholdByExecutionTime"}
    };
}

OracleVerdict reject(const std::string& id, std::vector<std::string> blame={})
{
    OracleVerdict v;
    v.result=OracleVerdict::Rejected;
    v.id=id;
    v.message="synthetic "+id;
    v.blame=blame;
    v.violated.insert(id);
    return v;
}

const LearnedConstraint* findLearned(const ConfigurationSet& cs, const std::string& id)
{
    for (const auto& l: cs.learned)
        if (l.id==id) return &l;
    return nullptr;
}

std::string tupleOf(const ConfigurationSet& cs, const std::string& id)
{
    auto* l=findLearned(cs, id);
    return l ? l->tupleString() : std::string("(not learned)");
}

} // anonymous namespace


int main(int argc, char* argv[])
{
    try
    {
        if (argc<2)
        {
            std::cerr << "usage: test_oracle <dir of DummyAnalysis.features>" << std::endl;
            return 2;
        }
        fs::path dir=fs::absolute(argv[1]);

        auto mi=ModuleInfo::fromLoader();
        if (!mi.isLoaded("dummies"))
        {
            std::cout << "SKIPPED: module dummies is not loaded" << std::endl;
            return 77;
        }

        Repository repo;
        Diagnostics rd;
        repo.load({Registration{"dummies", dir}}, rd);
        const Manifest* m=repo.byFile(dir/"DummyAnalysis.features");
        if (!m) throw insight::Exception("DummyAnalysis.features not found in %s", dir.string().c_str());
        Diagnostics d;
        auto em=resolve(repo, *m, mi, d);
        if (!em.baseParameters) throw insight::Exception("could not resolve the manifest");

        auto base=baseValues();

        // ---------------------------------------------------------------
        // 1. A=selsubset=two & anArray=#0 (with blame),
        //    anArray2=#0 & emitThreshold=absoluteThreshold (without blame: shrinking)
        //    anotherArray=#0 & anArray2=#2 (base value of anArray2 involved: generalization)
        int calls=0;
        Oracle o1=[&](const Assignments& a)
        {
            ++calls;
            Values val{a, base};
            OracleVerdict v;
            std::vector<OracleVerdict> vs;
            if (val("selsubset")=="two" && val("anArray")=="#0")
                vs.push_back(reject("c.blamed", {"selsubset", "anArray"}));
            if (val("anArray2")=="#0" && val("emitThreshold")=="absoluteThreshold")
                vs.push_back(reject("c.shrunk"));
            if (val("anotherArray")=="#0" && val("anArray2")=="#2")
                vs.push_back(reject("c.generalized", {"anotherArray"}));
            if (vs.empty()) return v;
            v=vs.front();
            for (const auto& x: vs) v.violated.insert(x.id);
            return v;
        };
        GenerationOptions opts;
        opts.oracle=&o1;
        Diagnostics d1;
        auto cs1=generateConfigurations(em, d1, opts);

        expect(d1.errors.empty(), "learning: no errors");
        expect(cs1.learned.size()==3, "learning: 3 constraints learned");
        expect(tupleOf(cs1, "c.blamed")=="anArray=#0 selsubset=two",
               "blamed tuple: "+tupleOf(cs1, "c.blamed"));
        expect(tupleOf(cs1, "c.shrunk")=="anArray2=#0 emitThreshold=absoluteThreshold",
               "shrunk tuple: "+tupleOf(cs1, "c.shrunk"));
        expect(tupleOf(cs1, "c.generalized")=="anArray2=#2 anotherArray=#0",
               "generalized tuple (base value of anArray2 included): "+tupleOf(cs1, "c.generalized"));
        expect(cs1.nNewConstraints()==3, "new constraints are not approved");

        int nvio=0;
        for (const auto& c: cs1.configurations)
        {
            if (c.kind=="positive")
                expect(o1(c.assignments).result==OracleVerdict::Accepted,
                       "positive "+c.id+" is accepted by the oracle");
            if (!c.issue.empty())
            {
                ++nvio;
                expect(o1(c.assignments).violates(c.issue),
                       "negative "+c.id+" violates "+c.issue);
            }
        }
        expect(nvio==3, "one negative configuration per learned constraint");

        // determinism
        {
            Diagnostics dd;
            auto cs1b=generateConfigurations(em, dd, opts);
            expect(cs1b.text(m->file)==cs1.text(m->file), "deterministic result");
        }

        // seeded: no new learning, approval kept
        {
            GenerationOptions so=opts;
            so.previous=cs1.learned;
            for (auto& l: so.previous) l.approved=true;
            Diagnostics dd;
            auto cs1c=generateConfigurations(em, dd, so);
            expect(cs1c.learned.size()==3 && cs1c.nNewConstraints()==0,
                   "seeded constraints are kept with their approval");
            expect(cs1c.dropped.empty(), "nothing dropped");
        }

        // .configs round trip
        {
            auto f=fs::temp_directory_path()/fs::unique_path("test_oracle-%%%%%%.configs");
            {
                std::ofstream os(f.string());
                os << cs1.text(m->file);
            }
            auto r=ConfigurationSet::read(f);
            expect(r.learned.size()==3, "round trip: learned constraints read");
            bool sameTuples=true;
            for (size_t k=0; k<std::min(r.learned.size(), cs1.learned.size()); ++k)
                sameTuples = sameTuples && r.learned[k].sameAs(cs1.learned[k])
                             && r.learned[k].message==cs1.learned[k].message;
            expect(sameTuples, "round trip: identical learned constraints");
            int issues=0;
            for (const auto& c: r.configurations) if (!c.issue.empty()) ++issues;
            expect(issues==3, "round trip: issue ids of the negative configurations");
            expect(acceptConstraints(f, {"c.shrunk"})==1, "accept one constraint");
            r=ConfigurationSet::read(f);
            expect(r.nNewConstraints()==2, "two remain NEW");
            expect(acceptConstraints(f, {})==2, "accept the others");
            fs::remove(f);
        }

        // ---------------------------------------------------------------
        // 2. stale seeded constraint: the oracle accepts everything now
        {
            Oracle all=[](const Assignments&) { return OracleVerdict(); };
            GenerationOptions so;
            so.oracle=&all;
            so.previous=cs1.learned;
            Diagnostics dd;
            auto cs2=generateConfigurations(em, dd, so);
            expect(cs2.learned.empty() && cs2.dropped.size()==3, "relaxed validation: constraints dropped");
        }

        // ---------------------------------------------------------------
        // 3. a failing oracle (bug in the input data computation) is not learned
        {
            Oracle failing=[&](const Assignments& a)
            {
                Values val{a, base};
                OracleVerdict v;
                if (val("emitThreshold")=="absoluteThreshold" && val("anotherArray")=="#1")
                {
                    v.result=OracleVerdict::Failed;
                    v.error="synthetic crash";
                }
                return v;
            };
            GenerationOptions so;
            so.oracle=&failing;
            Diagnostics dd;
            auto cs3=generateConfigurations(em, dd, so);
            expect(cs3.learned.empty(), "failure: nothing learned");
            bool reported=false, stays=false;
            for (const auto& e: dd.errors)
                if (e.find("input data computation failed")!=std::string::npos) reported=true;
            for (const auto& c: cs3.configurations)
                if (c.kind=="positive"
                    && value(c.assignments, "emitThreshold")=="absoluteThreshold"
                    && value(c.assignments, "anotherArray")=="#1")
                    stays=true;
            expect(reported, "failure: reported as error");
            expect(stays, "failure: the configuration stays in the set");
        }

        // ---------------------------------------------------------------
        // 4. wrong blame: blamed path does not cause the rejection
        {
            Oracle wrongBlame=[&](const Assignments& a)
            {
                Values val{a, base};
                if (val("anArray")=="#1" && val("anotherArray")=="#1")
                    return reject("c.wrongBlame", {"emitThreshold"});
                return OracleVerdict();
            };
            GenerationOptions so;
            so.oracle=&wrongBlame;
            Diagnostics dd;
            auto cs4=generateConfigurations(em, dd, so);
            expect(tupleOf(cs4, "c.wrongBlame")=="anArray=#1 anotherArray=#1",
                   "wrong blame: found by shrinking: "+tupleOf(cs4, "c.wrongBlame"));
        }

        // ---------------------------------------------------------------
        // 5. without oracle: the previous constraints are used as they are
        {
            GenerationOptions so;
            so.previous=cs1.learned;
            Diagnostics dd;
            auto cs5=generateConfigurations(em, dd, so);
            expect(cs5.text(m->file)==cs1.text(m->file), "without oracle: same result with the previous constraints");
        }

        std::cout << "oracle calls in the first generation: " << calls << std::endl;
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAILED with exception: " << e.what() << std::endl;
        return 1;
    }

    if (failures)
    {
        std::cerr << failures << " check(s) FAILED" << std::endl;
        return 1;
    }
    std::cout << "PASSED" << std::endl;
    return 0;
}
