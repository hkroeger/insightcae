/*
 * isAnalysisFeatureManifest: create, update and check analysis feature
 * manifests, generate the test configurations and run them.
 * See doc/docs/api/insightcae-api.md, section "Testing".
 */

#include "featuremanifest.h"
#ifdef INSIGHT_FEATUREMANIFEST_GUI
#include "gui/featuremanifestgui.h"
#endif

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
#include "openfoam/oftimedirectories.h"

#include "openfoamtestcase.h" // checkSolverOutput

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"
#include "boost/format.hpp"
#include "boost/process/v1/search_path.hpp"
#include "boost/process/v1/child.hpp"
#include "boost/process/v1/io.hpp"
#include "boost/process/v1/args.hpp"
#include "boost/process/v1/start_dir.hpp"
#include "boost/property_tree/ptree.hpp"
#include "boost/property_tree/json_parser.hpp"

#include <iostream>
#include <fstream>
#include <cstdlib>
#include <cmath>
#include <sys/wait.h>
#include <unistd.h>
#include <regex>
#include <sstream>
#include <algorithm>
#include <cstring>
#include <cerrno>

namespace fs = boost::filesystem;
using namespace insight;
using namespace insight::featuremanifest;

int dispatch(const std::vector<std::string>& argl, int argc, char* argv[]);




namespace {


fs::path defaultDirsFile()
{
#ifdef INSIGHT_MANIFEST_DIRS_FILE
    return fs::path(INSIGHT_MANIFEST_DIRS_FILE);
#else
    return fs::path();
#endif
}


void usage(std::ostream& os)
{
    os <<
"usage: isAnalysisFeatureManifest [--dir <module>=<dir>]... [--dirs-file <file>] [-v] <command> ...\n"
"\n"
"commands:\n"
"  gui [<manifest>]                graphical curation of the manifests: all commands\n"
"                                  below in one window (default without command)\n"
"  list <analysis>                 list the features and values of an analysis\n"
"  generate <analysis> [--library <module>] [--inherits <name>]... [-o <file>]\n"
"                                  write a manifest skeleton\n"
"  update <manifest> [--in-place]  add NEW lines for unclassified features,\n"
"                                  mark STALE entries\n"
"  check [--tree-root <dir>] [--no-configs] [--no-oracle] [--oracle-timeout <s>]\n"
"                                  check all manifests of the registered directories\n"
"  not-yet-covered <module|library> [--reason <text>] [--write | -o <file>]\n"
"                                  add all analyses of a module (e.g. an add-on\n"
"                                  library) without manifest to its NOT_YET_COVERED\n"
"                                  file (default reason: \"manifest pending\");\n"
"                                  --write updates the file in the registered\n"
"                                  directory of the module\n"
"  configs <manifest> [--write] [--no-oracle] [--oracle-timeout <s>] [--ofe <name>]\n"
"                                  generate the test configurations (<manifest>.configs);\n"
"                                  the input data validation of the analysis rejects\n"
"                                  invalid combinations, they are learned as constraints\n"
"                                  (one negative configuration each)\n"
"  accept-constraints <manifest> [<id>...]\n"
"                                  approve the NEW learned constraints (all or the given ids)\n"
"  ctest-rerun [<n> | <test name or regex>] [--list] [--build-dir <dir>]\n"
"                                  run a ctest of the build tree (default: the first\n"
"                                  failed test of the last ctest run) with its command\n"
"                                  line and environment in this process, for debugging\n"
"                                  with one run configuration; --list numbers the failed tests\n"
"  run <manifest> <config-id> [--ofe <name>] [--workdir <dir>] [--case-from <dir>] [--dry-run]\n"
"                                  run one test configuration; setup configurations\n"
"                                  run the solver for a single time step on the real\n"
"                                  mesh, with the time step control of the case\n"
"                                  (--dry-run: ESI \"<solver> -dry-run\" instead,\n"
"                                  which uses a 1D column mesh)\n"
"                                  (exit code 0: passed, 77: skipped, other: failed);\n"
"                                  eval configurations evaluate a copy of the case\n"
"                                  in --case-from (the work directory of smk01)\n"
"\n"
"--dir registers a manifest directory of a module (repeatable). The directories\n"
"are needed for inherited and extending manifests and for \"check\".\n"
"Without --dir, the registrations are read from --dirs-file, by default from\n"
"the file written by the build tree of this executable:\n"
"  " << defaultDirsFile().string() << "\n"
"It also sets INSIGHT_FILTERMODULES to the modules configured in that build,\n"
"if the variable is not set.\n";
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


/**
 * reads the registrations from a file written by the build:
 *   dir <module>=<directory>
 *   filtermodules <module>...
 */
void readDirsFile(const fs::path& f, std::vector<Registration>& regs, std::string& filterModules)
{
    std::ifstream is(f.string());
    if (!is)
        throw insight::Exception("could not read the manifest directories file %s", f.string().c_str());
    std::string l;
    while (std::getline(is, l))
    {
        auto t=tokenize(l);
        if (t.size()<2) continue;
        if (t[0]=="dir")
            regs.push_back(parseRegistration(t[1]));
        else if (t[0]=="filtermodules")
            filterModules=boost::join(std::vector<std::string>(t.begin()+1, t.end()), " ");
    }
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


/**
 * setup check of an OpenFOAM case: by default, the solver runs a single time
 * step on the real mesh (decomposed cases in parallel). The ESI "-dry-run"
 * replaces the mesh by a 1D column mesh, on which cell sets, AMI patches,
 * force function objects etc. of the real case fail ("--dry-run" selects it
 * nevertheless).
 */
bool useDryRunCaseCheck = false;

/**
 * restores a file from its backup copy on destruction
 */
struct FileBackup
{
    fs::path file, backup;
    explicit FileBackup(const fs::path& f)
        : file(f), backup(f.string()+".casecheck")
    {
        fs::copy_file(file, backup, fs::copy_options::overwrite_existing);
    }
    ~FileBackup()
    {
        try { fs::copy_file(backup, file, fs::copy_options::overwrite_existing); fs::remove(backup); }
        catch (...) {}
    }
};

int decomposedProcessorCount(const fs::path& workdir)
{
    int n=0;
    while (fs::is_directory(workdir/("processor"+std::to_string(n)))) ++n;
    return n;
}

/**
 * removes all time directories later than t0 on destruction
 * (in the case directory and in the processor directories)
 */
struct LaterTimeDirectoriesRemover
{
    fs::path workdir;
    double t0;
    LaterTimeDirectoriesRemover(const fs::path& w, double t)
        : workdir(w), t0(t)
    {}
    ~LaterTimeDirectoriesRemover()
    {
        std::vector<fs::path> dirs{workdir};
        for (int i=0, n=decomposedProcessorCount(workdir); i<n; ++i)
            dirs.push_back(workdir/("processor"+std::to_string(i)));
        for (const auto& d: dirs)
        {
            try
            {
                for (const auto& td: listTimeDirectories(d))
                    if (td.first > t0)
                        fs::remove_all(td.second);
            }
            catch (...) {}
        }
    }
};

/**
 * runs one time step of app on the case in workdir, the solver output is
 * appended to out. Throws, if the solver fails.
 *
 * The time step control of the case is kept (adjustTimeStep, maxCo, ...):
 * the configured deltaT is only the initial value for setInitialDeltaT.
 * The solver stops after the first step by "stopAt nextWrite" with a write
 * after every step. The written time directory is removed afterwards.
 */
void runSingleTimeStep(
    const OpenFOAMCase& c,
    const fs::path& workdir,
    const std::string& app,
    std::vector<std::string>& out )
{
    fs::path cdf=workdir/"system"/"controlDict";
    OFDictData::dictFile cd;
    readOpenFOAMDict(cdf, cd);

    int np=decomposedProcessorCount(workdir);
    auto tdl=listTimeDirectories(np>1 ? workdir/"processor0" : workdir);
    double t0 = tdl.empty() ? 0. : tdl.rbegin()->first;

    if (cd.find("deltaT")==cd.end())
        throw insight::Exception("controlDict has no deltaT: cannot run a single time step");
    double dt=cd.getDoubleOrInt("deltaT");

    double endTime = t0+dt;
    if (cd.find("endTime")!=cd.end())
        endTime=std::max(endTime, cd.getDoubleOrInt("endTime"));

    cd["startFrom"]="latestTime";
    cd["stopAt"]="nextWrite";
    cd["endTime"]=endTime;
    cd["writeControl"]="timeStep";
    cd["writeInterval"]=1;

    // destroyed after the controlDict was restored
    LaterTimeDirectoriesRemover cleanup(workdir, t0);
    FileBackup bak(cdf);
    {
        std::ofstream f(cdf.string());
        writeOpenFOAMDict(f, cd, "controlDict");
    }
    c.executeCommand(workdir, app, {}, &out, np>1 ? np : 0);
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
                  ? loadBaseParameters(em.analysis, ref->base, em.alternatives)
                  : em.baseParameters->cloneAs<ParameterSet>(); // for the OpenFOAM environment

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
    params=configurationParameters(em, *cfg, em.isOpenFOAMAnalysis ? ofe : std::string());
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

    // input data validation (supplementedInputData constraints)
    const bool learnedNegative = cfg->kind=="negative" && !cfg->issue.empty();
    bool validated=false;
    if (learnedNegative || (em.oracle && cfg->kind!="eval" && cfg->kind!="negative"))
    {
        std::cout << "checking the input data" << std::endl;
        auto v=checkInputData(em, *cfg, em.isOpenFOAMAnalysis ? ofe : std::string(), 0);
        if (v.result==OracleVerdict::Failed)
        {
            std::cout << "FAILED: input data computation failed:\n" << v.error << std::endl;
            return 1;
        }
        if (learnedNegative)
        {
            if (v.result==OracleVerdict::Accepted)
            {
                std::cout << "FAILED: the input data was accepted, expected a violation of constraint "
                          << cfg->issue << " (" << cfg->label << ")" << std::endl;
                return 1;
            }
            if (!v.violates(cfg->issue))
            {
                std::cout << "FAILED: rejected with constraint " << v.id << " (" << v.message
                          << "), expected " << cfg->issue << std::endl;
                return 1;
            }
            std::cout << "rejected as expected: constraint " << cfg->issue
                      << " (" << cfg->label << ")" << std::endl;
            if (cfg->semanticIssue)
            {
                std::cout << "semantic constraint: no counter-check\nPASSED" << std::endl;
                return 0;
            }
            // counter-check below: the setup without validation
            setenv("INSIGHT_SKIP_INPUT_VALIDATION", "1", 1);
        }
        else if (v.result==OracleVerdict::Rejected)
        {
            std::cout << "FAILED: input data rejected [" << v.id << "]: " << v.message
                      << "\n(the configurations are outdated? regenerate them)" << std::endl;
            return 1;
        }
        else
        {
            validated=true;
            if (v.timedOut)
                std::cout << "note: the input data validation timed out" << std::endl;
        }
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

    // relative file paths (e.g. geometry next to the base parameter set)
    // have to be valid relative to the work directory
    params->resolveRelativePaths(workdir);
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

    if (learnedNegative)
    {
        unsetenv("INSIGHT_SKIP_INPUT_VALIDATION");
        if (error.empty())
        {
            std::cout << "UNCONFIRMED: the setup accepts this combination without the input data"
                         " validation (over-strict or semantic constraint?)" << std::endl;
        }
        else if (error.find("["+cfg->issue+"]")!=std::string::npos)
        {
            std::cout << "counter-check not possible: the constraint is checked in a deferred"
                         " quantity of the input data" << std::endl;
        }
        else
        {
            std::cout << "confirmed by setup: without the validation, the setup fails:\n"
                      << error << std::endl;
        }
        std::cout << "PASSED" << std::endl;
        return 0;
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
        if (validated)
            std::cout << "FAILED: VALIDATION GAP: the input data was accepted,"
                         " but the analysis stopped with an error:\n" << error << std::endl;
        else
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
        else if (!useDryRunCaseCheck || canDryRun)
        {
            const std::string what = useDryRunCaseCheck ? (app+" -dry-run") : (app+", single time step");
            const fs::path logfile = workdir/(useDryRunCaseCheck ? "log.dryrun" : "log.singlestep");
            std::cout << "checking the case with \"" << what << "\"" << std::endl;
            std::vector<std::string> out;
            try
            {
                if (useDryRunCaseCheck)
                    c.executeCommand(workdir, app, {"-dry-run"}, &out);
                else
                    runSingleTimeStep(c, workdir, app, out);
            }
            catch (const std::exception& e)
            {
                std::ofstream log(logfile.string());
                for (const auto& l: out) log << l << "\n";
                std::cout << "FAILED: " << what << " failed:\n" << e.what() << std::endl;
                return 1;
            }
            {
                std::ofstream log(logfile.string());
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


/**
 * The module libraries are loaded during the static initialization of
 * libtoolkit, i.e. before main: a changed INSIGHT_FILTERMODULES needs a new
 * process image. A debugger follows the exec.
 */
[[noreturn]] void reexecSelf(const std::vector<std::string>& argl)
{
    std::vector<std::string> a{"/proc/self/exe"};
    a.insert(a.end(), argl.begin(), argl.end());
    std::vector<char*> av;
    for (const auto& x: a) av.push_back(const_cast<char*>(x.c_str()));
    av.push_back(nullptr);
    std::cout.flush();
    std::cerr.flush();
    execv(av[0], av.data());
    throw insight::Exception("could not execute myself again: %s", strerror(errno));
}


// ------------------------------------------------------------------
// ctest-rerun
// ------------------------------------------------------------------

fs::path defaultBuildDir()
{
#ifdef INSIGHT_BUILD_DIR
    return fs::path(INSIGHT_BUILD_DIR);
#else
    return fs::current_path();
#endif
}


/**
 * names of the failed tests of the last ctest run in the build directory
 */
std::vector<std::string> lastFailedTests(const fs::path& build)
{
    std::vector<std::string> r;
    std::ifstream is((build/"Testing"/"Temporary"/"LastTestsFailed.log").string());
    std::string l;
    while (std::getline(is, l))
    {
        auto p=l.find(':');
        if (p==std::string::npos) continue;
        auto n=boost::trim_copy(l.substr(p+1));
        if (!n.empty()) r.push_back(n);
    }
    return r;
}


struct CTestInfo
{
    std::string name;
    std::vector<std::string> command;
    std::vector<std::string> environment;
    std::string workingDirectory;
};


/**
 * all tests of the build directory, from "ctest --show-only=json-v1"
 */
std::vector<CTestInfo> readCTests(const fs::path& build)
{
    namespace bp = boost::process::v1;
    auto ctest=bp::search_path("ctest");
    if (ctest.empty())
        throw insight::Exception("ctest not found in PATH");

    bp::ipstream out;
    bp::child c(ctest, bp::args({"--show-only=json-v1"}),
                bp::start_dir(build.string()),
                bp::std_out > out, bp::std_err > bp::null);
    std::stringstream json;
    json << out.rdbuf();
    c.wait();
    if (c.exit_code()!=0)
        throw insight::Exception("\"ctest --show-only=json-v1\" failed in %s (exit code %d)",
                                 build.string().c_str(), c.exit_code());

    boost::property_tree::ptree pt;
    boost::property_tree::read_json(json, pt);

    std::vector<CTestInfo> tests;
    for (const auto& t: pt.get_child("tests"))
    {
        CTestInfo ti;
        ti.name=t.second.get<std::string>("name");
        if (auto cmd=t.second.get_child_optional("command"))
            for (const auto& a: *cmd) ti.command.push_back(a.second.data());
        if (auto props=t.second.get_child_optional("properties"))
        {
            for (const auto& p: *props)
            {
                auto n=p.second.get<std::string>("name", "");
                const auto& v=p.second.get_child("value");
                if (n=="ENVIRONMENT")
                {
                    if (v.empty()) ti.environment.push_back(v.data());
                    else for (const auto& e: v) ti.environment.push_back(e.second.data());
                }
                else if (n=="WORKING_DIRECTORY")
                    ti.workingDirectory=v.data();
            }
        }
        tests.push_back(ti);
    }
    return tests;
}


/**
 * runs a ctest with its command line and environment in this process
 * (if its command is this executable, otherwise by exec), so that one
 * debugger run configuration covers all tests
 */
int ctestRerun(Args& args, int argc, char* argv[])
{
    std::string selector;
    bool list=false;
    fs::path build=defaultBuildDir();
    while (args.more())
    {
        auto o=args.next("option");
        if (o=="--list") list=true;
        else if (o=="--build-dir") build=fs::absolute(args.next("--build-dir"));
        else if (boost::starts_with(o, "-") && o.size()>1)
            throw insight::Exception("unknown option %s", o.c_str());
        else if (selector.empty()) selector=o;
        else throw insight::Exception("ctest-rerun takes only one test selector");
    }

    auto failed=lastFailedTests(build);
    if (list)
    {
        if (failed.empty())
            std::cout << "no failed tests in the last ctest run in " << build.string() << std::endl;
        for (size_t i=0; i<failed.size(); ++i)
            std::cout << (i+1) << ": " << failed[i] << std::endl;
        return 0;
    }

    auto tests=readCTests(build);
    auto byName=[&](const std::string& n) -> const CTestInfo*
    {
        for (const auto& t: tests) if (t.name==n) return &t;
        return nullptr;
    };

    std::string name;
    if (selector.empty())
    {
        if (failed.empty())
        {
            std::cout << "no failed tests in the last ctest run in " << build.string() << std::endl;
            return 0;
        }
        name=failed.front();
    }
    else if (std::all_of(selector.begin(), selector.end(), ::isdigit))
    {
        size_t i=std::stoul(selector);
        if (i<1 || i>failed.size())
            throw insight::Exception("there are %d failed tests, no number %s (see --list)",
                                     int(failed.size()), selector.c_str());
        name=failed[i-1];
    }
    else if (byName(selector))
    {
        name=selector;
    }
    else
    {
        std::regex re(selector);
        std::vector<std::string> m;
        for (const auto& f: failed)
            if (std::regex_search(f, re)) m.push_back(f);
        if (m.empty())
            for (const auto& t: tests)
                if (std::regex_search(t.name, re)) m.push_back(t.name);
        if (m.size()!=1)
        {
            std::cerr << "\"" << selector << "\" matches " << m.size() << " tests"
                      << (m.empty() ? "" : ":") << std::endl;
            for (const auto& n: m) std::cerr << "  " << n << std::endl;
            return 2;
        }
        name=m.front();
    }

    const auto* t=byName(name);
    if (!t)
        throw insight::Exception("test %s does not exist (any more) in %s", name.c_str(), build.string().c_str());
    if (t->command.empty())
        throw insight::Exception("test %s has no command", name.c_str());

    std::cerr << "ctest-rerun: " << t->name << "\n";
    if (failed.size()>1 && selector.empty())
        std::cerr << "  (" << failed.size() << " failed tests, see ctest-rerun --list)\n";
    for (const auto& e: t->environment)
        std::cerr << "  env: " << e << "\n";
    if (!t->workingDirectory.empty())
        std::cerr << "  working directory: " << t->workingDirectory << "\n";
    std::cerr << "  command:";
    for (const auto& a: t->command) std::cerr << " " << quoteIfNeeded(a);
    std::cerr << "\n" << std::endl;

    bool envChanged=false;
    for (const auto& e: t->environment)
    {
        auto p=e.find('=');
        if (p==std::string::npos || p==0) continue;
        auto k=e.substr(0, p), v=e.substr(p+1);
        const char* cur=getenv(k.c_str());
        if (!cur || v!=cur) envChanged=true;
        setenv(k.c_str(), v.c_str(), 1);
    }
    if (!t->workingDirectory.empty())
        fs::current_path(t->workingDirectory);

    boost::system::error_code ec1, ec2;
    auto self=fs::canonical("/proc/self/exe", ec1);
    auto exe=fs::canonical(t->command.front(), ec2);
    if (!ec1 && !ec2 && self==exe)
    {
        // the analysis runs in this process: breakpoints in the analysis code are hit
        std::vector<std::string> rest(t->command.begin()+1, t->command.end());
        if (envChanged)
            reexecSelf(rest); // the module libraries are loaded before main
        return dispatch(rest, argc, argv);
    }

    // another executable
    std::vector<char*> av;
    for (const auto& a: t->command) av.push_back(const_cast<char*>(a.c_str()));
    av.push_back(nullptr);
    std::cout.flush();
    execv(t->command.front().c_str(), av.data());
    throw insight::Exception("could not execute %s: %s", t->command.front().c_str(), strerror(errno));
}


} // anonymous namespace




int dispatch(const std::vector<std::string>& argl, int argc, char* argv[])
{
    Args args;
    args.a=argl;

    try
    {
        std::vector<Registration> regs;
        bool verbose=false;
        fs::path dirsFile;

        while (args.more() && boost::starts_with(args.peek(), "-"))
        {
            auto o=args.next("option");
            if (o=="--dir") regs.push_back(parseRegistration(args.next("--dir")));
            else if (o=="--dirs-file") dirsFile=args.next("--dirs-file");
            else if (o=="-v" || o=="--verbose") verbose=true;
            else if (o=="-h" || o=="--help") { usage(std::cout); return 0; }
            else throw insight::Exception("unknown option %s", o.c_str());
        }

        // a ctest brings its own command line and environment:
        // nothing may be set or loaded before
        if (args.more() && args.peek()=="ctest-rerun")
        {
            args.next("command");
            return ctestRerun(args, argc, argv);
        }

        // registrations of the build tree
        if (regs.empty())
        {
            bool explicitFile=!dirsFile.empty();
            if (!explicitFile) dirsFile=defaultDirsFile();
            if (!dirsFile.empty() && (explicitFile || fs::exists(dirsFile)))
            {
                std::string filterModules;
                readDirsFile(dirsFile, regs, filterModules);
                if (!filterModules.empty() && !getenv("INSIGHT_FILTERMODULES"))
                {
                    // the modules are already loaded: start again with the filter
                    setenv("INSIGHT_FILTERMODULES", filterModules.c_str(), 1);
                    reexecSelf(argl);
                }
                if (verbose)
                    std::cerr << "manifest directories from " << dirsFile.string() << std::endl;
            }
        }
        else if (!dirsFile.empty())
            throw insight::Exception("--dir and --dirs-file are exclusive");

        std::string cmd;
        if (!args.more())
        {
#ifdef INSIGHT_FEATUREMANIFEST_GUI
            cmd="gui";
#else
            usage(std::cerr);
            return 2;
#endif
        }
        else
            cmd=args.next("command");

        if (cmd=="gui")
        {
#ifdef INSIGHT_FEATUREMANIFEST_GUI
            GuiOptions go;
            go.registrations=regs;
            go.verbose=verbose;
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--selftest") go.selftest=true;
                else if (o=="--screenshot") go.screenshot=fs::absolute(args.next("--screenshot"));
                else if (o=="--screenshot-setup") go.screenshotSetup=args.next("--screenshot-setup");
                else if (boost::starts_with(o, "-"))
                    throw insight::Exception("unknown option %s", o.c_str());
                else go.manifests.push_back(fs::absolute(o));
            }
            return runFeatureManifestGui(argc, argv, go);
#else
            throw insight::Exception("isAnalysisFeatureManifest was built without GUI (needs the toolkit_gui library)");
#endif
        }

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
            double oracleTimeout=60;
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--tree-root") treeRoot=args.next("--tree-root");
                else if (o=="--no-configs") checkConfigs=false;
                else if (o=="--no-oracle") oracleTimeout=-1;
                else if (o=="--oracle-timeout") oracleTimeout=std::stod(args.next("--oracle-timeout"));
                else throw insight::Exception("unknown option %s", o.c_str());
            }
            checkRepository(repo, mi, treeRoot, checkConfigs, diag, oracleTimeout);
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
            bool useOracle=true;
            double oracleTimeout=60;
            std::string ofe; // input data validation with this OpenFOAM environment
            while (args.more())
            {
                auto o=args.next("option");
                if (o=="--write") write=true;
                else if (o=="--no-oracle") useOracle=false;
                else if (o=="--oracle-timeout") oracleTimeout=std::stod(args.next("--oracle-timeout"));
                else if (o=="--ofe") ofe=args.next("--ofe");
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
            GenerationOptions opts;
            opts.previous=previousLearnedConstraints(m);
            auto oracle=inputDataOracle(em, em.isOpenFOAMAnalysis ? ofe : std::string(), oracleTimeout);
            if (useOracle && em.oracle) opts.oracle=&oracle;
            auto cs=generateConfigurations(em, diag, opts);
            auto text=cs.text(m.file);
            for (const auto& l: cs.learned)
                std::cerr << (l.approved ? "learned constraint: " : "learned constraint (NEW, needs approval): ")
                          << l.id << ": " << l.tupleString() << " -- " << l.message << std::endl;
            for (const auto& l: cs.dropped)
                std::cerr << "dropped constraint (no longer violated): "
                          << l.id << ": " << l.tupleString() << std::endl;
            if (write)
            {
                std::ofstream(m.configsFile().string()) << text;
                std::cerr << "wrote " << m.configsFile().string()
                          << " (" << cs.configurations.size() << " configurations)" << std::endl;
                if (auto n=cs.nNewConstraints())
                    std::cerr << n << " learned constraint(s) need approval: review them and run"
                                 " \"isAnalysisFeatureManifest accept-constraints "
                              << m.file.filename().string() << "\"" << std::endl;
            }
            else
                std::cout << text;
            return finish(diag, verbose) ? 0 : 1;
        }
        else if (cmd=="accept-constraints")
        {
            fs::path file=args.next("manifest");
            std::set<std::string> ids;
            while (args.more()) ids.insert(args.next("constraint id"));
            const auto& m=manifestOf(repo, file, diag);
            auto cf=m.configsFile();
            if (!fs::exists(cf))
                throw insight::Exception("%s does not exist", cf.string().c_str());
            int n=acceptConstraints(cf, ids);
            std::cerr << "approved " << n << " learned constraint(s) in "
                      << cf.string() << std::endl;
            return 0;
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
                else if (o=="--dry-run") useDryRunCaseCheck=true;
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




int main(int argc, char* argv[])
{
    insight::UnhandledExceptionHandling ueh;
    insight::GSLExceptionHandling gsl_errtreatment;

    std::vector<std::string> args;
    for (int i=1; i<argc; ++i) args.push_back(argv[i]);
    return dispatch(args, argc, argv);
}
