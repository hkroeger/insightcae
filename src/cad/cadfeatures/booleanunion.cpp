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

#include "booleanunion.h"
#include "discretegeometry.h"
#include "parser.h"
#include "occshapeutils.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/tools.h"
#include "base/translations.h"
#include "cadexception.h"
#include "cadfeature.h"
#include "datum.h"
namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;

namespace insight 
{
namespace cad 
{


    
    
defineType(BooleanUnion);
//addToFactoryTable(Feature, BooleanUnion);
addToStaticFunctionTable(Feature, BooleanUnion, insertrule);
addToStaticFunctionTable(Feature, BooleanUnion, ruleDocumentation);

size_t BooleanUnion::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=bool(m2_); if (m2_) h+=*m2_;
  h+=DerivedFeature::calcHash();
  return h.getHash();
}



BooleanUnion::BooleanUnion(const BooleanUnion&o, TreeCloneMap& tcm)
    : DerivedFeature(o, tcm), CL(m2_)
{}


BooleanUnion::BooleanUnion(FeaturePtr m1)
: DerivedFeature(m1)
{
    setFeatureSymbolName( "merged("+m1->featureSymbolName()+")" );
}




BooleanUnion::BooleanUnion(FeaturePtr m1, FeaturePtr m2)
: DerivedFeature(m1),
  m2_(m2)
{
    setFeatureSymbolName( "("+m1->featureSymbolName()+" | "+m2->featureSymbolName()+")" );
}



     
     
     
     
void BooleanUnion::build()
{
    ExecTimer t("BooleanUnion::build() ["+featureSymbolName()+"]");
    
    if (m2_)
    {

        copyDatums(*baseFeature(), "m1_");
        copyDatums(*m2_, "m2_");

        if (isDiscrete(*baseFeature()) || isDiscrete(*m2_))
        {
            setDiscreteShape(
                discreteBoolean(*baseFeature(), *m2_, DiscreteBooleanOperation::Union) );
            baseFeature()->unsetLeaf();
            m2_->unsetLeaf();
            return;
        }

        BRepAlgoAPI_Fuse fuser;
        performBoolean(fuser, *baseFeature(), *m2_);
        if (!fuser.IsDone())
        {
            throw CADException
            (
                shared_from_this(),
                _("could not perform fuse operation.")
            );
        }
        setShape(fuser.Shape());
        baseFeature()->unsetLeaf();
        m2_->unsetLeaf();
    }
    else if (baseFeature())
    {
        copyDatums(*baseFeature());
        baseFeature()->unsetLeaf();

        if (isDiscrete(*baseFeature()))
        {
            // nothing to merge
            setDiscreteShape(discreteSurface(*baseFeature()));
            return;
        }

        TopoDS_Shape res;
        for (TopExp_Explorer ex(*baseFeature(), TopAbs_SOLID); ex.More(); ex.Next())
        {
            if (res.IsNull())
            {
                res=TopoDS::Solid(ex.Current());
            }
            else
            {
                BRepAlgoAPI_Fuse fuser;
                performBoolean(fuser, res, TopoDS::Solid(ex.Current()));
                if (!fuser.IsDone())
                {
                    throw CADException
                    (
                        shared_from_this(),
                        _("could not perform merge operation.")
                    );
                }                
                res=fuser.Shape();
            }
        }
        setShape(res);
    } 
    else
    {
        throw CADException(shared_from_this(), _("no valid base feature for fuse operation provided."));
    }
}




/*! \page BooleanUnion BooleanUnion
  * Return the union of feat1 with feat2.
  * 
  * Syntax: 
  * ~~~~
  * ( <feature expression: feat1> | <feature expression: feat2> ) : feature
  * ~~~~
  *
  * If one of the operands is discrete geometry (STL), the operation is done on
  * triangulated surfaces with CGAL (B-Rep operands are meshed) and the result is discrete.
  * If both surfaces are closed, the union volume is computed.
  * Otherwise the surfaces are just combined.
  * 
  * MergeSolids: Return the union of all solids in feat.
  * 
  * Syntax: 
  * ~~~~
  * MergeSolids( <feature expression: feat> ) : feature
  * ~~~~
  */
void BooleanUnion::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
  (
    "MergeSolids",
    std::make_shared<parser::ISCADParser::ModelstepRule>(
     ( '(' > ruleset.r_solidmodel_expression > ')' )
       [ qi::_val = phx::bind(&BooleanUnion::create<FeaturePtr>, qi::_1) ]
    )
  );
}





FeatureCmdInfoList BooleanUnion::ruleDocumentation()
{
  return {
        FeatureCmdInfo
        (
            "MergeSolids",
         
            "( <feature> )",

          _("Creates a boolean union of all (possibly intersecting) volumes of the given feature.")
        )
  };
}

FeaturePtr operator|(FeaturePtr m1, FeaturePtr m2)
{
  return BooleanUnion::create(m1, m2);
}




}
}
