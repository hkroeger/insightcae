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

#include <boost/filesystem.hpp>
#include <boost/format.hpp>
#include "boost/function.hpp"
#include "boost/python.hpp"

#include "base/pythoninterface.h"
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

}






std::unique_ptr<ParameterSet> PythonAnalysis::defaultParameters(
    const boost::filesystem::path& scriptfile )
{
    acquire_py_GIL locker;
    
    try
    {
        object main_module(handle<>(borrowed(PyImport_AddModule("__main__"))));
        object main_namespace = main_module.attr("__dict__");
        handle<> ignore(PyRun_String(
            boost::str( boost::format(
                           "import sys, importlib.util, importlib.machinery;_ldr = importlib.machinery.SourceFileLoader('module', '%s');mod = importlib.util.module_from_spec(importlib.util.spec_from_loader('module', _ldr));sys.modules['module'] = mod;_ldr.exec_module(mod); ps=mod.defaultParameters()"
                           ) % scriptfile.string() ).c_str(),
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
            descr = SWIG_TypeQuery("insight::ParameterSet *");    /* Get the type descriptor structure for Foo */
            std::cerr<<descr<<std::endl;
            assert(descr);
        }
        if ((SWIG_ConvertPtr(o.ptr(), (void **) &psp, descr, SWIG_POINTER_DISOWN) == -1))
        {
            throw insight::Exception("Could not convert default parameters return value!");
        }
        return std::unique_ptr<ParameterSet>(psp);
    }
    catch (const error_already_set &)
    {
        PyErr_Print();
        return ParameterSet::create();
    }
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
            boost::str( boost::format(
                           "import sys, importlib.util, importlib.machinery;_ldr = importlib.machinery.SourceFileLoader('module', '%s');mod = importlib.util.module_from_spec(importlib.util.spec_from_loader('module', _ldr));sys.modules['module'] = mod;_ldr.exec_module(mod); cat=mod.category()"
                           ) % scriptfile.string() ).c_str(),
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
 
 
ResultSetPtr PythonAnalysis::operator() ( ProgressDisplayer& )
{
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
