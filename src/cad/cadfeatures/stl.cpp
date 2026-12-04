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
 */

#include "stl.h"
#include "parser.h"
#include "cadfeature.h"
#include "datum.h"
#include "StlAPI.hxx"

#include <StlAPI_Reader.hxx>

#include <BRep_Builder.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <gp_Pnt.hxx>
#include <OSD_Path.hxx>
#include <RWStl.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <Graphic3d_MaterialAspect.hxx>
#include <AIS_ColoredShape.hxx>
#include <TColStd_HPackedMapOfInteger.hxx>
#include <Geom_SphericalSurface.hxx>
#include "Graphic3d_MaterialAspect.hxx"
#include "AIS_Triangulation.hxx"
#include "Poly.hxx"
#include "MeshVS_MeshPrsBuilder.hxx"
#include "MeshVS_ElementalColorPrsBuilder.hxx"
#include "MeshVS_Drawer.hxx"
#include "MeshVS_DrawerAttribute.hxx"
#include "gp_Sphere.hxx"

#include "base/tools.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>

#include "transform.h"

#include "base/units.h"
#include "base/translations.h"

#include "vtkSTLReader.h"
#include "vtkPolyDataNormals.h"
#include "vtkTriangleFilter.h"
#include "vtkCell.h"

#include "BRep_TFace.hxx"

namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;


namespace insight {
namespace cad {




defineType(STL);
//addToFactoryTable(Feature, STL);
addToStaticFunctionTable(Feature, STL, insertrule);
addToStaticFunctionTable(Feature, STL, ruleDocumentation);



size_t STL::calcHash() const
{
  ParameterListHash h;

  h+=this->type();

  if (const auto* fname = boost::get<boost::filesystem::path>(&geometry_))
  {
    h+=*fname;
  }
  else if (const auto* vpd = boost::get<vtkSmartPointer<vtkPolyData> >(&geometry_))
  {
    h+=vpd->Get(); // memory address
  }

  addTransformToHash(h);

  return h.getHash();
}



void STL::addTransformToHash(ParameterListHash& h) const
{
  if (const auto* trsf = boost::get<gp_Trsf>(&transform_))
  {
    h+=*trsf;
  }
  else if (const auto* ofeat = boost::get<FeaturePtr>(&transform_))
  {
    h+=*ofeat;
  }
}



STL::STL(const STL&o, TreeCloneMap& tcm)
    : Feature(o, tcm), geometry_(o.geometry_)
{
    if (auto *fp=boost::get<FeaturePtr>(&o.transform_))
    {
        transform_=tcm.clone(*fp);
    }
    else
    {
        transform_=o.transform_;
    }
}


STL::STL(GeometrySpecification geometry)
  : geometry_(geometry)
{}




STL::STL(GeometrySpecification geometry,
         TransformationSpecification transform)
  : geometry_(geometry), transform_(transform)
{}









std::unique_ptr<gp_Trsf> STL::geometryTransformation() const
{
  std::unique_ptr<gp_Trsf> tr;
  if (const auto* trsf = boost::get<gp_Trsf>(&transform_))
  {
    tr.reset(new gp_Trsf(*trsf));
  }
  else if (const auto* ofeat = boost::get<FeaturePtr>(&transform_))
  {
    tr.reset(new gp_Trsf(Transform::calcTrsfFromOtherTransformFeature(*ofeat)));
  }
  return tr;
}




vtkSmartPointer<vtkPolyData> STL::readGeometry()
{
  CurrentExceptionContext ex(_("reading STL geometry"));

  vtkSmartPointer<vtkPolyData> pd;

  if (const auto* fname = boost::get<boost::filesystem::path>(&geometry_))
  {
    vtkSmartPointer<vtkSTLReader> stl = vtkSmartPointer<vtkSTLReader>::New();
    stl->SetFileName(fname->string().c_str());
    stl->Update();
    pd=stl->GetOutput();
  }
  else if (const auto* vpd = boost::get<vtkSmartPointer<vtkPolyData> >(&geometry_))
  {
    pd=*vpd;
  }

  return pd;
}




void STL::build()
{
  ExecTimer t("STL::build() ["+featureSymbolName()+"]");

    vtkSmartPointer<vtkPolyData> pd = readGeometry();


    vtkSmartPointer<vtkPolyDataNormals> split = vtkSmartPointer<vtkPolyDataNormals>::New();
    split->SetInputData(pd);
    split->SplittingOn();
    split->ComputeCellNormalsOn();
    split->ConsistencyOn();

    vtkSmartPointer<vtkTriangleFilter> tri = vtkSmartPointer<vtkTriangleFilter>::New();
    tri->SetInputConnection(split->GetOutputPort());

    tri->Update();

    vtkPolyData *split_mesh = tri->GetOutput();

    {
      CurrentExceptionContext ex(_("creating Poly_Triangulation"));

      aSTLMesh_ =
          new Poly_Triangulation
          (
            split_mesh->GetNumberOfPoints(),
            split_mesh->GetNumberOfCells(),
            Standard_False
            );

      for (vtkIdType i = 0; i < split_mesh->GetNumberOfPoints(); i++)
      {
        double xyz[3];
        split_mesh->GetPoint(i, xyz);
        aSTLMesh_->SetNode( i+1, gp_Pnt(xyz[0], xyz[1], xyz[2]) );
      }

      for (vtkIdType i = 0; i < split_mesh->GetNumberOfCells(); i++)
      {
        vtkCell *c = split_mesh->GetCell(i);
        insight::assertion( c->GetNumberOfPoints()==3, _("STL mesh cell needs to have exactly 3 corners"));
        aSTLMesh_->
#if OCC_VERSION_MAJOR<7
            ChangeTriangles().ChangeValue(i+1)
#else
            ChangeTriangle(i+1)
#endif

            =
            Poly_Triangle
            (
              c->GetPointId(0)+1,
              c->GetPointId(1)+1,
              c->GetPointId(2)+1
              );
      }
    }

    // transform points, if required
    auto tr = geometryTransformation();
    if (tr)
    {
      CurrentExceptionContext ex(_("applying transformation"));

      for (int i=1; i<=aSTLMesh_->NbNodes();i++)
      {
        aSTLMesh_->SetNode( i, aSTLMesh_->Node(i).Transformed(*tr) );
      }
    }


    // get bounding box
    Bnd_Box bb;
    {
      CurrentExceptionContext ec(_("computing STL bounding box"));
      for (int i=1; i<=aSTLMesh_->NbNodes();i++)
      {
        bb.Add(aSTLMesh_->
#if OCC_VERSION_MAJOR<7
               Nodes().Value(i)
#else
               Node(i)
#endif
               );
      }
    }

    refvalues_["isSTLGeometry"]=1;

    if (!bb.IsVoid())
    {
      CurrentExceptionContext ex(_("creating TopoDS_Shape"));

      double r=bb.CornerMax().Distance(bb.CornerMin()) /2.;
      gp_Pnt ctr(0.5*(bb.CornerMin().XYZ()+bb.CornerMax().XYZ()));

      TopoDS_Face aFace;
      BRep_Builder aB;
      //  aB.MakeFace(aFace, aSTLMesh);
      aB.MakeFace(aFace, Handle(Geom_Surface)(new Geom_SphericalSurface(gp_Sphere(gp_Ax3(ctr, gp::DZ()), r))), Precision::Confusion());
      aB.UpdateFace(aFace, aSTLMesh_);
      TopLoc_Location nl;
      nl.Identity();
      aFace.Location(nl);

      setShape( aFace );

    }
    else
    {
      CurrentExceptionContext ex(_("insert proxy geometry in place of empty STL"));

      // just insert some non-void geometry
      setShape(BRepPrimAPI_MakeSphere(1).Shape());
    }

}


void STL::replaceDependency(const DependencyReplacement& repl)
{
    if (auto*of=boost::get<FeaturePtr>(&transform_))
    {
        repl(*of);
    }
    invalidate();
}

void STL::addDependencies(DependencyList& dl) const
{
    if (auto*of=boost::get<FeaturePtr>(&transform_))
    {
        return DepListInserter(dl, "transform_")(*of);
    }
}


void STL::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
      (
        "STL",
        std::make_shared<parser::ISCADParser::ModelstepRule>(
           ( '(' >> ruleset.r_path >> ')' )
                  [ qi::_val = phx::bind(
                       &STL::create<GeometrySpecification>,
                       qi::_1) ]
            |
           ( '(' >> ruleset.r_path >> ',' >> ruleset.r_solidmodel_expression >> ')' )
                  [ qi::_val = phx::bind(
                       &STL::create<GeometrySpecification, TransformationSpecification>,
                       qi::_1, qi::_2) ]
          )
      );
}



FeatureCmdInfoList STL::ruleDocumentation()
{
  return {
        FeatureCmdInfo
        (
          "STL",

          "( <path:filename> [, <feature:other transform feature> ] )",

          _("Import a triangulated surface for display. The result can only be used for display, no modelling operations can be performed on it."
            " It can be used as hull in Hydrostatics (evaluated from the triangulation, which should be closed). "
            "Transformations can be reused from other transform features. The name of another transformed feature can be provided optionally.")
          )
        };
}



boost::optional<BOMDescriptionData> STL::BOMDescription() const
{
    if (const auto* fname = boost::get<boost::filesystem::path>(&geometry_))
    {
        return BOMDescriptionData(
                   std::make_shared<DescriptionWithParameters>(
                       fname->filename().string(),
                       std::vector<ScalarPtr>{}),
                   nullptr
                   );
    }
    return boost::optional<BOMDescriptionData>();
}



}
}
