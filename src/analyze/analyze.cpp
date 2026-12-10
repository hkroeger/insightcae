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

#include <boost/concept_check.hpp>

#include "base/exception.h"
#include "base/exceptionhandling.h"
#include "base/warningdispatcher.h"
#include "base/parameters/subsetparameter.h"
#include "base/tools.h"
#include "base/linearalgebra.h"
#include "base/analysis.h"
#include "base/analysislibrary.h"
#include "base/analysisfeatures.h"
#include "base/analysisthread.h"
#include "base/progressdisplayer/textprogressdisplayer.h"
#include "base/streamtoprogressdisplayer.h"
#include "base/toolkitversion.h"
#include "base/parameters.h"
#include "base/parameters/labeledarrayparameter.h"
#include "base/cppextensions.h"
#include "base/translations.h"
#include "base/installationenvironment.h"
#include "openfoam/ofes.h"

#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <memory>
#include <iomanip>
#include <boost/algorithm/string.hpp>
#include <map>
#include <atomic>
#include "rapidxml/rapidxml.hpp"
#include "rapidxml/rapidxml_print.hpp"
#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/variables_map.hpp>
#include "boost/format.hpp"

#include <boost/array.hpp>
#include <boost/asio.hpp>
#include <boost/bind.hpp>
#include "boost/asio/io_context.hpp"

#ifdef HAVE_WT
#include "restapi.h"
#include "detectionhandler.h"
#endif


using namespace std;
using namespace insight;
using namespace boost;




namespace {


void listLibraries(std::ostream& os)
{
  const auto& loader = AnalysisLibraryLoader::analysisLibraries();

  os << _("Searched module directories:") << "\n";
  for (const auto& d: loader.searchedModuleDirectories())
  {
    os << "  " << d.string();
    if (!boost::filesystem::is_directory(d)) os << "  (" << _("not existing") << ")";
    os << "\n";
  }
  os << "\n";

  os << _("Add-on libraries:") << "\n";
  if (loader.libraryLoadInfo().empty())
  {
    os << "  (" << _("none") << ")\n";
  }
  for (const auto& li: loader.libraryLoadInfo())
  {
    std::string status;
    switch (li.status)
    {
      case AnalysisLibraryLoader::LibraryLoadInfo::Loaded: status="loaded"; break;
      case AnalysisLibraryLoader::LibraryLoadInfo::Failed: status="FAILED"; break;
      case AnalysisLibraryLoader::LibraryLoadInfo::Filtered: status="filtered"; break;
    }
    os << "  " << std::left << std::setw(11) << ("["+status+"]")
       << std::setw(28) << (li.module.empty() ? std::string("(--libs)") : li.module)
       << " " << li.library.string() << "\n";
    if (!li.configFile.empty())
      os << "             " << _("config") << ": " << li.configFile.string() << "\n";
    if (!li.message.empty())
      os << "             " << _("reason") << ": " << li.message << "\n";
    if (!li.analyses.empty())
      os << "             " << _("analyses") << ": " << boost::join(li.analyses, ", ") << "\n";
  }
  os << "\n";
}




// locate a bashrc the way "source" does: absolute path, or search in PATH
boost::filesystem::path resolveBashrc(const boost::filesystem::path& bashrc)
{
  if (bashrc.is_absolute())
  {
    return boost::filesystem::exists(bashrc) ? bashrc : boost::filesystem::path();
  }
  if (const char* pathvar = getenv("PATH"))
  {
    std::vector<std::string> dirs;
    boost::split(dirs, pathvar, boost::is_any_of(":"));
    for (const auto& d: dirs)
    {
      if (d.empty()) continue;
      auto candidate = boost::filesystem::path(d)/bashrc;
      if (boost::filesystem::is_regular_file(candidate)) return candidate;
    }
  }
  return boost::filesystem::path();
}




void listOFEs(std::ostream& os)
{
  // bashrc names are looked up in the PATH of this InsightCAE tree
  ensureInstallationEnvironment();

  std::string current;
  try
  {
    bool currentDefined=false;
    current = OFEs::detectCurrentOFE(&currentDefined);
  }
  catch (const std::exception& e)
  {
    os << _("Note") << ": " << e.what() << "\n";
  }
  std::string preferred = OFEs::preferredOFE();

  os << _("OpenFOAM environments") << " (* " << _("current")
     << ", + " << _("preferred") << "):\n";

  if (OFEs::list().empty())
  {
    os << "  (" << _("none") << ")\n";
  }
  for (const auto& ofe: OFEs::list())
  {
    std::string mark = std::string(ofe.first==current ? "*" : " ")
                       + (ofe.first==preferred ? "+" : " ");
    os << " " << mark << " " << std::left << std::setw(14) << ofe.first
       << " " << _("version") << " " << std::setw(5) << ofe.second->version() << " ";

    boost::filesystem::path bashrc;
    try
    {
      bashrc = ofe.second->bashrc();
    }
    catch (...) {}

    if (bashrc.empty())
    {
      os << "(" << _("not configured") << ")";
    }
    else
    {
      auto resolved = resolveBashrc(bashrc);
      os << bashrc.string() << " -> "
         << ( resolved.empty() ? std::string(_("NOT FOUND")) : resolved.string() );
    }
    os << "\n";
  }
  os << "\n";
}




struct AnalysisProvider
{
  std::string label;              ///< module label, or library file name
  boost::filesystem::path library;
};

// analysis type => providing add-on library (missing for built-in analyses)
std::map<std::string, AnalysisProvider> analysisProviders()
{
  const auto& loader = AnalysisLibraryLoader::analysisLibraries();

  std::map<std::string, AnalysisProvider> provider;
  for (const auto& li: loader.libraryLoadInfo())
  {
    for (const auto& a: li.analyses)
      provider[a] = { li.module.empty() ? li.library.filename().string() : li.module, li.library };
  }

  // analyses from libraries, which were not requested for loading themselves
  // (e.g. pulled in as dependency of a module library without own .module file)
  {
    auto toolkit = insight::sharedObjectContaining(
        reinterpret_cast<const void*>(&insight::installationPrefix) );
    auto exe = insight::sharedObjectContaining(
        reinterpret_cast<const void*>(&analysisProviders) );
    auto sameFile = [](const boost::filesystem::path& a, const boost::filesystem::path& b)
    {
      boost::system::error_code ec;
      bool eq = boost::filesystem::equivalent(a, b, ec);
      return !ec && eq;
    };
    for (const auto& dl: Analysis::definingLibraries())
    {
      if ( provider.count(dl.first) || dl.second.empty()
          || sameFile(dl.second, toolkit) || sameFile(dl.second, exe) )
        continue;
      provider[dl.first] = { dl.second.filename().string(), dl.second };
    }
  }

  return provider;
}




std::string analysisCategory(const std::string& t)
{
  try { return Analysis::categories()(t); }
  catch (...) { return std::string(); }
}




std::string analysisName(const std::string& t)
{
  try
  {
    auto d = Analysis::descriptions()(t);
    if (d.name!=t) return d.name;
  }
  catch (...) {}
  return std::string();
}




void listAnalyses(std::ostream& os)
{
  const auto& loader = AnalysisLibraryLoader::analysisLibraries();
  (void)loader; // ensure modules are loaded

  auto provider = analysisProviders();

  std::map<std::string, std::vector<std::string> > byCategory;
  for (const auto& t: Analysis::availableAnalysisTypes())
  {
    byCategory[analysisCategory(t)].push_back(t);
  }

  os << _("Available analysis types:") << "\n";
  if (byCategory.empty())
  {
    os << "  (" << _("none") << ")\n";
  }
  for (const auto& c: byCategory)
  {
    os << "\n  " << (c.first.empty() ? std::string("("+std::string(_("uncategorized"))+")") : c.first) << "\n";
    for (const auto& t: c.second)
    {
      auto p = provider.find(t);
      os << "    " << std::left << std::setw(40) << t
         << " " << std::setw(16)
         << ("["+(p==provider.end() ? std::string(_("built-in")) : p->second.label)+"]");
      auto name = analysisName(t);
      if (!name.empty()) os << " " << name;
      os << "\n";
    }
  }
  os << "\n";
}




void describeAnalysis(std::ostream& os, const std::string& t)
{
  const auto& loader = AnalysisLibraryLoader::analysisLibraries();
  (void)loader; // ensure modules are loaded

  if (!Analysis::analyses().count(t))
  {
    throw insight::Exception(
        str(boost::format(_("unknown analysis type \"%s\" (see --list-analyses)")) % t) );
  }

  auto provider = analysisProviders();
  auto p = provider.find(t);

  AnalysisDescription d;
  try { d = Analysis::descriptions()(t); }
  catch (...) {}

  auto cat = analysisCategory(t);

  auto field = [&os](const std::string& label) -> std::ostream&
  {
    return os << std::left << std::setw(16) << (label+":") << " ";
  };

  field(_("Analysis type")) << t << "\n";
  if (!d.name.empty())
    field(_("Name")) << d.name << "\n";
  field(_("Category")) << (cat.empty() ? std::string(_("(uncategorized)")) : cat) << "\n";
  field(_("Provided by"));
  if (p==provider.end())
    os << _("built-in");
  else
  {
    os << p->second.label;
    if (!p->second.library.empty() && p->second.library.filename().string()!=p->second.label)
      os << " (" << p->second.library.string() << ")";
  }
  os << "\n";
  if (!d.description.empty())
    os << "\n" << d.description << "\n";
  os << "\n";
}


}

int main(int argc, char *argv[])
{
    GettextInit gti(GETTEXT_DOMAIN, GETTEXT_OUTPUT_DIR, GettextInit::Application);

    insight::UnhandledExceptionHandling ueh;
    insight::GSLExceptionHandling gsl_errtreatment;

    using namespace rapidxml;
    namespace po = boost::program_options;

    typedef std::vector<string> StringList;

    // Declare the supported options.
    po::options_description desc(_("Allowed options"));
    desc.add_options()
      ("help,h", _("produce help message"))
      ("skiplatex,x", _("skip execution of pdflatex"))
      ("report-skip-input-parameters", _("skip inclusion of input parameters into report"))
      ("version,r", _("print version and exit"))
      ("new,n", po::value<std::string>(), _("run analysis of given type with default parameters"))
      ("workdir,w", po::value<std::string>(), _("execution directory"))
      ("savecfg,c", po::value<std::string>(), _("save final configuration (including command line overrides) to this file"))
      ("bool,b", po::value<StringList>(), _("boolean variable assignment"))
      ("selection,l", po::value<StringList>(), _("selection variable assignment"))
      ("string,s", po::value<StringList>(), _("string variable assignment"))
      ("path,p", po::value<StringList>(), _("path variable assignment"))
      ("double,d", po::value<StringList>(), _("double variable assignment"))
      ("vector,v", po::value<StringList>(), _("vector variable assignment"))
      ("int,i", po::value<StringList>(), _("int variable assignment"))
      ("set-array-size", po::value<StringList>(), _("set size of array"))
      ("add-to-labeledarray", po::value<StringList>(), _("add item to labelled array"))
      ("merge,m", po::value<StringList>(), _("additional input file to merge into analysis parameters before variable assignments"))
      ("libs", po::value< StringList >(), _("Additional libraries with analysis modules to load"))
      ("list-libraries", _("list the add-on libraries, which were found and loaded, and exit"))
      ("list-ofes", _("list the available OpenFOAM environments and exit"))
      ("list-analyses", _("list the available analysis types and exit"))
      ("describe-analysis", po::value<std::string>(), _("print name, category, providing library and description of the given analysis type and exit"))
      ("list-features", po::value<std::string>(), _("list the switchable features (bool, selection, selectable subset, array) and the other parameters of the given analysis type and exit"))
      ("input-file,f", po::value< std::string >(),_("Specifies input file."))
      ("output-file,o", po::value< std::string >(),_("Specifies output file. May be a PDF report or an ISR InsightCAE XML result set."))
#ifdef HAVE_WT
      ("server", _("Start with REST API server. Keeps the application running after the analysis has finished. Once the result set is fetched via the REST API, the application exits."))
      ("listen", po::value<std::string>()->default_value("127.0.0.1"), _("Server address"))
      ("port", po::value<int>()->default_value(8090), _("Server port"))
      ("broadcastport", po::value<int>()->default_value(8090), _("Broadcast listen port"))
#endif
    ;

    po::positional_options_description p;
    p.add("input-file", -1);

    auto displayHelp = [&]{
      std::ostream &os = std::cout;

      os << _("Usage:") << std::endl;
      os << "  " << boost::filesystem::path(argv[0]).filename().string() << " ["<<_("options")<<"] " << p.name_for_position(0) << std::endl;
      os << std::endl;
      os << desc << endl;
    };


    po::variables_map vm;
    try
    {
      po::store
          (
            po::command_line_parser(argc, argv)
            .options(desc)
            .positional(p).run(),
            vm
           );
      po::notify(vm);
    }
    catch (const po::error& e)
    {
      std::cerr << std::endl << _("Could not parse command line")<<": "<< e.what() << std::endl<<std::endl;
      displayHelp();
      exit(-1);
    }

    if (vm.count("help"))
    {
      displayHelp();
      exit(0);
    }

    if (vm.count("version"))
    {
      cout << std::string(insight::ToolkitVersion::current()) << endl;
      exit(0);
    }

    boost::filesystem::path workdir = boost::filesystem::current_path();
    std::string filestem = "analysis";

    if (vm.count("workdir"))
    {
        workdir=boost::filesystem::absolute(vm["workdir"].as<std::string>());
        if (!boost::filesystem::exists(workdir))
        {
            std::cerr << std::endl
                      << _("Error: work directory does not exist: ")<<workdir
                <<std::endl<<std::endl;
            exit(-1);
        }
        boost::filesystem::current_path(workdir); // make it the current directory
    }

    boost::filesystem::path inputFileParentPath = workdir;

    auto summarizeWarnings = [&]()
    {
      if (WarningDispatcher::getCurrent().nWarnings()>0)
      {
        std::cerr
            << "\n"
            << boost::str(boost::format(
                           _("There have been %d warnings."))
                            % WarningDispatcher::getCurrent().nWarnings() )<<"\n"
            << _("Please review")<<":\n";

        int i=0;
        for (const auto& w: WarningDispatcher::getCurrent().warnings())
        {
            std::cerr<<"\n** "<<_("Warning")<<" "<<(++i)<<":\n";
            displayFramed(_("Warning"), w.what(), '-', std::cout);
        }
      }
    };


    try
    {

#ifdef HAVE_WT
      std::unique_ptr<AnalyzeRESTServer> server;
      std::unique_ptr<DetectionHandler> detectionHandler;

      if (vm.count("server"))
      {

        server.reset(new AnalyzeRESTServer(
                       argv[0],
                       vm["listen"].as<std::string>(),
                       vm["port"].as<int>()
            ));

        if (!server->start())
        {
            // without the server, the client could never contact this process
            throw insight::Exception(_("Could not start web server!"));
        }

//// disable for now. not working inside WSL
//#ifndef WIN32
//        detectionHandler = DetectionHandler::start(
//                        vm["broadcastport"].as<int>(),
//                        vm["listen"].as<std::string>(),
//                        vm["port"].as<int>(),
//                        analysisName
//                      );
//#endif
      }
#endif



        if (vm.count("libs"))
        {
            StringList libs=vm["libs"].as<StringList>();
            for (const string& l: libs)
            {
                if (!boost::filesystem::exists(l))
                {
                    std::cerr << std::endl
                              << _("Error: library file does not exist: ")<<l
                        <<std::endl<<std::endl;
                    exit(-1);
                }
                AnalysisLibraryLoader::analysisLibraries().addLibrary(l);
            }
        }

        if ( vm.count("list-libraries") || vm.count("list-ofes") || vm.count("list-analyses")
            || vm.count("describe-analysis") || vm.count("list-features") )
        {
            if (vm.count("list-libraries")) listLibraries(std::cout);
            if (vm.count("list-ofes")) listOFEs(std::cout);
            if (vm.count("list-analyses")) listAnalyses(std::cout);
            if (vm.count("describe-analysis"))
              describeAnalysis(std::cout, vm["describe-analysis"].as<std::string>());
            if (vm.count("list-features"))
            {
                auto ps = Analysis::defaultParameters()(vm["list-features"].as<std::string>());
                analysisfeatures::extractFeatures(*ps).print(std::cout);
            }
            exit(0);
        }
        
        boost::filesystem::path fn;

        std::unique_ptr<AnalysisParameterSet> parameters;

        if (!vm.count("input-file"))
        {
            if (vm.count("new"))
            {
                parameters = std::make_unique<AnalysisParameterSet>(
                    vm["new"].as<std::string>() );
                parameters->resolveRelativePaths(workdir);
            }
            else
            {
                cerr<<_("input file has to be specified!")<<endl;
                exit(-1);
            }
        }
        else
        {
            if (vm.count("input-file")>1)
            {
                cerr<<_("only one single input file has to be specified!")<<endl;
                exit(-1);
            }

            fn = vm["input-file"].as<std::string>();
            inputFileParentPath = boost::filesystem::absolute(fn).parent_path();
            filestem = fn.stem().string();

            {
                insight::CurrentExceptionContext ex(_("reading input parameter file"));

                insight::XMLDocument input(fn);
                parameters = std::make_unique<AnalysisParameterSet>();
                parameters->readFromRootNode(*input.rootNode);
                parameters->resolveRelativePaths(inputFileParentPath);

                cout<< str(format(
                        _("Executing analysis of type '%s' in directory '%s'"))
                            % parameters->analysisTypeName() % workdir.string()
                    ) << endl;
            }
        }

        if (vm.count("merge"))
        {
            StringList ists=vm["merge"].as<StringList>();
            for (const string& ist: ists)
            {
                std::vector<std::string> cargs;
                boost::split(cargs, ist, boost::is_any_of(":"));
                if (cargs.size()>0)
                {
                    insight::assertion(
                        cargs.size()==1 || cargs.size()==3,
                        _("merge command needs either one or three arguments!\nGot: %s"),
                        ist.c_str() );

                    boost::optional<AnalysisParameterSet::ParameterPath_SubNodePath> subset;
                    if (cargs.size()==3)
                    {
                        subset=AnalysisParameterSet::ParameterPath_SubNodePath
                            {cargs[1], cargs[2]};
                    }
                    parameters->mergeIncompatibleParameterSet(cargs[0], subset);
                }
                else
                {
                    throw insight::Exception(_("merge command needs either one or three arguments!\nGot: %s"), ist.c_str());
                }
            }
        }

        if (vm.count("set-array-size"))
        {
            StringList resizes=vm["set-array-size"].as<StringList>();
            for (const string& s: resizes)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                int ns=toNumber<int>(pair[1]);
                cout << boost::str(boost::format(
                                       _("Resizing array '%s' to %d")
                                       ) % pair[0] % ns )<<endl;
                auto& ap = parameters->get<ArrayParameter>(pair[0]);
                for (size_t i=ap.size(); i<ns; ++i)
                {
                    ap.appendEmpty();
                }
            }
        }

        if (vm.count("add-to-labeledarray"))
        {
            StringList addlbls=vm["add-to-labeledarray"].as<StringList>();
            for (const string& s: addlbls)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                auto lbl = pair[1];
                cout << boost::str(boost::format(
                                       _("Inserting element '%s' into %s")
                                       ) % lbl % pair[0]  )<<endl;
                auto& ap = parameters->get<LabeledArrayParameter>(pair[0]);
                ap.insertWithDefaults(lbl);
            }
        }
        if (vm.count("bool"))
        {
            StringList sets=vm["bool"].as<StringList>();
            for (const string& s: sets)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                bool v=toValue<bool>(pair[1]);
                cout << boost::str(boost::format(
                                       _("Setting boolean '%s' = %d")
                                       )% pair[0] % v) <<endl;
                parameters->setBool(pair[0], v);
            }
        }

        if (vm.count("string"))
        {
            StringList sets=vm["string"].as<StringList>();
            for (const string& s: sets)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                cout << boost::str(boost::format(
                                       _("Setting string '%s' = \"%s\"")
                                       ) % pair[0] % pair[1]) <<endl;
                parameters->setString(pair[0], pair[1]);
            }
        }

        if (vm.count("selection"))
        {
            StringList sets=vm["selection"].as<StringList>();
            for (const string& s: sets)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                cout << boost::str(boost::format(
                                       _("Setting selection '%s' = \"%s\"")
                                       ) % pair[0] % pair[1]) <<endl;
                parameters->get<SelectionParameter>(pair[0]).setSelection(pair[1]);
            }
        }

        if (vm.count("path"))
        {
            StringList sets=vm["path"].as<StringList>();
            for (const string& s: sets)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                cout << boost::str(boost::format(
                                       _("Setting path '%s' = \"%s\"")
                                       ) % pair[0] % pair[1]) <<endl;
                //parameters.getPath(pair[0])=pair[1];
                parameters->setOriginalFileName(pair[0], pair[1]);
            }
        }

        if (vm.count("double"))
        {
            StringList sets=vm["double"].as<StringList>();
            for (const string& s: sets)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                double v=toNumber<double>(pair[1]);
                cout << boost::str(boost::format(
                                       _("Setting double '%s' = %g")
                                       ) % pair[0] % v) << endl;
                parameters->setDouble(pair[0], v);
            }
        }

        if (vm.count("vector"))
        {
            StringList sets=vm["vector"].as<StringList>();
            for (const string& s: sets)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                arma::mat v=toValue<arma::mat>(pair[1]);
                cout << boost::str(boost::format(
                                        _("Setting vector '%s' = [%g %g %g]")
                                       ) % pair[0] % v(0) % v(1) % v(2)) <<endl;
                parameters->setVector(pair[0], v);
            }
        }

        if (vm.count("int"))
        {
            StringList sets=vm["int"].as<StringList>();
            for (const string& s: sets)
            {
                std::vector<std::string> pair;
                boost::split(pair, s, boost::is_any_of(":"));
                int v=boost::lexical_cast<int>(pair[1]);
                cout << boost::str(boost::format(
                                       _("Setting int '%s'= %d")
                                       ) % pair[0] % v) <<endl;
                parameters->setInt(pair[0], v);
            }
        }

        if (vm.count("savecfg"))
        {
            parameters->saveToFile( workdir/ vm["savecfg"].as<std::string>() );
        }

        std::cout<<std::string(80, '=')+'\n';
        std::cout<<_("Applied Parameters for this run")<<std::endl;
        std::cout<<*parameters;
        std::cout<<std::string(80, '=')+"\n\n";
        std::cout<<std::flush;

        ResultSetPtr results;
        bool errorReportedToServer = false;
        try
        {
          TextProgressDisplayer tpd;
          ProgressDisplayer* pd = &tpd;
          std::unique_ptr<StreamToProgressDisplayer> redirCout, redirCerr;
#ifdef HAVE_WT
          if (server)
          {
            pd = server.get();
            redirCout=std::make_unique<StreamToProgressDisplayer>(std::cout, *pd);
//              redirCerr=std::make_unique<StreamToProgressDisplayer>(std::cerr, *pd);
          }
#endif

#ifdef HAVE_WT
          if (server)
          {
              server->setAnalysis( inputFileParentPath );
              server->setAnalysisInfo( *parameters, workdir );
          }
#endif

          // run analysis
          AnalysisThread solver_thread;

          solver_thread.launch(
              parameters->analysisTypeName(),
              AnalysisThread::ParameterSetAndExePath{parameters.get(), workdir},
              pd);

#ifdef HAVE_WT
          if (server)
          {
            server->setSolverThread(&solver_thread);
          }
#endif

          solver_thread.join();

          results=std::move(solver_thread);
        }
        catch (insight::Exception& ex)
        {
          if (server)
          {
            server->setException(ex);
            errorReportedToServer = true;
          }
          else
          {
            // rethrow
            throw ex;
          }
        }

#ifdef HAVE_WT
        if (server)
        {
          server->setSolverThread(nullptr);

          // report the outcome and keep serving, until the client requests the exit
          if (results)
          {
            server->setResults(std::move(results));
            std::cout
                << "#### "<<_("ANALYSIS FINISHED SUCCESSFULLY.")<<" ####"
                <<std::endl;
          }
          else if (!errorReportedToServer)
          {
            // e.g. interrupted by "kill" request
            server->setException(insight::Exception(
                _("The analysis was interrupted before it produced results.") ));
          }
          server->waitForExitRequest();
        }
        else
#endif
        if (results)
        {
          {
            if (!vm.count("output-file"))
            {
                if (vm.count("report-skip-input-parameters"))
                {
                    results->clearInputParameters();
                }

                boost::filesystem::path resoutpath=workdir/ (filestem+".isr");
                results->saveToFile( resoutpath );

                if (vm.count("skiplatex"))
                {
                    boost::filesystem::path outpath=workdir/ (filestem+".tex");
                    results->writeLatexFile( outpath );
                }
                else
                {
                    boost::filesystem::path outpath=workdir/ (filestem+".pdf");
                    results->generatePDF( outpath );
                }
            }
            else
            {
                results->saveAs( vm["output-file"].as<std::string>() );
            }
          }

          std::cout
              << "#### "<<_("ANALYSIS FINISHED SUCCESSFULLY.")<<" ####"
              <<std::endl;
        }
        else
        {
          std::cerr
              << "#### "<<_("ANALYSIS STOPPED WITHOUT RESULTS.")<<" ####"
              <<std::endl;
        }

#ifdef HAVE_WT
        if (server)
        {
          server->stop();
        }
#endif
    }
    catch (...)
    {
      summarizeWarnings();

      std::cerr<<"*** "<<_("The analysis was stopped due to this error:")<<"\n\n";
      insight::printCurrentException();
      return -1;
    }

    summarizeWarnings();

    return 0;
}
