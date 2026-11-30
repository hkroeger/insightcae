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

#include "boundedflatface.h"
#include "parser.h"
#include "cadfeature.h"
#include "datum.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/translations.h"


#include "BRepOffsetAPI_MakeFilling.hxx"
#include "base/warningdispatcher.h"

namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;

namespace insight {
namespace cad {


    
    
defineType(BoundedFlatFace);
//addToFactoryTable(Feature, BoundedFlatFace);
addToStaticFunctionTable(Feature, BoundedFlatFace, insertrule);
addToStaticFunctionTable(Feature, BoundedFlatFace, ruleDocumentation);

size_t BoundedFlatFace::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  if (auto* feats
          = boost::get<std::vector<FeaturePtr> >(&edges_))
  {
      for (auto& f: *feats)
      {
        h+=*f;
      }
  }
  else if (auto* fsets
             = boost::get<std::vector<FeatureSetPtr> >(&edges_))
  {
      for (auto& f: *fsets)
      {
          h+=*f;
      }
  }
  return h.getHash();
}



BoundedFlatFace::BoundedFlatFace(const BoundedFlatFace&o, TreeCloneMap& tcm)
: SingleFaceFeature(o, tcm)
{
    if (auto*fv=boost::get<std::vector<FeaturePtr> >(&o.edges_))
    {
        edges_=std::vector<FeaturePtr>();
        auto& edgs=boost::get<std::vector<FeaturePtr> >(edges_);
        for (auto& e: *fv)
        {
            edgs.push_back(tcm.clone(e));
        }
    }
    else if (auto*fs=boost::get<std::vector<FeatureSetPtr> >(&o.edges_))
    {
        edges_=std::vector<FeatureSetPtr>();
        auto& edgs=boost::get<std::vector<FeatureSetPtr> >(edges_);
        for (auto& e: *fs)
        {
            edgs.push_back(tcm.clone(e));
        }
    }
}




BoundedFlatFace::BoundedFlatFace(const std::vector<FeaturePtr>& edges)
: edges_(edges)
{
    for (auto& e: edges)
    {
        insight::assertion(bool(e), "invalid feature pointer supplied");
    }
}




BoundedFlatFace::BoundedFlatFace(const std::vector<FeatureSetPtr>& edges)
: edges_(edges)
{
    for (auto& e: edges)
    {
        insight::assertion(bool(e), "invalid feature set pointer supplied");
    }
}


 
 
void BoundedFlatFace::build()
{
    ShapeFix_Face FixShape;

    TopTools_ListOfShape edgs;
    if
    (
        auto* edgesPtr
        = boost::get<std::vector<FeaturePtr> >(&edges_)
    )
    {
        const std::vector<FeaturePtr>& edges=*edgesPtr;

        int n_ok=0, n_nok=0;
        for (const FeaturePtr& m: edges)
        {
            if (m->isSingleEdge())
            {
                TopoDS_Edge e=m->asSingleEdge();
                edgs.Append(e);
                n_ok++;
            }
            else
            {
                // TopoDS_Wire wire=m->asSingleWire();
                for (TopExp_Explorer ex(m->shape(), TopAbs_EDGE); ex.More(); ex.Next())
                {
                    TopoDS_Edge e=TopoDS::Edge(ex.Current());
                    edgs.Append(e);
                }
                n_ok++;
            }
            //else n_nok++;
        }

        if (n_ok==0)
            throw insight::Exception(_("No valid edge given!"));
        if (n_nok>0)
            insight::Warning(str(format(_("Only %d out of %d given edges were valid!"))
                                 % n_ok % (n_ok+n_nok)));

    }
    else if
    (
        auto* edgesPtr
        = boost::get<std::vector<FeatureSetPtr> >(&edges_)
    )
    {
        const std::vector<FeatureSetPtr>& edges=*edgesPtr;

        for (const FeatureSetPtr& m: edges)
        {
            for (const FeatureID& fi: m->data())
            {
                TopoDS_Edge e=m->model()->edge(fi);
                edgs.Append(e);
            }
        }
    }

    if (edgs.Extent()<2)
        throw insight::Exception("insufficient number of edges (%d)", edgs.Extent());

    BRepBuilderAPI_MakeWire w;
    w.Add(edgs);

    BRepBuilderAPI_MakeFace fb1(w.Wire());
    TopoDS_Face res;
    if (!fb1.IsDone())
    {
     BRepOffsetAPI_MakeFilling fsb;
     for (TopExp_Explorer ex(w, TopAbs_EDGE); ex.More(); ex.Next())
     {
      fsb.Add(TopoDS::Edge(ex.Current()), GeomAbs_C0);
     }
     fsb.Build();

     FixShape.Init(TopoDS::Face(fsb.Shape()));
     FixShape.FixOrientation();
     FixShape.FixIntersectingWires();
     FixShape.FixWiresTwoCoincEdges();
 #if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<9))
     FixShape.FixSmallAreaWire();
 #endif
     FixShape.FixMissingSeam();
     FixShape.FixAddNaturalBound();
     FixShape.FixPeriodicDegenerated();
     FixShape.Perform();
     TopoDS_Face f=FixShape.Face();

     BRepBuilderAPI_MakeFace fb2(BRep_Tool::Surface(f), w.Wire());
     if (!fb2.IsDone())
      throw insight::Exception(_("Failed to generate planar face!"));
     else
       res=fb2.Face();
    }
    else
    {
      res=fb1.Face();
    }

    FixShape.Init(res);

    FixShape.FixOrientation();
    FixShape.FixIntersectingWires();
    FixShape.FixWiresTwoCoincEdges();
#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<9))
    FixShape.FixSmallAreaWire();
#endif
    FixShape.FixMissingSeam();
    FixShape.FixAddNaturalBound();
    FixShape.FixPeriodicDegenerated();
    FixShape.Perform();

    setShape(FixShape.Face());
}




BoundedFlatFace::operator const TopoDS_Face& () const
{
  return TopoDS::Face(shape());
}




/*! \page BoundedFlatFace BoundedFlatFace
  * Return a flat face, bounded by the given wires.
  * 
  * Syntax: 
  * ~~~~
  * BoundedFlatFace( [<feature expression>, ...] ) : feature
  * ~~~~
  * or
  * ~~~~
  * BoundedFlatFace( [<edge feature expression>, ...] ) : feature
  * ~~~~
  */
void BoundedFlatFace::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
  (
    "BoundedFlatFace",	
    typename parser::ISCADParser::ModelstepRulePtr(new typename parser::ISCADParser::ModelstepRule(
    '(' > (
        ( ( ruleset.r_edgeFeaturesExpression % ',' ) > ')' ) // feature expr might start with a solidmodel expression, so try first
            [ qi::_val = phx::bind(&BoundedFlatFace::create<const std::vector<FeatureSetPtr>&>, qi::_1) ]
        |
        ( ( ruleset.r_solidmodel_expression % ',' ) > ')' )
            [ qi::_val = phx::bind(&BoundedFlatFace::create<const std::vector<FeaturePtr>&>, qi::_1) ]
    )))
  );
}



FeatureCmdInfoList BoundedFlatFace::ruleDocumentation()
{
    return {
        FeatureCmdInfo
        (
            "BoundedFlatFace",
         
            "( <feature> [, ..., <feature>] )",

          _("Creates a flat face from a number of edges. Edges are taken from one or more features."
            " Alternative form: BoundedFlatFace( <edgesSelection> [, ..., <edgesSelection>] ) takes the edges from one or more edge selection sets.")
        )
  };
}




}
}
