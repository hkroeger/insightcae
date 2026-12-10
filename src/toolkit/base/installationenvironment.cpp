#include "installationenvironment.h"

#include "base/exception.h"

#include <cstdlib>
#include <iterator>
#include <mutex>
#include <string>

#include <boost/filesystem/operations.hpp>

#ifdef WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include "boost/process/v1.hpp"
#endif

namespace bfs = boost::filesystem;

namespace insight {


bfs::path sharedObjectContaining(const void* addr)
{
#ifdef WIN32
  HMODULE hm = nullptr;
  if (GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
          | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCSTR>(addr), &hm ))
  {
    char buf[MAX_PATH];
    if (GetModuleFileNameA(hm, buf, MAX_PATH)>0)
      return bfs::path(buf);
  }
#else
  Dl_info info;
  if ( dladdr(addr, &info)
      && info.dli_fname && info.dli_fname[0] )
  {
    return bfs::path(info.dli_fname);
  }
#endif
  return bfs::path();
}




namespace {

bfs::path locateLoadedModule()
{
  // the shared object which contains this function, i.e. libtoolkit.
  // This also works, if the library is loaded into a foreign host
  // process (python, pvpython, OpenFOAM solver)
  auto mod = sharedObjectContaining(reinterpret_cast<const void*>(&locateLoadedModule));
  if (!mod.empty()) return mod;
#ifndef WIN32
  // fallback: the executable
  boost::system::error_code ec;
  auto exe = bfs::read_symlink("/proc/self/exe", ec);
  if (!ec) return exe;
#endif
  return bfs::path();
}

}




const bfs::path& installationPrefix()
{
  static const bfs::path prefix = []()
  {
    bfs::path mod = locateLoadedModule();
    if (mod.empty()) return bfs::path();

    boost::system::error_code ec;
    auto cmod = bfs::weakly_canonical(bfs::absolute(mod), ec);
    if (!ec) mod=cmod;

    // <prefix>/lib/libtoolkit.so or <prefix>/bin/<exe> (resp. <prefix>/bin/toolkit.dll)
    return mod.parent_path().parent_path();
  }();
  return prefix;
}




bfs::path installationConfigScript()
{
  auto p = installationPrefix();
  if (p.empty()) return p;
  return p / "bin" / "insight_setenv.sh";
}




void ensureInstallationEnvironment()
{
#ifndef WIN32
  static std::once_flag once;
  std::call_once(once, []()
  {
    namespace bp = boost::process;

    const auto& prefix = installationPrefix();
    if (prefix.empty())
    {
      insight::dbg()<<"could not determine the InsightCAE installation prefix,"
                      " leaving the environment untouched"<<std::endl;
      return;
    }

    if (const char* instdir = getenv("INSIGHT_INSTDIR"))
    {
      boost::system::error_code ec;
      if (bfs::equivalent(bfs::path(instdir), prefix, ec))
      {
        return; // already set up for this tree
      }
      insight::dbg()<<"INSIGHT_INSTDIR="<<instdir<<" refers to another tree than "
                    <<prefix.string()<<", setting up environment for the latter"<<std::endl;
    }

    auto script = installationConfigScript();
    if (!bfs::exists(script))
    {
      insight::dbg()<<"no configuration script "<<script.string()
                     <<" found, leaving the environment untouched"<<std::endl;
      return;
    }

    try
    {
      auto bash = bp::search_path("bash");
      if (bash.empty()) bash="/bin/bash";

      // script path is passed as $0 to avoid quoting problems
      bp::ipstream out;
      bp::child c(
            bash,
            bp::args({
              "--noprofile", "--norc", "-c",
              "source \"$0\" </dev/null >/dev/null 2>&1; env -0",
              script.string() }),
            bp::std_in < bp::null,
            bp::std_out > out,
            bp::std_err > bp::null
            );

      std::string envout(
            (std::istreambuf_iterator<char>(out)),
            std::istreambuf_iterator<char>() );
      c.wait();

      if (c.exit_code()!=0)
      {
        insight::dbg()<<"sourcing "<<script.string()<<" failed (exit code "
                       <<c.exit_code()<<"), leaving the environment untouched"<<std::endl;
        return;
      }

      std::string::size_type b=0;
      while (b<envout.size())
      {
        auto e=envout.find('\0', b);
        if (e==std::string::npos) e=envout.size();
        std::string entry=envout.substr(b, e-b);
        b=e+1;

        auto eq=entry.find('=');
        if (eq==std::string::npos || eq==0) continue;
        std::string name=entry.substr(0, eq);
        std::string value=entry.substr(eq+1);

        // shell bookkeeping, not part of the configuration
        if ( name=="_" || name=="PWD" || name=="OLDPWD" || name=="SHLVL" )
          continue;

        const char* cur=getenv(name.c_str());
        if (cur && value==cur) continue;

        insight::dbg(2)<<"environment: "<<name<<"="<<value<<std::endl;
        setenv(name.c_str(), value.c_str(), 1);
      }
    }
    catch (const std::exception& ex)
    {
      insight::dbg()<<"could not set up the environment from "<<script.string()
                     <<": "<<ex.what()<<std::endl;
    }
  });
#endif
}


}
