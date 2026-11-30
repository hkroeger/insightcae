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

#include "circularpattern.h"
#include "parser_tools.h"
#include "transform.h"
#include "cadfeature.h"
#include "datum.h"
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


    
    
defineType(CircularPattern);
//addToFactoryTable(Feature, CircularPattern);
addToStaticFunctionTable(Feature, CircularPattern, insertrule);
addToStaticFunctionTable(Feature, CircularPattern, ruleDocumentation);


void CircularPattern::ExplicitTransformation::replaceDependency(
    const DependencyReplacement &repl )
{
    repl(p0_);
    repl(axis_);
    repl(n_);
}

void CircularPattern::ExplicitTransformation::addDependencies(DependencyList& dl) const
{
    DepListInserter(dl, "p0_")(p0_);
    DepListInserter(dl, "axis_")(axis_);
    DepListInserter(dl, "n_")(n_);
}

std::shared_ptr<DependencySource>
CircularPattern::ExplicitTransformation::shallowClone(TreeCloneMap& tcm) const
{
    auto a=std::make_shared<CircularPattern::ExplicitTransformation>();
    a->p0_=tcm.clone(p0_);
    a->axis_=tcm.clone(axis_);
    a->n_=tcm.clone(n_);
    a->center_=center_;
    return a;
}


size_t CircularPattern::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=*m1_;
  if (auto* otherpat =
      boost::get<FeaturePtr>(&transformation_))
  {
      h+=**otherpat;
  }
  else if (auto* extrsf =
             boost::get<ExplicitTransformation>(&transformation_))
    {
      h+=*extrsf->p0_;
      h+=*extrsf->axis_;
      h+=*extrsf->n_;
      h+=extrsf->center_;
      h+=filterrule_;
    }
  return h.getHash();
}



CircularPattern::CircularPattern(const CircularPattern&o, TreeCloneMap& tcm)
    : Compound(o, tcm),
    CL(m1_), filterrule_(o.filterrule_)
{
    if (auto * fp=boost::get<FeaturePtr>(&o.transformation_))
    {
        transformation_=tcm.clone(*fp);
    }
    else if (auto *et=boost::get<ExplicitTransformation>(&o.transformation_))
    {
        transformation_=
            dynamic_cast<ExplicitTransformation&>(
            *et->shallowClone(tcm));
    }
}

  
CircularPattern::CircularPattern(FeaturePtr m1, VectorPtr p0, VectorPtr axis, ScalarPtr n, bool center, const std::string& filterrule)
: m1_(m1),
  filterrule_(filterrule)
{
    ExplicitTransformation et;
    et.p0_=p0;
    et.axis_=axis;
    et.n_=n;
    et.center_=center;
    transformation_=et;
}




CircularPattern::CircularPattern(FeaturePtr m1, FeaturePtr otherpat)
: m1_(m1), transformation_(otherpat)
{
}





void CircularPattern::build()
{

    int n;
    arma::mat p0, axis;
    double delta_phi, phi0;
    
    if (auto *otherpat=boost::get<FeaturePtr>(&transformation_))
    {
        n=(*otherpat)->getDatumScalar("n");
        p0=(*otherpat)->getDatumPoint("p0");
        delta_phi=(*otherpat)->getDatumScalar("delta_phi");
        axis=(*otherpat)->getDatumVector("axis");
        phi0=(*otherpat)->getDatumScalar("phi0");
    }
    else if (auto* et=boost::get<ExplicitTransformation>(&transformation_))
    {
        n = et->n_->value();
        p0=et->p0_->value();
        delta_phi=norm(et->axis_->value(), 2);
        axis=et->axis_->value()/delta_phi;
        phi0=0.0;
        if (et->center_) phi0=-0.5*delta_phi*double(n-1);
    }
    
    gp_Ax1 ax(to_Pnt(p0), to_Vec(axis));
    
    refvalues_["n"]=n;
    refvalues_["delta_phi"]=delta_phi;
    refvalues_["phi0"]=phi0;
    refpoints_["p0"]=p0;
    refvectors_["axis"]=axis;
    providedSubshapes_["basefeat"]=m1_;
    

    std::vector<std::string> rules;
    if (!filterrule_.empty())
        boost::split(rules, filterrule_, boost::is_any_of(","));

    int j=0;
    CompoundFeatureMap instances;

    std::map<std::string, std::vector<FeaturePtr> > subshapeCompoundFeatures;
    auto sf = m1_->providedSubshapes();

    for (int i=0; i<n; i++)
    {
        bool ok=true;
        try
        {
            for (const std::string& r: rules)
            {
                if (boost::lexical_cast<int>(r)==(i+1)) ok=false;
            }
        }
        catch (...)
        {
            throw insight::Exception(
                _("CircularPattern: invalid filter expression! (was '%s')"),
                filterrule_.c_str());
        }

        if (ok)
        {
            gp_Trsf tr;
            tr.SetRotation(ax, phi0+delta_phi*double(i));
            
            components_[str( format("component%d") % (j+1) )] =
                Transform::create(m1_, tr);
                
            j++;

            for (const auto& pss: sf)
            {
              subshapeCompoundFeatures[pss.first].push_back(Transform::create( m1_->subshape(pss.first), tr ));
            }
        }
    }

    for (const auto& pss: sf)
    {
      providedSubshapes_[pss.first]=Compound::create(subshapeCompoundFeatures[pss.first]);
    }

    m1_->unsetLeaf();
    Compound::build();

}


void CircularPattern::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
  (
    "CircularPattern",
    typename parser::ISCADParser::ModelstepRulePtr(new typename parser::ISCADParser::ModelstepRule(

      '(' 
        > ruleset.r_solidmodel_expression [ qi::_val = qi::_1 ]
        > ',' >
      ( (
          ruleset.r_vectorExpression > ','
        > ruleset.r_vectorExpression > ','
        > ruleset.r_scalarExpression
                         > ( ( ',' >> parser::kw("centered") > qi::attr(true) ) | qi::attr(false) )
                         > ( ( ',' >> parser::kw("not") > ruleset.r_string ) | qi::attr(std::string()) )
        > ')'
      ) [ qi::_val = phx::bind(
                          &CircularPattern::create<FeaturePtr, VectorPtr, VectorPtr, ScalarPtr, bool, const std::string&>,
                          qi::_val, qi::_1, qi::_2, qi::_3, qi::_4, qi::_5) ]
      |
      (
        ruleset.r_solidmodel_expression
        > ')'
      ) [ qi::_val = phx::bind(
                          &CircularPattern::create<FeaturePtr, FeaturePtr>,
                          qi::_val, qi::_1) ]
      )
    ))
  );
}




FeatureCmdInfoList CircularPattern::ruleDocumentation()
{
    return {
        FeatureCmdInfo
        (
            "CircularPattern",
         
            "( <feature:base>, <vector:p0>, <vector:deltaphi>, <scalar:n> [, centered] [, not '<i>,<j>,...'] )",
         
            _("Copies the base feature base into a circular pattern."
            " The copies are rotated around the axis which goes through the point p0 and has the direction of deltaphi."
            " The angular step between successive copies is given by the length of deltaphi and the number of copies is n."
            " If the keyword centered is given, the pattern is created symmetrically in both directions of rotation (The total number of elements is kept)."
            " With not followed by a comma separated list of (one-based) instance numbers, single instances are omitted."
            " Alternative form: CircularPattern( <feature:base>, <feature:other_pattern> ) copies the settings from an existing CircularPattern-feature other_pattern.")
        )
    };
}



}
}
