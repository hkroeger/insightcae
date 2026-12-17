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

#include "TopAbs_State.hxx"
#include "BRepAdaptor_Curve.hxx"
#include "GCPnts_QuasiUniformDeflection.hxx"
#include "TopTools_IndexedMapOfShape.hxx"
#include "parser.h"
#include "base/exception.h"
#include "base/warningdispatcher.h"
#include "base/linearalgebra.h"
#include "base/spatialtransformation.h"
#include "boost/filesystem/operations.hpp"
#include "base/zipfile.h"
#include "cadparameters/constantscalar.h"
#include "cadtypes.h"
#include "geotest.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <memory>

#include "cadfeature.h"
#include "datum.h"
#include "openfoam/openfoamtools.h"
#include "sketch.h"
#include "cadfeatures/transform.h"
#include "base/tools.h"

#include "cadexception.h"
#include "boost/foreach.hpp"
#include <boost/iterator/counting_iterator.hpp>
#include "boost/make_shared.hpp"

#include "dxfwriter.h"
#include "featurefilter.h"
#include "featureset.h"
#include "gp_Cylinder.hxx"

#include <BRepLib_FindSurface.hxx>
#include <BRepCheck_Shell.hxx>
#include <numeric>
#include <string>
#include "BRepOffsetAPI_NormalProjection.hxx"
#include "HLRBRep_PolyHLRToShape.hxx"
#include "HLRBRep_PolyAlgo.hxx"
#include "GProp_PrincipalProps.hxx"
#include "Standard_Transient.hxx"
// #include "Standard_Transient_proto.hxx"
#include "CDM_Document.hxx"
// #include "MMgt_TShared.hxx"
#include "TopTools_DataMapOfIntegerShape.hxx"
#include "BRepClass3d_SolidClassifier.hxx"
#include "openfoam/openfoamdict.h"

#include "TColStd_SequenceOfTransient.hxx"
#include "TColStd_HSequenceOfTransient.hxx"


#include "BRepBuilderAPI_Copy.hxx"
#include "vtkCellArray.h"

#if (OCC_VERSION_MAJOR<7)
#include "compat/Bnd_OBB.hxx"
#include "compat/BRepBndLib.hxx"
#include "Poly_Triangulation.hxx"
#else
#include "StdPrs_ToolTriangulatedShape.hxx"
#include "Bnd_OBB.hxx"
#include "BRepBndLib.hxx"
#endif

#include "base/parameters/pathparameter.h"

#include "featurefilters/same.h"

#include "TDocStd_Application.hxx"
#include "XCAFDoc_ShapeTool.hxx"
#include "XCAFDoc_DocumentTool.hxx"

#include "cadfeatures/importsolidmodel.h"

#include "ivtkoccshape.h"

#include <vtkSmartPointer.h>
#include <vtkPolyDataMapper.h>
#include <vtkMapper.h>

#include "Poly.hxx"
#include "Poly_ListOfTriangulation.hxx"

#include "openfoam/openfoamdict.h"

#include "occtools.h"

namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;


namespace insight 
{
namespace cad 
{






std::ostream& operator<<(std::ostream& os, const Feature& m)
{
  os<<"ENTITIES\n================\n\n";
  BRepTools::Dump(m.shape(), os);
  os<<"\n================\n\n";
  return os;
}


FeatureCmdInfo::FeatureCmdInfo
(
    std::string command,
    std::string signature,
    std::string documentation
)
: command_(command), 
  signature_(signature), 
  documentation_(documentation)
{}


void FreelyIndexedMapOfShape::Add(const TopoDS_Shape& s, int index)
{
    // ensure that entity is only contained once
    int i=FindIndex(s);
    if (i>0) erase(find(i));
    
    if (index<=0) index=getMaxIndex()+1;
    
    (*this)[index]=s;
}

bool FreelyIndexedMapOfShape::contains (const TopoDS_Shape& K)  const
{
    return FindIndex(K)>0;
}

const TopoDS_Shape& FreelyIndexedMapOfShape::FindKey (const Standard_Integer I)  const
{
    const_iterator i=find(I);
    if (i==end())
        throw insight::Exception(boost::str(boost::format("No shape with tag %d") % I));
    return i->second;
}

const  TopoDS_Shape& FreelyIndexedMapOfShape::operator() (const Standard_Integer I)  const
{
    return FindKey(I);
} 

int FreelyIndexedMapOfShape::FindIndex (const TopoDS_Shape& K)  const
{
    if (size()==0) return -1;
    
    int k=-1;
    for (const value_type& i: *this)
    {
        if (K.IsSame(i.second))
        {
            if (k>=0)
            {
                insight::Warning(
                    boost::str(boost::format("Multiple keys for shape! (at least at %d and %d)") % k % i.first)
                );
//                 return k;
            }
//             else
//             {
                k=i.first;
//             }
        }
    }
    return k;
}

int FreelyIndexedMapOfShape::getMaxIndex() const
{
    if (size()==0)
    {
        return 0;
    }
    else
    {
        return rbegin()->first;
    }
}


TesselationResolution
TesselationResolution::absolute(double res)
{
    return TesselationResolution{
            Absolute, scalarconst(res) };
}
    

defineType(Feature);
//defineFactoryTableNoArgs(Feature);
//addToFactoryTable(Feature, Feature);

defineStaticFunctionTableWithArgs(
    Feature,
    insertrule,
    void,
    LIST(insight::cad::parser::ISCADParser& ruleset),
    LIST(ruleset) );

defineStaticFunctionTable(
    Feature,
    ruleDocumentation,
    FeatureCmdInfoList );





std::mutex Feature::step_read_mutex_;


void Feature::setShapeFromFile(const boost::filesystem::path& filename)
{
    std::string ext=filename.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

    if (ext==".brep")
    {
        BRep_Builder bb;
        TopoDS_Shape s;
        BRepTools::Read(s, filename.string().c_str(), bb);
        BRepTools::Clean(s);
        setShape(s);
    }
    else if ( (ext==".igs") || (ext==".iges") )
    {
        IGESControl_Controller::Init();
        Interface_Static::SetIVal("read.surfacecurve.mode",3);
        //        Interface_Static::SetIVal ("read.precision.mode",1);
        //        Interface_Static::SetRVal("read.precision.val",0.001);

        IGESControl_Reader igesReader;

        igesReader = IGESControl_Reader();
        igesReader.SetReadVisible( true );
        igesReader.ReadFile(filename.string().c_str());
        igesReader.PrintCheckLoad(false, IFSelect_ItemsByEntity);

        igesReader.TransferRoots();

        setShape(igesReader.OneShape());
    }
    else if ( (ext==".stp") || (ext==".step") )
    {
        TopoDS_Shape res;
        {
            std::lock_guard<std::mutex> guard(step_read_mutex_);

            // import STEP
            STEPControl_Reader reader;
            reader.ReadFile(filename.string().c_str());
            reader.TransferRoots();

            res=reader.OneShape();
        }
        // set shape
        setShape(res);

        //        // now detect named features
        //        //
        //        cout<<"detecting names"<<endl;

        //        typedef std::map<std::string, FeatureSetPtr> Feats;
        //        Feats feats;

        //        Handle(TColStd_HSequenceOfTransient) shapeList = reader.GiveList("xst-model-all");
        //        reader.TransferList(shapeList);


        //        const Handle(XSControl_WorkSession) & theSession = reader.WS();
        //        const Handle(XSControl_TransferReader) & aReader = theSession->TransferReader();
        //        const Handle(Transfer_TransientProcess) & tp = aReader->TransientProcess();

        //        for(int i=1; i <= shapeList->Length(); i++)
        //        {
        //            Handle(Standard_Transient) transient = shapeList->Value(i);
        //            TopoDS_Shape shape = TransferBRep::ShapeResult(tp, transient);
        //            if(!shape.IsNull())
        //            {
        //                Handle(Standard_Transient) anEntity = aReader->EntityFromShapeResult(shape, 1);
        //                if(!anEntity.IsNull())
        //                {
        //                    Handle(StepRepr_RepresentationItem) entity = Handle(StepRepr_RepresentationItem)::DownCast(anEntity);
        //                    if(!entity.IsNull())
        //                    {
        //                        if (!entity->Name()->IsEmpty())  // found named entity
        //                        {
        //                            std::string n(entity->Name()->ToCString());
        //                            if (shape.ShapeType()==TopAbs_FACE)
        //                            {
        //                                std::vector<FeatureID> ids;
        //                                for(TopExp_Explorer ex(res, TopAbs_FACE); ex.More(); ex.Next())
        //                                {
        //                                    TopoDS_Face f=TopoDS::Face(ex.Current());
        //                                    if (f.IsPartner(shape))
        //                                    {
        //                                        ids.push_back(faceID(f));
        ////                                        std::cout<<"MATCH! face id="<<(ids.back())<<std::endl;
        //                                    }
        //                                }
        //                                if (ids.size()==0)
        //                                {
        //                                    insight::Warning("could not identify named face in model! (face named \""+n+"\")");
        //                                }
        //                                else
        //                                {
        //                                    std::string name="face_"+n;
        //                                    if (feats.find(name)==feats.end())
        //                                        feats[name].reset(new FeatureSet(shared_from_this(), Face));
        //                                    for (const FeatureID& i: ids)
        //                                    {
        //                                        feats[name]->add(i);
        //                                    }
        //                                }
        //                            }
        //                            else if (shape.ShapeType()==TopAbs_SOLID)
        //                            {
        //                                std::vector<FeatureID> ids;
        //                                for(TopExp_Explorer ex(res, TopAbs_SOLID); ex.More(); ex.Next())
        //                                {
        //                                    TopoDS_Solid f=TopoDS::Solid(ex.Current());
        //                                    if (f.IsPartner(shape))
        //                                    {
        //                                        ids.push_back(solidID(f));
        ////                                        std::cout<<"MATCH! solid id="<<ids.back()<<std::endl;
        //                                    }
        //                                }
        //                                if (ids.size()==0)
        //                                {
        //                                    insight::Warning("could not identify named solid in model! (solid named \""+n+"\")");
        //                                }
        //                                else
        //                                {
        //                                    std::string name="solid_"+n;
        //                                    if (feats.find(name)==feats.end())
        //                                        feats[name].reset(new FeatureSet(shared_from_this(), Solid));
        //                                    for (const FeatureID& i: ids)
        //                                    {
        //                                        feats[name]->add(i);
        //                                    }
        //                                }
        //                            }
        //                        }
        //                    }
        //                }
        //            }
        //        }


        //        for (Feats::value_type& f: feats)
        //        {
        //            providedFeatureSets_[f.first]=f.second;
        //            providedSubshapes_[f.first].reset(new Feature(f.second));
        //        }

    }
    else if ( ext==".emesh" )
    {
        insight::eMesh emd;

        {
            std::shared_ptr<std::string> fc;
            std::shared_ptr<std::istream> f;
            if (!boost::filesystem::exists(filename))
            {
                boost::filesystem::path fn2(filename.string()+".gz");
                if (boost::filesystem::exists(fn2))
                {
                    auto unz=ZipFile(fn2).uncompressFiles();
                    insight::assertion(
                        unz.size()==1,
                        "expected a single file in archive %s, got %d",
                        fn2.string().c_str(), unz.size() );

                    fc=unz.begin()->second;
                    f=std::make_shared<std::istringstream>(*fc);
                }
                else
                    throw insight::Exception(
                            "neither %s nor %s found",
                            filename.string().c_str(),
                            fn2.string().c_str()
                        );
            }
            else
            {
                f=std::make_shared<std::ifstream>(filename.string());
            }

            readOpenFOAMEMesh(*f, emd);
        }

        BRep_Builder bb;
        TopoDS_Compound result;
        bb.MakeCompound ( result );

        for (auto& e: emd.edges())
        {
            if (e.first!=e.second)
            {
                bb.Add(
                    result,
                    BRepBuilderAPI_MakeEdge(
                        to_Pnt(emd.points()[e.first]),
                        to_Pnt(emd.points()[e.second]) ).Edge()
                    );
            }
        }

        setShape(result);
    }
    else
    {
        throw insight::Exception("Unknown import file format! (Extension "+ext+")");
        //     return TopoDS_Shape();
    }
}



void Feature::updateVolProps() const
{
  if (!volprops_)
  {
    volprops_.reset(new GProp_GProps());
    BRepGProp::VolumeProperties(shape(), *volprops_);
  }
}




void Feature::setShape(const TopoDS_Shape& shape)
{
  volprops_.reset();
  shape_=shape;
  nameFeatures();
  setValid();
}




Feature::Feature()
: isleaf_(true),
//   density_(1.0),
//   areaWeight_(0.0),
  featureSymbolName_()
{
    setLocalCoordinateSystem(
        vec3Zero(),
        vec3X(), vec3Z() );
}




Feature::Feature(const Feature& o)
: ASTBase(o),
  isleaf_(true),
  providedSubshapes_(o.providedSubshapes_),
  providedFeatureSets_(o.providedFeatureSets_),
  providedDatums_(o.providedDatums_),
  density_(o.density_),
  areaWeight_(o.areaWeight_),
  featureSymbolName_(o.featureSymbolName_),
  BOMDescription_(o.BOMDescription_),
    visresolution_(o.visresolution_)
{
  setShape(o.shape_);
}



Feature::Feature(const Feature &o, TreeCloneMap &tcm)
: BOMDescription_(o.BOMDescription_),
    visresolution_(o.visresolution_)
{}


void Feature::setLocalCoordinateSystem(
    const arma::mat& O,
    const arma::mat& ex,
    const arma::mat& ez )
{
    insight::CoordinateSystem cs(O, ex, ez);
    refpoints_["O"]=cs.origin;
    refvectors_["EX"]=cs.ex;
    refvectors_["EY"]=cs.ey;
    refvectors_["EZ"]=cs.ez;
    providedDatums_["XY"]=std::make_shared<DatumPlane>(
        cad::matconst(cs.origin), cad::matconst(cs.ez), cad::matconst(cs.ey)
        );
    providedDatums_["XZ"]=std::make_shared<DatumPlane>(
        cad::matconst(cs.origin), cad::matconst(cs.ey), cad::matconst(cs.ex)
        );
    providedDatums_["YZ"]=std::make_shared<DatumPlane>(
        cad::matconst(cs.origin), cad::matconst(cs.ex), cad::matconst(cs.ey)
        );
}



Feature::~Feature()
{
  cache.release(hash_, this);
}




void Feature::setFeatureSymbolName( const std::string& name)
{
  featureSymbolName_ = name;
}

bool Feature::isAnonymous() const
{
  return featureSymbolName_.empty();
}

std::string Feature::featureSymbolName() const
{
    return isAnonymous() ?
            ("anonymous_"+type()) :
             featureSymbolName_;
}

string Feature::label() const
{
    return featureSymbolName();
}


void Feature::setAbsoluteVisResolution( ScalarPtr r )
{
    visresolution_=TesselationResolution{
        TesselationResolution::Absolute, r};
}


void Feature::setRelativeVisResolution( ScalarPtr r )
{
    visresolution_=TesselationResolution{
        TesselationResolution::Relative, r};
}

boost::optional<TesselationResolution> Feature::visResolution() const
{
    return visresolution_;
}


void Feature::setDensity(ScalarPtr rho) 
{ 
  density_=rho; 
}
  

double Feature::density() const 
{ 
  if (density_)
    return density_->value(); 
  else
    return 1.0;
}

void Feature::setAreaWeight(ScalarPtr rho) 
{ 
  areaWeight_=rho; 
}

double Feature::areaWeight() const 
{ 
  if (areaWeight_)
    return areaWeight_->value(); 
  else
    return 0.0;
}

CoordinateSystem Feature::getLocalCoordinateSystem() const
{
    checkForBuildDuringAccess();
    return insight::CoordinateSystem(
        refpoints_.at("O"),
        refvectors_.at("EX"),
        refvectors_.at("EZ") );
}

double Feature::mass(double density_ovr, double aw_ovr) const
{
  checkForBuildDuringAccess();
  double rho=density();
  if (density_ovr>=0.) rho=density_ovr;
  
  double aw=areaWeight();
  if (aw_ovr>=0.) aw=aw_ovr;
  
  dbg()<<"rho="<<rho<<" ("<<density_ovr<<")"<<std::endl;
  
  double mtot=rho*modelVolume() + aw*modelSurfaceArea();

  dbg()<<"Computed mass rho / V = "<<rho<<" / "<<modelVolume()
       <<", mf / A = "<<aw<<" / "<<modelSurfaceArea()
       <<", m = "<<mtot<<endl;

  return mtot;
}




void Feature::checkForBuildDuringAccess() const
{
  try
  {
    if (!valid())
      {
        dbg(insight::DetailedBusiness)<<"trigger rebuild ["<<featureSymbolName()<<"]"<<std::endl;
      }
    ASTBase::checkForBuildDuringAccess();
  }
  catch (const Standard_Failure& e)
  {
    dbg()<<"exception during feature rebuild"<<std::endl;
    throw insight::CADException(
          shared_from_this(),
          e.GetMessageString() ? e.GetMessageString() : "(no error message)" );
  }
}





void Feature::invalidate()
{
  // the result is going to change: don't let other features take it over
  cache.release(hash_, this);
  ASTBase::invalidate();
}




bool Feature::isCacheable() const
{
  return false;
}




void Feature::copyResultsFrom(const Feature& o)
{
  shape_ = o.shape_;
  if (o.idx_)
    idx_.reset(new SubshapeNumbering(*o.idx_));
  else
    idx_.reset();
  if (o.volprops_)
    volprops_.reset(new GProp_GProps(*o.volprops_));
  else
    volprops_.reset();

  providedSubshapes_=o.providedSubshapes_;
  providedFeatureSets_=o.providedFeatureSets_;
  providedDatums_=o.providedDatums_;
  refvalues_=o.refvalues_;
  refpoints_=o.refpoints_;
  refvectors_=o.refvectors_;
}




size_t Feature::resultMemoryEstimate() const
{
  // rough figures per entity, including the geometry, pcurves, map entries etc.
  const size_t
      baseBytes = 4096,
      vertexBytes = 200,
      edgeBytes = 1500,
      faceBytes = 5000,
      otherBytes = 300,
      triNodeBytes = 60,
      triangleBytes = 16,
      numberingBytesPerShape = 150;

  if (!valid() || shape_.IsNull())
    return baseBytes;

  TopTools_IndexedMapOfShape vertices, edges, faces, others;
  TopExp::MapShapes(shape_, TopAbs_VERTEX, vertices);
  TopExp::MapShapes(shape_, TopAbs_EDGE, edges);
  TopExp::MapShapes(shape_, TopAbs_FACE, faces);
  TopExp::MapShapes(shape_, TopAbs_WIRE, others);
  TopExp::MapShapes(shape_, TopAbs_SHELL, others);
  TopExp::MapShapes(shape_, TopAbs_SOLID, others);

  size_t nShapes = vertices.Extent()+edges.Extent()+faces.Extent()+others.Extent();
  size_t bytes =
      baseBytes
      + vertexBytes*vertices.Extent()
      + edgeBytes*edges.Extent()
      + faceBytes*faces.Extent()
      + otherBytes*others.Extent();

  if (idx_)
    bytes += numberingBytesPerShape*nShapes;

  // triangulations are often the largest part.
  // They are possibly modified concurrently: only read them,
  // if this can be done without waiting (the cache must never block on this lock).
  std::unique_lock<std::recursive_mutex> lock(shapeModificationMutex(), std::try_to_lock);
  if (lock.owns_lock())
  {
    for (int i=1; i<=faces.Extent(); ++i)
    {
      TopLoc_Location loc;
      auto tri = BRep_Tool::Triangulation(TopoDS::Face(faces(i)), loc);
      if (!tri.IsNull())
      {
        bytes += triNodeBytes*tri->NbNodes() + triangleBytes*tri->NbTriangles();
      }
    }
  }
  else
  {
    // assume a moderate triangulation
    bytes += faces.Extent()*500*(triNodeBytes+2*triangleBytes);
  }

  return bytes;
}




bool Feature::restoreFromCache()
{
  if (!isCacheable())
    return false;

  double cachedBuildTime=0.;
  auto cached = cache.lookup(hash(), typeid(*this), &cachedBuildTime);
  if (!cached || cached.get()==this)
    return false;

  dbg(insight::DetailedBusiness)
      << "restore ["<<featureSymbolName()<<"] from cache: "
      << FeatureCache::featureInfo(cached) << std::endl;

  copyResultsFrom(*cached);

  buildTime_=0.;

  // let this feature take over the cache entry,
  // since the previous one is likely to be released soon.
  // The cost of a rebuild is still that of the original build.
  cache.insert(shared_from_this(), cachedBuildTime);
  return true;
}




void Feature::storeInCache()
{
  if (isCacheable())
  {
    cache.insert(shared_from_this(), buildTime_);
  }
}




FeaturePtr Feature::subshape(const std::string& name)
{
  checkForBuildDuringAccess();
  SubfeatureMap::iterator i = providedSubshapes_.find(name);
  if (i==providedSubshapes_.end())
  {
    throw SubElementNotFound(
          shared_from_this(),
          "Subfeature "+name+" is not present!" );
    return FeaturePtr();
  }
  else
  {
    return i->second;
  }
}


FeatureSetPtr Feature::providedFeatureSet(const std::string& name)
{
  checkForBuildDuringAccess();
  FeatureSetPtrMap::iterator i = providedFeatureSets_.find(name);
  if (i==providedFeatureSets_.end())
  {
    throw SubElementNotFound(
          shared_from_this(),
          "Feature set "+name+" is not present!");
    return FeatureSetPtr();
  }
  else
  {
    return i->second;
  }
}


boost::spirit::qi::symbols<char, FeatureSetPtr> Feature::featureSymbols(EntityType et) const
{
    boost::spirit::qi::symbols<char, FeatureSetPtr> res;
    checkForBuildDuringAccess();
    for (auto& fs: providedFeatureSets_)
    {
        if (fs.second->shape()==et)
            res.add(fs.first, fs.second);
    }
    return res;
}



Feature& Feature::operator=(const Feature& o)
{
  ASTBase::operator=(o);
  isleaf_=o.isleaf_;
  
  providedSubshapes_=o.providedSubshapes_;
  providedFeatureSets_=o.providedFeatureSets_;
  providedDatums_=o.providedDatums_;
  refvalues_=o.refvalues_;
  refpoints_=o.refpoints_;
  refvectors_=o.refvectors_;
  
  visresolution_=o.visresolution_;
  density_=o.density_;
  areaWeight_=o.areaWeight_;
  BOMDescription_=o.BOMDescription_;

  if (o.valid())
  {
    if (o.volprops_)
        volprops_.reset(new GProp_GProps(*o.volprops_));
    else
        volprops_.reset();

    idx_.reset(new SubshapeNumbering(*o.idx_));
    setValid();
    shape_ = o.shape_;
  }
  return *this;
}

bool Feature::operator==(const Feature& o) const
{
  return shape()==o.shape();
}


GeomAbs_CurveType Feature::edgeType(FeatureID i) const
{
    try
    {
  const TopoDS_Edge& e = edge(i);
  double t0, t1;
  Handle(Geom_Curve) crv=BRep_Tool::Curve(e, t0, t1);
  GeomAdaptor_Curve adapt(crv);
  return adapt.GetType();
    }
    catch (...)
    { }
    return GeomAbs_OtherCurve;
}

GeomAbs_SurfaceType Feature::faceType(FeatureID i) const
{
  const TopoDS_Face& f = face(i);
  Handle(Geom_Surface) surf=BRep_Tool::Surface(f);
  GeomAdaptor_Surface adapt(surf);
  return adapt.GetType();
}

arma::mat Feature::vertexLocation(FeatureID i) const
{
  gp_Pnt cog=BRep_Tool::Pnt(vertex(i));
  return insight::vec3( cog.X(), cog.Y(), cog.Z() );
}

arma::mat Feature::edgeCoG(FeatureID i) const
{
  GProp_GProps props;
  BRepGProp::LinearProperties(edge(i), props);
  gp_Pnt cog = props.CentreOfMass();
  return insight::vec3( cog.X(), cog.Y(), cog.Z() );
}

arma::mat Feature::faceCoG(FeatureID i) const
{
  GProp_GProps props;
  BRepGProp::SurfaceProperties(face(i), props);
  gp_Pnt cog = props.CentreOfMass();
  return insight::vec3( cog.X(), cog.Y(), cog.Z() );
}

arma::mat Feature::subsolidCoG(FeatureID i) const
{
  GProp_GProps props;
  BRepGProp::VolumeProperties(subsolid(i), props);
  gp_Pnt cog = props.CentreOfMass();
  return insight::vec3( cog.X(), cog.Y(), cog.Z() );
}

double Feature::subsolidVolume(FeatureID i) const
{
  GProp_GProps props;
  BRepGProp::VolumeProperties(subsolid(i), props);
  double m = props.Mass();
  return m;
}


arma::mat Feature::modelCoG(double /*density_ovr*/) const
{
  checkForBuildDuringAccess();
//   GProp_GProps props;
//   TopoDS_Shape sh=shape();
//   BRepGProp::VolumeProperties(sh, props);
  updateVolProps();
  gp_Pnt cog = volprops_->CentreOfMass();
  return vec3(cog);
}

arma::mat Feature::surfaceCoG(double /*areaWeight_ovr*/) const
{
  GProp_GProps props;
  BRepGProp::SurfaceProperties(shape(), props);
  gp_Pnt cog = props.CentreOfMass();
  return insight::vec3( cog.X(), cog.Y(), cog.Z() );
}

arma::mat Feature::surfaceInertia(int axis) const
{
  GProp_GProps props;
  BRepGProp::SurfaceProperties(shape(), props);
  GProp_PrincipalProps pcp = props.PrincipalProperties();
  double ix, iy, iz;
  pcp.Moments(ix, iy, iz);
  gp_Vec ax;
  if (axis==0)
  {
      ax=pcp.FirstAxisOfInertia().Normalized()*std::max(1e-9, ix);
  }
  else if (axis==1)
  {
      ax=pcp.SecondAxisOfInertia().Normalized()*std::max(1e-9, iy);
  }
  else if (axis==2)
  {
      ax=pcp.ThirdAxisOfInertia().Normalized()*std::max(1e-9, iz);
  }
  else
  {
      throw insight::Exception(boost::str(boost::format("surfaceInertia: improper selection of axis (%d)!")%axis));
  }
  return insight::vec3( ax.X(), ax.Y(), ax.Z() );
}

double Feature::modelVolume() const
{
  checkForBuildDuringAccess();
  updateVolProps();
  return volprops_->Mass();
//   TopoDS_Shape sh=shape();
//   TopExp_Explorer ex(sh, TopAbs_SOLID);
//   if (ex.More())
//   {
//     GProp_GProps props;
//     BRepGProp::VolumeProperties(sh, props);
//     return props.Mass();
//   }
//   else
//   {
//     return 0.;
//   }
}

double Feature::modelSurfaceArea() const
{
  checkForBuildDuringAccess();
  TopoDS_Shape sh=shape();
  TopExp_Explorer ex(sh, TopAbs_FACE);
  if (ex.More())
  {
    GProp_GProps props;
    BRepGProp::SurfaceProperties(sh, props);
    return props.Mass();
  }
  else
  {
    return 0.;
  }
}

double Feature::minDist(const arma::mat& p) const
{
  BRepExtrema_DistShapeShape dss
  (
    shape(),
    BRepBuilderAPI_MakeVertex(to_Pnt(p)).Vertex(),
    Precision::Confusion()
  );
  
  if (!dss.Perform())
    throw insight::Exception("determination of minimum distance to point failed!");
  auto dist= dss.Value();
  return dist;
}

double Feature::maxVertexDist(const arma::mat& p) const
{
  double maxdist=0.;
  for (TopExp_Explorer ex(shape(), TopAbs_VERTEX); ex.More(); ex.Next())
  {
    TopoDS_Vertex v=TopoDS::Vertex(ex.Current());
    arma::mat vp=insight::Vector(BRep_Tool::Pnt(v));
    maxdist=std::max(maxdist, norm(p-vp,2));
  }
  return maxdist;
}

double Feature::maxDist(const arma::mat& p) const
{
  if (!isSingleFace())
    throw insight::Exception("max distance determination from anything else than single face shapes is currently not supported!");
  
  BRepExtrema_ExtPF epf
  ( 
    BRepBuilderAPI_MakeVertex(to_Pnt(p)).Vertex(), 
    TopoDS::Face(asSingleFace()), 
    Extrema_ExtFlag_MAX,
    Extrema_ExtAlgo_Tree
  );
  if (!epf.IsDone())
    throw insight::Exception("determination of maximum distance to point failed!");
  double maxdistsq=0.;
  for (int i=1; i<epf.NbExt(); i++)
  {
    maxdistsq=std::max(maxdistsq, epf.SquareDistance(i));
  }
  return ::sqrt(maxdistsq);
}


arma::mat Feature::modelInertia(double density_ovr) const
{
  checkForBuildDuringAccess();

  updateVolProps();

  double rho=density();
  if (density_ovr>=0.) rho=density_ovr;

  GProp_PrincipalProps gpp = volprops_->PrincipalProperties();
  arma::mat T=arma::zeros(3,3);
  T.col(0)=vec3(gpp.FirstAxisOfInertia());
  T.col(1)=vec3(gpp.SecondAxisOfInertia());
  T.col(2)=vec3(gpp.ThirdAxisOfInertia());
  arma::mat Ip=arma::zeros(3,3);
  gpp.Moments( Ip(0,0), Ip(1,1), Ip(2,2) );
  
  return rho*T*Ip*T.t();
}

bool Feature::hasTriangulation() const
{
    for (TopExp_Explorer exp(shape(), TopAbs_FACE); exp.More(); exp.Next())
    {
        const TopoDS_Face& face = TopoDS::Face(exp.Current());
        TopLoc_Location loc;
        Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);

        if (tri.IsNull())
            return false; // at least one face has no mesh
    }
    return true; // all faces have triangulation
}


void Feature::createTriangulation(ResoArg deflection) const
{
    checkForBuildDuringAccess();

    if (deflection||visresolution_)
    {
        if (deflection)
        {
            performTriangulationBuilding(*deflection);
        }
        else if (visresolution_)
        {
            performTriangulationBuilding(*visresolution_);
        }
    }
    else
    {
        // triangulate with default settings
        auto bb=calcBndBox(shape_);
        double aDmc=(bb.col(1)-bb.col(0)).max();
        performTriangulationBuilding(
            TesselationResolution{
                TesselationResolution::Absolute,
                cad::scalarconst(aDmc*0.001*4.) });
    }
}

arma::mat Feature::modelBndBox(ResoArg deflection) const
{
  checkForBuildDuringAccess();

  std::lock_guard<std::recursive_mutex> lock(shapeModificationMutex());

  if (!hasTriangulation() || deflection )
      createTriangulation(deflection);

  return calcBndBox(shape());
}


arma::mat Feature::modelBndBoxSize(ResoArg deflection) const
{
    arma::mat bb=modelBndBox(deflection);
    return bb.col(1)-bb.col(0);
}

std::pair<CoordinateSystem, arma::mat>
Feature::orientedModelBndBox(ResoArg deflection) const
{
    checkForBuildDuringAccess();

    std::lock_guard<std::recursive_mutex> lock(shapeModificationMutex());

    if (!hasTriangulation() || deflection )
        createTriangulation(deflection);

#if (OCC_VERSION_MAJOR<7)
    ISOCC::Bnd_OBB boundingBox;
    ISOCC::BRepBndLib::AddOBB(shape(), boundingBox);
#else
    Bnd_OBB boundingBox;
    BRepBndLib::AddOBB(shape(), boundingBox);
#endif

    arma::mat x=arma::zeros(3,2);
    CoordinateSystem cs;

    if (!boundingBox.IsVoid())
    {
        arma::mat sizes=ArmaMatCmpts{
            { boundingBox.XHSize() },
            { boundingBox.YHSize() },
            { boundingBox.ZHSize() }
        };


//        arma::uvec si = arma::reverse( arma::sort_index(sizes) );
        arma::uvec si=arma::sort_index(sizes);
        std::reverse(si.begin(), si.end());

        cs.origin = insight::Vector(boundingBox.Center());
//        cs.ex = insight::Vector(boundingBox.XDirection());
//        cs.ey = insight::Vector(boundingBox.YDirection());
//        cs.ez = insight::Vector(boundingBox.ZDirection());

        for (int i=0; i<3; ++i)
        {
            arma::mat dr;
            double sz;

            switch (si(i))
            {
            case 0:
                dr=insight::Vector(boundingBox.XDirection());
                sz=boundingBox.XHSize();
                break;
            case 1:
                dr=insight::Vector(boundingBox.YDirection());
                sz=boundingBox.YHSize();
                break;
            case 2:
                dr=insight::Vector(boundingBox.ZDirection());
                sz=boundingBox.ZHSize();
                break;
            default:
                sz=-1;
                throw insight::UnhandledSelection();
            };

            switch (i)
            {
            case 0:
                cs.ex=dr;
                break;
            case 1:
                cs.ey=dr;
                break;
            case 2:
                cs.ez=dr;
                break;
            default:
                throw insight::UnhandledSelection();
            };


            x(i,0)=-sz;
            x(i,1)=sz;
        }
    }

    return {cs, x};
}




std::pair<CoordinateSystem, arma::mat>
Feature::orientedModelBndBoxSize(
    ResoArg deflection) const
{
    auto r=orientedModelBndBox(deflection);
    r.second = r.second.col(1)-r.second.col(0);
    return r;
}




arma::mat Feature::faceNormal(FeatureID i) const
{
  BRepGProp_Face prop(face(i));
  double u1,u2,v1,v2;
  prop.Bounds(u1, u2, v1, v2);
  double u = (u1+u2)/2.;
  double v = (v1+v2)/2.;
  gp_Vec vec;
  gp_Pnt pnt;
  prop.Normal(u,v,pnt,vec);
  vec.Normalize();
  return insight::vec3( vec.X(), vec.Y(), vec.Z() );  
}

arma::mat Feature::averageFaceNormal() const
{
  auto af = allFacesSet();
  insight::assertion(
      af.size()>=1,
      "there are no faces whose normals could be averaged." );
  arma::mat n=vec3Zero();
  for (const auto& i: af)
  {
        n+=faceNormal(i);
  }
  return normalized(n/double(af.size()));
}

FeatureSetData Feature::allVerticesSet() const
{
  checkForBuildDuringAccess();
  FeatureSetData fsd;
  idx_->insertAllVertexTags(fsd);
  return fsd;
}

FeatureSetData Feature::allEdgesSet() const
{
  checkForBuildDuringAccess();
  FeatureSetData fsd;
  idx_->insertAllEdgeTags(fsd);
  return fsd;
}

FeatureSetData Feature::allFacesSet() const
{
  checkForBuildDuringAccess();
  FeatureSetData fsd;
  idx_->insertAllFaceTags(fsd);
  return fsd;
}

FeatureSetData Feature::allSolidsSet() const
{
  checkForBuildDuringAccess();
  FeatureSetData fsd;
  idx_->insertAllSolidTags(fsd);
  return fsd;
}

FeatureSetPtr Feature::allOf(EntityType et) const
{
    switch(et)
    {
    case Vertex:
        return allVertices();
    case Edge:
        return allEdges();
    case Face:
        return allFaces();
    case Solid:
        return allSolids();
    default:
        throw insight::UnhandledSelection();
    }
}

FeatureSetPtr Feature::vertexAt(const arma::mat& p) const
{
    return makeVertexFeatureSet(
        shared_from_this(),
        "dist(loc,%m0)<1e-6",
        { cad::matconst(p) } );
}

FeatureSetPtr Feature::allVertices() const
{
    return DeferredFeatureSet::create(shared_from_this(), Vertex);
}

FeatureSetPtr Feature::allEdges() const
{
    return DeferredFeatureSet::create(shared_from_this(), Edge);
}

FeatureSetPtr Feature::allFaces() const
{
    return DeferredFeatureSet::create(shared_from_this(), Face);
}

FeatureSetPtr Feature::allSolids() const
{
    return DeferredFeatureSet::create(shared_from_this(), Solid);
}

FeatureSetPtr Feature::find(FeatureSetPtr fs) const
{
    checkForBuildDuringAccess();
    if ( *fs->model() == *this )
    {
        return fs;
    }
    else
    {
        switch (fs->shape())
        {
        case cad::Vertex:
            return std::make_shared<FeatureSet>(
                        shared_from_this(), cad::Vertex,
                        query_vertices(std::make_shared<sameVertex>(*fs)));
        case cad::Edge:
            return std::make_shared<FeatureSet>(
                        shared_from_this(), cad::Edge,
                        query_edges(std::make_shared<sameEdge>(*fs)));
        case cad::Face:
            return std::make_shared<FeatureSet>(
                        shared_from_this(), cad::Face,
                        query_faces(std::make_shared<sameFace>(*fs)));
        case cad::Solid:
            return std::make_shared<FeatureSet>(
                        shared_from_this(), cad::Solid,
                        query_solids(std::make_shared<sameSolid>(*fs)));
        default:
            throw insight::Exception("internal error");
        }
    }
}

FeatureSetData Feature::query_vertices(FilterPtr f) const
{
  return query_vertices_subset(*allVertices(), f);
}

FeatureSetData Feature::query_vertices(const string& queryexpr, const FeatureSetParserArgList& refs) const
{
  std::istringstream is(queryexpr);
  return query_vertices(parseVertexFilterExpr(is, refs));
}


FeatureSetData Feature::query_vertices_subset(const FeatureSetData& fs, FilterPtr f) const
{
//   Filter::Ptr f(filter.clone());
  checkForBuildDuringAccess();
  
  f->initialize(shared_from_this());
  for (int i: fs)
  {
    f->firstPass(i);
  }
  FeatureSetData res;
  for (int i: fs)
  {
    if (f->checkMatch(i)) res.insert(i);
  }
  // cout<<"QUERY_VERTICES RESULT = "<<res<<endl;
  return res;
}

FeatureSetData Feature::query_vertices_subset(const FeatureSetData& fs, const std::string& queryexpr, const FeatureSetParserArgList& refs) const
{
  std::istringstream is(queryexpr);
  return query_vertices_subset(fs, parseVertexFilterExpr(is, refs));
}



FeatureSetData Feature::query_edges(FilterPtr f) const
{
//   Filter::Ptr f(filter.clone());
  return query_edges_subset(*allEdges(), f);
}

FeatureSetData Feature::query_edges(const std::string& queryexpr, const FeatureSetParserArgList& refs) const
{
  std::istringstream is(queryexpr);
  return query_edges(parseEdgeFilterExpr(is, refs));
}

FeatureSetData Feature::query_edges_subset(const FeatureSetData& fs, FilterPtr f) const
{
  checkForBuildDuringAccess();
  
  f->initialize(shared_from_this());
  //for (int i=1; i<=emap_.Extent(); i++)
  for (int i: fs)
  {
    f->firstPass(i);
  }
  FeatureSetData res;
  //for (int i=1; i<=emap_.Extent(); i++)
  for (int i: fs)
  {
    if (f->checkMatch(i)) res.insert(i);
  }
  // cout<<"QUERY_EDGES RESULT = "<<res<<endl;
  return res;
}

FeatureSetData Feature::query_edges_subset(const FeatureSetData& fs, const std::string& queryexpr, const FeatureSetParserArgList& refs) const
{
  std::istringstream is(queryexpr);
  return query_edges_subset(fs, parseEdgeFilterExpr(is, refs));
}

FeatureSetData Feature::query_faces(FilterPtr f) const
{
  return query_faces_subset(*allFaces(), f);
}

FeatureSetData Feature::query_faces(const string& queryexpr, const FeatureSetParserArgList& refs) const
{
  std::istringstream is(queryexpr);
  return query_faces(parseFaceFilterExpr(is, refs));
}


FeatureSetData Feature::query_faces_subset(const FeatureSetData& fs, FilterPtr f) const
{
  checkForBuildDuringAccess();
  
  f->initialize(shared_from_this());
  for (int i: fs)
  {
    f->firstPass(i);
  }
  FeatureSetData res;
  for (int i: fs)
  {
    bool ok=f->checkMatch(i);
    if (ok) res.insert(i);
  }
  insight::dbg(insight::DetailedBusiness)<<"QUERY_FACES RESULT = "<<res<<endl;
  return res;
}

FeatureSetData Feature::query_faces_subset(const FeatureSetData& fs, const std::string& queryexpr, const FeatureSetParserArgList& refs) const
{
  std::istringstream is(queryexpr);
  return query_faces_subset(fs, parseFaceFilterExpr(is, refs));
}

FeatureSetData Feature::query_solids(FilterPtr f) const
{
  return query_solids_subset(*allSolids(), f);
}

FeatureSetData Feature::query_solids(const string& queryexpr, const FeatureSetParserArgList& refs) const
{
  std::istringstream is(queryexpr);
  return query_solids(parseSolidFilterExpr(is, refs));
}


FeatureSetData Feature::query_solids_subset(const FeatureSetData& fs, FilterPtr f) const
{
  checkForBuildDuringAccess();
  
  f->initialize(shared_from_this());
  for (int i: fs)
  {
    f->firstPass(i);
  }
  FeatureSetData res;
  for (int i: fs)
  {
    if (f->checkMatch(i)) res.insert(i);
  }
  insight::dbg(insight::DetailedBusiness)<<"QUERY_SOLIDS RESULT = "<<res<<endl;
  return res;
}

FeatureSetData Feature::query_solids_subset(const FeatureSetData& fs, const std::string& queryexpr, const FeatureSetParserArgList& refs) const
{
  std::istringstream is(queryexpr);
  return query_solids_subset(fs, parseSolidFilterExpr(is, refs));
}

FeatureSet Feature::verticesOfEdge(const FeatureID& e) const
{
  FeatureSet vertices(shared_from_this(), Vertex);
  FeatureSetData fsd;
  fsd.insert(idx_->/*_vmap.FindIndex*/tagOfVertex(TopExp::FirstVertex(edge(e))));
  fsd.insert(idx_->/*_vmap.FindIndex*/tagOfVertex(TopExp::LastVertex(edge(e))));
  vertices.setData(fsd);
  return vertices;
}

FeatureSet Feature::verticesOfEdges(const FeatureSet& es) const
{
  FeatureSet vertices(shared_from_this(), Vertex);
  FeatureSetData fsd;
  for (FeatureID i: es.data())
  {
    FeatureSet j=verticesOfEdge(i);
    fsd.insert(j.data().begin(), j.data().end());
  }
  vertices.setData(fsd);
  return vertices;
}

FeatureSet Feature::verticesOfFace(const FeatureID& f) const
{
  FeatureSet vertices(shared_from_this(), Vertex);
  FeatureSetData fsd;
  for (TopExp_Explorer ex(face(f), TopAbs_VERTEX); ex.More(); ex.Next())
  {
    fsd.insert(idx_->/*_vmap.FindIndex*/tagOfVertex(TopoDS::Vertex(ex.Current())));
  }
  vertices.setData(fsd);
  return vertices;
}

FeatureSet Feature::verticesOfFaces(const FeatureSet& fs) const
{
  FeatureSet vertices(shared_from_this(), Vertex);
  FeatureSetData fsd;
  for (FeatureID i: fs.data())
  {
    FeatureSet j=verticesOfFace(i);
    fsd.insert(j.data().begin(), j.data().end());
  }
  vertices.setData(fsd);
  return vertices;
}



void Feature::saveAs
(
  const boost::filesystem::path& filename, 
  const std::vector<boost::fusion::vector2<std::string, FeatureSetPtr> >& namedfeats
) const
{
  checkForBuildDuringAccess();
  

  std::string ext=filename.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);


  if (ext==".brep")
  {
    BRepTools::Write(shape(), filename.string().c_str());
  } 


  else if ( (ext==".igs") || (ext==".iges") )
  {
    Interface_Static::SetIVal("write.iges.brep.mode", 1);
    IGESControl_Controller igesctrl;
    igesctrl.Init();
    IGESControl_Writer igeswriter;
    igeswriter.AddShape(shape());
    igeswriter.Write(filename.string().c_str());
  } 


  else if ( (ext==".stp") || (ext==".step") )
  {

      // Handle(TDocStd_Application) app
      //     = new TDocStd_Application ();

      // Handle(TDocStd_Document) doc;
      // app->NewDocument("NewDocumentFormat", doc);

      // Handle (XCAFDoc_ShapeTool) myAssembly =
      //     XCAFDoc_DocumentTool::ShapeTool (doc->Main());
      // // TDF_Label aLabel = myAssembly->NewShape();

      // auto aLabel = myAssembly->AddShape(shape(), false);
      // TDataStd_Name::Set (aLabel, "shape");

      // STEPCAFControl_Writer writer;
      // insight::assertion(
      //   writer.Transfer(doc, STEPControl_AsIs),
      //     "Failed to translate feature into STEP model!" );

   STEPControl_Writer writer;
   writer.Transfer(shape(), STEPControl_AsIs);
   writer.Write(filename.string().c_str());

//   IFSelect_ReturnStatus stat;
   
//   // The various ways of reading a file are available here too :
//   // to read it by the reader, to take it from a WorkSession ...
//   Handle(TDocStd_Document) aDoc;
//   {
//      Handle(XCAFApp_Application) anApp = XCAFApp_Application::GetApplication();
//      anApp->NewDocument("MDTV-XCAF", aDoc);
//   }

//   Standard_Boolean ok;
//   Handle(XCAFDoc_ShapeTool) myAssembly = XCAFDoc_DocumentTool::ShapeTool(aDoc->Main());
//   myAssembly->AddShape(shape());
   
//   STEPControl_StepModelType mode = STEPControl_AsIs;
//   STEPCAFControl_Writer writer;

//   Interface_Static::SetCVal("write.step.schema", "AP214IS");
//   Interface_Static::SetCVal("write.step.product.name", "productInfo" );

//   // configure STEP interface
//   writer.SetColorMode(Standard_True);
//   writer.SetLayerMode(Standard_True);
//   writer.SetNameMode (Standard_True);

//   // Translating document (conversion) to STEP Writer
//   if ( !writer.Transfer ( aDoc, mode ) )
//   {
//      throw insight::Exception("The document cannot be translated or gives no result");
//   }

//   ////// Begin Hack to associate names to Faces/Edges/Vertices /////
//   const Handle(XSControl_WorkSession)& theSession = writer.Writer().WS();
//   const Handle(XSControl_TransferWriter)& aTransferWriter = theSession->TransferWriter();
//   const Handle(Transfer_FinderProcess) FP = aTransferWriter->FinderProcess();
   
//   typedef std::vector<boost::fusion::vector2<std::string, FeatureSetPtr> > FSM;

//   std::vector<boost::fusion::vector2<std::string, FeatureSetPtr> > all_namedfeats = namedfeats;

//   for (const FeatureSetPtrMap::value_type& pfs: providedFeatureSets_)
//   {
//     const std::string& name = pfs.first;
//     const FeatureSetPtr& feat = pfs.second;
//     if ( feat->shape() == Face )
//       {
//         all_namedfeats.push_back( boost::fusion::vector2<std::string, FeatureSetPtr>(name, feat) );
//       }
//   }

//   for (const FSM::value_type& fp: all_namedfeats)
//   {
//     std::string name = boost::fusion::get<0>(fp); // fp.first;
//     const FeatureSetPtr& fs = boost::fusion::get<1>(fp); //fp.second;
     
//     if ( fs->shape() == Face )
//     {
//       for (const FeatureID& id: fs->data())
//       {
//	 TopoDS_Face aFace = fs->model()->face(id);
//	 Handle(StepRepr_RepresentationItem) r = STEPConstruct::FindEntity(FP, aFace);
//	 if (r.IsNull() == Standard_False)
//	 {
//	    // cast the StepRepr_RepresentationItem to a StepShape_AdvancedFace of the STEP Writer : variable "x"
//	    Handle(StepShape_AdvancedFace) x = Handle(StepShape_AdvancedFace)::DownCast(r);
//	    if (x.IsNull() == Standard_True)
//	    {
//	      throw insight::Exception
//	      (
//		"Failed to Down-cast StepRepr_RepresentationItem into "+ std::string(x->DynamicType()->Name())
//	      );
//	    }
	    
//	    Handle(TCollection_HAsciiString) newid = new TCollection_HAsciiString(name.c_str());
//	    x->SetName(newid);
//	 #warning check, if already named?
//	 }
//	 else
//	 {
//	    insight::Warning
//	    (
//	      boost::str(boost::format("Feature set face#%d not found in model")%id)
//	    );
//	 }
//// 	 StepShape_SetName<Handle(StepShape_AdvancedFace)> (r, reader, aFace, "My Face", i++);
//       }
//     } else
//     {
//       throw insight::Exception("Given feature set not consisting of faces: yet unsupported");
//     }
//   }
   
//   // edit STEP header
//   APIHeaderSection_MakeHeader makeHeader(writer.ChangeWriter().Model());

//   Handle(TCollection_HAsciiString) headerFileName = new TCollection_HAsciiString(filename.stem().string().c_str());
////    Handle(TCollection_HAsciiString) headerAuthor      = new TCollection_HAsciiString("silentdynamics GmbH");
//   Handle(TCollection_HAsciiString) headerOrganization = new TCollection_HAsciiString("silentdynamics GmbH");
//   Handle(TCollection_HAsciiString) headerOriginatingSystem = new TCollection_HAsciiString("Insight CAD");
//   Handle(TCollection_HAsciiString) fileDescription = new TCollection_HAsciiString("iscad model");

//   makeHeader.SetName(headerFileName);
////    makeHeader.SetAuthorValue (1, headerAuthor);
//   makeHeader.SetOrganizationValue (1, headerOrganization);
//   makeHeader.SetOriginatingSystem(headerOriginatingSystem);
//   makeHeader.SetDescriptionValue(1, fileDescription);

//   // Writing the File (With names associated to Faces/Edges/Vertices)
//   ok=Standard_True;
//   stat = writer.Write(filename.string().c_str());
//   if (stat!=IFSelect_RetDone) ok = Standard_False;
   
//   if (!ok) throw insight::Exception("STEP export failed!");
    
  } 

  else if ( (ext==".stl") || (ext==".stlb") )
  {
    auto s=shape();

    if (!refvalues_.count("isSTLGeometry") && !hasTriangulation())
    {
        BRepMesh_IncrementalMesh Inc(s, 1e-2);
    }

    StlAPI_Writer stlwriter;

    stlwriter.ASCIIMode() = (ext==".stl");
    //stlwriter.RelativeMode()=false;
    //stlwriter.SetDeflection(maxdefl);
#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<9))
    stlwriter.SetCoefficient(5e-5);
#endif
    stlwriter.Write(s, filename.string().c_str());
  }
  else if ( (ext==".dot") )
  {
      std::ofstream f( filename.string() );
      {
        DOT dot(f);
        printDependencies(dot);
      }
  }
  else if ( ext==".emesh" )
  {
      exportEMesh(filename, *allEdges());
  }
  else
  {
    throw insight::Exception("Unknown export file format! (Extension "+ext+")");
  }
}

void Feature::exportSTL(const boost::filesystem::path& filename, double abstol, bool binary) const
{
    StlAPI_Writer stlwriter;
    stlwriter.ASCIIMode() = !binary; //false;

#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<9))
    stlwriter.RelativeMode()=false;
    stlwriter.SetDeflection(abstol);
#endif

    BRepBuilderAPI_Copy aCopy( shape(), Standard_False );
    TopoDS_Shape os=aCopy.Shape();

    if (refvalues_.count("isSTLGeometry"))
    {
        os=shape();
    }
    else
    {

#if !((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<9))
        BRepTools::Clean( os );
        //  ShapeFix_ShapeTolerance sf;
        //  sf.SetTolerance(os, abstol);
        BRepMesh_IncrementalMesh binc(os, abstol);
#endif
    }

    stlwriter.Write(os, filename.string().c_str());
}


void Feature::exportEMesh
(
  const boost::filesystem::path& filename, 
  const FeatureSet& fs, 
  double abstol,
  double maxlen
)
{
    if (fs.shape()!=Edge)
        throw insight::Exception("Called with incompatible feature set!");

    if (!(maxlen>0.))
        throw insight::Exception("maxlen has to be positive!");

    // Points closer than this are merged into one eMesh point.
    // A tolerant operator< as map key ordering is not a strict weak
    // ordering and must not be used here. Use a spatial hash instead.
    const double mergeTol = std::max(Precision::Confusion(), 1e-3*abstol);
    const double cellSize = 2.*mergeTol;

    typedef std::array<long long,3> CellKey;
    std::map<CellKey, std::vector<int> > grid;
    std::vector<arma::mat> ptList;
    std::vector<std::pair<int,int> > edges;

    auto cellOf = [&](const arma::mat& p) -> CellKey
    {
        return {
            (long long)std::floor(p(0)/cellSize),
            (long long)std::floor(p(1)/cellSize),
            (long long)std::floor(p(2)/cellSize) };
    };

    auto pointIndex = [&](const arma::mat& p) -> int
    {
        CellKey c=cellOf(p);
        for (long long i=-1; i<=1; ++i)
            for (long long j=-1; j<=1; ++j)
                for (long long k=-1; k<=1; ++k)
                {
                    auto gi=grid.find(CellKey{c[0]+i, c[1]+j, c[2]+k});
                    if (gi!=grid.end())
                    {
                        for (int idx: gi->second)
                        {
                            if (arma::norm(ptList[idx]-p, 2)<mergeTol)
                                return idx;
                        }
                    }
                }
        int idx=ptList.size();
        ptList.push_back(p);
        grid[c].push_back(idx);
        return idx;
    };

    auto addEdge = [&](const arma::mat& p1, const arma::mat& p2)
    {
        int i1=pointIndex(p1), i2=pointIndex(p2);
        if (i1!=i2) edges.push_back({i1, i2});
    };

    for (const FeatureID& fi: fs.data())
    {
        TopoDS_Edge e=fs.model()->edge(fi);
        if (!BRep_Tool::Degenerated(e))
        {
            BRepAdaptor_Curve ac(e);
            GCPnts_QuasiUniformDeflection qud(ac, abstol);

            if (!qud.IsDone())
                throw insight::Exception("Discretization of curves into eMesh failed!");

            if (qud.NbPoints()<2)
                throw insight::Exception("Edge discretizer returned less then 2 points !");

            for (int j=2; j<=qud.NbPoints(); j++)
            {
                arma::mat lp=insight::Vector(ac.Value(qud.Parameter(j-1)));
                arma::mat p=insight::Vector(ac.Value(qud.Parameter(j)));

                double rlen=arma::norm(p-lp, 2);
                if (rlen>maxlen)
                {
                    // split into equal parts, all not longer than maxlen
                    int n=int(std::ceil(rlen/maxlen));
                    arma::mat p0=lp;
                    for (int k=1; k<n; ++k)
                    {
                        arma::mat pi = p0 + (double(k)/double(n))*(p-p0);
                        addEdge(lp, pi);
                        lp=pi;
                    }
                }
                addEdge(lp, p);
            }
        }
    }

    std::ofstream f(filename.c_str());
    f<<"FoamFile {"<<endl
      <<" version     2.0;"<<endl
      <<" format      ascii;"<<endl
      <<" class       featureEdgeMesh;"<<endl
      <<" location    \"\";"<<endl
      <<" object      "<<filename.filename().string()<<";"<<endl
      <<"}"<<endl;

    f<<ptList.size()<<endl
      <<"("<<endl;
    for (const auto& p: ptList)
    {
        f<<OFDictData::vector3(p)<<endl;
    }
    f<<")"<<endl;

    f<<edges.size()<<endl
      <<"("<<endl;
    for (const auto& e: edges)
    {
        f<<"("<<e.first<<" "<<e.second<<")"<<endl;
    }
    f<<")"<<endl;

}


Feature::operator const TopoDS_Shape& () const 
{ 
  return shape(); 
}



const TopoDS_Shape& Feature::shape() const
{
  // if (building())
  //   throw insight::CADException(shared_from_this(), "Internal error: recursion during build!");

  checkForBuildDuringAccess();

  if (visresolution_)
  {
      performTriangulationBuilding(*visresolution_);
  }

  return shape_;
}



void Feature::performTriangulationBuilding(TesselationResolution res) const
{
    //     Bnd_Box box;
    //     BRepMesh_FastDiscret m
    //     (
    //       visresolution_->value(),
    //       0.5, box,
    //       true, false, false, false
    //     );
    //     m.Perform(shape_);

    std::lock_guard<std::recursive_mutex> lock(shapeModificationMutex());
    try
    {
        double resval=res.value->value();
        BRepTools::Clean(shape_);
        BRepMesh_IncrementalMesh aMesher(
            shape_, resval,
            res.specification==TesselationResolution::Relative );
    }
    catch (...)
    {
        throw insight::CADException({{"shape", shape_}}, "failed to build triangulation");
    }
}



Feature::View Feature::createView
(
    const arma::mat p0,
    const arma::mat n,
    bool section,
    const arma::mat up,
    bool poly,
    bool skiphl
) const
{
    View result_view;

    TopoDS_Shape dispshape=shape();

    gp_Pnt p_base = gp_Pnt(p0(0), p0(1), p0(2));
    gp_Dir view_dir = -gp_Dir(n(0), n(1), n(2));

    gp_Ax2 viewCS(p_base, view_dir);
    if (up.n_elem==3)
    {
        arma::mat ex = cross(up, n);
        viewCS=gp_Ax2(p_base, -view_dir, gp_Dir(to_Vec(ex)));
    }

    HLRAlgo_Projector projector( viewCS );
    gp_Trsf transform=projector.FullTransformation();

    if (section)
    {
        gp_Dir normal = -view_dir;
        gp_Pln plane = gp_Pln(p_base, normal);
        gp_Pnt refPnt = gp_Pnt(p_base.X()+normal.X(), p_base.Y()+normal.Y(), p_base.Z()+normal.Z());

        TopoDS_Face Face = BRepBuilderAPI_MakeFace(plane);
        TopoDS_Shape HalfSpace = BRepPrimAPI_MakeHalfSpace(Face,refPnt).Solid();

        TopoDS_Compound dispshapes;
        std::shared_ptr<TopTools_ListOfShape> xsecs(new TopTools_ListOfShape);
        BRep_Builder builder1;
        builder1.MakeCompound( dispshapes );
        int i=-1, j=0;
        for (TopExp_Explorer ex(shape(), TopAbs_SOLID); ex.More(); ex.Next())
        {
            TopoDS_Compound cxsecs;
            BRep_Builder builder2;
            builder2.MakeCompound( cxsecs );
            i++;
            try
            {
                builder1.Add(dispshapes, 	BRepAlgoAPI_Cut(ex.Current(), HalfSpace));
                builder2.Add(cxsecs, 		BRepBuilderAPI_Transform(BRepAlgoAPI_Common(ex.Current(), Face), transform).Shape());
                j++;
            }
            catch (...)
            {
                cout<<"Warning: Failed to compute cross section of solid #"<<i<<endl;
            }
            xsecs->Append(cxsecs);
        }
        dispshape=dispshapes;
        result_view.crossSections = xsecs;
    }

    TopoDS_Compound allVisible, allHidden;
//     TopoDS_Shape HiddenEdges;
    BRep_Builder builder, builderh;
    builder.MakeCompound( allVisible );
    builderh.MakeCompound( allHidden );

    if (poly)
    {

        // extracting the result sets:
        Handle(HLRBRep_PolyAlgo) aHlrPolyAlgo = new HLRBRep_PolyAlgo();
        HLRBRep_PolyHLRToShape shapes;
        // if (visresolution_)
        //     aHlrPolyAlgo->TolCoef(visresolution_->value());
        aHlrPolyAlgo->Load(dispshape);
        aHlrPolyAlgo->Projector(projector);
        aHlrPolyAlgo->Update();
        shapes.Update(aHlrPolyAlgo);

        TopoDS_Shape vs=shapes.VCompound();
        if (!vs.IsNull()) builder.Add(allVisible, vs);
        TopoDS_Shape r1vs=shapes.Rg1LineVCompound();
        if (!r1vs.IsNull()) builder.Add(allVisible, r1vs);
        TopoDS_Shape olvs = shapes.OutLineVCompound();
        if (!olvs.IsNull()) builder.Add(allVisible, olvs);

//         HiddenEdges = shapes.HCompound();
        TopoDS_Shape hs = shapes.HCompound();
        if (!hs.IsNull()) builderh.Add(allHidden, hs);
        TopoDS_Shape r1hs=shapes.Rg1LineHCompound();
        if (!r1hs.IsNull()) builderh.Add(allHidden, r1hs);
        TopoDS_Shape olhs = shapes.OutLineHCompound();
        if (!olhs.IsNull()) builderh.Add(allHidden, olhs);

    }
    else
    {
        Handle(HLRBRep_Algo) brep_hlr = new HLRBRep_Algo;
        brep_hlr->Add( dispshape );
        brep_hlr->Projector( projector );
        brep_hlr->Update();
        brep_hlr->Hide();
        HLRBRep_HLRToShape shapes( brep_hlr );

        TopoDS_Shape vs=shapes.VCompound();
        if (!vs.IsNull()) builder.Add(allVisible, vs);
        TopoDS_Shape r1vs=shapes.Rg1LineVCompound();
        if (!r1vs.IsNull()) builder.Add(allVisible, r1vs);
        TopoDS_Shape olvs = shapes.OutLineVCompound();
        if (!olvs.IsNull()) builder.Add(allVisible, olvs);

        TopoDS_Shape hs = shapes.HCompound();
        if (!hs.IsNull()) builderh.Add(allHidden, hs);
        TopoDS_Shape r1hs=shapes.Rg1LineHCompound();
        if (!r1hs.IsNull()) builderh.Add(allHidden, r1hs);
        TopoDS_Shape olhs = shapes.OutLineHCompound();
        if (!olhs.IsNull()) builderh.Add(allHidden, olhs);
    }

    result_view.visibleEdges=allVisible;
    if (!skiphl)
    {
        result_view.hiddenEdges=allHidden;
    }
    
    
    BRepMesh_IncrementalMesh Inc(allVisible, 0.0001);
    Bnd_Box boundingBox;
    BRepBndLib::Add(allVisible, boundingBox);

    arma::mat x=arma::zeros(3,2);
    boundingBox.Get
    (
        x(0,0), x(1,0), x(2,0), 
        x(0,1), x(1,1), x(2,1)
    );
    
    result_view.drawing_ctr_x=0.5*(x(0,1)+x(0,0));
    result_view.drawing_ctr_y=0.5*(x(1,1)+x(1,0));
    result_view.width=x(0,1)-x(0,0);
    result_view.height=x(1,1)-x(1,0);

    return result_view;

}



bool Feature::isSingleEdge() const
{
  return false;
}

bool Feature::isSingleFace() const
{
  return false;
}

bool Feature::isSingleOpenWire() const
{
  return false;
}

bool Feature::isSingleClosedWire() const
{
  return false;
}

bool Feature::isSingleWire() const
{
  return (isSingleOpenWire() || isSingleClosedWire());
}


bool Feature::isSingleVolume() const
{
  return false;
}

TopoDS_Edge Feature::asSingleEdge() const
{
  if (!isSingleEdge())
    throw insight::Exception("Feature "+type()+" does not provide a single edge!");
  else
    return TopoDS::Edge(shape());
}

TopoDS_Face Feature::asSingleFace() const
{
  if (!isSingleFace())
    throw insight::Exception("Feature "+type()+" does not provide a single face!");
  else
    return TopoDS::Face(shape());
}

TopoDS_Wire Feature::asSingleOpenWire() const
{
  if (!isSingleOpenWire())
    throw insight::Exception("Feature "+type()+" does not provide a single open wire!");
  else
  {
    return asSingleWire();
  }
}

TopoDS_Wire Feature::asSingleClosedWire() const
{
  if (!isSingleClosedWire())
    throw insight::Exception("Feature "+type()+" does not provide a single closed wire!");
  else
  {
    return asSingleWire();
  }
}

TopoDS_Wire Feature::asSingleWire() const
{
  if (isSingleEdge())
  {
      return BRepBuilderAPI_MakeWire(asSingleEdge()).Wire();
  }
  else if (isSingleWire())
  {
    return TopoDS::Wire(shape());
  }
  else
    throw insight::Exception("Feature "+type()+" does not provide a single wire!");
}


TopoDS_Shape Feature::asSingleVolume() const
{
  if (!isSingleVolume())
    throw insight::Exception("Feature "+type()+" does not provide a single volume!");
  else
    return shape();
}



void Feature::copyDatums(const Feature& m1, const std::string& prefix, std::set<std::string> excludes)
{
    copyDatumsTransformed(m1, gp_Trsf(), prefix, excludes);
}

bool isIdentity(const gp_Trsf& trsf)
{
    gp_Trsf identity;
    bool equal=true;
    for (int i=1; i<=3; ++i)
        for (int j=1; j<=4; ++j)
        {
            if (fabs(trsf.Value(i,j)-identity.Value(i,j))>SMALL)
                equal=false;
        }
    return equal;
}

void Feature::copyDatumsTransformed(
    const Feature& m1,
    const gp_Trsf& trsf,
    const std::string& prefix,
    std::set<std::string> excludes)
{

    // Transform all ref points and ref vectors
    copyDatumItems(m1.getDatumScalars(), refvalues_,
              [](double s)
                { return s; },
              "datum value", prefix, excludes);

    copyDatumItems(m1.getDatumPoints(), refpoints_,
              [&trsf](const arma::mat& p)
                { return vec3(to_Pnt(p).Transformed(trsf)); },
              "datum point", prefix, excludes, {"O"} );

    copyDatumItems(m1.getDatumVectors(), refvectors_,
              [&trsf](const arma::mat& v)
              { return vec3(to_Vec(v).Transformed(trsf)); },
              "datum vector", prefix, excludes, {"EX", "EY", "EZ"} );

    copyDatumItems(m1.providedSubshapes(), providedSubshapes_,
              [&trsf](FeaturePtr ss)
              { return isIdentity(trsf)?ss:Transform::create(ss, trsf); },
              "subshape", prefix, excludes);

    copyDatumItems(m1.providedDatums(), providedDatums_,
              [&trsf](DatumPtr sd)
              { return isIdentity(trsf)?sd:DatumPtr(new TransformedDatum(sd, trsf)); },
              "datum", prefix, excludes, {"XY", "XZ", "YZ"} );

    for (const auto& fs: m1.providedFeatureSets_)
    {
        providedFeatureSets_[prefix+fs.first]=
            // same IDs but on this model
            std::make_shared<FeatureSet>(
                shared_from_this(),
                fs.second->shape(),
                fs.second->data());
    };
}




const Feature::RefValuesList& Feature::getDatumScalars() const
{
  checkForBuildDuringAccess();
  return refvalues_;
}

const Feature::RefPointsList& Feature::getDatumPoints() const
{
  checkForBuildDuringAccess();
  return refpoints_;
}

const Feature::RefVectorsList& Feature::getDatumVectors() const
{
  checkForBuildDuringAccess();
  return refvectors_;
}

double Feature::getDatumScalar(const std::string& name) const
{
  checkForBuildDuringAccess();
  RefValuesList::const_iterator i = refvalues_.find(name);
  if (i!=refvalues_.end())
  {
    return i->second;
  }
  else
  {
    std::ostringstream av;
    for (const RefValuesList::value_type& i: refvalues_)
    {
      av<<" "<<i.first;
    }
    throw insight::Exception("the feature does not define a reference value named \""+name+"\". Available:"+av.str());
    return 0.0;
  }
}

arma::mat Feature::getDatumPoint(const std::string& name) const
{
  checkForBuildDuringAccess();
  RefPointsList::const_iterator i = refpoints_.find(name);
  if (i!=refpoints_.end())
  {
    return i->second;
  }
  else
  {
    std::ostringstream av;
    for (const RefPointsList::value_type& i: refpoints_)
    {
      av<<" "<<i.first;
    }
    throw insight::Exception("the feature does not define a reference point named \""+name+"\". Available:"+av.str());
    return arma::mat();
  }
}

arma::mat Feature::getDatumVector(const std::string& name) const
{
  checkForBuildDuringAccess();
  RefVectorsList::const_iterator i = refvectors_.find(name);
  if (i!=refvectors_.end())
  {
    return i->second;
  }
  else
  {
    std::ostringstream av;
    for (const RefVectorsList::value_type& i: refvectors_)
    {
      av<<" "<<i.first;
    }
    throw insight::Exception("the feature does not define a reference vector named \""+name+"\". Available:"+av.str());
    return arma::mat();
  }
}

#define GMSH_NUMBERING_V2
#undef GMSH_DEBUG

void Feature::nameFeatures()
{
  // Don't call "shape()" here!
    idx_.reset(new SubshapeNumbering(shape_));
}

void Feature::extractReferenceFeatures()
{
  ///////////////////////////////////////////////////////////////////////////////
  /////////////// save reference points
  auto allptidx=allVerticesSet();
  for (int i: allptidx)
  {
    refpoints_[ str(format("v%d")%i) ] = vertexLocation(i);
  }
}

const TopoDS_Face& Feature::face(FeatureID i) const
{
    checkForBuildDuringAccess();
    return idx_->faceByTag(i);
}

const TopoDS_Edge& Feature::edge(FeatureID i) const
{
    checkForBuildDuringAccess();
    return idx_->edgeByTag(i);
}

const TopoDS_Vertex& Feature::vertex(FeatureID i) const
{
    checkForBuildDuringAccess();
    return idx_->vertexByTag(i);
}

const TopoDS_Solid& Feature::subsolid(FeatureID i) const
{
    checkForBuildDuringAccess();
    return idx_->solidByTag(i);
}


FeatureID Feature::solidID(const TopoDS_Shape& f) const
{
    checkForBuildDuringAccess();
    return idx_->tagOfSolid(TopoDS::Solid(f));
}

FeatureID Feature::faceID(const TopoDS_Shape& f) const
{
    checkForBuildDuringAccess();
    return idx_->tagOfFace(TopoDS::Face(f));
}

FeatureID Feature::edgeID(const TopoDS_Shape& e) const
{
    checkForBuildDuringAccess();
    return idx_->tagOfEdge(TopoDS::Edge(e));
}

FeatureID Feature::vertexID(const TopoDS_Shape& v) const
{
    checkForBuildDuringAccess();
    return idx_->tagOfVertex(TopoDS::Vertex(v));
}


void Feature::write(const boost::filesystem::path& file) const
{
  std::ofstream f(file.c_str());
  write(f);
}


void Feature::write(std::ostream& f) const
{
  f<<isleaf_<<endl;

  // the shape
  {
    std::ostringstream bufs;
    BRepTools::Write(shape(), bufs);
    std::string buf=bufs.str();
    f<<buf.size()<<endl;
    f<<buf<<endl;
  }


//   RefValuesList refvalues_;
  f<<refvalues_.size()<<endl;
  for (const RefValuesList::value_type& i: refvalues_)
  {
    f<<i.first<<endl;
    f<<i.second<<endl;
  }
//   RefPointsList refpoints_;
  f<<refpoints_.size()<<endl;
  for (const RefPointsList::value_type& i: refpoints_)
  {
    f<<i.first<<endl;
    f<<i.second(0)<<" "<<i.second(1)<<" "<<i.second(2)<<endl;
  }
//   RefVectorsList refvectors_;
  f<<refvectors_.size()<<endl;
  for (const RefVectorsList::value_type& i: refvectors_)
  {
    f<<i.first<<endl;
    f<<i.second(0)<<" "<<i.second(1)<<" "<<i.second(2)<<endl;
  }

  f<<density()<<endl;
  f<<areaWeight()<<endl;
}

void Feature::read(const boost::filesystem::path& file)
{
  cout<<"Reading model of type "<<type()<<" from cache file "<<file<<endl;
  std::ifstream f(file.c_str());
  read(f);
}

bool Feature::isTransformationFeature() const
{
  return false;
}

gp_Trsf Feature::transformation() const
{
  throw insight::Exception("not implemented");
  return gp_Trsf();
}



string Feature::generateScriptCommand() const
{
    return std::string();
}


bool Feature::TopologicalProperties::onlyEdges() const
{
    return nEdges>0 && nFaces==0;
}


Feature::TopologicalProperties Feature::topologicalProperties() const
{
    ShapeAnalysis_ShapeContents sas;
    sas.Perform(shape());
    return {
        sas.NbVertices(), sas.NbEdges(),
        sas.NbFaces(), sas.NbShells(),
        sas.NbSolids() };
}



bool Feature::pointIsInsideVolume(const arma::mat& p, bool onBoundary) const
{
    BRepClass3d_SolidClassifier sc(
        shape(), to_Pnt(p), Precision::Confusion() );

    bool result = sc.State() == TopAbs_IN;
    if (onBoundary)
    {
        result = result || (sc.State() == TopAbs_ON);
    }
    return result;
}




VTKActorList Feature::createVTKActors() const
{
    if (topologicalProperties().onlyEdges())
    {
        // if shape consists only of edges,
        // create a set of actors for each edge
        // to be able to pick locations inside of
        // a possible edge loop without
        // triggering a selection
        std::vector<vtkSmartPointer<vtkProp> > actors;
        for (TopExp_Explorer ex(shape(),TopAbs_EDGE); ex.More(); ex.Next())
        {
            auto shape = vtkSmartPointer<ivtkOCCShape>::New();
            shape->SetShape( ex.Current() );

            auto actor = vtkSmartPointer<vtkActor>::New();
            actor->SetMapper( vtkSmartPointer<vtkPolyDataMapper>::New() );
            actor->GetMapper()->SetInputConnection(shape->GetOutputPort());

            actors.push_back(actor);
        }
        return actors;
    }
    else
    {
        auto shape = vtkSmartPointer<ivtkOCCShape>::New();
        shape->SetShape( this->shape() );

        auto actor = vtkSmartPointer<vtkActor>::New();
        actor->SetMapper( vtkSmartPointer<vtkPolyDataMapper>::New() );
        actor->GetMapper()->SetInputConnection(shape->GetOutputPort());
        return {actor};
    }
}



Handle(Poly_Triangulation) Feature::triangulation(double tol) const
{
    Poly_ListOfTriangulation triangulations;

    double  maxsize=1e300;

    Bnd_Box aBndBox;
    BRepBndLib::Add (shape(), aBndBox, Standard_False);
    if (!aBndBox.IsVoid())
    {
#define MAX2(X, Y)    (Abs(X) > Abs(Y) ? Abs(X) : Abs(Y))
#define MAX3(X, Y, Z) (MAX2 (MAX2 (X, Y), Z))
        Standard_Real aXmin, aYmin, aZmin, aXmax, aYmax, aZmax;
        aBndBox.Get (aXmin, aYmin, aZmin, aXmax, aYmax, aZmax);
        maxsize = MAX3 (aXmax-aXmin, aYmax-aYmin, aZmax-aZmin);
        tol=maxsize * tol /*theDrawer->DeviationCoefficient()*/;
        // we store computed relative deflection of shape as absolute deviation coefficient
        // in case relative type to use it later on for sub-shapes.
        // theDrawer->SetMaximalChordialDeviation (aDeflection);
#undef MAX2
#undef MAX3
    }
    // }


    for (TopExp_Explorer ex(shape(), TopAbs_FACE); ex.More(); ex.Next())
    {
        auto f=TopoDS::Face(ex.Current());

        TopLoc_Location loc;
        const int maxRefineAttempts=4;
        const double refine=0.25;

        auto mesh = BRep_Tool::Triangulation(f,loc);
        if (!mesh)
        {
            double curtol=tol;

            // if (theDrawer->TypeOfDeflection() == Aspect_TOD_RELATIVE)
            // {


            int attempt=0;
            // double curtol=aDeflection;

            do
            {
                if (attempt>0)
                {
                    std::cout<<"doing another attempt ("<<attempt<<") to mesh face"<<std::endl;
                }

                Bnd_Box box;

                double angtol = 20. * M_PI / 180.;
                bool relative = false;

#if (OCC_VERSION_HEX >= 0x070400)
                IMeshTools_Parameters p;
                p.Angle=angtol;
                p.Deflection=curtol;
                p.Relative=relative;
                BRepMesh_IncrementalMesh  m(f, p);
#else
# if (OCC_VERSION_MAJOR>=7)
                BRepMesh_FastDiscret::Parameters p;
                p.Angle=angtol;
                p.Deflection=curtol;
                p.Relative=relative;
                BRepMesh_FastDiscret m(box, p);
# else
                BRepMesh_FastDiscret m(curtol, angtol, box, true, false, relative, false);
# endif
                m.Perform(f);
#endif
                attempt++;
                curtol *= refine;

                mesh = BRep_Tool::Triangulation(f,loc);
            }
            while (!mesh && (attempt<maxRefineAttempts));

        }


        if (mesh.IsNull())
        {
            throw insight::CADException(
                {
                    {"face to triangulate", cad::Import::create(f)},
                    {"parent shape", shared_from_this()}
                },
                "face has no triangulation!" );
        }
        mesh=mesh->Copy();

        for (int i=1; i<=mesh->NbNodes(); ++i)
        {
            mesh->SetNode(i,
                mesh->Node(i).Transformed(loc) );
        }

        triangulations.Append(mesh);
    }

    insight::assertion(
        triangulations.Extent()>=1,
        "there are no triangulations!" );

    return Poly::Catenate(triangulations);
}




vtkSmartPointer<vtkPolyData> Feature::triangulationToVTK(double tol) const
{
    auto mesh = triangulation(tol);

    auto pts = vtkSmartPointer<vtkPoints>::New();
    pts->SetDataTypeToDouble();
    pts->SetNumberOfPoints(mesh->NbNodes());

    for (int i=1; i<=mesh->NbNodes(); ++i)
    {
        auto p=mesh->
#if OCC_VERSION_MAJOR<7
                 Nodes().Value(i)
#else
                 Node(i)
#endif
                     .XYZ();
        pts->SetPoint(i-1, p.X(), p.Y(), p.Z());
    }


    auto cells = vtkSmartPointer<vtkCellArray>::New();
    for (int i=1; i<=mesh->NbTriangles(); ++i)
    {
        auto t=mesh->
#if OCC_VERSION_MAJOR<7
                 Triangles().Value(i)
#else
                 Triangle(i)
#endif
            ;
        vtkIdType vtx[]={t.Value(1)-1, t.Value(2)-1, t.Value(3)-1};
        cells->InsertNextCell(3, vtx);
    }

    auto vmesh = vtkSmartPointer<vtkPolyData>::New();
    vmesh->SetPoints(pts);
    vmesh->SetPolys(cells);
    return vmesh;
}



std::vector<double> Feature::samplePoints(double tol) const
{
    checkForBuildDuringAccess();

    // the triangulation may be created here and is stored in the (possibly shared) shape
    std::lock_guard<std::recursive_mutex> lock(shapeModificationMutex());

    std::vector<double> pts;
    auto addPoint = [&pts](const gp_Pnt& p)
    {
        pts.push_back(p.X());
        pts.push_back(p.Y());
        pts.push_back(p.Z());
    };

    bool hasFaces = TopExp_Explorer(shape(), TopAbs_FACE).More();
    if (hasFaces)
    {
        auto mesh = triangulation(tol);
        if (!mesh.IsNull())
        {
            pts.reserve(3*mesh->NbNodes());
            for (int i=1; i<=mesh->NbNodes(); ++i)
                addPoint(mesh->Node(i));
        }
    }

    // edges and vertices of discrete geometry (STL carrier face) are meaningless
    if (!refvalues_.count("isSTLGeometry"))
    {
        auto bb=calcBndBox(shape());
        double absTol = tol*std::max(SMALL, arma::norm(bb.col(1)-bb.col(0), 2));

        TopTools_IndexedMapOfShape vertices, edges;
        TopExp::MapShapes(shape(), TopAbs_VERTEX, vertices);
        TopExp::MapShapes(shape(), TopAbs_EDGE, edges);

        for (int i=1; i<=vertices.Extent(); ++i)
            addPoint(BRep_Tool::Pnt(TopoDS::Vertex(vertices(i))));

        for (int i=1; i<=edges.Extent(); ++i)
        {
            TopoDS_Edge e=TopoDS::Edge(edges(i));
            if (BRep_Tool::Degenerated(e)) continue;

            BRepAdaptor_Curve crv(e);
            GCPnts_QuasiUniformDeflection disc(crv, absTol);
            if (disc.IsDone())
            {
                for (int j=1; j<=disc.NbPoints(); ++j)
                    addPoint(disc.Value(j));
            }
        }
    }

    return pts;
}




void Feature::setBOMDescription(
    const BOMDescriptionData &desc )
{
    BOMDescription_ = desc;
}




boost::optional<BOMDescriptionData> Feature::BOMDescription() const
{
    return BOMDescription_;
}




void Feature::addToBOM(BOM &bom) const
{
    if (BOMDescription_.is_initialized())
    {
        bom.insert(shared_from_this());
    }
}




Mass_CoG_Inertia compoundProps(const std::vector<std::shared_ptr<Feature> >& feats, double density_ovr, double aw_ovr)
{
  double m=0.0;
  arma::mat cog=vec3(0,0,0);
  
  double mcs[feats.size()];
  arma::mat cogs[feats.size()];
  
  int i=-1;
  for (const FeaturePtr& f: feats)
  {
      i++;
    mcs[i]=f->mass(density_ovr, aw_ovr);
    cogs[i]=f->modelCoG(density_ovr);

    m += mcs[i];
    cog += cogs[i]*mcs[i];
  }
  cog/=m;
  
  arma::mat inertia=arma::zeros(3,3);
  i=-1;
  for (const FeaturePtr& f: feats)
  { i++;
    arma::mat d = cogs[i] - cog;
    arma::mat dt=arma::zeros(3,3);
    dt(0,1)=-d(2);
    dt(0,2)=d(1);
    dt(1,2)=-d(0);
    dt(1,0)=d(2);
    dt(2,0)=-d(1);
    dt(2,1)=d(0);
    
    inertia += f->modelInertia(density_ovr) + mcs[i]*dt.t()*dt;
  }

  return Mass_CoG_Inertia(m, cog, inertia);
}

arma::mat rotTrsf(const gp_Trsf& tr)
{
  gp_Mat m=tr.VectorialPart();
  
  arma::mat R=arma::zeros(3,3);
  for (int i=0; i<3; i++)
    for (int j=0; j<3; j++)
      R(i,j)=m.Value(i+1,j+1);
    
  return R;
}

arma::mat transTrsf(const gp_Trsf& tr)
{
  gp_XYZ v=tr.TranslationPart();
  return vec3( v.X(), v.Y(), v.Z() );
}

void Feature::read(std::istream& f)
{
  int n;
  
  f>>isleaf_;

  {
    size_t s;
    f>>s;
    
    char buf[s+2];
    f.read(buf, s);
    buf[s]='\0';
//     cout<<buf<<endl;
    
    BRep_Builder b;
    std::istringstream bufs(buf);
    TopoDS_Shape sh;
    BRepTools::Read(sh, bufs, b);
    setShape(sh);
  }



//   RefValuesList refvalues_;
  f>>n;
  cout<<"reading "<<n<<" ref values"<<endl;
  for (int i=0; i<n; i++)
  {
    std::string name;
//     getline(f, name);
    f>>name;
    double v;
    f>>v;
    cout<<name<<": "<<v<<endl;
    refvalues_[name]=v;
  }
//   RefPointsList refpoints_;
  f>>n;
  cout<<"reading "<<n<<" ref points"<<endl;
  for (int i=0; i<n; i++)
  {
    std::string name;
//     getline(f, name);
    f>>name;
    double x, y, z;
    f>>x>>y>>z;
    cout<<name<<": "<<x<<" "<<y<<" "<<z<<endl;
    refpoints_[name]=vec3(x, y, z);
  }
//   RefVectorsList refvectors_;
  f>>n;
  cout<<"reading "<<n<<" ref vectors"<<endl;
  for (int i=0; i<n; i++)
  {
    std::string name;
//     getline(f, name);
    f>>name;
    double x, y, z;
    f>>x>>y>>z;
    refvectors_[name]=vec3(x, y, z);
  }

//   double density_, areaWeight_;

}




bool SingleFaceFeature::isSingleFace() const
{
  return true;
}

bool SingleFaceFeature::isSingleCloseWire() const
{
  return true;
}

TopoDS_Wire SingleFaceFeature::asSingleClosedWire() const
{
  return BRepTools::OuterWire(TopoDS::Face(shape()));;
}



bool SingleVolumeFeature::isSingleVolume() const
{
    return true;
}




void BOM::report(ostream &os) const
{
    os << "=== BOM: ===\n";

    typedef std::map<std::string, int> Customizations;
    typedef std::map<std::string, Customizations> Types;

    Types types;
    for (auto& entry: *this)
    {
        auto bd=entry->BOMDescription();
        if (bd)
        {
            auto t=bd->typeDescription();
            std::string cn;
            if (auto c=bd->customizationDescription())
                cn=*c;

            auto existing=types.find(t);
            if (existing==types.end())
            {
                types[t]=Customizations({{cn, 1}});
            }
            else
            {
                auto &ctl = existing->second;
                auto ictl=ctl.find(cn);
                if (ictl==ctl.end())
                {
                    ctl[cn]=1;
                }
                else
                {
                    ictl->second++;
                }
            }
        }
    }

    for (auto& t:types)
    {
        auto name=t.first;
        auto ctl=t.second;
        int ntotal=0;
        std::for_each(
            ctl.begin(), ctl.end(),
            [&](const decltype(ctl)::value_type& v)
            { ntotal+=v.second; } );
        os << "- " << ntotal << "x " << name << "\n";
        if (ctl.size()>1)
        {
            for (auto& c: ctl)
            {
                os << " * " << c.second << "x " << c.first << "\n";
            }
        }
    }

    os << "== END BOM ==\n";
}


DescriptionWithParameters::DescriptionWithParameters(
    const std::string& templ,
    const std::vector<ScalarPtr>& args )
 :  std::vector<ScalarPtr>(args), template_(templ)
{}

string DescriptionWithParameters::toString() const
{
    auto fmt=boost::format(template_);
    for (auto& a: *this)
    {
        fmt = fmt % a->value() ;
    }
    return str(fmt);
}

DescriptionWithParameters::operator std::string() const
{
    return toString();
}

BOMDescriptionData::BOMDescriptionData(
    DescriptionWithParametersPtr td,
    DescriptionWithParametersPtr cd )
    : typeDescription_(*td)
{
    if (cd) customizationDescription_=*cd;
}

std::string BOMDescriptionData::typeDescription() const
{
    return typeDescription_.toString();
}

boost::optional<std::string> BOMDescriptionData::customizationDescription() const
{
    if (customizationDescription_)
        return customizationDescription_->toString();
    else
        return boost::none;
}

string BOMDescriptionData::toString() const
{
    auto s=typeDescription();
    if (customizationDescription_)
        s+=" ("+customizationDescription_->toString()+")";
    return s;
}

BOMDescriptionData::operator std::string() const
{
    return toString();
}


}


std::shared_ptr<PathParameter> make_filepath(
        cad::FeaturePtr ft,
        const boost::filesystem::path &originalFilePath)
{
    TemporaryFile tf(
                originalFilePath.filename().stem().string()
                +"-%%%%%%"
                +originalFilePath.extension().string()
                );
    ft->saveAs( tf.path() );
    return std::make_shared<PathParameter>(
          FileContainer(tf, originalFilePath),
          "temporary file path" );
}



}
