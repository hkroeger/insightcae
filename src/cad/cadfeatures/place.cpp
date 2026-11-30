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

#include "place.h"
#include "parser.h"
#include "cadfeature.h"
#include "datum.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/tools.h"
#include "base/translations.h"

namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;

namespace insight {
namespace cad {


    
    
defineType(Place);
//addToFactoryTable(Feature, Place);
addToStaticFunctionTable(Feature, Place, insertrule);
addToStaticFunctionTable(Feature, Place, ruleDocumentation);

size_t Place::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=*m_;
  if (refpt_) h+=*refpt_;
  if (other_)
    {
      h+=*other_;
    }
  else
    {
      h+=*p0_;
      h+=*ex_;
      h+=*ez_;
    }
  return h.getHash();
}



Place::Place(const Place&o, TreeCloneMap& tcm)
    : DerivedFeature(o, tcm),
    CL(m_),
    CL(p0_),
    CL(ex_),
    CL(ez_),
    CL(refpt_),
    CL(other_),
    trsf_(o.trsf_)
{}




Place::Place(FeaturePtr m, const gp_Ax2& cs)
: DerivedFeature(m), m_(m) 
{
  trsf_.reset(new gp_Trsf);
  trsf_->SetTransformation(gp_Ax3(cs));
  
  trsf_->Invert();
//   makePlacement(m, tr.Inverted());
}




Place::Place(FeaturePtr m, VectorPtr p0, VectorPtr ex, VectorPtr ez, VectorPtr refpt)
: DerivedFeature(m), m_(m), p0_(p0), ex_(ex), ez_(ez), refpt_(refpt)
{}




Place::Place(FeaturePtr m, FeaturePtr other)
: DerivedFeature(m), m_(m), other_(other)
{}





void Place::build()
{
  ExecTimer t("Place::build() ["+featureSymbolName()+"]");

  if (!trsf_)
  {
      
    trsf_.reset(new gp_Trsf);
    
    if (other_)
    {
        trsf_->SetTransformation
        (
            gp_Ax3(to_Pnt(other_->getDatumPoint("origin")), 
            to_Vec(other_->getDatumVector("ez")), 
            to_Vec(other_->getDatumVector("ex")))
        );
    }
    else
    {
        arma::mat p0=p0_->value(), ez=ez_->value(), ex=ex_->value();
        trsf_->SetTransformation(gp_Ax3(to_Pnt(p0), to_Vec(ez), to_Vec(ex)));

        refpoints_["origin"]=p0;
        refvectors_["ex"]=ex;
        refvectors_["ez"]=ez;
    }
    
    trsf_->Invert();

    if (refpt_)
    {
      gp_Trsf translat;
      translat.SetTranslation(to_Vec(-refpt_->value()));
      trsf_->Multiply(translat);
    }

  }
 
  setShape(BRepBuilderAPI_Transform(m_->shape(), *trsf_).Shape());
  
  copyDatumsTransformed( *m_, *trsf_, "", {"origin", "ex", "ez"} );
}




void Place::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
  (
    "Place",	
    std::make_shared<parser::ISCADParser::ModelstepRule>(
    '(' > ruleset.r_solidmodel_expression [ qi::_val = qi::_1 ]  > ','
    > ( (  ruleset.r_vectorExpression > ','
       > ruleset.r_vectorExpression > ','
       > ruleset.r_vectorExpression >
      ( ( ',' > ruleset.r_vectorExpression ) | qi::attr(VectorPtr()) )
       > ')' )
       [ qi::_val = phx::bind(
                       &Place::create<FeaturePtr, VectorPtr, VectorPtr, VectorPtr, VectorPtr>,
                       qi::_val, qi::_1, qi::_2, qi::_3, qi::_4) ]
    |
    ( ruleset.r_solidmodel_expression > ')' )
         [ qi::_val = phx::bind(
                       &Place::create<FeaturePtr, FeaturePtr>,
                       qi::_val, qi::_1 ) ]
       )
    )
  );
}




FeatureCmdInfoList Place::ruleDocumentation()
{
    return {
        FeatureCmdInfo
        (
            "Place",
            "( <feature:base>, <vector:p0>, <vector:ex>, <vector:ez> [, <vector:refpt> ] )",
            _("Places the feature base in a new coordinate system. The new origin is at point p0, the new x-axis along vector ex and the new z-direction is ez. "
            "Optionally, the point refpt is made coincident with p0 instead of the origin."
            " Alternative form: Place( <feature:base>, <feature:other_place> ) copies the placement from another Place-feature other_place.")
        )
    };
}



gp_Trsf Place::transformation() const
{
  checkForBuildDuringAccess();
  return *trsf_;
}




}
}
