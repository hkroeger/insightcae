#include "base/analysislibrary.h"

#include "base/analysis.h"
#include "base/tools.h"
#include "base/cppextensions.h"
#include "base/exception.h"
#include "toolkit_export.h"

#include <dlfcn.h>
#ifndef WIN32
#include <link.h> // dlinfo, link_map
#endif
#include <set>




using namespace std;
using namespace boost;
using namespace boost::filesystem;




namespace insight {




// ====================================================================================
// ======== AnalysisLibraryLoader




namespace {

/**
 * Returns true, if libtoolkit is part of the global symbol lookup scope.
 *
 * This is the case, if libtoolkit was linked into the executable. It is not the case,
 * while libtoolkit is being initialized as part of a dlopen call (e.g. when an OpenFOAM
 * solver loads an InsightCAE library listed in "libs"): glibc adds the newly loaded objects
 * to the global scope only after their static initializers have run. Module libraries
 * loaded from within that initializer would then not see the VTK libraries pulled in by
 * the outer library and fail with undefined symbols (e.g. in libinsightcad.so).
 *
 * Note: dlsym(RTLD_DEFAULT, ...) can't be used for this check, since it also searches the
 * dependencies of the calling object. The handle of the main program covers the global
 * scope only.
 */
bool toolkitInGlobalScope()
{
#ifdef WIN32
  return true;
#else
  void *mainProgram = dlopen(nullptr, RTLD_LAZY);
  if (!mainProgram) return true; // cannot check, keep previous behaviour
  bool found = dlsym(mainProgram, "insight_toolkit_global_scope_marker") != nullptr;
  dlclose(mainProgram);
  return found;
#endif
}

} // anonymous namespace

} // namespace insight

extern "C" TOOLKIT_EXPORT int insight_toolkit_global_scope_marker()
{
  return 1;
}

namespace insight {

AnalysisLibraryLoader::AnalysisLibraryLoader(LoadableItem it)
  : item_(it),
    modulesLoaded_(false)
{
  if (toolkitInGlobalScope())
  {
    ensureModulesLoaded();
  }
  else
  {
    dbg()<<"libtoolkit was loaded via dlopen: deferring loading of module libraries"<<std::endl;
  }
}


void AnalysisLibraryLoader::ensureModulesLoaded()
{
  if (!modulesLoaded_)
  {
    modulesLoaded_=true;
    loadConfiguredModules();
  }
}


void AnalysisLibraryLoader::loadConfiguredModules()
{
  const LoadableItem it = item_;
  CurrentExceptionContext ex("loading analysis libraries");

  std::set<std::string> moduleFilter; // only load modules contained in this list, if something is in the list

  if (auto *e = getenv("INSIGHT_FILTERMODULES"))
  {
      std::vector<std::string> tokens;
      boost::split(tokens, e,
                   boost::is_space(), boost::token_compress_on);
      std::copy(tokens.begin(), tokens.end(),
                std::last_inserter(moduleFilter));
  }

  auto paths = SharedPathList::global();
  for ( const path& p: paths )
  {
      CurrentExceptionContext ex("checking path "+p.string());

      searchedModuleDirectories_.push_back(p / "modules.d");

      if ( exists(p) && is_directory ( p ) )
      {
          path userconfigdir ( p );
          userconfigdir /= "modules.d";

          CurrentExceptionContext ex("checking directory "+userconfigdir.string());

          if ( exists(userconfigdir) )
          {
              if ( is_directory ( userconfigdir ) )
              {
                  for ( directory_iterator itr ( userconfigdir );
                       itr != directory_iterator(); ++itr )
                  {
                      if ( is_regular_file ( itr->status() ) )
                      {
                          if ( itr->path().extension() == ".module" )
                          {
                              CurrentExceptionContext ex("processing config file "+itr->path().string());

                              std::string label=itr->path().filename().stem().string();

                              bool filtered = !(moduleFilter.empty() || moduleFilter.count(label));

                              std::ifstream f ( itr->path().string() );

                              std::string line;
                              while (getline(f, line))
                              {
                                  istringstream is(line);

                                  std::string type;
                                  is>>type;

                                  if ( ( (type=="library") && (it==AnalysisLibrary) )
                                      || ( (type=="guilibrary")  && (it==AnalysisVisualizationLibrary) ) )
                                  {
                                      path location;
                                      is>>location;

                                      LibraryLoadInfo info;
                                      info.module=label;
                                      info.configFile=itr->path();

                                      if (filtered)
                                      {
                                          info.library=location;
                                          info.status=LibraryLoadInfo::Filtered;
                                          info.message="not in INSIGHT_FILTERMODULES";
                                          libraryLoadInfo_.push_back(info);
                                      }
                                      else
                                      {
                                          addLibrary(location, info);
                                      }
                                  }
                              }

                          }
                      }
                  }
              }
          }
      }
    else
    {
      //cout<<"Not existing: "<<p<<endl;
    }
  }
}




AnalysisLibraryLoader::~AnalysisLibraryLoader()
{}




void AnalysisLibraryLoader::addLibrary(const boost::filesystem::path& location)
{
  addLibrary(location, LibraryLoadInfo());
}




const std::vector<AnalysisLibraryLoader::LibraryLoadInfo>&
AnalysisLibraryLoader::libraryLoadInfo() const
{
  return libraryLoadInfo_;
}




const std::vector<boost::filesystem::path>&
AnalysisLibraryLoader::searchedModuleDirectories() const
{
  return searchedModuleDirectories_;
}




void AnalysisLibraryLoader::addLibrary(const boost::filesystem::path& location, LibraryLoadInfo info)
{
  CurrentExceptionContext ex("loading library "+location.string());

  boost::filesystem::path libFile = location;
  if (libFile.extension().empty())
  {
#ifdef WIN32
    libFile = libFile.parent_path()/("lib"+libFile.stem().string()+".dll");
#else
    libFile = libFile.parent_path()/("lib"+libFile.stem().string()+".so");
#endif
    dbg()<<libFile<<std::endl;
  }

  info.library=libFile;

#ifdef WIN32
  HMODULE lib = LoadLibraryA(libFile.string().c_str());
  if (!lib)
  {
    std::cerr<<"Could not load module library "<<libFile<< std::endl;
    info.status=LibraryLoadInfo::Failed;
    info.message="LoadLibrary failed";
  }
  else
  {
    info.status=LibraryLoadInfo::Loaded;

    // the file, which was actually loaded (relative names are searched by the loader)
    char buf[MAX_PATH];
    if (GetModuleFileNameA(lib, buf, MAX_PATH)>0)
      info.library = boost::filesystem::path(buf);
  }
#else
    void *handle = dlopen ( libFile.c_str(), RTLD_LAZY|RTLD_GLOBAL|RTLD_NODELETE );
    if ( !handle )
    {
        const char* err = dlerror();
        std::string reason( err ? err : "unknown" );
        std::cerr<<"Could not load module library "<<libFile<<"!\nReason: " << reason << std::endl;
        info.status=LibraryLoadInfo::Failed;
        info.message=reason;
    } else
    {
        handles_.push_back ( handle );
        info.status=LibraryLoadInfo::Loaded;

        // the file, which was actually loaded (relative names are searched by the loader)
        struct link_map* lm = nullptr;
        if ( dlinfo(handle, RTLD_DI_LINKMAP, &lm)==0 && lm && lm->l_name && lm->l_name[0] )
        {
            info.library = boost::filesystem::path(lm->l_name);
        }
    }
#endif

  libraryLoadInfo_.push_back(info);

  // loading may have pulled in other module libraries as dependencies,
  // or the library may have been loaded before as a dependency:
  // reassign all analyses
  updateLibraryAnalyses();
}




void AnalysisLibraryLoader::updateLibraryAnalyses()
{
  // Analysis types are registered by static initialization. The registration
  // records the shared object, which contains the analysis
  // (Analysis::definingLibraries()). A difference of the factory tables
  // before and after loading would be wrong, if a library depends on another
  // module library: the analyses of the latter are registered as well.

  auto sameFile = [](const boost::filesystem::path& a, const boost::filesystem::path& b)
  {
    boost::system::error_code ec;
    bool eq = boost::filesystem::equivalent(a, b, ec);
    return !ec && eq;
  };

  for (auto& info: libraryLoadInfo_)
  {
    info.analyses.clear();
    if (info.status!=LibraryLoadInfo::Loaded) continue;

    for (const auto& dl: Analysis::definingLibraries())
    {
      if (!dl.second.empty() && sameFile(dl.second, info.library))
        info.analyses.push_back(dl.first);
    }
  }
}


AnalysisLibraryLoader AnalysisLibraryLoader::theAnalysisLibraries(AnalysisLibraryLoader::AnalysisLibrary);

AnalysisLibraryLoader& AnalysisLibraryLoader::analysisLibraries()
{
    theAnalysisLibraries.ensureModulesLoaded();
    return theAnalysisLibraries;
}



std::set<std::string> Analysis::availableAnalysisTypes(
    const std::set<std::string>& restrictToCategories )
{
    AnalysisLibraryLoader::analysisLibraries();
    std::set<std::string> al;
    for (auto f: insight::Analysis::analyses().ToC())
    {
        if (restrictToCategories.size())
        {
            if (restrictToCategories.count(
                    Analysis::categories()(f))<1)
                continue;
        }
        al.insert(f);
    }
    // std::transform(
    //             insight::Analysis::factories_->begin(),
    //             insight::Analysis::factories_->end(),
    //             std::inserter(al, al.begin()),
    //             [](const insight::Analysis::FactoryTable::value_type &f)
    //             { return f.first; }
    // );
    return al;
}





} // namespace insight
