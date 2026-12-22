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

#include <iostream>

#include "base/exception.h"
#include "base/warningdispatcher.h"
#include "base/shelltools.h"
#include "base/analysis.h"
#include <boost/filesystem.hpp>
#include <boost/format.hpp>
#include <boost/ptr_container/ptr_vector.hpp>
#include <boost/fusion/tuple.hpp>
#include <boost/algorithm/string.hpp>
#include <boost/regex.hpp>
#include "base/outputanalyzer.h"
#include "openfoam/blockmeshoutputanalyzer.h"

#include "openfoam/ofes.h"
#include "openfoam/openfoamcase.h"
#include "openfoam/openfoamtools.h"
#include "openfoam/openfoamdict.h"

#include "openfoam/caseelements/boundarycondition.h"
#include "openfoam/caseelements/boundaryconditions/cyclicpairbc.h"
#include "openfoam/caseelements/numerics/fvnumerics.h"
//#include "openfoam/caseelements/basiccaseelements.h"
//#include "openfoam/caseelements/numerics/basicnumericscaseelements.h"


#include <boost/asio.hpp>
#include <boost/process/v1/async.hpp>


using namespace std;
using namespace boost;
using namespace boost::filesystem;
namespace fs = boost::filesystem;
using namespace insight::OFDictData;


namespace insight
{




OFDictData::dict OpenFOAMCase::diagonalSolverSetup() const
{
  OFDictData::dict d;
  d["solver"]="diagonal";
  return d;
}




OFDictData::dict OpenFOAMCase::stdAsymmSolverSetup(
    double tol, double reltol, int minIter, const std::string& preCon ) const
{
  OFDictData::dict d;
  if (OFversion()<170)
    d["solver"]="BiCGStab";
  else
    d["solver"]="PBiCGStab";
  d["preconditioner"]=preCon;
  d["tolerance"]=tol;
  d["relTol"]=reltol;
  if (minIter) d["minIter"]=minIter;
  return d;
}




OFDictData::dict OpenFOAMCase::stdSymmSolverSetup(
    double tol, double reltol, int maxIter ) const
{
  OFDictData::dict d;
  if (OFversion()>=400)
  {
      d["solver"]="PBiCGStab";
  }
  else
  {
      d["solver"]="PCG";
  };
  d["preconditioner"]="DIC";
  d["tolerance"]=tol;
  d["relTol"]=reltol;
  d["maxIter"]=maxIter;
  return d;
}




OFDictData::dict OpenFOAMCase::GAMGSolverSetup(double tol, double reltol) const
{
  OFDictData::dict d;
  d["solver"]="GAMG";
  d["minIter"]=1;
  d["tolerance"]=tol;
  d["relTol"]=reltol;
  d["smoother"]="DICGaussSeidel";
  d["nPreSweeps"]=2;
  d["nPostSweeps"]=2;
  d["cacheAgglomeration"]="on";
  d["agglomerator"]="faceAreaPair";
  d["nCellsInCoarsestLevel"]=100;
  d["mergeLevels"]=1;
  return d;
}




OFDictData::dict OpenFOAMCase::GAMGPCGSolverSetup(double tol, double reltol) const
{
  OFDictData::dict d;
  d["solver"]="PCG";
  d["tolerance"]=tol;
  d["relTol"]=reltol;
  d["minIter"]=1;
  OFDictData::dict pd;
  pd["preconditioner"]="GAMG";
  pd["smoother"]="DICGaussSeidel";
  pd["nPreSweeps"]=2;
  pd["nPostSweeps"]=2;
  pd["cacheAgglomeration"]="on";
  pd["agglomerator"]="faceAreaPair";
  pd["nCellsInCoarsestLevel"]=100;
  pd["mergeLevels"]=1;
  d["preconditioner"]=pd;
  return d;
}




OFDictData::dict OpenFOAMCase::smoothSolverSetup(double tol, double reltol, int minIter) const
{
  OFDictData::dict d;
  d["solver"]="smoothSolver";
  d["smoother"]="symGaussSeidel";
  d["tolerance"]=tol;
  d["relTol"]=reltol;
  d["nSweeps"]=1;
  if (minIter) d["minIter"]=minIter;
  return d;
}











const OFDictData::dimensionSet dimPressure = OFDictData::dimension(1, -1, -2, 0, 0, 0, 0);
const OFDictData::dimensionSet dimKinPressure = OFDictData::dimension(0, 2, -2, 0, 0, 0, 0);
const OFDictData::dimensionSet dimKinEnergy = OFDictData::dimension(0, 2, -2, 0, 0, 0, 0);
const OFDictData::dimensionSet dimVelocity = OFDictData::dimension(0, 1, -1, 0, 0, 0, 0);
const OFDictData::dimensionSet dimLength = OFDictData::dimension(0, 1, 0, 0, 0, 0, 0);
const OFDictData::dimensionSet dimDensity = OFDictData::dimension(1, -3, 0, 0, 0, 0, 0);
const OFDictData::dimensionSet dimless = OFDictData::dimension(0, 0, 0, 0, 0, 0, 0);
const OFDictData::dimensionSet dimKinViscosity = OFDictData::dimension(0, 2, -1, 0, 0, 0, 0);
const OFDictData::dimensionSet dimDynViscosity = OFDictData::dimension(1, -1, -1, 0, 0, 0, 0);
const OFDictData::dimensionSet dimTemperature = OFDictData::dimension(0, 0, 0, 1, 0, 0, 0);
const OFDictData::dimensionSet dimCurrent = OFDictData::dimension(0, 0, 0, 0, 0, 1, 0);




bool OpenFOAMCase::isCompressible() const
{
  return findUniqueElement<FVNumerics>().isCompressible();
}

bool OpenFOAMCase::isCompressible(const std::string& phaseName) const
{
  return findUniqueElement<FVNumerics>().isCompressible(phaseName);
}




bool OpenFOAMCase::hasCyclicBC() const
{
  std::set<CyclicPairBC*> cyclics = const_cast<OpenFOAMCase*>(this)->findElements<CyclicPairBC>();
  return (cyclics.size()>0);
}




void OpenFOAMCase::modifyFilesOnDiskBeforeDictCreation ( const boost::filesystem::path& location ) const
{
  for (boost::ptr_vector<CaseElement>::const_iterator i=elements_.begin();
      i!=elements_.end(); i++)
  {
    const OpenFOAMCaseElement *e= dynamic_cast<const OpenFOAMCaseElement*>(&(*i));
    if (e)
    {
      e->modifyFilesOnDiskBeforeDictCreation(*this, location);
    }
  }
}




std::string modifyPathForRegion(const std::string& orgPath, const std::string& regionName)
{
  fs::path dpath(orgPath);

  cout<<dpath<< " ==>> ";

  if (dpath.is_relative())
  {
    std::vector<fs::path> pathcmpts;
    std::copy(dpath.begin(), dpath.end(), std::back_inserter(pathcmpts));
    if (
        (pathcmpts[0]=="constant")
        ||
        (pathcmpts[0]=="system")
        ||
        isNumber(pathcmpts[0].string())
        )
    {
      pathcmpts.insert( ++pathcmpts.begin(), regionName );
    }

    dpath = pathcmpts[0];
    for (auto i = ++pathcmpts.begin(); i!=pathcmpts.end(); ++i)
    {
      dpath /= *i;
    }
  }

  cout << dpath << endl;

  return dpath.string();
}




std::shared_ptr<OFdicts> OpenFOAMCase::createDictionaries() const
{
  std::shared_ptr<OFdicts> dictionaries(new OFdicts);

  // populate fields list
  createFieldListIfRequired();
  
  // create field dictionaries first
  for ( const FieldList::value_type& i: fields_)
  {
    OFDictData::dictFile& field = dictionaries->addFieldIfNonexistent("0/"+i.first, i.second);
    
    const dimensionSet& dimset=boost::fusion::get<1>(i.second);
    std::ostringstream dimss; 
    //dimss << dimset;
    dimss <<"[ "; for (int c: dimset) dimss <<c<<" "; dimss<<"]";
    field["dimensions"] = OFDictData::data( dimss.str() );
    
    arma::mat val ( boost::fusion::get<2>(i.second) );
    
    field["internalField"] = OFDictData::toUniformField( val );
    field["boundaryField"] = OFDictData::dict();
  }
  
  for (boost::ptr_vector<CaseElement>::const_iterator i=elements_.begin();
       i!=elements_.end(); i++)
       {
	 const OpenFOAMCaseElement *e= dynamic_cast<const OpenFOAMCaseElement*>(&(*i));
	 if (e)
	 {
	   e->addIntoDictionaries(*dictionaries);
	 }
       }  

  for (const auto& i: elements_)
  {
    if (const auto *e = dynamic_cast<const OpenFOAMCaseElement*>(&i))
    {
      e->finalizeDictionaries(*dictionaries);
    }
  }

  // Include all dicts belonging to regions. Modify their path accordingly.
  for (const auto& region: regions_)
  {
    std::shared_ptr<OFdicts> rd = region.second->createDictionaries();

    while (rd->size())
    {
      auto dictName = rd->begin()->first;
      auto dict = rd->release(rd->begin());
      auto newPath=modifyPathForRegion(dictName, region.first);
      dictionaries->insert(newPath, dict.release());
    }
  }

  return dictionaries;
}




void OpenFOAMCase::modifyMeshOnDisk(const boost::filesystem::path& location) const
{
  for (boost::ptr_vector<CaseElement>::const_iterator i=elements_.begin();
      i!=elements_.end(); i++)
  {
    const OpenFOAMCaseElement *e= dynamic_cast<const OpenFOAMCaseElement*>(&(*i));
    if (e)
    {
      e->modifyMeshOnDisk(*this, location);
    }
  }
}




void OpenFOAMCase::modifyCaseOnDisk(const boost::filesystem::path& location) const
{
  for (boost::ptr_vector<CaseElement>::const_iterator i=elements_.begin();
      i!=elements_.end(); i++)
  {
    const OpenFOAMCaseElement *e= dynamic_cast<const OpenFOAMCaseElement*>(&(*i));
    if (e)
    {
      e->modifyCaseOnDisk(*this, location);
    }
  }
}




void OpenFOAMCase::createOnDisk
(
    const boost::filesystem::path& location, 
    const std::shared_ptr<std::vector<boost::filesystem::path> > restrictToFiles
) const
{

  if (!restrictToFiles)
    modifyFilesOnDiskBeforeDictCreation( location );

  std::shared_ptr<OFdicts> dictionaries=createDictionaries();
  createOnDisk(location, dictionaries, restrictToFiles);
}




void OpenFOAMCase::createOnDisk
(
    const boost::filesystem::path& location, 
    std::shared_ptr<OFdicts> dictionaries, 
    const std::shared_ptr<std::vector<boost::filesystem::path> > restrictToFiles
) const
{
  boost::filesystem::path basepath(location);

  for (OFdicts::const_iterator i=dictionaries->begin();
      i!=dictionaries->end(); i++)
  {
    boost::filesystem::path dictpath = basepath / i->first;
    std::cout<<"FILE "<<dictpath<<": ";
    
    bool ok_to_create=true;
    
    if (restrictToFiles)
    {
        ok_to_create=false;
        for (const boost::filesystem::path& fp: *restrictToFiles)
        {
            if (
                //boost::filesystem::equivalent(dictpath, fp)
                fp==dictpath
                )
            {
                ok_to_create=true;
            }
        }
    }
    
    if (ok_to_create)
    {
        if (!exists(dictpath.parent_path())) 
        {
          boost::filesystem::create_directories(dictpath.parent_path());
        }
        
        {
          std::ofstream f(dictpath.c_str());
          i->second->write(dictpath);
        }
        std::cout<<"CREATED."<<std::endl;
    } else
    {
        std::cout<<"SKIPPED."<<std::endl;
    }
  }

  for (auto& af: dictionaries->additionalInputFiles_)
  {
    af.first->copyTo( basepath / af.second );
  }
}




bool OpenFOAMCase::controlDictLoadsLibrary(
    const boost::filesystem::path& location,
    const std::string& libName )
{
  auto cdfn = location/"system"/"controlDict";
  if (!boost::filesystem::exists(cdfn)) return false;

  OFDictData::dict controlDict;
  readOpenFOAMDict(cdfn, controlDict);

  auto libs = controlDict.find("libs");
  if (libs==controlDict.end()) return false;

  if (auto *l = boost::get<OFDictData::list>(&libs->second))
  {
    for (const auto& e: *l)
    {
      auto n = OFDictData::toString(e);
      boost::trim_if(n, boost::is_any_of("\" \t"));
      if (n==libName) return true;
    }
  }
  return false;
}




bool OpenFOAMCase::meshPresentOnDisk( const boost::filesystem::path& location ) const
{
  path meshPath = location/"constant"/"polyMesh";
  return
    exists(meshPath) &&
    ( exists(meshPath/"points") || exists(meshPath/"points.gz") ) &&
    ( exists(meshPath/"faces") || exists(meshPath/"faces.gz") ) &&
    ( exists(meshPath/"neighbour") || exists(meshPath/"neighbour.gz") ) &&
    ( exists(meshPath/"owner") || exists(meshPath/"owner.gz") ) &&
    exists(meshPath/"boundary");
}




bool OpenFOAMCase::outputTimesPresentOnDisk( const boost::filesystem::path& location, bool checkpar ) const
{

  OFDictData::dict controlDict;
  try
  {
    readOpenFOAMDict(location/"system"/"controlDict", controlDict);
  }
  catch (const std::exception&)
  {
    return false;
  }

  double startTime = controlDict.getDoubleOrInt("startTime");
  
  TimeDirectoryList timedirs;
  if (checkpar)
  {
    boost::filesystem::path pd=location/"processor0";
    if (!boost::filesystem::exists(pd)) return false;
    timedirs=listTimeDirectories(pd);
  }
  else
    timedirs=listTimeDirectories(location);
  
  if (timedirs.size()<1)
      return false;
  
  if (fabs(timedirs.rbegin()->first - startTime)<1e-10)
      return false;
  else
      return true;
//   return (timedirs.size()>1);
}




void OpenFOAMCase::removeProcessorDirectories( const boost::filesystem::path& location ) const
{
  boost::regex re_pdn("^processor([0-9]+)$");
  std::vector<path> list;
  if ( exists( location ) ) 
  {
    directory_iterator end_itr; // default construction yields past-the-end
    for ( directory_iterator itr( location );
          itr != end_itr;
          ++itr )
    {
      if ( is_directory(itr->status()) )
      {
	boost::match_results<std::string::const_iterator> what;
        std::string fn=itr->path().filename().string();
	if (boost::regex_match(fn, what, re_pdn))
	  remove_all(itr->path());
      }
    }
  }  
}




void OpenFOAMCase::setFromXML(const std::string& contents, const boost::filesystem::path& file, bool skipOFE, bool skipBCs, const boost::filesystem::path& casepath)
{
  using namespace rapidxml;

    insight::XMLDocument doc(contents.begin(), contents.end());

  if (!skipOFE)
  {
    xml_node<> *OFEnode = doc.rootNode->first_node ( "OFE" );
    if ( OFEnode )
      {
        env_ = OFEnode->first_attribute ( "name" )->value();
      }
  }

  for ( xml_node<> *e = doc.rootNode->first_node ( "OpenFOAMCaseElement" ); e; e = e->next_sibling ( "OpenFOAMCaseElement" ) )
    {
      std::string type_name = e->first_attribute ( "type" )->value();

      auto cp = OpenFOAMCaseElement::defaultParametersFor(type_name);
      cp->readFromNode ( std::string(), *e );
      cp->resolveRelativePaths(file.parent_path());
      this->insert(OpenFOAMCaseElement::lookup(type_name, *this, *cp));
    }

  if ( !skipBCs )
    {
        insight::OFDictData::dict boundaryDict;
        
      xml_node<> *BCnode = doc.rootNode->first_node ( "BoundaryConditions" );
      if ( BCnode )
        {
          bool bdp=true;
          try
            {
              // parse boundary information
              this->parseBoundaryDict ( casepath, boundaryDict );
            }
          catch ( ... )
            {
              bdp=false;
            }

          if ( bdp )
            {
              xml_node<> *unassignedBCnode = BCnode->first_node ( "UnassignedPatches" );
              std::string def_bc_type = unassignedBCnode->first_attribute ( "BCtype" )->value();
              std::unique_ptr<ParameterSet> defp;
              if ( def_bc_type!="" )
                {
                  defp =
                      BoundaryCondition::defaultParametersFor(
                      def_bc_type );
                }

              for ( xml_node<> *e = BCnode->first_node ( "Patch" ); e; e = e->next_sibling ( "Patch" ) )
                {
                  std::string patch_name = e->first_attribute ( "patchName" )->value();
                  std::string bc_type = e->first_attribute ( "BCtype" )->value();
                  if ( bc_type!="" )
                    {
                      auto curp =
                          BoundaryCondition::defaultParametersFor( bc_type );
                      curp->readFromNode ( std::string(), *e);
                      curp->resolveRelativePaths(file.parent_path());
                      this->insert ( insight::BoundaryCondition::lookup (
                          bc_type, *this, patch_name, boundaryDict, *curp ) );
                    }
                }
              if ( def_bc_type!="" )
                {
                  this->addRemainingBCs ( def_bc_type, boundaryDict, *defp );
                }
            }
          else
            {
              insight::Warning("The boundary file could not be parsed! Skipping BC configuration." );
            }
        }
    }
}




void OpenFOAMCase::loadFromFile(const boost::filesystem::path& filename, bool skipOFE, bool skipBCs, const boost::filesystem::path& casepath)
{
    if (!boost::filesystem::exists(filename))
        throw insight::Exception("Input file "+filename.string()+" does not exist!");
    
    std::string contents;
    readFileIntoString(filename, contents);
    
    setFromXML(contents, filename, skipOFE, skipBCs, casepath);
}




std::vector< string > OpenFOAMCase::fieldNames() const
{
    createFieldListIfRequired();
  std::vector<std::string> fns;
  for (const FieldList::value_type& v: fields_)
  {
    fns.push_back(v.first);
  }
  return fns;
}




bool OpenFOAMCase::hasField(const std::string& fname ) const
{
  createFieldListIfRequired();
  return fields_.find ( fname ) != fields_.end();
}




bool OpenFOAMCase::hasPrghPressureField() const
{
  bool has=false;
  for (const auto& fn: std::vector<std::string>({"pd", "p_gh", "p_rgh"}) )
  {
    has = has || hasField(fn);
  }

  return has;
}




void OpenFOAMCase::createFieldListIfRequired() const
{
  if ( !fieldListCompleted_ )
    {
//      FieldList& fields = const_cast<FieldList&> ( fields_ );

      for ( boost::ptr_vector<CaseElement>::const_iterator i=elements_.begin();
            i!=elements_.end(); i++ )
        {
          const OpenFOAMCaseElement *e= dynamic_cast<const OpenFOAMCaseElement*> ( & ( *i ) );
          if ( e )
            {
              e->addFields ( const_cast<OpenFOAMCase&> ( *this ) );
            }
        }
      const_cast<bool&>(fieldListCompleted_)=true;
    }
}



const OFEnvironment &OpenFOAMCase::env() const
{
    if (!boost::get<OFEnvironment>(&env_))
    {
        auto OFELabel=boost::get<std::string>(env_);
        env_ = OFEnvironment(OFEs::get(OFELabel));
    }
    return boost::get<OFEnvironment>(env_);
}


OpenFOAMCase OpenFOAMCase::createEmptyCompatibleCase() const
{
    if (auto *e=boost::get<OFEnvironment>(&env_))
    {
        return OpenFOAMCase(*e);
    }
    else
    {
        // by label, deferred init
        return OpenFOAMCase(
            boost::get<std::string>(env_));
    }
}



OpenFOAMCase::OpenFOAMCase(const std::string& OFELabel)
: Case(),
  env_(OFELabel),
  fieldListCompleted_(false),
  requiredMapMethod_(directMapMethod),
  parentRegion_(nullptr)
{
}

OpenFOAMCase::OpenFOAMCase ( const OFEnvironment& env )
: Case(),
  env_(OFEnvironment(env)),
  fieldListCompleted_(false),
  requiredMapMethod_(directMapMethod),
  parentRegion_(nullptr)
{
}


OpenFOAMCase::OpenFOAMCase(OpenFOAMCase&& other)
: Case(std::move(other)),
  env_(std::move(other.env_)),
  fields_(std::move(other.fields_)),
  fieldListCompleted_(other.fieldListCompleted_),
  requiredMapMethod_(other.requiredMapMethod_),
  parentRegion_(other.parentRegion_),
  regions_(std::move(other.regions_))
{
    other.fields_.clear();
    other.fieldListCompleted_=false;
    other.parentRegion_=nullptr;
    other.regions_.clear();
    for (auto& r: regions_)
        r.second->setParentRegion(this);
}


OpenFOAMCase& OpenFOAMCase::operator=(OpenFOAMCase&& other)
{
    if (this!=&other)
    {
        Case::operator=(std::move(other));
        env_=std::move(other.env_);
        fields_=std::move(other.fields_);
        fieldListCompleted_=other.fieldListCompleted_;
        requiredMapMethod_=other.requiredMapMethod_;
        parentRegion_=other.parentRegion_;
        regions_=std::move(other.regions_);

        other.fields_.clear();
        other.fieldListCompleted_=false;
        other.parentRegion_=nullptr;
        other.regions_.clear();
        for (auto& r: regions_)
            r.second->setParentRegion(this);
    }
    return *this;
}




OpenFOAMCase::~OpenFOAMCase()
{
}


bool OpenFOAMCase::hasParentRegion() const
{
    return parentRegion_!=nullptr;
}

OpenFOAMCase &OpenFOAMCase::parentRegion() const
{
    insight::assertion(hasParentRegion(), "no parent region assigned");
    return *parentRegion_;
}




void OpenFOAMCase::addRegionCase(const std::string& regionName, std::shared_ptr<OpenFOAMCase> regionCase)
{
  insight::assertion(
        regionCase->OFversion()==OFversion(),
        "the selected OpenFOAM versions have to be identical"
        );

  regions_.emplace(regionName, regionCase);
  regionCase->setParentRegion(this);
}




void OpenFOAMCase::addField(const std::string& name, const FieldInfo& field)
{
    if (fieldListCompleted_)
        throw insight::Exception("Internal error: tryed to add field "+name+" after field list was already build!");
    
  fields_[name]=field;
}




boost::filesystem::path OpenFOAMCase::boundaryDictPath(const boost::filesystem::path& location, const std::string& regionName, const std::string& time) const
{
  boost::filesystem::path basepath(location);
  if (regionName.empty())
    return basepath / time / "polyMesh" / "boundary";
  else
    return basepath / time / regionName / "polyMesh" / "boundary";
}




void OpenFOAMCase::parseBoundaryDict(
        const boost::filesystem::path& location,
        OFDictData::dict& boundaryDict,
        const std::string& regionName,
        const std::string& time ) const
{
  boost::filesystem::path dictpath = boundaryDictPath(location, regionName, time);
  std::ifstream f(dictpath.c_str());
  if (!readOpenFOAMBoundaryDict(f, boundaryDict))
      throw insight::Exception("Failed to parse boundary dict "+dictpath.string());
}


std::unique_ptr<OFDictData::dict>
OpenFOAMCase::parseBoundaryDict(
    const boost::filesystem::path& location,
    const std::string& regionName,
    const std::string& time ) const
{
    auto boundaryDict=std::make_unique<OFDictData::dict>();
    parseBoundaryDict(location, *boundaryDict, regionName, time);
    return boundaryDict;
}



std::string OpenFOAMCase::cmdString
(
  const boost::filesystem::path& location, 
  const std::string& cmd,
  std::vector<std::string> argv
)
const
{
  std::string shellcmd="";
  
  shellcmd += 
    "source "+env().bashrc().string()+";"
    "cd \""+boost::filesystem::absolute(location).string()+"\";"
    + cmd;
  for (std::string& arg: argv)
  {
    shellcmd+=" \""+escapeShellSymbols(arg)+"\"";
  }

  return shellcmd;
}


std::string mpirunCommand(int np)
{
    std::string execmd("mpirun");

    if ( char *alternative_mpirun_cmd =
            getenv ( "INSIGHT_MPIRUN_CMD" ) )
    {
        execmd = alternative_mpirun_cmd;
    }

    execmd += str(format(" -np %d") % np);

    if ( char *addargs =
            getenv ( "INSIGHT_ADDITIONAL_MPIRUN_ARGS" ) )
    {
        execmd += " "+std::string(addargs);
    }

    return execmd;
}


void OpenFOAMCase::executeCommand
(
  const boost::filesystem::path& location, 
  const std::string& cmd,
  std::vector<std::string> argv,
  std::vector<std::string>* output,
  int np,
  std::string *ovr_machine
) const
{
  string execmd=cmd;
  if (np>1)
  {
    execmd = mpirunCommand(np)+" "+cmd;
    argv.push_back("-parallel");
  }
  
  env().executeCommand( cmdString(location, execmd, argv), { }, output, ovr_machine );
}




void OpenFOAMCase::runSolver
(
  const boost::filesystem::path& location, 
  OutputAnalyzer& analyzer,
  std::string cmd,
  int np,
  const std::vector<std::string>& addopts
) const
{
  // some OF versions increase the time precision at runtime and fall back to the
  // controlDict value when it is re-read => restart may look into wrong time directory
  ensureTimePrecisionCoversTimeDirectories(location, np>1);

  string execmd=cmd;
  std::vector<std::string> argv;
  if (np>1)
  {
    execmd=mpirunCommand(np)+" "+cmd;
    argv.push_back("-parallel");
  }
  std::copy(addopts.begin(), addopts.end(), back_inserter(argv));



  auto job = env().forkCommand( cmdString(location, execmd, argv) );

  std::vector<std::string> errout;

  job->ios_run_with_interruption(

        [&](const std::string& line)
        {
          cout<<line<<endl; // mirror to console
          analyzer.update(line);

          if (analyzer.stopIsDemanded())
          {
            std::ofstream f( (location/"wnowandstop").string() );
            f<<"STOP"<<std::endl;
          }
        },

        [&](const std::string& line)
        {
          // mirror to console
          cout<<"[E] "<<line<<endl; // mirror to console
          analyzer.update("[E] "+line);
          errout.push_back(line);
        }
  );

  job->wait();

  int retcode=job->process().exit_code();
  if (retcode!=0)
      throw insight::ExternalProcessFailed
        (retcode, cmd, boost::join(errout, "\n "));
}




std::set<std::string> OpenFOAMCase::getUnhandledPatches(OFDictData::dict& boundaryDict) const
{
  typedef std::set<std::string> StringSet;
  StringSet unhandledPatches;
  for (const OFDictData::dict::value_type& bde: boundaryDict)
  {
    unhandledPatches.insert(bde.first);
  }
  
  for (boost::ptr_vector<CaseElement>::const_iterator i=elements_.begin();
      i!=elements_.end(); i++)
      {
	const OpenFOAMCaseElement* e= dynamic_cast<const OpenFOAMCaseElement*>(&(*i));
	for (const OFDictData::dict::value_type& bde: boundaryDict)
	{
	  std::string pn(bde.first);
	  
	  if (e->providesBCsForPatch(pn))
	  {
	    StringSet::iterator i=unhandledPatches.find(pn);
	    if (i!=unhandledPatches.end()) unhandledPatches.erase(i);
	  }
	}

      }
      
   return unhandledPatches;
}




JobPtr OpenFOAMCase::forkCommand
(
    const boost::filesystem::path& location,
    const std::string& cmd,
    std::vector<std::string> argv,
    std::string *ovr_machine
) const
{
    return env().forkCommand ( cmdString ( location, cmd, argv ), { }, ovr_machine );
}




void OpenFOAMCase::runBlockMesh
(
    const boost::filesystem::path& location,
    int nBlocks,
    ProgressDisplayer* progressDisplayer
) const
{
  BlockMeshOutputAnalyzer bma(progressDisplayer, nBlocks);
  runSolver(location, bma, "blockMesh");
}




void OpenFOAMCase::addRemainingBCs ( const std::string& bc_type, OFDictData::dict& boundaryDict, const ParameterSet& ps )
{
    typedef std::set<std::string> StringSet;
    StringSet unhandledPatches = getUnhandledPatches ( boundaryDict );

    for ( StringSet::const_iterator i=unhandledPatches.begin(); i!=unhandledPatches.end(); i++ ) {
        insert ( BoundaryCondition::lookup ( bc_type, *this, *i, boundaryDict, ps ) );
    }
}





std::vector<boost::filesystem::path> OpenFOAMCase::functionObjectOutputDirectories
(
    const boost::filesystem::path& caseLocation
) const
{
  path fp;
  std::shared_ptr<regex> filter;
  if ( OFversion() <170 )
  {
    fp=absolute ( caseLocation );
    filter.reset(new regex("(processor.*|constant|system|[0-9].*)"));
  }
  else
  {
    fp=absolute ( caseLocation ) / "postProcessing";
  }

  std::vector<boost::filesystem::path> results;

  for (directory_iterator it(fp);
       it!=directory_iterator(); ++it)
  {
    if (is_directory(it->status())) // if is directory
    {
      auto cp=it->path();
      if (!filter || (filter && !regex_search(cp.filename().string(), *filter))) // and not matching filter
      {
        if (listTimeDirectories(cp).size()>0) // and if contains time dirs
        {
          results.push_back(cp); // then add
        }
      }
    }
  }

  return results;
}




}
