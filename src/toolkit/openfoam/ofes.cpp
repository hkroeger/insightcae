#include "ofes.h"
#include "base/tools.h"
#include "base/rapidxml.h"

#include <iostream>
#include <fstream>
#include <iterator>
#include "base/warningdispatcher.h"

// default environment, selected by CMake (top level CMakeLists.txt)
#if !defined(INSIGHT_DEFAULT_OFE) || !defined(INSIGHT_DEFAULT_OFE_VERSION)
#error "INSIGHT_DEFAULT_OFE and INSIGHT_DEFAULT_OFE_VERSION have to be defined by the build system"
#endif

namespace insight {




OFEs& OFEs::list()
{
    static OFEs theOFEList;
    return theOFEList;
}




std::vector<std::string> OFEs::all()
{
    std::vector<std::string> entries;
    for (auto& vr: list())
    {
//         std::cout<<vr.first<<std::endl;
        entries.push_back(vr.first);
    }
    return entries;
}




std::string OFEs::resolve(const std::string& name)
{
    if (name.empty())
        return preferredOFE();
    return name;
}




const OFEnvironment& OFEs::get(const std::string& requestedName)
{
    auto name=resolve(requestedName);
    auto it=list().find(name);
    if (it==list().end())
        throw insight::Exception
            (
                "OFEs::get(): Requested OpenFOAM environment "+name+" is undefined.\n"
                    "(Check environment variable INSIGHT_OFES)"
                );

    return *(it->second);
}




std::string OFEs::detectCurrentOFE(bool *currentOFEDefined)
{
  const char *envvar=getenv("CURRENT_OFE");
  if (!envvar)
  {
      if (currentOFEDefined)
      {
          *currentOFEDefined=false;
          return std::string();
      }
      else
      {
        throw insight::Exception(
              "Environment variable CURRENT_OFE not set."
              " Check, if OpenFOAM environment is loaded." );
      }
  }
  else
  {
      if (currentOFEDefined)
      {
          *currentOFEDefined=true;
      }
  }

  for (auto &ofe: list())
  {
    if (ofe.first==envvar)
    {
      return ofe.first;
    }
  }

  throw insight::Exception(
      "Environment \"%s\" is unknown, i.e. not contained in INSIGHT_OFES. "
      "Please check validity of installation.",
      envvar );
}




std::string OFEs::currentOrPreferredOFE()
{
    bool currentDefined=true;

    auto ce=detectCurrentOFE(&currentDefined);

    if (!currentDefined)
    {
        ce=preferredOFE();
    }
    return ce;
}


std::string OFEs::preferredOFE()
{
    return INSIGHT_DEFAULT_OFE;
}


const OFEnvironment& OFEs::getCurrent()
{
  return get( detectCurrentOFE() );
}

const OFEnvironment& OFEs::getPreferred()
{
    return get( preferredOFE() );
}

const OFEnvironment& OFEs::getCurrentOrPreferred()
{
  return get( currentOrPreferredOFE() );
}




OFEs::OFEs()
{

    // Insert a dummy entry for the default environment with version
    // information only to enable proper function of some visualization code,
    // where blockMesh case elements are created (also without OpenFOAM installed).
    // It is overwritten further below, if the installation is configured.
    (*this)[INSIGHT_DEFAULT_OFE].reset(
        new OFEnvironment(INSIGHT_DEFAULT_OFE_VERSION, boost::filesystem::path()) );

  using namespace rapidxml;
  using namespace std;
  using namespace boost::filesystem;

  auto spaths = SharedPathList::global();
  for ( const path& p: spaths )
  {
   if ( exists(p) && is_directory(p) )
   {
    path ofesdir = p / "ofes.d";
    if ( exists(ofesdir) && is_directory (ofesdir) )
     {
       for ( directory_iterator itr(ofesdir);
              itr != directory_iterator();
              ++itr )
       {
        if ( is_regular_file(itr->status()) )
        {
         if ( itr->path().extension() == ".ofe" )
         {
          path fn= itr->path();
          try
          {
              XMLDocument doc(fn);
              xml_node<> *rootnode = doc.rootNode;

              for (xml_node<> *e = rootnode->first_node("ofe"); e; e = e->next_sibling("ofe"))
              {
                  std::string label(e->first_attribute("label")->value());
                  std::string bashrc(e->first_attribute("bashrc")->value());
                  std::string version(e->first_attribute("version")->value());

                  (*this)[label].reset(
                      new OFEnvironment(
                          boost::lexical_cast<int>(version),
                          bashrc )
                      );
              }
          }
          catch (const std::exception& e)
          {
              insight::Warning("Failed to read OpenFOAM environments from file "+fn.string()+".\nReason: "+e.what());
          }
         }
        }
       }
     }
   }
  }

  char *envvar=getenv("INSIGHT_OFES");
  if (envvar!=nullptr)
  {
   std::string cfgvar(envvar);
   std::vector<std::string> ofestrs;
   boost::split(ofestrs, cfgvar, boost::is_any_of(":"));
   for (const std::string& ofe: ofestrs)
   {
     std::vector<std::string> strs;
     boost::split(strs, ofe, boost::is_any_of("@#"));
     if (strs.size()==3)
     {
         try
         {
             (*this)[strs[0]].reset(
                 new OFEnvironment(
                     boost::lexical_cast<int>(strs[2]),
                     strs[1])
                 );
         }
         catch (...)
         {
             insight::Warning("Error while parsing INSIGHT_OFES environment variable: OFE specification is invalid: \""+ofe+"\"");
         }
     }
   }
  }

#if not defined(WIN32)
  if (this->size()==0)
  {
   insight::Warning("There are no OpenFOAM environments defined!");
  }
#endif
}




OFEs::~OFEs()
{
}



} // namespace insight
