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

#ifndef INSIGHT_CAD_CADFEATURE_H
#define INSIGHT_CAD_CADFEATURE_H

#include <set>
#include <map>
#include <string>
#include <vector>
#include <memory>

#include "base/boost_include.h"
#include "base/spatialtransformation.h"
#include "cadtypes.h"

#ifndef Q_MOC_RUN
#include "boost/functional/hash.hpp"
//#include "boost/enable_shared_from_this.hpp"
#endif

#include "base/linearalgebra.h"
#include "base/factory.h"

#include "occinclude.h"
#include "TopTools_ListOfShape.hxx"

#include "astbase.h"

#include "featureset.h"
#include "datum.h"
#include "parser_fwd.h"
#include "spirit_fwd.h"

#include "parameterlisthash.h"
#include "featurecache.h"
#include "subshapenumbering.h"

namespace insight 
{

class PathParameter;

namespace cad 
{
  class Feature;
  class Datum;
}
}

namespace insight 
{
namespace cad 
{
  



  
/* \mainpage
 * 
 * \section cad CAD
 * The CAD module of Insight CAE
 * 
 * \subsection cadparser CAD parser
 * Reference of the CAD parser language
 */


// class DatumPlane;
// class Feature;



std::ostream& operator<<(std::ostream& os, const Feature& m);

struct FeatureCmdInfo
{
    std::string command_;
    std::string signature_;
    std::string documentation_;
    
    FeatureCmdInfo
    (
        std::string command,
        std::string signature,
        std::string documentation
    );
};
typedef std::vector<FeatureCmdInfo> FeatureCmdInfoList;

class FreelyIndexedMapOfShape
 : public std::map<int, TopoDS_Shape>
{
public:
    void Add(const TopoDS_Shape& s, int index=-1);
    bool contains (const TopoDS_Shape& K)  const;
    const  TopoDS_Shape& FindKey (const Standard_Integer I)  const;
    const  TopoDS_Shape& operator () (const Standard_Integer I)  const;
    int FindIndex (const TopoDS_Shape& K)  const;
    int getMaxIndex() const;
};



typedef std::vector<vtkSmartPointer<vtkProp> >  VTKActorList;




template<class SourceContainer, class TargetContainer, class TrsfFunction>
void copyDatumItems(
    const SourceContainer& source, TargetContainer& target,
    TrsfFunction tr, const std::string& lbl,
    const std::string& prefix = std::string(),
    std::set<std::string> excludes = {},
    std::set<std::string> enforce = {} )
{
    for (const auto& e: source)
    {
        if (excludes.count(e.first)==0)
        {
            if (
                (target.find(prefix+e.first)!=target.end())
                && !enforce.count(e.first) )
            {
                throw insight::Exception(lbl+" "+prefix+e.first+" already present!");
            }

            target[prefix+e.first]=tr(e.second);
        }
    }
}




/**
 * @brief The BOM class
 * a flattenend list of components the comprise the feature
 */
class BOM
    : public std::set<ConstFeaturePtr>
{
public:
    void report(std::ostream& os) const;
};




class DescriptionWithParameters
    : public std::vector<ScalarPtr>
{
    std::string template_;
public:
    DescriptionWithParameters(
        const std::string& templ,
        const std::vector<ScalarPtr>& args );

    std::string toString() const;
    operator std::string() const;
};





struct BOMDescriptionData
{
    DescriptionWithParameters
        typeDescription_;

    boost::optional<DescriptionWithParameters>
        customizationDescription_;

    BOMDescriptionData(
        DescriptionWithParametersPtr td,
        DescriptionWithParametersPtr cd );

    std::string typeDescription() const;
    boost::optional<std::string> customizationDescription() const;
    std::string toString() const;
    operator std::string() const;
};



struct TesselationResolution
{
    enum Specification { Relative, Absolute } specification;
    ScalarPtr value;

    static TesselationResolution absolute(double res);
};

typedef boost::optional<TesselationResolution> ResoArg;



/**
 * Base class of all CAD modelling features
 */
class Feature
: public ASTBase,
  public DependencySource,
  public std::enable_shared_from_this<Feature>
{
  
  friend class ParameterListHash;


  
public:
  
  struct View
  {
    TopoDS_Shape visibleEdges, hiddenEdges;
    std::shared_ptr<TopTools_ListOfShape> crossSections;
    /**
     * 2D size of projection
     */
    double width, height;
    /**
     * center of features
     */
    double drawing_ctr_x=0, drawing_ctr_y=0;
    /**
     * placement on drawing
     */
    double insert_x=0, insert_y=0;
  };
  typedef std::map<std::string, View> Views;
  
  typedef std::map<std::string, double> RefValuesList;
  typedef std::map<std::string, arma::mat> RefPointsList;
  typedef std::map<std::string, arma::mat> RefVectorsList;
  
protected :
  // needs to be unset, if this shape is used as a tool to create another shape
  mutable bool isleaf_;
  
  mutable std::shared_ptr<GProp_GProps> volprops_;
  
private:
  // the shape
  // shall only be accessed via the shape() function, which triggers the build function if needed
  TopoDS_Shape shape_;

  void performTriangulationBuilding(TesselationResolution res) const;

protected:
  // all the (sub) TopoDS_Shapes in 'shape'
  std::unique_ptr<SubshapeNumbering> idx_;


  SubfeatureMap providedSubshapes_;
  FeatureSetPtrMap providedFeatureSets_;
  DatumPtrMap providedDatums_;
  
  RefValuesList refvalues_;
  RefPointsList refpoints_;
  RefVectorsList refvectors_;
  
  boost::optional<TesselationResolution> visresolution_;
  ScalarPtr density_;
  ScalarPtr areaWeight_;
  
  /**
   * symbol name of this feature in the defining model
   */
  std::string featureSymbolName_;

  boost::optional<BOMDescriptionData> BOMDescription_;
  
  void updateVolProps() const;
  virtual void setShape(const TopoDS_Shape& shape);

  /**
   * set the result to a discrete (triangulated) surface
   * and mark this feature as discrete geometry (see isDiscrete()).
   */
  void setDiscreteShape(vtkSmartPointer<vtkPolyData> surface);

  /**
   * Result caching across rebuilds.
   * If isCacheable() returns true, a feature whose hash matches that of
   * a live, already built feature of the same type takes over that
   * feature's results via copyResultsFrom() instead of calling build().
   */
  virtual bool isCacheable() const;

  /**
   * Copies the build products (shape, subshapes, feature sets, datums,
   * reference values) from o. Inputs (including density, area weight,
   * visualization resolution, BOM description and leaf state) are kept.
   * Derived classes with additional result members need to override
   * this and call the base implementation.
   */
  virtual void copyResultsFrom(const Feature& o);

  bool restoreFromCache() override;
  void storeInCache() override;
  
  
  static std::mutex step_read_mutex_;
  void setShapeFromFile(const boost::filesystem::path& filepath);

  Feature();
  Feature(const Feature& o);
  Feature(const Feature&o, TreeCloneMap& tcm);

  void setLocalCoordinateSystem(
        const arma::mat& O,
        const arma::mat& ex,
      const arma::mat& ez=vec3(0,0,1) );

public:
  declareType("Feature");

  declareStaticFunctionTableWithArgs(
      insertrule,
      void,
      LIST(parser::ISCADParser&),
      LIST(parser::ISCADParser& ruleset));

  declareStaticFunctionTable(
    ruleDocumentation,
    FeatureCmdInfoList );

  virtual ~Feature();

  inline bool isleaf() const { return isleaf_; }
  inline void unsetLeaf() const { isleaf_=false; }
    
  void setFeatureSymbolName( const std::string& name);
  bool isAnonymous() const;
  std::string featureSymbolName() const;
  std::string label() const override;
  
  virtual void setAbsoluteVisResolution( ScalarPtr r );
  virtual void setRelativeVisResolution( ScalarPtr r );
  boost::optional<TesselationResolution> visResolution() const;

  virtual void setDensity(ScalarPtr rho);
  virtual double density() const;
  
  virtual void setAreaWeight(ScalarPtr rho);
  virtual double areaWeight() const;

  insight::CoordinateSystem getLocalCoordinateSystem() const;
  
  virtual double mass(double density_ovr=-1., double aw_ovr=-1.) const;
  
  void checkForBuildDuringAccess() const override;
  void invalidate() override;
    
  inline const DatumPtrMap& providedDatums() const 
    { checkForBuildDuringAccess(); return providedDatums_; }
    
  FeaturePtr subshape(const std::string& name);
  FeatureSetPtr providedFeatureSet(const std::string& name);

  virtual boost::spirit::qi::default_symbols<char, FeatureSetPtr> featureSymbols(EntityType et) const;
  
  inline const SubfeatureMap& providedSubshapes() const // caused failure with phx::bind!
    { checkForBuildDuringAccess(); return providedSubshapes_; }
  
  Feature& operator=(const Feature& o);
  
  bool operator==(const Feature& o) const;

  void nameFeatures();
  void extractReferenceFeatures();
  
  const TopoDS_Face& face(FeatureID i) const;
  const TopoDS_Edge& edge(FeatureID i) const;
  const TopoDS_Vertex& vertex(FeatureID i) const;
  const TopoDS_Solid& subsolid(FeatureID i) const;

  FeatureID solidID(const TopoDS_Shape& f) const;
  FeatureID faceID(const TopoDS_Shape& f) const;
  FeatureID edgeID(const TopoDS_Shape& e) const;
  FeatureID vertexID(const TopoDS_Shape& v) const;
  
  GeomAbs_CurveType edgeType(FeatureID i) const;
  GeomAbs_SurfaceType faceType(FeatureID i) const;
  
  arma::mat vertexLocation(FeatureID i) const;
  arma::mat edgeCoG(FeatureID i) const;
  arma::mat faceCoG(FeatureID i) const;
  arma::mat subsolidCoG(FeatureID i) const;
  double subsolidVolume(FeatureID i) const;
  
  /**
   * returns the center of gravity of the shape volume
   */
  virtual arma::mat modelCoG(double density_ovr=-1.) const;
  
  /**
   * returns the center of gravity of the shape surface
   */
  virtual arma::mat surfaceCoG(double areaWeight_ovr=-1.) const;

  /**
   * returns selected axes of inertia of the model surface only
   */
  virtual arma::mat surfaceInertia(int axis=0) const;
  
  /**
   * rough estimate of the memory in bytes, which is occupied by the build
   * results (topology, geometry, triangulation, subshape numbering).
   * Does not trigger a build. Used for limiting the feature cache.
   */
  size_t resultMemoryEstimate() const;

  virtual double modelVolume() const;
  virtual double modelSurfaceArea() const;
  virtual double minDist(const arma::mat& p) const;
  virtual double maxVertexDist(const arma::mat& p) const;
  virtual double maxDist(const arma::mat& p) const;

  /**
   * return  the inertia tensor with respect to the current CS and the global origin
   */
  virtual arma::mat modelInertia(double density_ovr=-1.) const;
  
  bool hasTriangulation() const;
  void createTriangulation(
      ResoArg deflection = ResoArg() ) const;

  /**
   * return bounding box of model
   * first col: min point
   * second col: max point
   */
  arma::mat modelBndBox(
      ResoArg deflection = ResoArg() ) const;

  /**
   * @brief modelBndBoxSize
   * @param deflection
   * @return
   * max point-min point, i.e. vector across diagonal
   */
  arma::mat modelBndBoxSize(
      ResoArg deflection = ResoArg() ) const;

  std::pair<CoordinateSystem,arma::mat> orientedModelBndBox(
      ResoArg deflection = ResoArg() ) const;

  std::pair<CoordinateSystem,arma::mat> orientedModelBndBoxSize(
      ResoArg deflection = ResoArg() ) const;

  arma::mat faceNormal(FeatureID i) const;
  arma::mat averageFaceNormal() const;

  FeatureSetData allVerticesSet() const;
  FeatureSetData allEdgesSet() const;
  FeatureSetData allFacesSet() const;
  FeatureSetData allSolidsSet() const;

  FeatureSetPtr allOf(cad::EntityType et) const;
  FeatureSetPtr vertexAt(const arma::mat& p) const;
  FeatureSetPtr allVertices() const;
  FeatureSetPtr allEdges() const;
  FeatureSetPtr allFaces() const;
  FeatureSetPtr allSolids() const;

  FeatureSetPtr find(FeatureSetPtr fs) const;
  
  FeatureSetData query_vertices(FilterPtr filter) const;
  FeatureSetData query_vertices(const std::string& queryexpr, const FeatureSetParserArgList& refs=FeatureSetParserArgList()) const;
  FeatureSetData query_vertices_subset(const FeatureSetData& fs, FilterPtr filter) const;
  FeatureSetData query_vertices_subset(const FeatureSetData& fs, const std::string& queryexpr, const FeatureSetParserArgList& refs) const;
  
  FeatureSetData query_edges(FilterPtr filter) const;
  FeatureSetData query_edges(const std::string& queryexpr, const FeatureSetParserArgList& refs=FeatureSetParserArgList()) const;
  FeatureSetData query_edges_subset(const FeatureSetData& fs, FilterPtr filter) const;
  FeatureSetData query_edges_subset(const FeatureSetData& fs, const std::string& queryexpr, const FeatureSetParserArgList& refs) const;
  
  FeatureSetData query_faces(FilterPtr filter) const;
  FeatureSetData query_faces(const std::string& queryexpr, const FeatureSetParserArgList& refs=FeatureSetParserArgList()) const;
  FeatureSetData query_faces_subset(const FeatureSetData& fs, FilterPtr filter) const;
  FeatureSetData query_faces_subset(const FeatureSetData& fs, const std::string& queryexpr, const FeatureSetParserArgList& refs) const;
  
  FeatureSetData query_solids(FilterPtr filter) const;
  FeatureSetData query_solids(const std::string& queryexpr, const FeatureSetParserArgList& refs=FeatureSetParserArgList()) const;
  FeatureSetData query_solids_subset(const FeatureSetData& fs, FilterPtr filter) const;
  FeatureSetData query_solids_subset(const FeatureSetData& fs, const std::string& queryexpr, const FeatureSetParserArgList& refs) const;
  
  FeatureSet verticesOfEdge(const FeatureID& e) const;
  FeatureSet verticesOfEdges(const FeatureSet& es) const;
  
  FeatureSet verticesOfFace(const FeatureID& f) const;
  FeatureSet verticesOfFaces(const FeatureSet& fs) const;

  void saveAs
  (
    const boost::filesystem::path& filename,
    const std::vector<boost::fusion::vector2<std::string, FeatureSetPtr> >& namedfeats
      = std::vector<boost::fusion::vector2<std::string, FeatureSetPtr> >()
  ) const;
  
  void exportSTL(const boost::filesystem::path& filename, double abstol=5e-5, bool binary=true) const;
  static void exportEMesh(const boost::filesystem::path& filename, const FeatureSet& fs, double abstol=1e-3, double maxlen=1e10);
  
  operator const TopoDS_Shape& () const;
  const TopoDS_Shape& shape() const;

  View createView
  (
    const arma::mat p0,
    const arma::mat n,
    bool section,
    const arma::mat up=arma::mat(),
    bool poly=false,
    bool skiphl=false
  ) const;
  
  friend std::ostream& operator<<(std::ostream& os, const Feature& m);

  
  virtual bool isSingleEdge() const;
  virtual bool isSingleOpenWire() const;
  virtual bool isSingleClosedWire() const;
  virtual bool isSingleWire() const;
  virtual bool isSingleFace() const;
  virtual bool isSingleVolume() const;

  virtual TopoDS_Edge asSingleEdge() const;
  virtual TopoDS_Wire asSingleOpenWire() const;
  virtual TopoDS_Wire asSingleClosedWire() const;
  virtual TopoDS_Wire asSingleWire() const;
  virtual TopoDS_Face asSingleFace() const;
  virtual TopoDS_Shape asSingleVolume() const;
  
  void copyDatums(
      const Feature& m1,
      const std::string& prefix=std::string(),
      std::set<std::string> excludes = {} );

  void copyDatumsTransformed(
      const Feature& m1,
      const gp_Trsf& trsf,
      const std::string& prefix=std::string(),
      std::set<std::string> excludes = {} );

  virtual const RefValuesList& getDatumScalars() const;
  virtual double getDatumScalar(const std::string& name="") const;
  virtual const RefPointsList& getDatumPoints() const;
  virtual arma::mat getDatumPoint(const std::string& name="") const;
  virtual const RefVectorsList& getDatumVectors() const;
  virtual arma::mat getDatumVector(const std::string& name="") const;
  
  virtual void write(std::ostream& file) const;
  virtual void write(const boost::filesystem::path& file) const;
  virtual void read(std::istream& file);
  virtual void read(const boost::filesystem::path& file);
  
  /**
   * whether this feature does not create or alters geometry but only transforms it.
   * Return false e.g. four compound or transform
   */
  virtual bool isTransformationFeature() const;
  virtual gp_Trsf transformation() const;


  /**
   * @brief generateScriptCommand
   * This API needs is conceptually incomplete.
   * currently only used to save constrained sketch scripts without external dependencies
   * everything else is unsupported.
   * @return
   */
  virtual std::string generateScriptCommand() const;

  struct TopologicalProperties
  {
      int nVertices, nEdges, nFaces, nShells, nSolids;
      bool onlyEdges() const;
  };
  TopologicalProperties topologicalProperties() const;


  bool pointIsInsideVolume(const arma::mat& p, bool onBoundary=false) const;

  virtual VTKActorList createVTKActors() const;

  Handle(Poly_Triangulation) triangulation(double tol=1e-3) const;
  vtkSmartPointer<vtkPolyData> triangulationToVTK(double tol=1e-3) const;

  /**
   * @brief samplePoints
   * points on the geometry in global coordinates, xyz interleaved.
   * These are the nodes of the triangulation (see triangulation()) and,
   * for non-discrete features, additionally the vertices and points
   * of the discretized edges (so that wire-only features are covered as well).
   * For BRep features, the result approximates the geometry within the deflection.
   * @param tol
   * deflection, relative to the bounding box size
   */
  std::vector<double> samplePoints(double tol=1e-3) const;

  void setBOMDescription(
      const BOMDescriptionData &desc );

  virtual boost::optional<BOMDescriptionData> BOMDescription() const;
  virtual void addToBOM(BOM& bom) const;

};


typedef boost::fusion::vector3<double, arma::mat, arma::mat> Mass_CoG_Inertia;

Mass_CoG_Inertia compoundProps(const std::vector<std::shared_ptr<Feature> >& feats, double density_ovr=-1., double aw_ovr=-1.);

arma::mat rotTrsf(const gp_Trsf& tr);
arma::mat transTrsf(const gp_Trsf& tr);




class SingleFaceFeature
: public Feature
{
public:
  using Feature::Feature;

  virtual bool isSingleCloseWire() const;
  virtual TopoDS_Wire asSingleClosedWire() const;
  virtual bool isSingleFace() const;
};


class SingleVolumeFeature
: public Feature
{
public:
  using Feature::Feature;

  virtual bool isSingleVolume() const;
};



}

/**
 * @brief make_filepath
 * insert a CAD feature mesh as STL file
 * @param ft
 * @param originalFilePath
 * @return
 */
std::shared_ptr<PathParameter> make_filepath(
        cad::FeaturePtr ft,
        const boost::filesystem::path& originalFilePath);


}

#endif // INSIGHT_CAD_SOLIDMODEL_H
