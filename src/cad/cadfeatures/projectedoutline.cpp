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

#include "projectedoutline.h"
#include "parser.h"
#include "datum.h"
#include "BRepOffsetAPI_NormalProjection.hxx"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/translations.h"


namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;

namespace insight {
namespace cad {



defineType(ProjectedOutline);
//addToFactoryTable(Feature, ProjectedOutline);
addToStaticFunctionTable(Feature, ProjectedOutline, insertrule);
//addToStaticFunctionTable(Feature, ProjectedOutline, ruleDocumentation);


size_t ProjectedOutline::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=*source_;
  h+=*target_;
  return h.getHash();
}



TopoDS_Shape makeOutlineProjection
(
  const Feature& source, 
  const Datum& target
)
{
  if (!target.providesPlanarReference())
      throw insight::Exception(_("Error: Wrong parameter. ProjectedOutline needs a planar reference!"));
  
  gp_Ax3 pln=target;
  
  HLRAlgo_Projector projector( pln.Ax2() );
  gp_Trsf transform=projector.FullTransformation();
  
  
  Handle(HLRBRep_Algo) brep_hlr = new HLRBRep_Algo;
  brep_hlr->Add( source );
  brep_hlr->Projector( projector );
  brep_hlr->Update();
  brep_hlr->Hide();

  // extracting the result sets:
  HLRBRep_HLRToShape shapes( brep_hlr );
  
  TopoDS_Compound allVisible;
  BRep_Builder builder;
  builder.MakeCompound( allVisible );
  TopoDS_Shape vs=shapes.VCompound();
  if (!vs.IsNull()) builder.Add(allVisible, vs);
//   TopoDS_Shape r1vs=shapes.Rg1LineVCompound();
//   if (!r1vs.IsNull()) builder.Add(allVisible, r1vs);
  TopoDS_Shape olvs = shapes.OutLineVCompound();
  if (!olvs.IsNull()) builder.Add(allVisible, olvs);
  
  return allVisible;
}


TopoDS_Shape makeOutlineProjectionEdges
(
  const Feature& source, 
  const Datum& target
)
{
  if (!target.providesPlanarReference())
      throw insight::Exception(_("Error: Wrong parameter. ProjectedOutline needs a planar reference!"));
  
  gp_Ax3 pln=target;

  TopoDS_Face face=BRepBuilderAPI_MakeFace(gp_Pln(pln));
  gp_Trsf trsf;
  trsf.SetTransformation(
    pln,
    gp_Ax3(gp_Pnt(0,0,0), gp_Dir(0,0,1), gp_Dir(1,0,0))
  );
  
  TopoDS_Compound allVisible;
  BRep_Builder builder;
  builder.MakeCompound( allVisible );

  TopoDS_Shape src=source;
  for (TopExp_Explorer ex(src, TopAbs_EDGE); ex.More(); ex.Next())
  {
    TopoDS_Edge edge=TopoDS::Edge(ex.Current());
    BRepLib::BuildCurve3d(edge); // just to be sure...

    //     BRepProj_Projection proj(edge, face, pln.Direction().Reversed());
    BRepOffsetAPI_NormalProjection proj(face);
    proj.SetLimit(false);
    proj.Add(edge);
    proj.Build();

    BRepBuilderAPI_Transform tr( proj.Shape(), trsf.Inverted() );

    builder.Add(allVisible, tr.Shape());
  }

  return allVisible;
}


ProjectedOutline::ProjectedOutline(const ProjectedOutline&o, TreeCloneMap& tcm)
    : Feature(o, tcm), CL(source_), CL(target_)
{}


ProjectedOutline::ProjectedOutline(FeaturePtr source, DatumPtr target)
: source_(source), target_(target)
{}

void ProjectedOutline::build()
{
  if (source_->allFaces()->size()==0)
    setShape(makeOutlineProjectionEdges(*source_, *target_));
  else
    setShape(makeOutlineProjection(*source_, *target_));
}

void ProjectedOutline::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
  (
    "ProjectedOutline",	
    std::make_shared<parser::ISCADParser::ModelstepRule>(

    ( '(' > ruleset.r_solidmodel_expression > ','
             > ruleset.r_datumExpression > ')' )
                  [ qi::_val = phx::bind(
                       &ProjectedOutline::create<FeaturePtr, DatumPtr>,
                       qi::_1, qi::_2) ]
    )
  );
}

}
}
