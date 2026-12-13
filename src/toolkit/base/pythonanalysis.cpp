/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering 
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */


#include "pythonanalysis.h"
#include "exception.h"

#include <fstream>
#include <cstdlib>
#include <dlfcn.h>
#include <functional>
#include <regex>

#include <boost/filesystem.hpp>
#include <boost/format.hpp>
#include <boost/algorithm/string.hpp>
#include "boost/function.hpp"
#include "boost/python.hpp"

#include "base/pythoninterface.h"
#include "base/externalprocess.h"
#include "base/parameters/pathparameter.h"
#include "base/warningdispatcher.h"

#include <boost/preprocessor/stringize.hpp>
#include "swigpyrun.h"
#define SWIG_as_voidptr(a) const_cast< void * >(static_cast< const void * >(a))

using namespace std;
using namespace boost;
using namespace boost::filesystem;


namespace insight
{



using namespace boost::python;




namespace
{

/**
 * takes the pending python exception and returns its formatted traceback
 * (also clears the error indicator). The GIL must be held.
 */
std::string fetchPythonError()
{
    PyObject *type=nullptr, *value=nullptr, *tb=nullptr;
    PyErr_Fetch(&type, &value, &tb);
    if (!type) return "(no python error set)";
    PyErr_NormalizeException(&type, &value, &tb);
    if (tb && value) PyException_SetTraceback(value, tb);

    std::string msg;
    try
    {
        auto obj = [](PyObject* o) { return o ? object(handle<>(borrowed(o))) : object(); };
        object lines = import("traceback").attr("format_exception")(
            obj(type), obj(value), obj(tb) );
        msg = extract<std::string>( boost::python::str("").attr("join")(lines) );
    }
    catch (const error_already_set&)
    {
        PyErr_Clear();
        try { msg = extract<std::string>( boost::python::str(object(handle<>(borrowed(value)))) ); }
        catch (const error_already_set&) { PyErr_Clear(); msg="(unprintable python error)"; }
    }
    Py_XDECREF(type);
    Py_XDECREF(value);
    Py_XDECREF(tb);
    return msg;
}


/**
 * python code which loads the script as module 'mod'
 */
std::string loadScriptCode(const boost::filesystem::path& scriptfile)
{
    return boost::str( boost::format(
        "import sys, importlib.util, importlib.machinery;"
        "_ldr = importlib.machinery.SourceFileLoader('module', %s);"
        "mod = importlib.util.module_from_spec(importlib.util.spec_from_loader('module', _ldr));"
        "sys.modules['module'] = mod;"
        "_ldr.exec_module(mod);" // imp was removed in python 3.12
        ) % ("r'''"+scriptfile.string()+"'''") );
}




const char* venvParameterSubset = "run";
const char* venvParameterName = "venvScript";
const char* venvParameterPath = "run/venvScript";
const char* venvScriptHeaderKey = "insight-venv-script";


/**
 * expands a leading ~ and $VAR / ${VAR} (unset variables expand to nothing).
 * A relative result is taken relative to baseDir.
 */
boost::filesystem::path expandUserPath(
    std::string s,
    const boost::filesystem::path& baseDir )
{
    boost::trim(s);
    if (s.empty()) return boost::filesystem::path();

    if (s[0]=='~' && (s.size()==1 || s[1]=='/'))
    {
        const char* home=getenv("HOME");
        s = std::string(home?home:"") + s.substr(1);
    }

    static const std::regex var(R"(\$\{([A-Za-z_][A-Za-z0-9_]*)\}|\$([A-Za-z_][A-Za-z0-9_]*))");
    std::string r;
    auto b = std::sregex_iterator(s.begin(), s.end(), var);
    std::size_t last=0;
    for (auto i=b; i!=std::sregex_iterator(); ++i)
    {
        const auto& m=*i;
        r += s.substr(last, m.position()-last);
        std::string name = m[1].matched ? m[1].str() : m[2].str();
        if (const char* v=getenv(name.c_str())) r+=v;
        last = m.position()+m.length();
    }
    r += s.substr(last);

    boost::filesystem::path p(r);
    if (p.is_relative() && !baseDir.empty()) p = baseDir/p;
    return p;
}


/**
 * the venv script declared in the script's header by a comment line
 * "# insight-venv-script: <path>" (within the first 50 lines).
 * Empty, if there is none.
 */
boost::filesystem::path declaredVenvScript(const boost::filesystem::path& scriptfile)
{
    std::ifstream f(scriptfile.string());
    static const std::regex decl(
        std::string(R"(^\s*#\s*)")+venvScriptHeaderKey+R"(\s*:\s*(.*\S)\s*$)" );
    std::string line;
    for (int i=0; i<50 && std::getline(f, line); ++i)
    {
        std::smatch m;
        if (std::regex_match(line, m, decl))
        {
            return expandUserPath(m[1].str(), boost::filesystem::absolute(scriptfile).parent_path());
        }
    }
    return boost::filesystem::path();
}


/**
 * adds the parameter run/venvScript, unless the script defined it itself.
 * Its default is the venv script declared in the script header.
 */
void addVenvParameter(ParameterSet& ps, const boost::filesystem::path& scriptfile)
{
    if (!ps.contains(venvParameterSubset))
    {
        ps.insert(venvParameterSubset, ParameterSet::create("Execution settings"));
    }
    ParameterSet* run=nullptr;
    try
    {
        run=&ps.getSubset(venvParameterSubset);
    }
    catch (...)
    {
        insight::Warning(
            "Python analysis %s: the parameter \"%s\" is not a subset."
            " The parameter %s for selecting a venv is not available.",
            scriptfile.string().c_str(), venvParameterSubset, venvParameterPath );
        return;
    }
    if (!run->contains(venvParameterName))
    {
        run->insert(
            venvParameterName,
            std::make_unique<PathParameter>(
                declaredVenvScript(scriptfile),
                "Environment for executing the analysis."
                " If set, the analysis is run by a separate python process"
                " after sourcing this script in bash."
                " Either the activate script of a python venv (bin/activate),"
                " a venv directory or a shell script with environment settings."
                " The python of that environment must have the same version"
                " as the one InsightCAE was built with ("
                BOOST_PP_STRINGIZE(PY_MAJOR_VERSION) "." BOOST_PP_STRINGIZE(PY_MINOR_VERSION) ")."
                " Empty: the analysis is run in the python interpreter of InsightCAE.",
                false, true ) );
    }
}


/**
 * the venv script, which was selected in the parameters. Empty, if none.
 */
boost::filesystem::path selectedVenvScript(
    const ParameterSet& ps,
    const boost::filesystem::path& scriptfile )
{
    if (!ps.contains(venvParameterSubset)) return boost::filesystem::path();
    const auto& run=ps.getSubset(venvParameterSubset);
    if (!run.contains(venvParameterName)) return boost::filesystem::path();

    auto fp = run.get<PathParameter>(venvParameterName).filePath();
    if (fp.empty()) return fp;
    auto s=fp.string();
    if (s[0]=='~' || s.find('$')!=std::string::npos)
    {
        return expandUserPath(s, boost::filesystem::absolute(scriptfile).parent_path());
    }
    return run.getPath(venvParameterName);
}


/**
 * the directory, which contains the Insight python package of this installation
 */
std::string insightPythonPath()
{
    acquire_py_GIL locker;
    try
    {
        object m = import("Insight.toolkit");
        std::string f = extract<std::string>(m.attr("__file__"));
        return boost::filesystem::absolute(f).parent_path().parent_path().string();
    }
    catch (const error_already_set&)
    {
        PyErr_Clear();
        return std::string();
    }
}


/**
 * bash code which sources the venv script and starts the runner.
 * Arguments: venv script, Insight python path, runner code, runner arguments...
 */
const char* venvLauncherCode = R"BASH(
venv=$1; pyp=$2; code=$3; shift 3; args=("$@"); set --
if [ -d "$venv" ]; then venv=$venv/bin/activate; fi
if [ ! -f "$venv" ]; then
  echo "the venv script $venv does not exist" >&2; exit 97
fi
. "$venv" || { echo "sourcing the venv script $venv failed" >&2; exit 97; }
if [ -n "$pyp" ]; then export PYTHONPATH="$pyp${PYTHONPATH:+:$PYTHONPATH}"; fi
export PYTHONUNBUFFERED=1
exec python3 -c "$code" "${args[@]}"
)BASH";


/**
 * python code, which runs the analysis script in the venv process.
 * Arguments: script, parameter file, work dir, result file, expected python version
 */
const char* venvRunnerCode = R"PY(
import sys, os, traceback
sys.path[:] = [p for p in sys.path if p not in ('', '.')]
script, paramfile, workdir, resultfile, pyver = sys.argv[1:6]
if '%d.%d' % sys.version_info[:2] != pyver:
    sys.stderr.write(
        'the python of the venv (%s, version %d.%d) does not match the python version'
        ' of InsightCAE (%s). Create the venv with python%s.\n'
        % (sys.executable, sys.version_info[0], sys.version_info[1], pyver, pyver))
    sys.exit(98)
try:
    import importlib.util, importlib.machinery
    import Insight.toolkit as insight
    ldr = importlib.machinery.SourceFileLoader('module', script)
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader('module', ldr))
    sys.modules['module'] = mod
    ldr.exec_module(mod)
    ps = mod.defaultParameters()
    ps.readFromFile(paramfile)
    os.chdir(workdir)
    result = mod.executeAnalysis(ps, workdir)
    if result is None:
        raise RuntimeError('executeAnalysis returned None (a ResultSet is required)')
    if not isinstance(result, insight.ResultSet):
        raise TypeError('executeAnalysis has to return an Insight.toolkit.ResultSet, not %s'
                        % type(result).__name__)
    sys.stdout.flush()
    result.saveToFile(resultfile)
except BaseException:
    sys.stdout.flush()
    traceback.print_exc()
    sys.stderr.flush()
    sys.exit(1)
)PY";

}






std::unique_ptr<ParameterSet> PythonAnalysis::defaultParameters(
    const boost::filesystem::path& scriptfile )
{
    std::unique_ptr<ParameterSet> ps;
    {
        acquire_py_GIL locker;

        try
        {
            object main_module(handle<>(borrowed(PyImport_AddModule("__main__"))));
            object main_namespace = main_module.attr("__dict__");
            handle<> ignore(PyRun_String(
                ( loadScriptCode(scriptfile) + "ps=mod.defaultParameters()" ).c_str(),
                Py_file_input,
                main_namespace.ptr(),
                main_namespace.ptr() )
            );
            object o =  extract<object>(main_namespace["ps"]);
            ParameterSet *psp;
            object toolkit = import("Insight.toolkit"); // ensures SWIG runtime module for insight::ParameterSet is registered before SWIG_TypeQuery is used below
            static swig_type_info *descr = nullptr;
            if (!descr)
            {
                descr = SWIG_TypeQuery("insight::ParameterSet *");
                insight::assertion(descr!=nullptr,
                    "SWIG type insight::ParameterSet is not registered");
            }
            if ((SWIG_ConvertPtr(o.ptr(), (void **) &psp, descr, SWIG_POINTER_DISOWN) == -1))
            {
                throw insight::Exception("Could not convert default parameters return value!");
            }
            ps.reset(psp);
        }
        catch (const error_already_set &)
        {
            PyErr_Print();
            if (!declaredVenvScript(scriptfile).empty())
            {
                std::cerr
                    << "Note: python analysis " << scriptfile.string()
                    << " declares a venv, but its default parameters are evaluated"
                       " by the python interpreter of InsightCAE."
                       " Import packages of the venv only inside executeAnalysis()."
                    << std::endl;
            }
            ps = ParameterSet::create();
        }
    }
    addVenvParameter(*ps, scriptfile);
    return ps;
}




std::string PythonAnalysis::category(
    const boost::filesystem::path& scriptfile )
{
    acquire_py_GIL locker;
    
    try
    {
        object main_module(handle<>(borrowed(PyImport_AddModule("__main__"))));
        object main_namespace = main_module.attr("__dict__");
        handle<> ignore(PyRun_String(
            ( loadScriptCode(scriptfile) + "cat=mod.category()" ).c_str(),
            Py_file_input,
            main_namespace.ptr(),
            main_namespace.ptr() )
        );
        return std::string( extract<std::string>(main_namespace["cat"]) );
    }
    catch (const error_already_set &)
    {
        PyErr_Print();
        return "With Error";
    }
}



AnalysisDescription PythonAnalysis::description(
    const boost::filesystem::path& scriptfile )
{
    AnalysisDescription d{ scriptfile.string(), "" };

    acquire_py_GIL locker;

    try
    {
        object main_module(handle<>(borrowed(PyImport_AddModule("__main__"))));
        object main_namespace = main_module.attr("__dict__");
        handle<> ignore(PyRun_String(
            ( loadScriptCode(scriptfile) +
              "desc = mod.description() if hasattr(mod, 'description') else None\n"
              "if isinstance(desc, str): desc=(desc, '')\n"
              "if desc is not None: desc=(str(desc[0]), str(desc[1]) if len(desc)>1 else '')\n"
            ).c_str(),
            Py_file_input,
            main_namespace.ptr(),
            main_namespace.ptr() )
        );
        object desc = main_namespace["desc"];
        if (!desc.is_none())
        {
            d.name = extract<std::string>(desc[0]);
            d.description = extract<std::string>(desc[1]);
        }
    }
    catch (const error_already_set &)
    {
        PyErr_Print();
    }
    return d;
}




PythonAnalysis::PythonAnalysis(
    const boost::filesystem::path& scriptfile,
    const std::shared_ptr<supplementedInputDataBase>& sid )
: Analysis(sid),
  scriptfile_(scriptfile)
{}
 
 
ResultSetPtr PythonAnalysis::runInVenv( const boost::filesystem::path& venvScript )
{
    namespace fs = boost::filesystem;

    // exchange directory: kept after the run for inspection
    auto xdir = fs::absolute(executionPath()) / (".python_analysis_"+scriptfile_.stem().string());
    fs::create_directories(xdir);
    auto paramfile = xdir/"parameters.ist";
    auto resultfile = xdir/"result.isr";
    if (fs::exists(resultfile)) fs::remove(resultfile);

    {
        // the run/venvScript parameter is unknown to the script's own defaults:
        // remove it (and the run subset, if it was added for it only)
        auto ps = parameters().cloneAs<ParameterSet>();
        if (ps->contains(venvParameterSubset))
        {
            auto& run = ps->getSubset(venvParameterSubset);
            if (run.contains(venvParameterName)) run.remove(venvParameterName);
            if (run.size()==0) ps->remove(venvParameterSubset);
        }
        ps->resolveRelativePaths(xdir); // stored paths relative to the exchange file
        ps->saveToFile(paramfile);
    }

    std::cout << "Running python analysis " << scriptfile_.string()
              << " in the environment of " << venvScript.string() << std::endl;

    Job job(
        "bash",
        {
            "-c", venvLauncherCode, "insight-venv",
            venvScript.string(),
            insightPythonPath(),
            venvRunnerCode,
            fs::absolute(scriptfile_).string(),
            paramfile.string(),
            fs::absolute(executionPath()).string(),
            resultfile.string(),
            BOOST_PP_STRINGIZE(PY_MAJOR_VERSION) "." BOOST_PP_STRINGIZE(PY_MINOR_VERSION)
        },
        true,
        true // own process group: stopping the analysis kills all children
    );
    job.closeInput();

    std::vector<std::string> errlines;
    job.runAndTransferOutput(nullptr, &errlines, true, true); // interruptible

    int ec = job.process().exit_code();
    if (ec!=0 || !fs::exists(resultfile))
    {
        // the last lines of stderr contain the traceback
        std::size_t n=std::min<std::size_t>(errlines.size(), 60);
        std::string msg = boost::join(
            std::vector<std::string>(errlines.end()-n, errlines.end()), "\n" );
        throw insight::Exception(
            "Python analysis %s failed in the environment %s (exit code %d):\n%s",
            scriptfile_.string().c_str(), venvScript.string().c_str(), ec, msg.c_str() );
    }

    return ResultSet::createFromFile(resultfile);
}




ResultSetPtr PythonAnalysis::operator() ( ProgressDisplayer& )
{
    auto venvScript = selectedVenvScript(parameters(), scriptfile_);
    if (!venvScript.empty())
    {
        return runInVenv(venvScript);
    }

    acquire_py_GIL locker;
    
    try
    {
        object toolkit = import("Insight.toolkit"); // ensures SWIG runtime module for insight::ParameterSet etc. is registered before SWIG_TypeQuery is used below

        static swig_type_info *ps_descr = nullptr;
        if (!ps_descr) {
            ps_descr = SWIG_TypeQuery("insight::ParameterSet *");    /* Get the type descriptor structure for Foo */
            assert(ps_descr);
        }

        PyObject *paramobj;
        if (!(paramobj = SWIG_NewPointerObj(SWIG_as_voidptr(&parameters()), ps_descr, 0 )))
        {
            throw insight::Exception("Could not create python parameter object!");
        }
        
        
        object main_module(handle<>(borrowed(PyImport_AddModule("__main__"))));
        object main_namespace = main_module.attr("__dict__");
        main_module.attr("parameters")=python::borrowed(paramobj);
        main_module.attr("workdir")=executionPath().string();
        
        handle<> ignore(PyRun_String(
            ( loadScriptCode(scriptfile_) +
              "result=mod.executeAnalysis(parameters,workdir)" ).c_str(),
            Py_file_input,
            main_namespace.ptr(),
            main_namespace.ptr() )
        );
        
        object o =  extract<object>(main_namespace["result"]);
        if (o.is_none())
        {
            throw insight::Exception(
                "Python analysis %s: executeAnalysis returned None"
                " (a ResultSet is required)", scriptfile_.string().c_str() );
        }
        // ResultSet is wrapped with %unique_ptr: the python object holds a
        // plain insight::ResultSet*, whose ownership is taken over here
        ResultSet *res = nullptr;
        static swig_type_info *rs_descr = nullptr;
        if (!rs_descr) {
            rs_descr = SWIG_TypeQuery("insight::ResultSet *");
            insight::assertion(rs_descr!=nullptr,
                "SWIG type insight::ResultSet is not registered");
        }
        if (!SWIG_IsOK(SWIG_ConvertPtr(o.ptr(), (void **) &res, rs_descr, SWIG_POINTER_DISOWN)) || !res) {
            throw insight::Exception(
                "Python analysis %s: executeAnalysis has to return"
                " an Insight.toolkit.ResultSet", scriptfile_.string().c_str() );
        }
        return ResultSetPtr(res);
    }
    catch (const error_already_set &)
    {
        // a failed python analysis must not end with an empty result:
        // report the python traceback as an error of the analysis
        auto msg = fetchPythonError();
        std::cerr << msg << std::endl;
        // the message is a printf format: never pass the traceback as format
        throw insight::Exception(
            "Python analysis %s failed:\n%s",
            scriptfile_.string().c_str(), msg.c_str() );
    }
}





    

PythonAnalysisLoader::PythonAnalysisLoader()
{
    auto paths = SharedPathList::global();
    for ( auto& p: paths )
    {
        if ( exists(p) && is_directory ( p ) )
        {
            path pydir ( p );
            pydir /= "python_modules";
            if ( exists(pydir) )
            {
                if (is_directory ( pydir ) )
                {
                    directory_iterator end_itr; // default construction yields past-the-end
                    for ( directory_iterator itr ( pydir );
                        itr != end_itr;
                        ++itr ) {
                    if ( is_regular_file ( itr->status() ) )
                    {
                        if ( itr->path().extension() == ".py" )
                        {
                            auto scriptfile = itr->path();
                            std::string analysisName = scriptfile.string();
                            
                            Analysis::descriptions().emplace(
                                analysisName,
                                [scriptfile](){ return PythonAnalysis::description(scriptfile); }
                                );

                            Analysis::categories().emplace(
                                analysisName,
                                [scriptfile](){ return PythonAnalysis::category(scriptfile); }
                                );

                            Analysis::galleryOrders().emplace(
                                analysisName,
                                [](){ return PythonAnalysis::galleryOrder(); }
                                );

                            Analysis::defaultParameters().emplace(
                                analysisName,
                                [scriptfile](){ return PythonAnalysis::defaultParameters(scriptfile); }
                                );

                            // the workbench queries these tables for every
                            // analysis; lookup throws on missing entries
                            Analysis::compatibleOperatingSystemFunctions().emplace(
                                analysisName,
                                &Analysis::compatibleOperatingSystems
                                );

                            Analysis::propositionsForParameter().emplace(
                                analysisName,
                                &Analysis::getPropositionsForParameter
                                );


                            Analysis::supplementedInputDatas().emplace(
                                analysisName,
                                [](ParameterSetInput ip,
                                   const boost::filesystem::path& exePath,
                                   ActionProgress& ap)
                                { return std::make_unique<supplementedInputDataBase>(std::move(ip), exePath, ap); }
                                );

                            Analysis::analyses().emplace(
                                analysisName,
                                [scriptfile](const std::shared_ptr<supplementedInputDataBase>& sp)
                                { return std::make_unique<PythonAnalysis>(scriptfile, sp); }
                            );
                            
                        }
                    }
                }
            }}

        } else {
            //cout<<"Not existing: "<<p<<endl;
        }
    }
}

PythonAnalysisLoader::~PythonAnalysisLoader()
{
}



PythonAnalysisLoader pyloader;

}
