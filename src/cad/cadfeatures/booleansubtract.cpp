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

#include "booleansubtract.h"
#include "discretegeometry.h"
#include "parser.h"
#include "cadfeature.h"
#include "datum.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/tools.h"
#include "base/translations.h"
#include "cadexception.h"
#include "occshapeutils.h"

namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;

namespace insight 
{
namespace cad 
{


    
    
defineType(BooleanSubtract);
//addToFactoryTable(Feature, BooleanSubtract);
addToStaticFunctionTable(Feature, BooleanSubtract, insertrule);
addToStaticFunctionTable(Feature, BooleanSubtract, ruleDocumentation);

size_t BooleanSubtract::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=*m2_;
  h+=DerivedFeature::calcHash();
  return h.getHash();
}


BooleanSubtract::BooleanSubtract(const BooleanSubtract&o, TreeCloneMap& tcm)
    : DerivedFeature(o, tcm), CL(m2_)
{}


BooleanSubtract::BooleanSubtract(ConstFeaturePtr m1, FeaturePtr m2)
: DerivedFeature(m1),
  m2_(m2)
{
  setFeatureSymbolName( "("+m1->featureSymbolName()+" - "+m2->featureSymbolName()+")" );
}






void BooleanSubtract::build()
{
  ExecTimer t("BooleanSubtract::build() ["+featureSymbolName()+"]");

  if (!baseFeature()) throw insight::CADException(shared_from_this(), _("Boolean subtract: invalid base shape") );
  if (!m2_) throw insight::CADException(shared_from_this(), _("Boolean subtract: invalid tool shape") );

  if (isDiscrete(*baseFeature()) || isDiscrete(*m2_))
  {
    copyDatums(*baseFeature());
    setDiscreteShape(
        discreteBoolean(*baseFeature(), *m2_, DiscreteBooleanOperation::Subtract) );
    baseFeature()->unsetLeaf();
    m2_->unsetLeaf();
    return;
  }

  BRepAlgoAPI_Cut cutter;
  performBoolean(cutter, *baseFeature(), *m2_);

  if (!cutter.IsDone())
  {
      throw insight::CADException
      (
          shared_from_this(),
          _("could not perform cut operation.")
      );
  }

  TopoDS_Shape subs=cutter.Shape();
  setShape(subs);

  copyDatums(*baseFeature());
  baseFeature()->unsetLeaf();
  m2_->unsetLeaf();
}


FeaturePtr operator-(FeaturePtr m1, FeaturePtr m2)
{
  return BooleanSubtract::create(m1, m2);
}




/*! \page BooleanSubtract BooleanSubtract
  * Return the subtraction of feat2 from feat1.
  * 
  * Syntax: 
  * ~~~~
  * ( <feature expression: feat1> - <feature expression: feat2> ) : feature
  * ~~~~
  *
  * If one of the operands is discrete geometry (STL), the operation is done on
  * triangulated surfaces with CGAL (B-Rep operands are meshed) and the result is discrete.
  * If both surfaces are closed, the difference volume is computed.
  * Otherwise feat1 is clipped by the surface feat2 and the part on the outer side
  * of feat2 (in direction of its face normals) is kept.
  */
void BooleanSubtract::insertrule(parser::ISCADParser& ruleset)
{
//   ruleset.modelstepFunctionRules.add
//   (
//     "",	
//     typename parser::ISCADParser::ModelstepRulePtr(new typename parser::ISCADParser::ModelstepRule( 
// 
//     
//       
//     ))
//   );
}




FeatureCmdInfoList BooleanSubtract::ruleDocumentation()
{
  return {};
}




}
}
