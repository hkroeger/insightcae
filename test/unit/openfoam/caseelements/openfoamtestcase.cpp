#include "openfoamtestcase.h"
#include "openfoam/ofes.h"
#include "base/boost_include.h"
#include "base/elementpath.h"
#include "openfoam/oftimedirectories.h"
#include <exception>
#include <array>
#include <cstdio>
#include "boost/algorithm/string/join.hpp"
#include "boost/algorithm/string/trim.hpp"
#include "boost/algorithm/string/case_conv.hpp"


OpenFOAMTestCase::OpenFOAMTestCase(const string &OFEname, CaseFeatures exclFeats)
  : OpenFOAMCase(OFEname),
    dir_(false),
    exclFeats_(exclFeats)
{}



void OpenFOAMTestCase::runTest()
{
    try
    {
        try
        {
            run();
        }
        catch (const insight::ExternalProcessFailed& ex)
        {
            // OF-1.6.4: solvers will always segfault at exit
            // because of error in leastSquares-related destructor.
            // Accept, if there are results.
            auto tds = listTimeDirectories(dir_);
            if ( !( (OFversion()==164) && (tds.size()>1) ) )
                throw;
        }
    }
    catch(...)
    {
        // report contents of all files (best effort: must never
        // replace the original exception)
        try
        {
            for (auto& d : std::vector<boost::filesystem::path>{"0", "constant", "system"})
            {
                auto dir=dir_/d;
                if (!boost::filesystem::is_directory(dir)) continue;

                for (const auto& entry : boost::filesystem::recursive_directory_iterator(dir))
                {
                    if (
                        !boost::filesystem::is_regular_file(entry)
                        || boost::filesystem::path_contains_file(
                            dir_/"constant"/"polyMesh",
                            entry.path())
                        ) continue;

                    std::ifstream f(entry.path().string());
                    if (!f) continue;

                    std::cerr
                        << "=== " << entry.path() << " ===\n"
                        << f.rdbuf()
                        << '\n';
                }
            }
        }
        catch (const std::exception& e)
        {
            std::cerr<<"(could not list case files: "<<e.what()<<")"<<std::endl;
        }

        std::rethrow_exception(std::current_exception());
    }
}

const boost::filesystem::path& OpenFOAMTestCase::dir() const
{
    return dir_;
}




const std::vector<std::string>& OpenFOAMTestCase::solverOutput() const
{
    return solverOutput_;
}




void OpenFOAMTestCase::runAndCheckSolver(
    const std::string& solverName,
    const std::vector<std::string>& args,
    int np )
{
    solverOutput_.clear();
    executeCommand(dir_, solverName+" 2>&1", args, &solverOutput_, np);
    checkSolverOutput(solverOutput_);
}




void requireExecutable(const OpenFOAMCase& c, const std::string& exeName)
{
    std::vector<std::string> out;
    c.executeCommand(".", "which "+exeName+" || true", {}, &out);
    if (out.size()==0 || boost::algorithm::trim_copy(out.front()).empty())
    {
        throw insight::UnsupportedFeature(
            "executable "+exeName+" is not available in this OpenFOAM installation", false );
    }
}




void checkSolverOutput(const std::vector<std::string>& output)
{
    static const std::vector<std::string> patterns = {
        // lower case, comparison is case-insensitive
        // (e.g. v1806 writes "could not load", v2112 "Could not load")
        "unknown function type",
        "unknown function object type",
        "could not load ",
        "cannot open shared object file",
        "unknown fvoption",
        "unknown fvconstraint",
        "unknown fvmodel"
    };

    std::vector<std::string> found;
    for (const auto& l: output)
    {
        for (const auto& pat: patterns)
        {
            if (boost::algorithm::to_lower_copy(l).find(pat)!=std::string::npos)
            {
                found.push_back(l);
                break;
            }
        }
    }

    if (found.size()>0)
    {
        throw insight::Exception(
            "The solver output contains messages, which indicate that"
            " parts of the case configuration have been ignored:\n"
            + boost::join(found, "\n") );
    }
}




int executeTest(std::function<void(void)> testFunction)
{
  try
  {
    testFunction();
    return 0;
  }
  catch(const insight::UnsupportedFeature& ue)
  {
    cout
       <<"Skipped because feature is unsupported:"<<endl
       <<ue<<endl;
    return 0;
  }
  catch(const std::exception& e)
  {
    cout<<e.what()<<endl;
    return 1;
  }
}




std::vector<boost::filesystem::path> assertFunctionObjectOutput(
    const boost::filesystem::path& caseDir,
    const std::string& foName )
{
    std::vector<boost::filesystem::path> files;

    std::vector<boost::filesystem::path> candidates {
        caseDir/"postProcessing"/foName,
        caseDir/foName // old OF versions
    };

    for (const auto& c: candidates)
    {
        if (boost::filesystem::is_directory(c))
        {
            for (const auto& e: boost::filesystem::recursive_directory_iterator(c))
            {
                if ( boost::filesystem::is_regular_file(e)
                    && boost::filesystem::file_size(e)>0 )
                    files.push_back(e.path());
            }
        }
    }

    insight::assertion(
        files.size()>0,
        "function object \"%s\" did not write any output in case %s",
        foName.c_str(), caseDir.string().c_str() );

    return files;
}




std::string readCaseFile(const boost::filesystem::path& file)
{
    boost::filesystem::path f=file;
    if (!boost::filesystem::exists(f))
        f=file.string()+".gz";
    insight::assertion(
        boost::filesystem::exists(f),
        "file %s does not exist (neither compressed nor uncompressed)",
        file.string().c_str() );

    std::string cmd="gzip -dcf \""+f.string()+"\"";
    std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(cmd.c_str(), "r"), &pclose);
    insight::assertion(bool(pipe), "could not execute %s", cmd.c_str());

    std::string content;
    std::array<char, 4096> buf;
    size_t n;
    while ( (n=fread(buf.data(), 1, buf.size(), pipe.get())) > 0 )
        content.append(buf.data(), n);
    return content;
}




void assertFieldInLatestTimeDirectory(
    const boost::filesystem::path& caseDir,
    const std::string& fieldName )
{
    auto tds = listTimeDirectories(caseDir);
    insight::assertion(
        tds.size()>0,
        "no time directories in case %s",
        caseDir.string().c_str() );

    auto f = tds.rbegin()->second / fieldName;
    insight::assertion(
        boost::filesystem::exists(f) || boost::filesystem::exists(f.string()+".gz"),
        "expected field %s not found",
        f.string().c_str() );
}
