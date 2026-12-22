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

#ifndef INSIGHT_SNAPPYHEXMESH_H
#define INSIGHT_SNAPPYHEXMESH_H

#include <string>
#include <vector>
#include <set>

#include "base/boost_include.h"

#include "boost/algorithm/string/classification.hpp"
#include "boost/algorithm/string/replace.hpp"
#include "boost/filesystem/path.hpp"
#include "cadfeatures/inhomscale.h"
#include "openfoam/caseelements/openfoamcaseelement.h"
#include "base/progressdisplayer.h"

#include "openfoam/ofenvironment.h"
#include "snappyhexmesh__ExternalGeometryFile__Parameters_headers.h"

#include "openfoam/openfoamtools.h"
#include "base/spatialtransformation.h"
#include "base/vtktransformation.h"

#include "occtools.h"
#include "cadfeatures/transform.h"

#include "vtkFeatureEdges.h"

namespace insight {


cad::FeaturePtr surfaceFeatureExtract
    (
        cad::FeaturePtr f,
        double featureAngle = 60.
        );


namespace snappyHexMeshFeats
{

boost::filesystem::path
geometryDir(const OFEnvironment& ofe, const boost::filesystem::path& caseDir);

boost::filesystem::path
geometryDir(const OpenFOAMCase& cm, const boost::filesystem::path& caseDir);


/**
 * @brief cleanedName
 * modifies a string so that it is suitable as a patchname in OpenFOAM,
 * i.e. no spaces, umlauts, dashes...
 * @param fn
 * input string
 * @return
 * cleaned string
 */
std::string cleanedName(const std::string& fn);

}






template<class Base>
class ExternalGeometryFile
: public Base
{
public:
#include "snappyhexmesh__ExternalGeometryFile__Parameters.h"
/*
PARAMETERSET>>> ExternalGeometryFile Parameters
inherits Base::Parameters

geometry = cadgeometry "" "Geometry or geometry file (STL or CAD exchange format)" *necessary

scalefactor = double 1 "Geometry scaling factor"
inhomscale = vector (1 1 1) "Inhomogeneous scale factors for X, Y and Z direction respectively"
translate = vector (0 0 0) "Translation vector"
rollPitchYaw = vector (0 0 0) "Euler angles around X, Y and Z axis respectively"

createGetter
<<<PARAMETERSET
*/


public:
  ExternalGeometryFile( ParameterSetInput ip = Parameters() )
        : Base(ip.forward<Parameters>())
    {}

  std::string name() const override
  {
      auto n=Base::name();
      if (n.empty())
      {
          boost::optional<boost::filesystem::path> fn =
              p().geometry->filePath();
          if (fn.is_initialized())
          {
              n=fn->filename().stem().string();
          }
      }
      if (n.empty())
      {
          throw insight::Exception("the feature name must not be empty");
      }
      return n;
  }

  std::string cleanName() const
  {
      return snappyHexMeshFeats::cleanedName( this->name() );
  }

  virtual std::string fileName() const =0;
  
  virtual void writeTo(cad::FeaturePtr f, const boost::filesystem::path& fn) const =0;

  virtual void putIntoConstantTrisurface(
      const OpenFOAMCase& ofc,
      const boost::filesystem::path& location
      ) const
    {
        // boost::filesystem::path from( p().fileName->localFilePath() );
        boost::filesystem::path to(
            snappyHexMeshFeats::geometryDir(ofc, location)
            /fileName() );

        if (!exists(to.parent_path()))
            create_directories(to.parent_path());


        insight::SpatialTransformation trsf(
            p().translate, p().rollPitchYaw, p().scalefactor );

        std::cout
            << "transforming " << this->name()
            << " by " << trsf
            << " to " << to
            << std::endl;

        cad::FeaturePtr geo= cad::Transform::create(
            p().geometry->geometry(),
            cad::is_gp_Trsf(trsf)
        );

        arma::mat as=p().inhomscale;
        if ( arma::norm( as-vec3One(), 2 ) > SMALL )
        {
            geo=cad::InhomScale::create(geo, cad::matconst(as));
        }

        writeTo(
            geo,
            to
        );

        // writeSTL(
        //     readSTL(from, {&trsf}),
        //     to );
    }


};




namespace snappyHexMeshFeats
{



/**
 * Minimal base without own parameters.
 * ExternalGeometryFile<GeometryOnly>::Parameters contains only the geometry
 * and placement parameters (no feature name), e.g. for use in includedset.
 */
class GeometryOnly
{
public:
#include "snappyhexmesh__GeometryOnly__Parameters.h"
/*
PARAMETERSET>>> GeometryOnly Parameters

createGetter
<<<PARAMETERSET
*/
public:
  GeometryOnly( ParameterSetInput ip = Parameters() )
    : p_(ip.forward<Parameters>())
  {}

  virtual ~GeometryOnly() = default;

  virtual std::string name() const { return std::string(); }
};




class Feature;

typedef std::shared_ptr<Feature> FeaturePtr;
    



class Feature
{
public:
#include "snappyhexmesh__Feature__Parameters.h"
/*
PARAMETERSET>>> Feature Parameters

name = string "" "Name of the geometry feature"  *necessary

createGetter
<<<PARAMETERSET
*/
public:
  declareType ( "Feature" );

  declareDynamicClass ( Feature );

  Feature( ParameterSetInput ip = Parameters() );
  virtual void addIntoDictionary ( OFDictData::dict& sHMDict ) const =0;
  virtual void modifyFiles (
      const OpenFOAMCase& ofc,
      const boost::filesystem::path& location ) const;

  virtual bool producesPrismLayers() const;

  virtual std::string name() const;

  /**
   * names of the boundary patches, which snappyHexMesh will create from this feature
   * (empty for pure refinement features)
   */
  virtual std::set<std::string> createdPatches() const;
};



class Geometry
: public ExternalGeometryFile<Feature>
{
public:
#include "snappyhexmesh__Geometry__Parameters.h"
/*
PARAMETERSET>>> Geometry Parameters
inherits ExternalGeometryFile<Feature>::Parameters

minLevel = int 0 "Minimum refinement level"
maxLevel = int 4 "Maximum refinement level"
nLayers = int 2 "Number of prism layers"

zone = selectablesubset {{

 none set { }

 cellZone set {
  zoneName = string "" "name of the cell zone"
  selection = selection (inside outside) inside ""
 }

 faceZone set {
  zoneName = string "" "name of the face zone"
  faceType = selection (internal baffle boundary) internal ""
 }

}} none ""

#zoneName = string "" "If this is not an empty string, the mesh inside the geometry will be kept and assigned to a cell zone with this name."

regionRefinements = array [ set {
 regionname = string "" "Name of geometry region" *necessary
 minLevel = int 0 "Minimum refinement level"
 maxLevel = int 0 "Maximum refinement level"
} ]*0 "Refinement regions"

createGetter
<<<PARAMETERSET
*/

public:
  declareType("Geometry");

  Geometry(ParameterSetInput ip = Parameters() );

  std::string fileName() const override;
  void writeTo(cad::FeaturePtr f, const boost::filesystem::path& fn) const override;
  
  void addIntoDictionary(OFDictData::dict& sHMDict) const override;
  void modifyFiles(const OpenFOAMCase& ofc,
                   const boost::filesystem::path& location) const override;
  bool producesPrismLayers() const override;
  std::set<std::string> createdPatches() const override;

};




class PatchLayers
: public Feature
{
public:
#include "snappyhexmesh__PatchLayers__Parameters.h"
/*
PARAMETERSET>>> PatchLayers Parameters
inherits Feature::Parameters

nLayers = int 2 "Number of layers"

createGetter
<<<PARAMETERSET
*/


public:
  declareType("PatchLayers");

  PatchLayers(ParameterSetInput ip = Parameters() );

  void addIntoDictionary(OFDictData::dict& sHMDict) const override;
  bool producesPrismLayers() const override;
};




class ExplicitFeatureCurve
    : public ExternalGeometryFile<Feature>
{
public:
#include "snappyhexmesh__ExplicitFeatureCurve__Parameters.h"
/*
PARAMETERSET>>> ExplicitFeatureCurve Parameters
inherits ExternalGeometryFile<Feature>::Parameters

level = int 4 "Refinement level at curve"
distance = double 0 "Refinement distance"

createGetter
<<<PARAMETERSET
*/


public:
  declareType("ExplicitFeatureCurve");

  ExplicitFeatureCurve(ParameterSetInput ip = Parameters() );

  std::string fileName() const override;
  void writeTo(cad::FeaturePtr f, const boost::filesystem::path& fn) const override;

  void modifyFiles(const OpenFOAMCase& ofc,
                   const boost::filesystem::path& location) const override;

  void addIntoDictionary(OFDictData::dict& sHMDict) const override;
};




class RefinementRegion
  : public Feature
{
public:
#include "snappyhexmesh__RefinementRegion__Parameters.h"
/*
PARAMETERSET>>> RefinementRegion Parameters
inherits Feature::Parameters

dist = double 1e15 "Maximum distance for refinement"
mode = selection ( inside outside distance ) inside "Refinement mode"
level = int 1 "Refinement level"

createGetter
<<<PARAMETERSET
*/


public:
  declareType ( "RefinementRegion" );

  RefinementRegion (ParameterSetInput ip = Parameters() );

  /**
   * create entry into geometry subdict.
   * supply handle to title, since it is not always equal to name and there might be need to change it
   */
  virtual bool setGeometrySubdict ( OFDictData::dict& d, std::string& entryTitle ) const =0;
  void addIntoDictionary ( OFDictData::dict& sHMDict ) const override;
};




class RefinementBox
  : public RefinementRegion
{
public:
#include "snappyhexmesh__RefinementBox__Parameters.h"
/*
PARAMETERSET>>> RefinementBox Parameters
inherits insight::snappyHexMeshFeats::RefinementRegion::Parameters

min = vector (0 0 0) "Minimum corner of refinement box" *necessary
max = vector (1 1 1) "Maximum corner of refinement box" *necessary

createGetter
<<<PARAMETERSET
*/


public:
  declareType ( "RefinementBox" );

  RefinementBox (ParameterSetInput ip = Parameters() );

  bool setGeometrySubdict ( OFDictData::dict& d, std::string& entryTitle ) const override;
};




class RefinementCylinder
  : public RefinementRegion
{
public:
#include "snappyhexmesh__RefinementCylinder__Parameters.h"
/*
PARAMETERSET>>> RefinementCylinder Parameters
inherits insight::snappyHexMeshFeats::RefinementRegion::Parameters

point1 = vector (0 0 0) "Base point of the refinement cylinder" *necessary
point2 = vector (1 0 0) "Tip point of the refinement cylinder" *necessary
radius = double 1 "Radius of the refinement region" *necessary

createGetter
<<<PARAMETERSET
*/


public:
  declareType ( "RefinementCylinder" );

  RefinementCylinder (ParameterSetInput ip = Parameters() );

  bool setGeometrySubdict ( OFDictData::dict& d, std::string& entryTitle ) const override;
};



class RefinementSphere
  : public RefinementRegion
{
public:
#include "snappyhexmesh__RefinementSphere__Parameters.h"
/*
PARAMETERSET>>> RefinementSphere Parameters
inherits insight::snappyHexMeshFeats::RefinementRegion::Parameters

center = vector (0 0 0) "Center of the refinement sphere" *necessary
radius = double 1 "Radius of the refinement region" *necessary

createGetter
<<<PARAMETERSET
*/


public:
  declareType ( "RefinementSphere" );

  RefinementSphere (ParameterSetInput ip = Parameters() );

  bool setGeometrySubdict ( OFDictData::dict& d, std::string& entryTitle ) const override;
};




class RefinementGeometry
    : public ExternalGeometryFile<RefinementRegion>
{
public:
#include "snappyhexmesh__RefinementGeometry__Parameters.h"
/*
PARAMETERSET>>> RefinementGeometry Parameters
inherits ExternalGeometryFile<RefinementRegion>::Parameters

createGetter
<<<PARAMETERSET
*/


public:
  declareType("RefinementGeometry");

  RefinementGeometry(ParameterSetInput ip = Parameters() );

  std::string fileName() const override;
  void writeTo(cad::FeaturePtr f, const boost::filesystem::path& fn) const override;

  bool setGeometrySubdict(OFDictData::dict& d, std::string& entryTitle) const override;
  //   virtual void addIntoDictionary(OFDictData::dict& sHMDict) const;
  void modifyFiles(const OpenFOAMCase& ofc,
                   const boost::filesystem::path& location) const override;

};




class NearSurfaceRefinement
: public RefinementRegion
{
public:
  declareType("NearSurfaceRefinement");

  NearSurfaceRefinement(ParameterSetInput ip = Parameters() );

  bool setGeometrySubdict(OFDictData::dict& d, std::string& entryTitle) const override;
};




class NearTemplatePatchRefinement
  : public RefinementRegion
{
public:
#include "snappyhexmesh__NearTemplatePatchRefinement__Parameters.h"
/*
PARAMETERSET>>> NearTemplatePatchRefinement Parameters
inherits insight::snappyHexMeshFeats::RefinementRegion::Parameters

fileName = path "" "Path to geometry file (STL format)" *necessary

createGetter
<<<PARAMETERSET
*/

public:
  declareType ( "NearTemplatePatchRefinement" );

  NearTemplatePatchRefinement (ParameterSetInput ip = Parameters() );

  void modifyFiles ( const OpenFOAMCase& ofc,
                     const boost::filesystem::path& location ) const override;
  bool setGeometrySubdict ( OFDictData::dict& d, std::string& entryTitle ) const override;
};




}


struct RefinementLevel
{
    double L, delta, level;

    struct L_delta { double L; double delta; };
    struct L_level { double L; int level; };
    struct level_delta { double delta; int level; };
    RefinementLevel(const boost::variant<L_delta,L_level,level_delta>& input);
};


class snappyHexMeshConfiguration
    : public OpenFOAMCaseElement
{
public:
#include "snappyhexmesh__snappyHexMeshConfiguration__Parameters.h"
/*
PARAMETERSET>>> snappyHexMeshConfiguration Parameters
inherits OpenFOAMCaseElement::Parameters

doCastellatedMesh = bool true "Enable castellated meshing step"
doSnap = bool true "Enable snapping step"
doAddLayers = bool true "Enable layer addition step"
tlayer= double 0.5 "Layer thickness value"
erlayer = double 1.3 "Expansion ratio of layers"
relativeSizes = bool true "Whether tlayer specifies relative thickness (absolute thickness if set to false)"
nLayerIter= int 10 "Maximum number of layer iterations"
stopOnBadPrismLayer = bool false "Whether to stop of too few layers get extruded"

qualityCtrls = selection ( standard relaxed disabled ) relaxed "Select quality requirements"

PiM = array [ vector (0 0 0) "point inside mesh" ]*0 "One or more points inside meshing domain"
PiMZoneNames = array [ string "zone%d"
 "name of zone which is created from the PiM with the same index as this name.
 May contain %d as a placeholder of the zone index starting from one.
 If this list is shorter than the list of PiMs, the default 'zone%d' will be used for the remainder." ]*0
 "Names for the cell zones which are created by the according points in mesh."

features = array [
 dynamicclassconfig "insight::snappyHexMeshFeats::Feature" default "Geometry" "SnappyHexMesh feature"
]*0 "Mesh generation features" *necessary

doExplicitFeatureSnap = bool false "Disable/Enable snapping of explicit features (eMesh)"
doImplicitFeatureSnap = bool true "Disable/Enable snapping to implicit features"
nSmoothPatch = int 3 "Number of patch smoothing operations"

allowFreeStandingZoneFaces = bool true "allowFreeStandingZoneFaces"
    
createGetter
<<<PARAMETERSET
*/


public:
  declareType ( "snappyHexMeshConfiguration" );

  snappyHexMeshConfiguration ( OpenFOAMCase& c, ParameterSetInput ip = Parameters() );
  void addIntoDictionaries ( OFdicts& dictionaries ) const override;
  void modifyCaseOnDisk ( const OpenFOAMCase& cm, const boost::filesystem::path& location ) const override;

  static std::string category() { return "Meshing"; }

};




/**
 * names of all boundary patches, which snappyHexMesh will create from the features
 * in the given configuration. The patches already present in the
 * background mesh are not included.
 */
std::set<std::string> createdPatches(const snappyHexMeshConfiguration::Parameters& cfg);




void setStdCastellatedCtrls(OFDictData::dict& castellatedCtrls);
void setStdSnapCtrls(OFDictData::dict& snapCtrls);
void setStdLayerCtrls(OFDictData::dict& layerCtrls);
void setStdQualityCtrls(OFDictData::dict& qualityCtrls);
void setRelaxedQualityCtrls(OFDictData::dict& qualityCtrls);
void setDisabledQualityCtrls(OFDictData::dict& qualityCtrls);
void setNoQualityCtrls(OFDictData::dict& qualityCtrls);




double computeFinalLayerThickness(double totalLayerThickness, double expRatio, int nlayer);




void reconstructParMesh
(
  const OpenFOAMCase& ofc,
  const boost::filesystem::path& location
);




void snappyHexMesh
(
  const OpenFOAMCase& ofc, 
  const boost::filesystem::path& location, 
//   const OFDictData::list& PiM,
//   const std::vector<snappyHexMeshFeats::FeaturePtr>& ops,
//   snappyHexMeshOpts::Parameters const& p = snappyHexMeshOpts::Parameters(),
  const snappyHexMeshConfiguration::Parameters &p,
  bool overwrite=true,
  bool isalreadydecomposed=false,
  bool keepdecomposedafterfinish=false,
  ProgressDisplayer* progress=nullptr,
  std::function<void(OFDictData::dict&)> sHMDictModifier = std::function<void(OFDictData::dict&)>()
);


void createPrismLayers
(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& casePath,
    double finalLayerThickness,
    bool relativeSizes,
    const PatchLayers& nLayers,
    double expRatio,
    bool twodForExtrusion = false,
    bool isalreadydecomposed = false,
    bool keepdecomposedafterfinish = false,
    ProgressDisplayer* progress = nullptr
);

}

#endif // INSIGHT_SNAPPYHEXMESH_H
