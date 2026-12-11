/*
 * isAnalysisFeatureManifest: create, update and check analysis feature
 * manifests, generate the test configurations and run them.
 * See doc/docs/api/insightcae-api.md, section "Testing".
 */

#include "featuremanifest.h"

#include "base/exception.h"
#include "base/exceptionhandling.h"
#include "base/analysis.h"
#include "base/analysisthread.h"
#include "base/analysislibrary.h"
#include "base/parameterset.h"
#include "base/resultset.h"
#include "base/progressdisplayer/textprogressdisplayer.h"
#include "openfoam/ofes.h"
#include "openfoam/openfoamcase.h"
#include "openfoam/openfoamdict.h"

#include "openfoamtestcase.h" // checkSolverOutput

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"
#include "boost/format.hpp"
#include "boost/process/v1/search_path.hpp"

#include <iostream>
#include <fstream>
#include <cstdlib>
#include <cmath>
#include <sys/wait.h>

namespace fs = boost::filesystem;
using namespace insight;
using namespace insight::featuremanifest;




namespace {


void usage(std::ostream& os)
{
    os <<
"usage: isAnalysisFeatureManifest [--dir <module>=<dir>]... [-v] <command> ...\n"
"\n"
"commands:\n"
"  list <analysis>                 list the features and values of an analysis\n"
"  generate <analysis> [--library <module>] [--inherits <name>]... [-o <file>]\n"
"                                  write a manifest skeleton\n"
"  update <manifest> [--in-place]  add NEW lines for unclassified features,\n"
"                                  mark STALE entries\n"
"  check [--tree-root <dir>] [--no-configs]\n"
"                                  check all manifests of the registered directories\n"
"  not-yet-covered <module|library> [--reason <text>] [--write | -o <file>]\n"
"                                  add all analyses of a module (e.g. an add-on\n"
"                                  library) without manifest to its NOT_YET_COVERED\n"
"                                  file (default reason: \"manifest pending\");\n"
"                                  --write updates the file in the registered\n"
"                                  directory of the module\n"
"  configs <manifest> [--write]    generate the test configurations (<manifest>.configs)\n"
"  run <manifest> <config-id> [--ofe <name>] [--workdir <dir>] [--case-from <dir>]\n"
"                                  run one test configuration\n"
"                                  (exit code 0: passed, 77: skipped, other: failed);\n"
"                                  eval configurations evaluate a copy of the case\n"
"                                  in --case-from (the work directory of smk01)\n"
"\n"
"--dir registers a manifest directory of a module (repeatable). The directories\n"
"are needed for inherited and extending manifests and for \"check\".\n";
}


struct Args
{
    std::vector<std::string> a;
    size_t i=0;

    bool more() const { return i<a.size(); }
    const std::string& peek() const { return a[i]; }
    std::string next(const std::string& what)
    {
        if (i>=a.size())
            throw insight::Exception("missing argument: %s", what.c_str());
        return a[i++];
    }
};


Registration parseRegistration(const std::string& s)
{
    auto p=s.find('=');
    if (p==std::string::npos)
        throw insight::Exception("--dir expects <module>=<directory>, got \"%s\"", s.c_str());
    return Registration{ s.substr(0,p), fs::absolute(s.substr(p+1)) };
}


const Manifest& manifestOf(Repository& repo, const fs::path& file, Diagnostics& diag)
{
    if (!fs::exists(file))
        throw insight::Exception("manifest %s does not exist", file.string().c_str());
    if (auto* m=repo.byFile(file)) return *m;
    // not in a registered directory
    repo.addFile(file, "", diag);
    auto& m=repo.manifests.back();
    m.module=m.library;
    return m;
}


bool finish(const Diagnostics& diag, bool verbose)
{
    diag.print(std::cerr, verbose);
    return diag.errors.empty();
}


std::string toolName(const std::string& analysis)
{
    std::string r;
    bool up=true;
    for (char c: analysis)
    {
        if (isalnum(c)) { r+= up ? toupper(c) : c; up=false; }
        else up=true;
    }
    return r;
}




// ------------------------------------------------------------------
// run
// ------------------------------------------------------------------

bool compareVersion(int v, const std::string& op, int ref)
{
    if (op==">=") return v>=ref;
    if (op=="<=") return v<=ref;
    if (op=="<") return v<ref;
    if (op==">") return v>ref;
    return v==ref;
}


/**
 * copy a case directory; symbolic links, which point into the
 * source directory, are redirected into the copy
 */
void copyDirectory(const fs::path& from, const fs::path& to)
{
    fs::create_directories(to);
    const auto src=fs::absolute(from).lexically_normal();
    for (fs::recursive_directory_iterator i(src), e; i!=e; ++i)
    {
        // no fs::relative: it would resolve the symbolic links
        auto rel=i->path().lexically_relative(src);
        if (fs::is_symlink(i->symlink_status()))
        {
            auto target=fs::read_symlink(i->path());
            if (target.is_absolute())
            {
                auto r=target.lexically_normal().lexically_relative(src);
                if (!r.empty() && *r.begin()!="..")
                    target=to/r;
            }
            fs::create_symlink(target, to/rel);
        }
        else if (fs::is_directory(i->status()))
            fs::create_directories(to/rel);
        else
            fs::copy_file(i->path(), to/rel, fs::copy_options::overwrite_existing);
    }
}


/**
 * checks after a full run: results present, saved, report generated,
 * expectations of a reference met
 */
int checkResults(
    const EffectiveManifest& em,
    const Configuration& cfg,
    const Reference* ref,
    const ResultSetPtr& results,
    const fs::path& workdir )
{
    if (!results)
    {
        std::cout << "FAILED: the analysis returned no result set" << std::endl;
        return 1;
    }
    if (results->nChildren()==0)
    {
        std::cout << "FAILED: the result set is empty" << std::endl;
        return 1;
    }
    std::cout << "result set: " << results->contents().size() << " elements" << std::endl;

    try
    {
        results->saveAs(workdir/"results.isr");
    }
    catch (const std::exception& e)
    {
        std::cout << "FAILED: the result set could not be saved:\n" << e.what() << std::endl;
        return 1;
    }

    if (getenv("INSIGHT_TEST_SKIP_REPORT"))
        std::cout << "note: report generation skipped (INSIGHT_TEST_SKIP_REPORT)" << std::endl;
    else if (boost::process::v1::search_path("pdflatex").empty())
        std::cout << "note: pdflatex not found, report generation skipped" << std::endl;
    else
    {
        try
        {
            results->generatePDF(workdir/"report.pdf");
        }
        catch (const std::exception& e)
        {
            std::cout << "FAILED: the report could not be generated:\n" << e.what() << std::endl;
            return 1;
        }
        if (!fs::exists(workdir/"report.pdf"))
        {
            std::cout << "FAILED: no report was generated" << std::endl;
            return 1;
        }
        std::cout << "report: " << (workdir/"report.pdf").string() << std::endl;
    }

    if (ref)
    {
        bool ok=true;
        std::cout << "\nexpected results of reference \"" << ref->name << "\":\n"
                  << boost::format("  %-50s %14s %14s %10s  %s\n")
                     % "result" % "expected" % "actual" % "deviation" % "";
        for (const auto& x: em.expectations)
        {
            if (x.reference!=ref->name) continue;
            double v=0.;
            std::string status;
            try
            {
                v=results->getScalar(x.resultPath);
            }
            catch (const std::exception& e)
            {
                std::cout << "  " << x.resultPath << ": not found in the result set ("
                          << e.what() << ")\n";
                ok=false;
                continue;
            }
            double d=v-x.value;
            double rd= std::fabs(x.value)>1e-300 ? d/std::fabs(x.value) : 0.;
            bool pass=false;
            if (x.absTol>=0 && std::fabs(d)<=x.absTol) pass=true;
            if (x.relTol>=0 && std::fabs(x.value)>1e-300 && std::fabs(rd)<=x.relTol) pass=true;
            if (!pass) ok=false;
            std::cout << boost::format("  %-50s %14g %14g %9.2f%%  %s\n")
                         % x.resultPath % x.value % v % (100.*rd)
                         % (pass ? "ok" : ("FAILED ("+x.str()+")"));
        }
        std::cout << std::endl;
        if (!ok)
        {
            std::cout << "FAILED: results deviate from the reference" << std::endl;
            return 1;
        }
    }
    return 0;
}


int runConfiguration(
    Repository& repo,
    const ModuleInfo& mi,
    const fs::path& manifestFile,
    const std::string& configId,
    std::string ofe,
    fs::path workdir,
    fs::path caseFrom,
    bool verbose )
{
    Diagnostics diag;
    const auto& m=manifestOf(repo, manifestFile, diag);
    if (m.kind==Manifest::Abstract)
        throw insight::Exception("%s is an abstract manifest", manifestFile.string().c_str());

    if (!mi.isLoaded(m.library))
    {
        std::cout << "SKIPPED: module \"" << m.library << "\" is not loaded" << std::endl;
        return 77;
    }

    auto em=resolve(repo, m, mi, diag);
    if (!finish(diag, verbose)) return 1;
    for (const auto& mod: em.modules)
    {
        if (!mi.isLoaded(mod))
        {
            std::cout << "SKIPPED: module \"" << mod << "\" is not loaded" << std::endl;
            return 77;
        }
    }

    auto cs=ConfigurationSet::read(m.configsFile());
    const Configuration* cfg=nullptr;
    for (const auto& c: cs.configurations)
        if (c.id==configId) cfg=&c;
    if (!cfg)
        throw insight::Exception("configuration %s not found in %s",
                                 configId.c_str(), m.configsFile().string().c_str());

    std::cout << "analysis:      " << em.analysis << "\n"
              << "configuration: " << cfg->id << " (" << cfg->kind << ")"
              << (cfg->label.empty() ? "" : " \""+cfg->label+"\"") << "\n"
              << "assignments:   " << cfg->assignmentString() << std::endl;

    const bool fullRun=cfg->isFullRun();
    const Reference* ref=nullptr;
    if (cfg->kind=="reference")
    {
        ref=em.reference(cfg->label);
        if (!ref)
            throw insight::Exception("reference \"%s\" is not defined in the manifest", cfg->label.c_str());
    }

    auto params = (ref && !ref->base.empty())
                  ? loadBaseParameters(em.analysis, ref->base)
                  : em.baseParameters->cloneAs<ParameterSet>();

    if (em.isOpenFOAMAnalysis)
    {
        if (ofe.empty())
            ofe=OFEs::resolve(params->getString("run/OFEname"));
        if (!OFEs::list().count(ofe))
        {
            std::cout << "SKIPPED: OpenFOAM environment \"" << ofe << "\" is not available" << std::endl;
            return 77;
        }
    }

    // requirements
    for (const auto& r: em.requirements)
    {
        bool ok=true;
        if (r.key=="ofversion")
        {
            ok = em.isOpenFOAMAnalysis
                 && compareVersion(OFEs::get(ofe).version(), r.op, std::stoi(r.value));
        }
        else if (r.key=="exe")
        {
            ok = !boost::process::v1::search_path(r.value).empty();
        }
        else if (r.key=="module")
        {
            ok = mi.isLoaded(r.value);
        }
        if (!ok)
        {
            std::cout << "SKIPPED: requirement " << r.str() << " is not met" << std::endl;
            return 77;
        }
    }

    // parameters
    std::set<std::string> assigned;
    if (cfg->kind=="smoke" || cfg->kind=="eval")
    {
        // shorten the run (e.g. run/limitTimeSteps)
        for (const auto& o: em.smokeOverrides)
            analysisfeatures::applyFeatureValue(*params, o.first, o.second);
    }
    for (const auto& a: cfg->assignments)
    {
        analysisfeatures::applyFeatureValue(*params, a.first, a.second);
        assigned.insert(a.first);
    }
    bool evaluateExistingCase=false;
    if (cfg->kind=="eval" && params->hasPath("run/evaluateonly"))
    {
        if (caseFrom.empty() || !fs::is_directory(caseFrom))
        {
            std::cout << "FAILED: eval configuration needs the case of the first smoke"
                         " configuration (--case-from), which does not exist: "
                      << caseFrom.string() << std::endl;
            return 1;
        }
        params->setBool("run/evaluateonly", true);
        evaluateExistingCase=true;
    }
    if (em.isOpenFOAMAnalysis)
    {
        params->setString("run/OFEname", ofe);
        if (params->hasPath("run/preprocessonly"))
            params->setBool("run/preprocessonly", !fullRun);
        if (!assigned.count("run/np") && params->getInt("run/np")<1)
            params->setInt("run/np", 1);
    }

    if (workdir.empty())
        workdir=fs::current_path()/("run_"+toolName(em.analysis)+"_"+cfg->id);
    workdir=fs::absolute(workdir);
    if (fs::exists(workdir)) fs::remove_all(workdir);
    if (evaluateExistingCase)
    {
        std::cout << "copying the case from " << caseFrom.string() << std::endl;
        copyDirectory(caseFrom, workdir);
        // results of the original run
        for (const auto& f: {"results.isr", "report.pdf", "configuration.ist"})
            if (fs::exists(workdir/f)) fs::remove(workdir/f);
    }
    else
        fs::create_directories(workdir);

    params->saveToFile(workdir/"configuration.ist");
    std::cout << "work directory: " << workdir.string() << "\n"
              << "(reproduce with: analyze -w " << workdir.string() << " "
              << (workdir/"configuration.ist").string() << ")" << std::endl;

    // execution
    std::string error;
    ResultSetPtr results;
    try
    {
        TextProgressDisplayer tpd;
        AnalysisThread thread;
        thread.launch(
            em.analysis,
            AnalysisThread::ParameterSetAndExePath{params.get(), workdir},
            &tpd );
        thread.join();
        results=std::move(static_cast<std::unique_ptr<ResultSet>&>(thread));
    }
    catch (const std::exception& e)
    {
        error = e.what();
        if (error.empty()) error="(exception without message)";
    }
    catch (...)
    {
        error = "(unknown exception)";
    }

    if (cfg->kind=="negative")
    {
        if (error.empty())
        {
            std::cout << "FAILED: the analysis accepted an excluded combination"
                         " (expected an error: " << cfg->label << ")" << std::endl;
            return 1;
        }
        std::cout << "rejected as expected:\n" << error << "\nPASSED" << std::endl;
        return 0;
    }

    if (!error.empty())
    {
        std::cout << "FAILED: the analysis stopped with an error:\n" << error << std::endl;
        return 1;
    }

    if (fullRun)
    {
        int rc=checkResults(em, *cfg, ref, results, workdir);
        if (rc!=0) return rc;
    }

    // OpenFOAM case checks
    if (!fullRun && em.isOpenFOAMAnalysis && fs::exists(workdir/"system"/"controlDict"))
    {
        OFDictData::dict cd;
        readOpenFOAMDict(workdir/"system"/"controlDict", cd);
        std::string app;
        if (cd.find("application")!=cd.end())
            app=cd.getString("application");

        OpenFOAMCase c(OFEs::get(ofe));
        bool canDryRun=false;
        if (!app.empty() && app!="none")
        {
            std::vector<std::string> help;
            try
            {
                c.executeCommand(workdir, app, {"-help"}, &help);
            }
            catch (const std::exception&)
            {
                help.clear();
            }
            for (const auto& l: help)
                if (l.find("-dry-run")!=std::string::npos) canDryRun=true;
        }

        if (app.empty() || app=="none")
        {
            std::cout << "note: the case in the work directory has no solver application,"
                         " it is not started" << std::endl;
        }
        else if (canDryRun)
        {
            std::cout << "checking the case with \"" << app << " -dry-run\"" << std::endl;
            std::vector<std::string> out;
            try
            {
                c.executeCommand(workdir, app, {"-dry-run"}, &out);
            }
            catch (const std::exception& e)
            {
                std::ofstream log((workdir/"log.dryrun").string());
                for (const auto& l: out) log << l << "\n";
                std::cout << "FAILED: " << app << " -dry-run failed:\n" << e.what() << std::endl;
                return 1;
            }
            {
                std::ofstream log((workdir/"log.dryrun").string());
                for (const auto& l: out) log << l << "\n";
            }
            try
            {
                checkSolverOutput(out);
            }
            catch (const std::exception& e)
            {
                std::cout << "FAILED: " << e.what() << std::endl;
                return 1;
            }
        }
        else
        {
            std::cout << "note: " << app << " has no -dry-run option in " << ofe
                      << ", the case is not started" << std::endl;
        }
    }

    // check scripts
    for (const auto& chk: em.checks)
    {
        if ((chk.scope=="eval") != fullRun) continue;
        std::string cmd = "bash '"+chk.script.string()+"' '"+workdir.string()+"' '"
                          + boost::replace_all_copy(cfg->assignmentString(), "'", "'\\''") +"'";
        std::cout << "running check " << chk.script.filename().string() << std::endl;
        int rc=std::system(cmd.c_str());
        int ec = WIFEXITED(rc) ? WEXITSTATUS(rc) : 1;
        if (ec==77)
        {
            std::cout << "SKIPPED by check " << chk.script.string() << std::endl;
            return 77;
        }
        if (ec!=0)
        {
            std::cout << "FAILED: check " << chk.script.string() << " returned " << ec << std::endl;
            return 1;
        }
    }

    std::cout << "PASSED" << std::endl;
    return 0;
}


} // anonymous namespace




int main(int argc, char* argv[])
{
    insight::UnhandledExceptionHandling ueh;
    insight::GSLExceptionHandling gsl_errtreatment;

    Args args;
    for (int i=1; i<argc; ++i) args.a.push_back(argv[i]);

    try
    {
        std::vector<Registration> regs;
        bool verbose=false;

        while (args.more() && boost::starts_with(args.peek(), "-"))
        {
            auto o=args.next("option");
            if (o=="--dir") regs.push_back(parseRegistration(args.next("--dir")));
            else if (o=="-v" || o=="--verbose") verbose=true;
            else if (o=="-h" || o=="--help") { usage(std::cout); return 0; }
            else throw insight::Exception("unknown option %s", o.c_str());
        }

        if (!args.more())
        {
            usage(std::cerr);
            return 2;
        }
        std::string cmd=args.next("command");

        auto mi=ModuleInfo::fromLoader();

        Diagnostics diag;
        Repository repo;
        repo.load(regs, diag);

        if (cmd=="list")
        {
            auto analysis=args.next("analysis");
            auto ps=loadBaseParameters(analysis, fs::path());
            analysisfeatures::extractFeatures(*ps).print(std::cout);
            return 0;
        }
        else if (cmd=="generate")
        {
            auto analysis=args.next("analysis");
            std::string library;
            std::vector<std::string> inherits;
            fs::path out;
            bool inheritsGiven=false;
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--library") library=args.next("--library");
                else if (o=="--inherits") { inherits.push_back(args.next("--inherits")); inheritsGiven=true; }
                else if (o=="-o") out=args.next("-o");
                else throw insight::Exception("unknown option %s", o.c_str());
            }
            if (library.empty())
            {
                auto pi=mi.providerOfAnalysis.find(analysis);
                if (pi==mi.providerOfAnalysis.end())
                    throw insight::Exception("analysis \"%s\" is not available", analysis.c_str());
                library=pi->second;
            }
            if (!inheritsGiven)
            {
                auto ps=loadBaseParameters(analysis, fs::path());
                if (ps->hasPath("run/OFEname") && repo.abstractManifest("OpenFOAMAnalysis"))
                    inherits.push_back("OpenFOAMAnalysis");
            }
            auto text=generateSkeleton(analysis, library, inherits, repo, mi);
            if (out.empty())
                std::cout << text;
            else
            {
                if (fs::exists(out))
                    throw insight::Exception("%s exists already (use update)", out.string().c_str());
                std::ofstream(out.string()) << text;
                std::cerr << "wrote " << out.string() << std::endl;
            }
            return finish(diag, verbose) ? 0 : 1;
        }
        else if (cmd=="update")
        {
            fs::path file=args.next("manifest");
            bool inPlace=false;
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--in-place") inPlace=true;
                else throw insight::Exception("unknown option %s", o.c_str());
            }
            const auto& m=manifestOf(repo, file, diag);
            auto text=updateManifest(repo, m, mi, diag);
            if (inPlace)
                std::ofstream(file.string()) << text;
            else
                std::cout << text;
            diag.print(std::cerr, true);
            return 0;
        }
        else if (cmd=="check")
        {
            fs::path treeRoot;
            bool checkConfigs=true;
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--tree-root") treeRoot=args.next("--tree-root");
                else if (o=="--no-configs") checkConfigs=false;
                else throw insight::Exception("unknown option %s", o.c_str());
            }
            checkRepository(repo, mi, treeRoot, checkConfigs, diag);
            bool ok=finish(diag, verbose);
            std::cerr << (ok ? "feature manifests OK" : "feature manifest check FAILED")
                      << " (" << repo.manifests.size() << " manifests, "
                      << diag.errors.size() << " errors, "
                      << diag.warnings.size() << " warnings)" << std::endl;
            return ok ? 0 : 1;
        }
        else if (cmd=="not-yet-covered")
        {
            auto name=args.next("module or library");
            std::string reason="manifest pending";
            bool write=false;
            fs::path out;
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--reason") reason=args.next("--reason");
                else if (o=="--write") write=true;
                else if (o=="-o") out=args.next("-o");
                else throw insight::Exception("unknown option %s", o.c_str());
            }
            if (write && !out.empty())
                throw insight::Exception("--write and -o are exclusive");

            auto mod=mi.findModule(name);
            if (mod.empty())
                throw insight::Exception("\"%s\" is neither a known module nor the library of one", name.c_str());

            // existing file in the registered directory of the module
            fs::path regFile;
            for (const auto& r: repo.registrations)
                if (r.module==mod) regFile=r.dir/"NOT_YET_COVERED";
            if (write && regFile.empty())
                throw insight::Exception(
                    "module \"%s\" has no registered manifest directory (--dir %s=<dir>)",
                    mod.c_str(), mod.c_str());

            fs::path file = write ? regFile : out;
            fs::path base = (!out.empty() && fs::exists(out)) ? out : regFile;

            std::vector<std::string> added;
            auto text=addNotYetCovered(repo, mi, mod, base, reason, &added);
            if (file.empty())
                std::cout << text;
            else
            {
                std::ofstream(file.string()) << text;
                std::cerr << "wrote " << file.string() << std::endl;
            }
            std::cerr << "module \"" << mod << "\": " << added.size() << " analyses added"
                      << (added.empty() ? "" : " ("+boost::join(added, ", ")+")") << std::endl;
            return finish(diag, verbose) ? 0 : 1;
        }
        else if (cmd=="configs")
        {
            fs::path file=args.next("manifest");
            bool write=false;
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--write") write=true;
                else throw insight::Exception("unknown option %s", o.c_str());
            }
            const auto& m=manifestOf(repo, file, diag);
            auto em=resolve(repo, m, mi, diag);
            checkManifest(em, diag);
            if (!diag.errors.empty())
            {
                finish(diag, verbose);
                return 1;
            }
            auto cs=generateConfigurations(em, diag);
            auto text=cs.text(m.file);
            if (write)
            {
                std::ofstream(m.configsFile().string()) << text;
                std::cerr << "wrote " << m.configsFile().string()
                          << " (" << cs.configurations.size() << " configurations)" << std::endl;
            }
            else
                std::cout << text;
            return finish(diag, verbose) ? 0 : 1;
        }
        else if (cmd=="run")
        {
            fs::path file=args.next("manifest");
            std::string id=args.next("configuration id");
            std::string ofe;
            fs::path workdir, caseFrom;
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--ofe") ofe=args.next("--ofe");
                else if (o=="--workdir") workdir=args.next("--workdir");
                else if (o=="--case-from") caseFrom=args.next("--case-from");
                else throw insight::Exception("unknown option %s", o.c_str());
            }
            return runConfiguration(repo, mi, file, id, ofe, workdir, caseFrom, verbose);
        }
        else
        {
            usage(std::cerr);
            return 2;
        }
    }
    catch (...)
    {
        insight::printCurrentException();
        return 1;
    }
}
