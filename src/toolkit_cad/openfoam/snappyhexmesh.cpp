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

#include "snappyhexmesh.h"

#include "base/boost_include.h"
#include "base/linearalgebra.h"
#include "openfoam/openfoamtools.h"
#include "base/exception.h"
#include "base/warningdispatcher.h"

#include "openfoam/openfoamcase.h"
#include "openfoam/snappyhexmeshoutputanalyzer.h"

#include "cadfeatures/importsolidmodel.h"
#include "vtkLine.h"


using namespace std;
using namespace boost;
using namespace boost::filesystem;




namespace insight
{



cad::FeaturePtr surfaceFeatureExtract
    (
        cad::FeaturePtr f,
        double featureAngle
        )
{
    auto inp=f->triangulationToVTK();
    auto fe=vtkSmartPointer<vtkFeatureEdges>::New();
    fe->SetInputData(inp);
    fe->SetFeatureAngle(featureAngle);
    fe->Update();
    auto feo=fe->GetOutput();

    BRep_Builder bb;
    TopoDS_Compound result;
    bb.MakeCompound ( result );

    for (vtkIdType i=0; i<feo->GetNumberOfCells(); ++i)
    {
        auto c=feo->GetCell(i);
        if (auto l=vtkLine::SafeDownCast(c))
        {
            insight::assertion(
                l->GetNumberOfPoints()==2,
                "expected 2 points per line, found %d",
                l->GetNumberOfPoints() );

            auto p1 = vec3FromComponents(
                feo->GetPoint(l->GetPointId(0)));
            auto p2 = vec3FromComponents(
                feo->GetPoint(l->GetPointId(1)));
            if (arma::norm(p2-p1,2)>SMALL)
            {
                bb.Add(
                        result,
                        BRepBuilderAPI_MakeEdge(
                            cad::to_Pnt(p1),
                            cad::to_Pnt(p2) ).Edge()
                        );
            }
        }
        else
        {
            throw insight::Exception(
                "expect feature edge mesh comprised of lines only, got cell of type %d",
                c->GetCellType()
                );
        }
    }

    return cad::Import::create(result);
}





enum trimmedMesher {sHM, cfM};


  
  
namespace snappyHexMeshFeats
{




boost::filesystem::path
geometryDir(const OFEnvironment& ofe, const boost::filesystem::path& caseDir)
{
    return caseDir/"constant"/"triSurface";
}




boost::filesystem::path
geometryDir(const OpenFOAMCase& cm, const boost::filesystem::path& caseDir)
{
    return geometryDir(cm.ofe(), caseDir);
}


std::string cleanedName(const std::string& fn)
{
    auto c1=boost::is_alnum();
    auto c2=boost::is_digit();
    auto c3=boost::is_any_of("_");

    std::string fnf;
    for (auto& c: fn)
    {
        if (c1(c)||c2(c)||c3(c))
            fnf.append(1, c);
    }

    if ((fnf.size()>0) && !std::isalpha(fnf[0]))
    {
        fnf="f"+fnf;
    }
    return fnf;
}

    
defineType(Feature);
defineDynamicClass(Feature);




Feature::Feature(ParameterSetInput ip)
 : p_(ip.forward<Parameters>())
{}




void Feature::modifyFiles
(
  const OpenFOAMCase&,
  const boost::filesystem::path&
) const
{}




bool Feature::producesPrismLayers() const
{
  return false;
}


std::string Feature::name() const
{
    return p().name;
}


std::set<std::string> Feature::createdPatches() const
{
    return {};
}



defineType(Geometry);
addToFactoryTable(Feature, Geometry);
addToStaticFunctionTable(Feature, Geometry, defaultParameters);




Geometry::Geometry( ParameterSetInput ip )
    : ExternalGeometryFile<Feature>(ip.forward<Parameters>())
{}



std::string Geometry::fileName() const
{
    return cleanName()+".stlb";
}

void Geometry::writeTo(cad::FeaturePtr f, const boost::filesystem::path &fn) const
{
    f->saveAs(fn);
}


void Geometry::addIntoDictionary(OFDictData::dict& sHMDict) const
{

    bool skipLayers=false;

    auto n=this->cleanName();

  OFDictData::dict geodict;
  geodict["type"]="triSurfaceMesh";
  geodict["name"]=n;
  std::string fn="\""+fileName()+"\"";
  sHMDict.subDict("geometry")[fn]=geodict;

  OFDictData::dict refinementSurface;

  refinementSurface["level"] =
    OFDictData::list{
        p().minLevel, p().maxLevel
    };

  if (auto *fz=boost::get<Parameters::zone_faceZone_type>(
          &p().zone))
  {
      refinementSurface["faceZone"]=fz->zoneName;
      switch (fz->faceType)
      {
      case Parameters::zone_faceZone_type::internal:
          refinementSurface["faceType"]="internal";
          skipLayers=true;
          break;
      case Parameters::zone_faceZone_type::baffle:
          refinementSurface["faceType"]="baffle";
          break;
      case Parameters::zone_faceZone_type::boundary:
          refinementSurface["faceType"]="boundary";
          break;
      }
  }
  else if (auto *cz=boost::get<Parameters::zone_cellZone_type>(
                 &p().zone))
  {
      refinementSurface["faceZone"]=cz->zoneName; // always required
      skipLayers=true; // default is faceType=internal
      refinementSurface["cellZone"]=cz->zoneName;
      switch (cz->selection)
      {
      case Parameters::zone_cellZone_type::inside:
          refinementSurface["cellZoneInside"]="inside";
          break;
      case Parameters::zone_cellZone_type::outside:
          refinementSurface["cellZoneInside"]="outside";
          break;
      }
  }

  if (p().regionRefinements.size()>0)
  {
    OFDictData::dict rrd;
    for (const auto& rr: p().regionRefinements)
    {
      OFDictData::dict ld;
      OFDictData::list rrl;
      rrl.push_back(rr.minLevel);
      rrl.push_back(rr.maxLevel);
      ld["level"]=rrl;
      rrd[rr.regionname] = ld;
    }
    refinementSurface["regions"]=rrd;
  }
  sHMDict.subDict("castellatedMeshControls").subDict("refinementSurfaces")[n]=refinementSurface;

  if (!skipLayers)
  {
      auto &layers=sHMDict.subDict("addLayersControls").subDict("layers");
      OFDictData::dict layerdict;
      layerdict["nSurfaceLayers"]=p().nLayers;
      layers["\""+n+".*\""]=layerdict;
      for (const Parameters::regionRefinements_default_type& rr: p().regionRefinements)
      {
       OFDictData::dict layerdict;
       layerdict["nSurfaceLayers"]=0;
       layers[n+"_"+rr.regionname]=layerdict;
      }
  }
}

void Geometry::modifyFiles(
    const OpenFOAMCase& ofc,
    const boost::filesystem::path& location ) const
{
  putIntoConstantTrisurface(ofc, location);
}

bool Geometry::producesPrismLayers() const
{
  return p().nLayers>0;
}


std::set<std::string> Geometry::createdPatches() const
{
    // geometry is always written as single-region STL (see fileName()),
    // so snappyHexMesh names the patch like the surface
    auto n=cleanName();

    if (auto *fz=boost::get<Parameters::zone_faceZone_type>(&p().zone))
    {
        if (fz->faceType==Parameters::zone_faceZone_type::internal)
            return {};
        else // baffle, boundary: master/slave patch pair
            return { n, n+"_slave" };
    }
    else if (boost::get<Parameters::zone_cellZone_type>(&p().zone))
    {
        return {}; // faceType internal
    }

    return { n };
}




defineType(PatchLayers);
addToFactoryTable(Feature, PatchLayers);
addToStaticFunctionTable(Feature, PatchLayers, defaultParameters);

PatchLayers::PatchLayers(ParameterSetInput ip)
    : Feature(ip.forward<Parameters>())
{
}


void PatchLayers::addIntoDictionary(OFDictData::dict& sHMDict) const
{
  OFDictData::dict layerdict;
  layerdict["nSurfaceLayers"]=p().nLayers;
  sHMDict.subDict("addLayersControls").subDict("layers")[p().name]=layerdict;
}

bool PatchLayers::producesPrismLayers() const
{
  return p().nLayers>0;
}




defineType(ExplicitFeatureCurve);
addToFactoryTable(Feature, ExplicitFeatureCurve);
addToStaticFunctionTable(Feature, ExplicitFeatureCurve, defaultParameters);


ExplicitFeatureCurve::ExplicitFeatureCurve(ParameterSetInput ip)
    : ExternalGeometryFile<Feature>(ip.forward<Parameters>())
{
}


std::string ExplicitFeatureCurve::fileName() const
{
    return cleanName()+".eMesh";
}

void ExplicitFeatureCurve::writeTo(cad::FeaturePtr f, const boost::filesystem::path &fn) const
{
    f->exportEMesh(fn, *f->allEdges(), 1e-1);
}

void ExplicitFeatureCurve::modifyFiles(
    const OpenFOAMCase &ofc,
    const boost::filesystem::path &location) const
{
  putIntoConstantTrisurface(ofc, location);
}

void ExplicitFeatureCurve::addIntoDictionary(OFDictData::dict& sHMDict) const
{
  OFDictData::dict refdict;
  refdict["file"]="\""+this->fileName()+"\"";
  refdict["levels"]=OFDictData::list( {OFDictData::list({p().distance, p().level}) });
  sHMDict.subDict("castellatedMeshControls").getList("features").push_back(refdict);

}




defineType(RefinementRegion);

RefinementRegion::RefinementRegion(ParameterSetInput ip)
    : Feature(ip.forward<Parameters>())
{
}

void RefinementRegion::addIntoDictionary(OFDictData::dict& sHMDict) const
{
  OFDictData::dict geodict;
  std::string entryTitle=p().name;
  if (setGeometrySubdict(geodict, entryTitle))
    sHMDict.subDict("geometry")[entryTitle]=geodict;

  OFDictData::dict castdict;
  std::string mode;
  if ( p().mode == Parameters::inside )
  {
      mode="inside";
  }
  else if (p().mode==Parameters::outside)
  {
      mode="outside";
  }
  else if (p().mode == Parameters::distance)
  {
      mode="distance";
  }
  castdict["mode"]=mode;
  OFDictData::list level;
  level.push_back(p().dist);
  level.push_back(p().level);
  OFDictData::list levels;
  levels.push_back(level);
  castdict["levels"]=levels;
  sHMDict.subDict("castellatedMeshControls").subDict("refinementRegions")[p().name]=castdict;
}




defineType(RefinementBox);
addToFactoryTable(Feature, RefinementBox);
addToStaticFunctionTable(Feature, RefinementBox, defaultParameters);

RefinementBox::RefinementBox(ParameterSetInput ip)
    : RefinementRegion(ip.forward<Parameters>())
{
}

bool RefinementBox::setGeometrySubdict(OFDictData::dict& d, std::string&) const
{
  d["type"]="searchableBox";
  d["min"]=OFDictData::vector3(p().min);
  d["max"]=OFDictData::vector3(p().max);
  return true;
}





defineType(RefinementCylinder);
addToFactoryTable(Feature, RefinementCylinder);
addToStaticFunctionTable(Feature, RefinementCylinder, defaultParameters);

RefinementCylinder::RefinementCylinder(ParameterSetInput ip)
    : RefinementRegion(ip.forward<Parameters>())
{}

bool RefinementCylinder::setGeometrySubdict(OFDictData::dict& d, std::string&) const
{
  d["type"]="searchableCylinder";
  d["point1"]=OFDictData::vector3(p().point1);
  d["point2"]=OFDictData::vector3(p().point2);
  d["radius"]=p().radius;
  return true;
}





defineType(RefinementSphere);
addToFactoryTable(Feature, RefinementSphere);
addToStaticFunctionTable(Feature, RefinementSphere, defaultParameters);

RefinementSphere::RefinementSphere(ParameterSetInput ip)
    : RefinementRegion(ip.forward<Parameters>())
{
}

bool RefinementSphere::setGeometrySubdict(OFDictData::dict& d, std::string&) const
{
  d["type"]="searchableSphere";
  d["centre"]=OFDictData::vector3(p().center);
  d["radius"]=p().radius;
  return true;
}





defineType(RefinementGeometry);
addToFactoryTable(Feature, RefinementGeometry);
addToStaticFunctionTable(Feature, RefinementGeometry, defaultParameters);

RefinementGeometry::RefinementGeometry(ParameterSetInput ip)
: ExternalGeometryFile<RefinementRegion>(ip.forward<Parameters>())
{}

void RefinementGeometry::writeTo(
    cad::FeaturePtr f,
    const boost::filesystem::path &fn ) const
{
    f->saveAs(fn);
}


string RefinementGeometry::fileName() const
{
    return cleanName()+".stlb";
}


bool RefinementGeometry::setGeometrySubdict(
    OFDictData::dict& geodict,
    std::string& entryTitle ) const
{
  entryTitle="\""+this->fileName()+"\"";
  geodict["type"]="triSurfaceMesh";
  geodict["name"]=p().name;
  return true;
}

void RefinementGeometry::modifyFiles(const OpenFOAMCase& ofc, 
	      const boost::filesystem::path& location) const
{
  putIntoConstantTrisurface(ofc, location);
}



defineType(NearSurfaceRefinement);
addToFactoryTable(Feature, NearSurfaceRefinement);
addToStaticFunctionTable(Feature, NearSurfaceRefinement, defaultParameters);


NearSurfaceRefinement::NearSurfaceRefinement(ParameterSetInput ip)
    : RefinementRegion(ip.forward<Parameters>())
{
}

bool NearSurfaceRefinement::setGeometrySubdict(OFDictData::dict&, std::string&) const
{
  // do nothing
  return false;
}





defineType(NearTemplatePatchRefinement);
addToFactoryTable(Feature, NearTemplatePatchRefinement);
addToStaticFunctionTable(Feature, NearTemplatePatchRefinement, defaultParameters);

NearTemplatePatchRefinement::NearTemplatePatchRefinement(
    ParameterSetInput ip )
    : RefinementRegion(ip.forward<Parameters>())
{}

void NearTemplatePatchRefinement::modifyFiles(const OpenFOAMCase& ofc, const path& location) const
{
  boost::filesystem::path to( boost::filesystem::path("constant")/"triSurface"/p().fileName->fileName() );

  if (!exists((location/to).parent_path()))
    create_directories((location/to).parent_path());

  ofc.executeCommand(location,
    ofc.OFversion() <=600 ? "surfaceMeshTriangulate" : "surfaceMeshExtract",
    { "-patches", "("+p().name+")", to.string() }
  );
}


bool NearTemplatePatchRefinement::setGeometrySubdict(OFDictData::dict& geodict, std::string& entryTitle) const
{
  entryTitle=p().fileName->fileName().string();
  geodict["type"]="triSurfaceMesh";
  geodict["name"]=p().name;
  return true;
}




}

void setStdCastellatedCtrls(OFDictData::dict& castellatedCtrls)
{
  castellatedCtrls["maxLocalCells"]  = 10000000;
  castellatedCtrls["maxGlobalCells"] = 100000000;
  castellatedCtrls["minRefinementCells"] = 10;
  castellatedCtrls["maxLoadUnbalance"]=0.1;
  castellatedCtrls["nCellsBetweenLevels"]=8;
  castellatedCtrls["resolveFeatureAngle"]=15.0;
  castellatedCtrls["allowFreeStandingZoneFaces"]=true;
}

void setStdSnapCtrls(OFDictData::dict& snapCtrls)
{
  snapCtrls["nSmoothPatch"]=3;
  snapCtrls["tolerance"]=4.0;
  snapCtrls["nSolveIter"]=30;
  snapCtrls["nRelaxIter"]=15;  

  snapCtrls["nFeatureSnapIter"]=15;  
  snapCtrls["implicitFeatureSnap"]=true;
  snapCtrls["explicitFeatureSnap"]=false;
  snapCtrls["multiRegionFeatureSnap"]=false;  

}

void setStdLayerCtrls(OFDictData::dict& layerCtrls)
{
  layerCtrls["relativeSizes"]=true;
  layerCtrls["expansionRatio"]=1.3;
  layerCtrls["finalLayerThickness"]=0.5;
  layerCtrls["minThickness"]=1e-5;  
  layerCtrls["nGrow"]=0;  
  layerCtrls["featureAngle"]=60.0;  

  layerCtrls["slipFeatureAngle"]=30.0;  

  layerCtrls["nRelaxIter"]=10;  
  layerCtrls["nSmoothSurfaceNormals"]=1;  
  layerCtrls["nSmoothNormals"]=3;  
  layerCtrls["nSmoothThickness"]=10;  
  layerCtrls["maxFaceThicknessRatio"]=10.0;
  layerCtrls["maxThicknessToMedialRatio"]=0.75;
  layerCtrls["minMedialAxisAngle"]=130.0; // since OF2.3.0 / ESI 1712 no longer minMedianAxisAngle
  layerCtrls["nBufferCellsNoExtrude"]=0;  
  layerCtrls["nLayerIter"]=2;  //OCFD
  layerCtrls["maxLayerIter"]=2;  // engys
}

void setStdQualityCtrls(OFDictData::dict& qualityCtrls)
{
  qualityCtrls["maxNonOrtho"]=65.0;
  qualityCtrls["maxBoundarySkewness"]=20.0;
  qualityCtrls["maxInternalSkewness"]=4.0;
  qualityCtrls["maxConcave"]=80.0;  
  qualityCtrls["minFlatness"]=0.01;  
  qualityCtrls["minVol"]=1e-13;  
  qualityCtrls["minArea"]=1e-30;
  qualityCtrls["minTwist"]=0.02;  
  qualityCtrls["minDeterminant"]=0.001;  
  qualityCtrls["minFaceWeight"]=0.05;  
  qualityCtrls["minVolRatio"]=0.01;  
  qualityCtrls["minTriangleTwist"]=0.01;
  qualityCtrls["nSmoothScale"]=4;  
  qualityCtrls["errorReduction"]=0.75;  

  qualityCtrls["minTetQuality"]=1e-15;
}

void setRelaxedQualityCtrls(OFDictData::dict& qualityCtrls)
{
  qualityCtrls["maxNonOrtho"]=75.0;
  qualityCtrls["maxBoundarySkewness"]=20.0;
  qualityCtrls["maxInternalSkewness"]=4.0;
  qualityCtrls["maxConcave"]=85.0;
  qualityCtrls["minFlatness"]=0.002;  
  qualityCtrls["minVol"]=1e-18;  
  qualityCtrls["minArea"]=-1.0;  
  qualityCtrls["minTwist"]=0.001;  
  qualityCtrls["minDeterminant"]=0.00001;  
  qualityCtrls["minFaceWeight"]=0.01;  
  qualityCtrls["minVolRatio"]=0.0005;  
  qualityCtrls["minTriangleTwist"]=-1.0;  
  qualityCtrls["nSmoothScale"]=4;
  qualityCtrls["errorReduction"]=0.75;

  qualityCtrls["minTetQuality"]= -1;
}

void setDisabledQualityCtrls(OFDictData::dict& qualityCtrls)
{
  qualityCtrls["maxNonOrtho"]=180.0;
  qualityCtrls["maxBoundarySkewness"]=20.0;
  qualityCtrls["maxInternalSkewness"]=4.0;
  qualityCtrls["maxConcave"]=180.0;  
  qualityCtrls["minFlatness"]=0.002;  
  qualityCtrls["minVol"]=-1e30;  
  qualityCtrls["minArea"]=-1.0;  
  qualityCtrls["minTwist"]=-1;  
  qualityCtrls["minDeterminant"]=1e-6;  
  qualityCtrls["minFaceWeight"]=1e-6;  
  qualityCtrls["minVolRatio"]=1e-6;  
  qualityCtrls["minTriangleTwist"]=-1.0;  
  qualityCtrls["nSmoothScale"]=4;  
  qualityCtrls["errorReduction"]=0.75;  

  qualityCtrls["minTetQuality"]=1e-40;  
}


void setNoQualityCtrls(OFDictData::dict& qualityCtrls)
{
  qualityCtrls["maxNonOrtho"]=180.0;
  qualityCtrls["maxBoundarySkewness"]=-1;
  qualityCtrls["maxInternalSkewness"]=-1;
  qualityCtrls["maxConcave"]=180.0;  
  qualityCtrls["minFlatness"]=0.002;  
  qualityCtrls["minVol"]=-1e30;  
  qualityCtrls["minArea"]=-1.0;  
  qualityCtrls["minTwist"]=-1;  
  qualityCtrls["minDeterminant"]=0;  
  qualityCtrls["minFaceWeight"]=0;  
  qualityCtrls["minVolRatio"]=0;  
  qualityCtrls["minTriangleTwist"]=-1.0;  
  qualityCtrls["nSmoothScale"]=4;  
  qualityCtrls["errorReduction"]=0.75;  

  qualityCtrls["minTetQuality"]=-1;  
}

std::set<std::string> createdPatches(const snappyHexMeshConfiguration::Parameters& cfg)
{
    std::set<std::string> patches;
    for (const auto& f: cfg.features)
    {
        auto fp=f->createdPatches();
        patches.insert(fp.begin(), fp.end());
    }
    return patches;
}




double computeFinalLayerThickness(double totalLayerThickness, double expRatio, int nlayer)
{
  return totalLayerThickness*pow(expRatio, nlayer-1)*(expRatio-1.0)/(pow(expRatio, nlayer)-1.0);
}


RefinementLevel::RefinementLevel(
    const boost::variant<L_delta,L_level,level_delta>& input)
{
    if (const auto * Ld = boost::get<L_delta>(&input))
    {
        L=Ld->L;
        delta=Ld->delta;
        insight::assertion(
            delta>SMALL,
            "refinement level target mesh size must be larger than zero");
        insight::assertion(
            L>SMALL,
            "refinement level target length must be larger than zero");
        double dlevel=log(L/delta)/log(2.);
        level=std::max<int>(0, std::round(dlevel));
    }
    else if (const auto * Ll = boost::get<L_level>(&input))
    {
        L=Ll->L;
        level=Ll->level;
        delta=std::max(0., L/pow(2., level));
    }
    else if (const auto * ld = boost::get<level_delta>(&input))
    {
        level=ld->level;
        delta=ld->delta;
        L=std::max(0., delta*pow(2,level));
    }
    else
        throw insight::Exception("unhandled input");
}




defineType(snappyHexMeshConfiguration);
addToOpenFOAMCaseElementFactoryTable(snappyHexMeshConfiguration);

snappyHexMeshConfiguration::snappyHexMeshConfiguration( OpenFOAMCase& c, ParameterSetInput ip )
    : OpenFOAMCaseElement(c, /*"snappyHexMeshConfiguration", */ip.forward<Parameters>())
{
}

void snappyHexMeshConfiguration::addIntoDictionaries(OFdicts& dictionaries) const
{
  using namespace snappyHexMeshFeats;
  
  OFDictData::dict& sHMDict=dictionaries.lookupDict("system/snappyHexMeshDict");
  
  // setup dict structure
  sHMDict["castellatedMesh"] = p().doCastellatedMesh;
  sHMDict["snap"] = p().doSnap;
  sHMDict["addLayers"] = p().doAddLayers;
  sHMDict["debug"] = 0;
  sHMDict["mergeTolerance"] = 1e-6;
  OFDictData::dict& geomCtrls=sHMDict.subDict("geometry");
  OFDictData::dict& castellatedCtrls = sHMDict.subDict("castellatedMeshControls");
  castellatedCtrls.getList("features");
  castellatedCtrls.subDict("refinementSurfaces");
  castellatedCtrls.subDict("refinementRegions");
  OFDictData::dict& snapCtrls=sHMDict.subDict("snapControls");
  OFDictData::dict& layerCtrls=sHMDict.subDict("addLayersControls");
  layerCtrls.subDict("layers");
  OFDictData::dict& qualityCtrls=sHMDict.subDict("meshQualityControls");

  //  populate with defaults
  setStdSnapCtrls(snapCtrls);
  snapCtrls["implicitFeatureSnap"]=p().doImplicitFeatureSnap;
  snapCtrls["explicitFeatureSnap"]=p().doExplicitFeatureSnap;

  setStdCastellatedCtrls(castellatedCtrls);
  castellatedCtrls["allowFreeStandingZoneFaces"]=p().allowFreeStandingZoneFaces;
  
  if (p().PiM.size()>1)
  {
    OFDictData::list PiM;
    int i=1;
    for (const snappyHexMeshConfiguration::Parameters::PiM_default_type& pim: p().PiM)
    {
      if (OFversion()>=600)
      {
        PiM.push_back(OFDictData::list{ OFDictData::vector3(pim), str(format("zone%d")%(i++)) });
      }
      else
      {
        PiM.push_back(OFDictData::vector3(pim));
      }
    }
    castellatedCtrls["locationsInMesh"]=PiM;
  }
  else if (p().PiM.size()==1)
  {
    castellatedCtrls["locationInMesh"]=OFDictData::vector3(p().PiM[0]);
  }
  else
      throw insight::Exception("snappyHexMesh: at least one point in mesh has to be provided!");
  
  setStdLayerCtrls(layerCtrls);
  layerCtrls["relativeSizes"]=p().relativeSizes;
  layerCtrls["finalLayerThickness"]=p().tlayer;
  layerCtrls["expansionRatio"]=p().erlayer;
  layerCtrls["nLayerIter"]=p().nLayerIter;  //OCFD
  layerCtrls["maxLayerIter"]=p().nLayerIter;  // engys
  
  if (p().qualityCtrls==snappyHexMeshConfiguration::Parameters::standard)
  {
    setStdQualityCtrls(qualityCtrls);
  }
  else if (p().qualityCtrls==snappyHexMeshConfiguration::Parameters::relaxed)
  {
    setRelaxedQualityCtrls(qualityCtrls);
  }
  else if (p().qualityCtrls==snappyHexMeshConfiguration::Parameters::disabled)
  {
    setNoQualityCtrls(qualityCtrls);
  }

  for (const snappyHexMeshConfiguration::Parameters::features_default_type& feat: p().features)
  {
      feat->addIntoDictionary(sHMDict);
  }
  
}

void snappyHexMeshConfiguration::modifyCaseOnDisk (
    const OpenFOAMCase& cm, const boost::filesystem::path& location ) const
{
  for (auto& feat: p().features)
  {
      feat->modifyFiles(cm, location);
  }
}


void reconstructParMesh
(
  const OpenFOAMCase& ofc,
  const boost::filesystem::path& location
)
{
    int np=readDecomposeParDict(location);
    bool is_parallel = (np>1);


    if (is_parallel)
    {
      ofc.executeCommand(location, "reconstructParMesh", {"-constant"} );
      ofc.removeProcessorDirectories(location);
    }
}


namespace
{

bool hasMeshFile(const boost::filesystem::path& meshDir, const std::string& name)
{
  return boost::filesystem::exists(meshDir/name) || boost::filesystem::exists(meshDir/(name+".gz"));
}

/**
 * Repairs a mesh, whose points ended up in a time directory while all other
 * mesh files stayed in constant/polyMesh.
 *
 * snappyHexMesh -overwrite moves the points during layer addition
 * (polyMesh::movePoints sets the points instance to the current time). The
 * instance is reset to constant only when the layer topology change is
 * applied. OpenFOAM-v2606 skips that step, if no layers were added at all
 * (snappyLayerDriver: "if (nTotalAdded == 0) break;"). The mesh is then
 * written with its points to <startTime>/polyMesh, though snappyHexMesh
 * reports "Writing mesh to time constant". Subsequent tools (e.g.
 * renumberMesh -overwrite) take that time directory as the mesh instance and
 * write the whole mesh there, so changes to constant/polyMesh are ignored.
 *
 * The stray points are the current ones, so they are moved to
 * constant/polyMesh instead of being deleted.
 */
void moveStrayPointsToConstant(const boost::filesystem::path& caseDir)
{
  auto constMesh = caseDir/"constant"/"polyMesh";
  if (!hasMeshFile(constMesh, "faces")) return;

  auto times = listTimeDirectories(caseDir, "polyMesh");
  for (auto it=times.rbegin(); it!=times.rend(); ++it)
  {
    const auto& timeMesh = it->second;
    if (hasMeshFile(timeMesh, "points") && !hasMeshFile(timeMesh, "faces"))
    {
      std::cout
          << "Moving points from " << timeMesh
          << " to " << constMesh
          << " (snappyHexMesh wrote them to a time directory, although -overwrite was given)"
          << std::endl;

      for (const std::string fn: {"points", "points.gz"})
      {
        if (boost::filesystem::exists(constMesh/fn)) boost::filesystem::remove(constMesh/fn);
      }
      for (const std::string fn: {"points", "points.gz"})
      {
        if (boost::filesystem::exists(timeMesh/fn)) boost::filesystem::rename(timeMesh/fn, constMesh/fn);
      }

      if (boost::filesystem::is_empty(timeMesh))
      {
        boost::filesystem::remove_all(timeMesh);
        auto timeDir = timeMesh.parent_path();
        if (boost::filesystem::is_empty(timeDir)) boost::filesystem::remove(timeDir);
      }
      break; // only the latest one can stem from this run
    }
  }
}

}


void snappyHexMesh
(
  const OpenFOAMCase& ofc, 
  const boost::filesystem::path& location,
//   const OFDictData::list& PiM,
//   const boost::ptr_vector<snappyHexMeshFeats::Feature>& ops,
//   snappyHexMeshOpts::Parameters const& p,
  const snappyHexMeshConfiguration::Parameters& p,
  bool overwrite,
  bool isalreadydecomposed,
  bool keepdecomposedafterfinish,
  ProgressDisplayer* progress,
  std::function<void(OFDictData::dict&)> sHMDictModifier
)
{
  using namespace snappyHexMeshFeats;
  
  OFDictData::dictFile sHMDict;
  
  // setup dict structure
  sHMDict["castellatedMesh"] = p.doCastellatedMesh;
  sHMDict["snap"] = p.doSnap;
  sHMDict["addLayers"] = p.doAddLayers;
  sHMDict["debug"] = 0;
  sHMDict["mergeTolerance"] = 1e-6;
  OFDictData::dict& geomCtrls=sHMDict.subDict("geometry");
  OFDictData::dict& castellatedCtrls = sHMDict.subDict("castellatedMeshControls");
  castellatedCtrls.getList("features");
  castellatedCtrls.subDict("refinementSurfaces");
  castellatedCtrls.subDict("refinementRegions");
  OFDictData::dict& snapCtrls=sHMDict.subDict("snapControls");
  OFDictData::dict& layerCtrls=sHMDict.subDict("addLayersControls");
  layerCtrls.subDict("layers");
  OFDictData::dict& qualityCtrls=sHMDict.subDict("meshQualityControls");

  //  populate with defaults
  setStdSnapCtrls(snapCtrls);

  snapCtrls["nSmoothPatch"]=p.nSmoothPatch;
  snapCtrls["implicitFeatureSnap"]=p.doImplicitFeatureSnap;
  snapCtrls["explicitFeatureSnap"]=p.doExplicitFeatureSnap;

  setStdCastellatedCtrls(castellatedCtrls);
  castellatedCtrls["allowFreeStandingZoneFaces"]=p.allowFreeStandingZoneFaces;

  if (p.PiM.size()>1)
  {
    OFDictData::list PiM;
    int i=0;
    for (const snappyHexMeshConfiguration::Parameters::PiM_default_type& pim: p.PiM)
    {
      if (ofc.OFversion()>=600)
      {
        std::string zoneName="zone%d";

        if (p.PiMZoneNames.size()>=size_t(i+1))
        {
          zoneName=p.PiMZoneNames[i];
        }

        if (zoneName.find("%d")!=std::string::npos)
        {
          zoneName=str(format(zoneName)%(i+1));
        }

        PiM.push_back(OFDictData::list{ OFDictData::vector3(pim), zoneName });
      }
      else
      {
        PiM.push_back(OFDictData::vector3(pim));
      }

      ++i;
    }
    castellatedCtrls["locationsInMesh"]=PiM;
  }
  else if (p.PiM.size()==1)
  {
    castellatedCtrls["locationInMesh"]=OFDictData::vector3(p.PiM[0]);
  }
  else
      throw insight::Exception("snappyHexMesh: at least one point in mesh has to be provided!");
  
  setStdLayerCtrls(layerCtrls);
  layerCtrls["relativeSizes"]=p.relativeSizes;
  layerCtrls["finalLayerThickness"]=p.tlayer;
  layerCtrls["expansionRatio"]=p.erlayer;
  layerCtrls["nLayerIter"]=p.nLayerIter;  //OCFD
  layerCtrls["maxLayerIter"]=p.nLayerIter;  // engys
  
  if (p.qualityCtrls==snappyHexMeshConfiguration::Parameters::standard)
  {
    setStdQualityCtrls(qualityCtrls);
  }
  else if (p.qualityCtrls==snappyHexMeshConfiguration::Parameters::relaxed)
  {
    setRelaxedQualityCtrls(qualityCtrls);
  }
  else if (p.qualityCtrls==snappyHexMeshConfiguration::Parameters::disabled)
  {
    setNoQualityCtrls(qualityCtrls);
  }

  for (const snappyHexMeshConfiguration::Parameters::features_default_type& feat: p.features)
  {
      feat->modifyFiles(ofc, location);
      feat->addIntoDictionary(sHMDict);
  }
  
  // then write to file
  boost::filesystem::path dictpath = location / "system" / "snappyHexMeshDict";
  if (!exists(dictpath.parent_path())) 
  {
    boost::filesystem::create_directories(dictpath.parent_path());
  }

  if (sHMDictModifier) sHMDictModifier(sHMDict);
  
  {
    std::ofstream f(dictpath.c_str());
    writeOpenFOAMDict(f, sHMDict, boost::filesystem::path(dictpath).stem().string());
  }

  std::vector<std::string> opts;
  if (overwrite) opts.push_back("-overwrite");
        
  int np=readDecomposeParDict(location);
  bool is_parallel = (np>1);

  if (is_parallel && (!isalreadydecomposed) )
  {
    ofc.executeCommand(location, "decomposePar");
  }
  
  //cm.runSolver(executionPath(), analyzer, solverName, &stopFlag_, np);
//  std::vector<std::string> output;

  snappyHexMeshOutputAnalyzer saa(progress);
//  ofc.executeCommand(location, "snappyHexMesh", opts, &output, np);
  ofc.runSolver(location, saa, "snappyHexMesh", np, opts);

  if (overwrite)
  {
    moveStrayPointsToConstant(location);
    if (is_parallel)
    {
      for ( directory_iterator itr( location ), end_itr; itr != end_itr; ++itr )
      {
        if ( is_directory(itr->status())
             && starts_with(itr->path().filename().string(), "processor") )
        {
          moveStrayPointsToConstant(itr->path());
        }
      }
    }
  }

  
  // Check fraction of extruded faces on wall patches
//  boost::regex re_extrudedfaces("^Extruding ([0-9]+) out of ([0-9]+) faces.*");
//  boost::match_results<std::string::const_iterator> what;
//  int exfaces=-1, totalfaces=-1;
//  for (const std::string& line: output)
//  {
//    if (boost::regex_match(line, what, re_extrudedfaces))
//    {
//      //cout<< "\""<<line<<"\""<<what[1]<<", "<<what[2]<<endl;
//      exfaces=lexical_cast<int>(what[1]);
//      totalfaces=lexical_cast<int>(what[2]);
//    }
//  }
  bool anyExtrusionRequested=false;
  for (const auto& f: p.features)
  {
    anyExtrusionRequested = anyExtrusionRequested || f->producesPrismLayers();
  }
  if ( (saa.totalFaces()>=0) && anyExtrusionRequested )
  {
//    double exfrac=double(exfaces)/double(totalfaces);
    if (saa.extrudedFraction()<0.9)
    {
      std::string msg=
      "Prism layer covering is only "+str(format("%g")%(100.*saa.extrudedFraction()))+"\% (<90%)!\n"
      "Please reconsider prism layer thickness and tune number of prism layers!";
      
      if (p.stopOnBadPrismLayer)
      {
	throw insight::Exception(msg);
      }
      else
      {
	insight::Warning(msg);
      }
    }
  }
  
//  if (is_parallel && (!keepdecomposedafterfinish) )
//  {
//    ofc.executeCommand(location, "reconstructParMesh", list_of<string>("-constant") );
//    ofc.removeProcessorDirectories(location);
//  }

  if (!keepdecomposedafterfinish)
  {
    reconstructParMesh(ofc, location);
  }
  
  
  //ofc.executeCommand(location, "snappyHexMesh", opts);
}






void createPrismLayers
    (
        const OpenFOAMCase& cm,
        const boost::filesystem::path& casePath,
        double finalLayerThickness,
        bool relativeSizes,
        const insight::PatchLayers& nLayers,
        double expRatio,
        bool twodForExtrusion,
        bool isalreadydecomposed,
        bool keepdecomposedafterfinish,
        ProgressDisplayer* progress
        )
{

    //   boost::ptr_vector<snappyHexMeshFeats::Feature> shm_feats;
    snappyHexMeshConfiguration::Parameters shm_cfg;

    shm_cfg.set_erlayer(expRatio)
        .set_tlayer(finalLayerThickness)
        .set_relativeSizes(relativeSizes)

        .set_doCastellatedMesh(false)
        .set_doSnap(false)
        .set_doAddLayers(true)
        ;
    for (const PatchLayers::value_type& pl: nLayers)
    {
        //     shm_feats.push_back(new snappyHexMeshFeats::PatchLayers(snappyHexMeshFeats::PatchLayers::Parameters()
        shm_cfg.features.push_back( snappyHexMeshFeats::FeaturePtr( new snappyHexMeshFeats::PatchLayers( snappyHexMeshFeats::PatchLayers::Parameters()
                                                                                                          .set_nLayers(pl.second)
                                                                                                          .set_name(pl.first)
                                                                                                      )));
    }

    if (twodForExtrusion)
    {
        //     setNoQualityCtrls(*qualityCtrls);
        shm_cfg.qualityCtrls = snappyHexMeshConfiguration::Parameters::disabled;
    }
    else
    {
        shm_cfg.qualityCtrls = snappyHexMeshConfiguration::Parameters::relaxed;
        //      shm_cfg.qualityCtrls = snappyHexMeshConfiguration::Parameters::standard;
        //     setRelaxedQualityCtrls(*qualityCtrls);
        //     (*qualityCtrls)["maxConcave"]=180.0; //85.0;
        //     (*qualityCtrls)["minTetQuality"]=-1; //1e-40;
    }

    shm_cfg.PiM.push_back(vec3(0,0,0));
    snappyHexMesh
        (
            cm, casePath,
            //     OFDictData::vector3(vec3(0,0,0)),
            //     shm_feats,
            //     snappyHexMeshOpts::Parameters()
            // //       .set_stopOnBadPrismLayer(p.getBool("mesh/prismfailcheck"))
            //       .set_erlayer(expRatio)
            //       .set_tlayer(finalLayerThickness)
            //       .set_relativeSizes(relativeSizes)
            //
            //       .set_doCastellatedMesh(false)
            //       .set_doSnap(false)
            //       .set_doAddLayers(true)
            //
            //       .set_qualityCtrls(qualityCtrls)
            // /*
            //       .set_tlayer(p.getDouble("mesh/mlayer"))
            //       .set_relativeSizes(true)
            //   */
            //     ,
            shm_cfg,
            true,
            isalreadydecomposed,
            keepdecomposedafterfinish,
            progress
            );
}

  
}
