/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2026  Hannes Kroeger <hannes@kroegeronline.net>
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

#include "sailboathull.h"
#include "parser.h"
#include "cadexception.h"
#include "cadfeature.h"
#include "featureset.h"
#include "base/tools.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/translations.h"

#include "BRepBuilderAPI_MakeEdge.hxx"
#include "BRepBuilderAPI_MakeFace.hxx"
#include "BRepBuilderAPI_MakeSolid.hxx"
#include "BRepBuilderAPI_MakeWire.hxx"
#include "BRepBuilderAPI_Sewing.hxx"
#include "BRepBuilderAPI_Transform.hxx"
#include "BRepCheck_Analyzer.hxx"
#include "BRepClass3d_SolidClassifier.hxx"
#include "BRepGProp.hxx"
#include "BRep_Tool.hxx"
#include "GProp_GProps.hxx"
#include "GeomAPI_PointsToBSplineSurface.hxx"
#include "Geom_BSplineSurface.hxx"
#include "Geom_Curve.hxx"
#include "Precision.hxx"
#include "ShapeFix_Solid.hxx"
#include "TColgp_Array2OfPnt.hxx"
#include "TopExp_Explorer.hxx"
#include "TopoDS.hxx"
#include "TopoDS_Shell.hxx"
#include "TopoDS_Solid.hxx"
#include "gp_Ax2.hxx"
#include "gp_Pnt.hxx"
#include "gp_Trsf.hxx"

#include <cmath>
#include <map>


namespace qi = boost::spirit::qi;
namespace phx = boost::phoenix;

using namespace std;

namespace insight {
namespace cad {


defineType(SailboatHull);
addToStaticFunctionTable(Feature, SailboatHull, insertrule);
addToStaticFunctionTable(Feature, SailboatHull, ruleDocumentation);


const std::string
    SailboatHull::DECK="deck",
    SailboatHull::TRANSOM="transom",
    SailboatHull::SIDE_STARBOARD="side_starboard",
    SailboatHull::SIDE_PORT="side_port",
    SailboatHull::BOTTOM_STARBOARD="bottom_starboard",
    SailboatHull::BOTTOM_PORT="bottom_port";


namespace {

// number of sections along the hull
const int nU = 41;
// number of points across the deck (full width), the side and the bilge arc
const int nVDeck = 5, nVSide = 5, nVArc = 9;


struct Section
{
    double t;
    double b;  // half beam
    double zd; // deck elevation
    double zk; // keel elevation
    double a;  // vertical semi axis of the bilge arc
    double zs; // lower end of the side line
    double s;  // slope dx/dz of the section plane
};


TopoDS_Face makeFace(const TColgp_Array2OfPnt& pts, double tol)
{
    GeomAPI_PointsToBSplineSurface ip;
    ip.Interpolate(pts, Approx_IsoParametric);
    if (!ip.IsDone())
        throw insight::Exception(_("SailboatHull: surface interpolation failed"));
    Handle(Geom_BSplineSurface) srf = ip.Surface();
    BRepBuilderAPI_MakeFace mf(srf, tol);
    if (!mf.IsDone())
        throw insight::Exception(_("SailboatHull: face creation failed"));
    return mf.Face();
}


TopoDS_Edge sternEdge(const TopoDS_Face& f)
{
    TopLoc_Location loc;
    Handle(Geom_Surface) srf = BRep_Tool::Surface(f, loc);
    double u0, u1, v0, v1;
    srf->Bounds(u0, u1, v0, v1);
    Handle(Geom_Curve) c = srf->UIso(u0);
    return BRepBuilderAPI_MakeEdge(c, v0, v1).Edge();
}


Handle(Geom_Surface) surfaceOf(const TopoDS_Shape& f)
{
    TopLoc_Location loc;
    return BRep_Tool::Surface(TopoDS::Face(f), loc);
}


} // anonymous namespace




size_t SailboatHull::calcHash() const
{
    ParameterListHash h;
    h+=this->type();
    h+=*L_;
    h+=*keelHeight_;
    h+=*deckWidth_;
    h+=*deckHeight_;
    h+=*bowAngle_;
    h+=*transomAngle_;
    return h.getHash();
}




SailboatHull::SailboatHull(const SailboatHull& o, TreeCloneMap& tcm)
    : SingleVolumeFeature(o, tcm),
      CL(L_),
      CL(keelHeight_), CL(deckWidth_), CL(deckHeight_),
      CL(bowAngle_), CL(transomAngle_)
{}




SailboatHull::SailboatHull(
    ScalarPtr L,
    FunctionPtr keelHeight,
    FunctionPtr deckWidth,
    FunctionPtr deckHeight,
    ScalarPtr bowAngle,
    ScalarPtr transomAngle )
    : L_(L),
      keelHeight_(keelHeight), deckWidth_(deckWidth), deckHeight_(deckHeight),
      bowAngle_(bowAngle), transomAngle_(transomAngle)
{}




void SailboatHull::build()
{
    ExecTimer t("SailboatHull::build() ["+featureSymbolName()+"]");

    const double L = L_->value();
    const double beta = bowAngle_->value();
    const double tau = transomAngle_->value();

    if (L<=0.)
        throw insight::CADException(
            shared_from_this(), _("SailboatHull: length has to be positive (got %g)"), L);
    if (std::fabs(beta)>=0.5*M_PI || std::fabs(tau)>=0.5*M_PI)
        throw insight::CADException(
            shared_from_this(), _("SailboatHull: bow and transom angles have to be within (-90deg, 90deg)"));

    const double tol = 1e-7*L;

    // ===== evaluate sections
    std::vector<Section> secs(nU);
    for (int i=0; i<nU; ++i)
    {
        Section& sc = secs[i];

        // clustered near both ends
        sc.t = (i==nU-1) ? 1. : 0.5*(1.-std::cos(M_PI*double(i)/double(nU-1)));

        sc.b = 0.5*deckWidth_->value(sc.t);
        sc.zd = deckHeight_->value(sc.t);
        sc.zk = keelHeight_->value(sc.t);

        if (i==nU-1)
        {
            if (std::fabs(sc.b)>1e-6*L)
                throw insight::CADException(
                    shared_from_this(),
                    _("SailboatHull: the deck width has to vanish at the bow (t=1), but it is %g"),
                    2.*sc.b );
            sc.b = 0.;
        }
        else if (sc.b <= tol)
        {
            throw insight::CADException(
                shared_from_this(),
                _("SailboatHull: the deck width has to be positive for t<1, but it is %g at t=%g"),
                2.*sc.b, sc.t );
        }

        double d = sc.zd - sc.zk;
        if (d <= tol)
            throw insight::CADException(
                shared_from_this(),
                _("SailboatHull: the deck has to be above the keel line, but deck height=%g and keel height=%g at t=%g"),
                sc.zd, sc.zk, sc.t );

        sc.a = std::min(sc.b, d); // side line vanishes, if depth < half beam
        sc.zs = sc.zk + sc.a;
        sc.s = (1.-sc.t)*(-std::tan(tau)) + sc.t*std::tan(beta);
    }

    auto pnt = [&](const Section& sc, double y, double z)
    {
        return gp_Pnt( sc.t*L + (z-sc.zd)*sc.s, y, z );
    };

    // ===== point grids (starboard side, deck full width)
    TColgp_Array2OfPnt deckPts(1, nU, 1, nVDeck);
    TColgp_Array2OfPnt sidePts(1, nU, 1, nVSide);
    TColgp_Array2OfPnt bottomPts(1, nU, 1, nVArc);

    for (int i=0; i<nU; ++i)
    {
        const Section& sc = secs[i];

        for (int j=0; j<nVDeck; ++j)
        {
            double y = sc.b*(-1. + 2.*double(j)/double(nVDeck-1));
            if (j==nVDeck-1) y = sc.b; // identical to side top
            deckPts.SetValue(i+1, j+1, pnt(sc, y, sc.zd));
        }

        for (int j=0; j<nVSide; ++j)
        {
            double z = (j==nVSide-1) ? sc.zs
                       : sc.zd + (sc.zs-sc.zd)*double(j)/double(nVSide-1);
            sidePts.SetValue(i+1, j+1, pnt(sc, sc.b, z));
        }

        for (int j=0; j<nVArc; ++j)
        {
            double y, z;
            if (j==0)
            {
                y = sc.b; z = sc.zs; // identical to side bottom
            }
            else if (j==nVArc-1)
            {
                y = 0.; z = sc.zk;
            }
            else
            {
                double phi = 0.5*M_PI*double(j)/double(nVArc-1);
                y = sc.b*std::cos(phi);
                z = sc.zs - sc.a*std::sin(phi);
            }
            bottomPts.SetValue(i+1, j+1, pnt(sc, y, z));
        }
    }

    // ===== check for crossing sections
    for (const TColgp_Array2OfPnt* g: {&deckPts, &sidePts, &bottomPts})
    {
        for (int j=g->LowerCol(); j<=g->UpperCol(); ++j)
        {
            for (int i=g->LowerRow(); i<g->UpperRow(); ++i)
            {
                if (g->Value(i+1, j).X() - g->Value(i, j).X() <= tol)
                {
                    throw insight::CADException(
                        shared_from_this(),
                        _("SailboatHull: the sections near t=%g overlap. Reduce the bow or transom angle."),
                        secs[i-1].t );
                }
            }
        }
    }

    // ===== faces
    TopoDS_Face deck = makeFace(deckPts, tol);
    TopoDS_Face sideS = makeFace(sidePts, tol);
    TopoDS_Face bottomS = makeFace(bottomPts, tol);

    gp_Trsf mirr;
    mirr.SetMirror(gp_Ax2(gp_Pnt(0,0,0), gp_Dir(0,1,0)));
    TopoDS_Face sideP = TopoDS::Face(
        BRepBuilderAPI_Transform(sideS, mirr, true).Shape() );
    TopoDS_Face bottomP = TopoDS::Face(
        BRepBuilderAPI_Transform(bottomS, mirr, true).Shape() );

    // transom from the stern boundaries of the other faces
    BRepBuilderAPI_MakeWire mw;
    for (const TopoDS_Face* f: {&deck, &sideS, &bottomS, &bottomP, &sideP})
    {
        mw.Add(sternEdge(*f));
        if (!mw.IsDone())
            throw insight::CADException(
                shared_from_this(), _("SailboatHull: could not build the transom outline"));
    }
    if (!mw.Wire().Closed())
        throw insight::CADException(
            shared_from_this(), _("SailboatHull: the transom outline is not closed"));

    BRepBuilderAPI_MakeFace mt(mw.Wire(), true);
    if (!mt.IsDone())
        throw insight::CADException(
            shared_from_this(), _("SailboatHull: could not build the planar transom face"));
    TopoDS_Face transom = mt.Face();

    std::map<std::string, TopoDS_Face> namedFaces = {
        {DECK, deck}, {TRANSOM, transom},
        {SIDE_STARBOARD, sideS}, {SIDE_PORT, sideP},
        {BOTTOM_STARBOARD, bottomS}, {BOTTOM_PORT, bottomP}
    };

    // ===== sew & make solid
    BRepBuilderAPI_Sewing sew(1e-5*L);
    for (const auto& nf: namedFaces)
        sew.Add(nf.second);
    sew.Perform();

    TopoDS_Shape sewed = sew.SewedShape();
    TopExp_Explorer exs(sewed, TopAbs_SHELL);
    if (!exs.More())
        throw insight::CADException(
            std::map<std::string,TopoDS_Shape>{{"sewed faces", sewed}}, _("SailboatHull: sewing did not produce a shell"));
    TopoDS_Shell shell = TopoDS::Shell(exs.Current());
    exs.Next();
    if (exs.More() || sew.NbFreeEdges()>0)
        throw insight::CADException(
            std::map<std::string,TopoDS_Shape>{{"sewed faces", sewed}},
            _("SailboatHull: the hull surfaces could not be sewn into a closed shell (%d free edges)"),
            sew.NbFreeEdges() );

    BRepBuilderAPI_MakeSolid ms(shell);
    ShapeFix_Solid sfs(ms.Solid());
    sfs.Perform();
    TopoDS_Solid solid = TopoDS::Solid(sfs.Solid());

    BRepClass3d_SolidClassifier cls(solid);
    cls.PerformInfinitePoint(Precision::Confusion());
    if (cls.State() == TopAbs_IN)
        solid.Reverse();

    if (!BRepCheck_Analyzer(solid).IsValid())
        throw insight::CADException(
            std::map<std::string,TopoDS_Shape>{{"hull", solid}}, _("SailboatHull: the resulting solid is invalid"));

    setShape(solid);

    // ===== named face sets
    // sewing and fixing keep the underlying surfaces, so identify faces by them
    // (use idx_ directly: faceID() would wait for this build to finish)
    std::map<const Geom_Surface*, std::string> surfName;
    for (const auto& nf: namedFaces)
        surfName[surfaceOf(nf.second).get()] = nf.first;

    std::map<std::string, std::vector<FeatureID> > ids;
    for (TopExp_Explorer ex(solid, TopAbs_FACE); ex.More(); ex.Next())
    {
        auto it = surfName.find(surfaceOf(ex.Current()).get());
        if (it!=surfName.end())
            ids[it->second].push_back(idx_->tagOfFace(TopoDS::Face(ex.Current())));
    }
    for (const auto& nf: namedFaces)
    {
        auto i = ids.find(nf.first);
        if (i==ids.end() || i->second.empty())
            throw insight::CADException(
                shared_from_this(),
                _("SailboatHull: face \"%s\" not found in the resulting solid"),
                nf.first.c_str() );
        providedFeatureSets_[nf.first] =
            std::make_shared<FeatureSet>(shared_from_this(), Face, i->second);
    }

    // ===== reference data
    const Section &st=secs.front(), &bw=secs.back();
    refpoints_["transom_top"] = vec3(0., 0., st.zd);
    refpoints_["transom_bottom"] = vec3(st.t*L + (st.zk-st.zd)*st.s, 0., st.zk);
    refpoints_["bow_top"] = vec3(L, 0., bw.zd);
    refpoints_["bow_bottom"] = vec3(L + (bw.zk-bw.zd)*bw.s, 0., bw.zk);

    double bmax=0.;
    for (const auto& sc: secs) bmax = std::max(bmax, 2.*sc.b);
    refvalues_["L"] = L;
    refvalues_["beam_max"] = bmax;
    refvalues_["bow_line_length"] =
        arma::norm(refpoints_["bow_top"]-refpoints_["bow_bottom"], 2);
}




void SailboatHull::insertrule(parser::ISCADParser& ruleset)
{
    ruleset.modelstepFunctionRules.add
    (
        "SailboatHull",
        std::make_shared<parser::ISCADParser::ModelstepRule>(

            ( '('
              > ruleset.r_scalarExpression > ','
              > ruleset.r_functionExpression > ','
              > ruleset.r_functionExpression > ','
              > ruleset.r_functionExpression > ','
              > ruleset.r_scalarExpression > ','
              > ruleset.r_scalarExpression
              > ')' )
            [ qi::_val = phx::bind(
                 &SailboatHull::create<ScalarPtr, FunctionPtr, FunctionPtr, FunctionPtr, ScalarPtr, ScalarPtr>,
                 qi::_1, qi::_2, qi::_3, qi::_4, qi::_5, qi::_6) ]
        )
    );
}




FeatureCmdInfoList SailboatHull::ruleDocumentation()
{
    return {
        FeatureCmdInfo
        (
            "SailboatHull",
            "( <scalar:L>, <function:keelHeight>, <function:deckWidth>, <function:deckHeight>,\n"
            "  <scalar:bowAngle>, <scalar:transomAngle> )",
            _("Creates the solid of a sailboat hull, symmetric about the plane y=0 (x forward, z up, base plane z=0)."
              " The deck reaches from x=0 (transom top) to x=L (bow top)."
              " The functions are evaluated at t=0 (stern) ... t=1 (bow):"
              " keelHeight is the elevation of the keel line, deckWidth the full beam (has to be zero at t=1)"
              " and deckHeight the elevation of the deck."
              " The cross section consists of a horizontal deck line, a vertical side line and a quarter circle with the half beam as radius,"
              " which is tangent to the side and meets the center plane orthogonally."
              " If the depth is less than the half beam, the side line vanishes and the arc becomes a quarter ellipse."
              " bowAngle is the rake of the straight bow line (positive: top forward),"
              " transomAngle the rake of the planar transom (positive: top aft)."
              " Provided face sets: deck, transom, side_starboard, side_port, bottom_starboard, bottom_port."
              " Reference points: transom_top, transom_bottom, bow_top, bow_bottom."
              " Reference values: L, beam_max, bow_line_length.")
        )
    };
}



}
}
