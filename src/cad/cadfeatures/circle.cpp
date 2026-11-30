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

#include "circle.h"
#include "parser.h"
#include "cadfeature.h"
#include "datum.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/translations.h"
#include "cadfeatures/importsolidmodel.h"


namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;

namespace insight {
namespace cad {


    
    
defineType(Circle);
//addToFactoryTable(Feature, Circle);
addToStaticFunctionTable(Feature, Circle, insertrule);
addToStaticFunctionTable(Feature, Circle, ruleDocumentation);

size_t Circle::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=*p0_;
  h+=*n_;
  h+=*D_;
  if (d_) h+=*d_;
  return h.getHash();
}




void Circle::build()
{
  Handle(Geom_Circle) c =
        GC_MakeCircle(
            to_Pnt(p0_->value()),
            to_Vec(n_->value()),
            0.5*D_->value()
        ).Value();
  
  refpoints_["p0"]=p0_->value();
  
  BRepBuilderAPI_MakeEdge e(c);
  BRepBuilderAPI_MakeWire w;
  w.Add(e.Edge());

  auto face=BRepBuilderAPI_MakeFace(w.Wire()).Shape();

  if (d_)
  {
      Handle(Geom_Circle) ci =
          GC_MakeCircle(
              to_Pnt(p0_->value()),
              to_Vec(n_->value()),
              0.5*d_->value()
              ).Value();
      BRepBuilderAPI_MakeEdge e(ci);
      BRepBuilderAPI_MakeWire w;
      w.Add(e.Edge());
      BRepAlgoAPI_Cut cutter(
          face,
          BRepBuilderAPI_MakeFace(w.Wire()));
      cutter.Build();
      face=cutter.Shape();
  }
  providedSubshapes_["OuterWire"]=Import::create(e.Edge());
  setShape(face);
}



Circle::Circle(const Circle&o, TreeCloneMap& tcm)
    : SingleFaceFeature(o, tcm), CL(p0_), CL(n_), CL(D_), CL(d_)
{}


Circle::Circle(VectorPtr p0, VectorPtr n, ScalarPtr D, ScalarPtr d)
    : p0_(p0), n_(n), D_(D), d_(d)
{
}






Circle::operator const TopoDS_Face& () const
{
  return TopoDS::Face(shape());
}




void Circle::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
  (
    "Circle",	
    std::make_shared<parser::ISCADParser::ModelstepRule>(

    ( '(' > ruleset.r_vectorExpression > ','
             > ruleset.r_vectorExpression > ','
             > ruleset.r_scalarExpression
             > ( ( ',' > ruleset.r_scalarExpression ) | qi::attr(ScalarPtr()) )
             > ')' )
    [ qi::_val = phx::bind(
                       &Circle::create<VectorPtr, VectorPtr, ScalarPtr, ScalarPtr>,
                       qi::_1, qi::_2, qi::_3, qi::_4) ]
      
    )
  );
}




FeatureCmdInfoList Circle::ruleDocumentation()
{
  return {
        FeatureCmdInfo
        (
            "Circle",
         
            "( <vector:p0>, <vector:n>, <scalar:D> [, <scalar:d> ] )",

            std::string(_("Creates a circular face. The circle is centered at p0, the axis vector is n and the diameter D."))
          + _("Optionally, an internal hole is cout out with a diameter d.")
        )
  };
}



}
}
