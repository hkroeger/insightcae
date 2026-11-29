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

#include "naca4wing.h"
#include "nacafourdigit.h"
#include "parser.h"
#include "parser_tools.h"
#include "cadexception.h"
#include "cadfeature.h"
#include "featureset.h"
#include "cadfeatures/importsolidmodel.h"
#include "base/tools.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/translations.h"

#include "BRepBuilderAPI_MakeEdge.hxx"
#include "BRepBuilderAPI_MakeFace.hxx"
#include "BRepBuilderAPI_MakeSolid.hxx"
#include "BRepBuilderAPI_MakeWire.hxx"
#include "BRepBuilderAPI_Sewing.hxx"
#include "BRepCheck_Analyzer.hxx"
#include "BRepClass3d_SolidClassifier.hxx"
#include "BRep_Tool.hxx"
#include "GeomAPI_Interpolate.hxx"
#include "GeomAPI_PointsToBSplineSurface.hxx"
#include "GeomFill.hxx"
#include "Geom_BSplineCurve.hxx"
#include "Geom_BSplineSurface.hxx"
#include "Geom_Curve.hxx"
#include "Precision.hxx"
#include "ShapeFix_Solid.hxx"
#include "TColgp_Array2OfPnt.hxx"
#include "TColgp_HArray1OfPnt.hxx"
#include "TopExp_Explorer.hxx"
#include "TopoDS.hxx"
#include "TopoDS_Shell.hxx"
#include "TopoDS_Solid.hxx"

#include <cmath>
#include <map>


namespace qi = boost::spirit::qi;
namespace phx = boost::phoenix;

using namespace std;

namespace insight {
namespace cad {


defineType(Naca4Wing);
addToStaticFunctionTable(Feature, Naca4Wing, insertrule);
addToStaticFunctionTable(Feature, Naca4Wing, ruleDocumentation);


const std::string
    Naca4Wing::UPPER="upper",
    Naca4Wing::LOWER="lower",
    Naca4Wing::ROOT="root",
    Naca4Wing::TIP="tip",
    Naca4Wing::TRAILING_EDGE="trailing_edge";


namespace {

// number of sections along the span
const int nSec = 21;


Handle(Geom_BSplineSurface) interpolateSurface(const TColgp_Array2OfPnt& pts)
{
    GeomAPI_PointsToBSplineSurface ip;
    ip.Interpolate(pts, Approx_IsoParametric);
    if (!ip.IsDone())
        throw insight::Exception(_("Naca4Wing: surface interpolation failed"));
    return ip.Surface();
}


TopoDS_Face makeFace(const Handle(Geom_Surface)& srf, double tol)
{
    BRepBuilderAPI_MakeFace mf(srf, tol);
    if (!mf.IsDone())
        throw insight::Exception(_("Naca4Wing: face creation failed"));
    return mf.Face();
}


// boundary curves of a surface: iso line at first or last u parameter (root/tip)
TopoDS_Edge uIsoEdge(const Handle(Geom_Surface)& srf, bool last)
{
    double u0, u1, v0, v1;
    srf->Bounds(u0, u1, v0, v1);
    Handle(Geom_Curve) c = srf->UIso(last ? u1 : u0);
    return BRepBuilderAPI_MakeEdge(c, v0, v1).Edge();
}


Handle(Geom_Surface) surfaceOf(const TopoDS_Shape& f)
{
    TopLoc_Location loc;
    return BRep_Tool::Surface(TopoDS::Face(f), loc);
}


} // anonymous namespace




size_t Naca4Wing::calcHash() const
{
    ParameterListHash h;
    h+=this->type();
    if (tc_)
    {
        h+=*tc_;
        h+=*m_;
        h+=*p_;
    }
    else
    {
        h+=code_;
    }
    h+=*p0_;
    h+=*ex_;
    h+=*ez_;
    h+=*chord_;
    h+=*displacement_;
    h+=*tofs_;
    h+=*clipte_;
    return h.getHash();
}




Naca4Wing::Naca4Wing(const Naca4Wing& o, TreeCloneMap& tcm)
    : SingleVolumeFeature(o, tcm),
      code_(o.code_), CL(tc_), CL(m_), CL(p_),
      CL(p0_), CL(ex_), CL(ez_),
      CL(chord_), CL(displacement_),
      CL(tofs_), CL(clipte_)
{}




Naca4Wing::Naca4Wing(
    const std::string& code,
    VectorPtr p0, VectorPtr ex, VectorPtr ez,
    FunctionPtr chord, FunctionPtr displacement,
    ScalarPtr tofs, ScalarPtr clipte )
    : code_(code),
      p0_(p0), ex_(ex), ez_(ez),
      chord_(chord), displacement_(displacement),
      tofs_(tofs), clipte_(clipte)
{}




Naca4Wing::Naca4Wing(
    ScalarPtr tc, ScalarPtr m, ScalarPtr p,
    VectorPtr p0, VectorPtr ex, VectorPtr ez,
    FunctionPtr chord, FunctionPtr displacement,
    ScalarPtr tofs, ScalarPtr clipte )
    : tc_(tc), m_(m), p_(p),
      p0_(p0), ex_(ex), ez_(ez),
      chord_(chord), displacement_(displacement),
      tofs_(tofs), clipte_(clipte)
{}




std::shared_ptr<Naca4Wing> Naca4Wing::createFromProfileParameters(
    const std::vector<ScalarPtr>& tcmp,
    VectorPtr p0, VectorPtr ex, VectorPtr ez,
    FunctionPtr chord, FunctionPtr displacement,
    ScalarPtr tofs, ScalarPtr clipte )
{
    insight::assertion(tcmp.size()==3, "expected three profile parameters");
    return create<ScalarPtr, ScalarPtr, ScalarPtr,
                  VectorPtr, VectorPtr, VectorPtr,
                  FunctionPtr, FunctionPtr,
                  ScalarPtr, ScalarPtr>(
        tcmp[0], tcmp[1], tcmp[2], p0, ex, ez, chord, displacement, tofs, clipte );
}




void Naca4Wing::build()
{
    ExecTimer t("Naca4Wing::build() ["+featureSymbolName()+"]");

    // ===== profile parameters
    double tc=0., m=0., p=0.;
    if (tc_)
    {
        tc=tc_->value();
        m=m_->value();
        p=p_->value();
    }
    else
    {
        NacaFourDigit::parseCode(code_, tc, m, p);
    }
    const double tofs=tofs_->value();
    const double clipte=clipte_->value();

    // ===== coordinate system
    arma::mat p0=p0_->value();
    arma::mat ez=ez_->value();
    const double S=arma::norm(ez, 2);
    if (S<SMALL)
        throw insight::CADException(
            shared_from_this(), _("Naca4Wing: the span vector must not be zero"));
    ez/=S;

    arma::mat ex=ex_->value();
    ex -= arma::dot(ex, ez)*ez; // sections normal to the span direction
    const double L0=arma::norm(ex, 2);
    if (L0 < 1e-9*S)
        throw insight::CADException(
            shared_from_this(), _("Naca4Wing: the chord vector must not be parallel to the span vector"));
    ex/=L0;
    arma::mat ey=arma::cross(ez, ex);

    const double tol = 1e-7*std::max(S, L0);

    // ===== sections
    const int np=NacaFourDigit::nProfilePoints;
    std::vector<NacaFourDigit::SectionPoints> secs;
    std::vector<double> ts, chords;
    for (int i=0; i<nSec; ++i)
    {
        // clustered near root and tip
        double ti = (i==nSec-1) ? 1. : 0.5*(1.-std::cos(M_PI*double(i)/double(nSec-1)));

        double c = chord_->value(ti);
        double d = displacement_->value(ti);
        double Lc = c*L0;
        if ( (Lc - 2.*tofs - clipte) <= tol )
            throw insight::CADException(
                shared_from_this(),
                _("Naca4Wing: the chord length has to be positive (and larger than the offset and TE clipping), but it is %g at t=%g"),
                Lc, ti );

        arma::mat ple = p0 + ti*S*ez + d*Lc*ex; // positive d: towards TE
        secs.push_back(
            NacaFourDigit::sectionPoints(ple, ex, ey, Lc, tc, m, p, tofs, clipte) );
        ts.push_back(ti);
        chords.push_back(Lc);
    }
    const bool clipped=secs.front().clipped;

    // ===== upper and lower surface: u along span, v from LE to TE
    TColgp_Array2OfPnt upPts(1, nSec, 1, np), loPts(1, nSec, 1, np);
    for (int i=0; i<nSec; ++i)
    {
        for (int j=0; j<np; ++j)
        {
            upPts.SetValue(i+1, j+1, secs[i].up[j]);
            loPts.SetValue(i+1, j+1, secs[i].lo[j]);
        }
    }
    Handle(Geom_BSplineSurface) upSrf = interpolateSurface(upPts);
    Handle(Geom_BSplineSurface) loSrf = interpolateSurface(loPts);

    std::map<std::string, std::vector<TopoDS_Face> > namedFaces;
    namedFaces[UPPER].push_back(makeFace(upSrf, tol));
    namedFaces[LOWER].push_back(makeFace(loSrf, tol));

    // ===== clipped trailing edge: ruled faces from upper/lower TE to the camber line
    Handle(Geom_Surface) teUpSrf, teLoSrf;
    if (clipped)
    {
        Handle(TColgp_HArray1OfPnt) cpts = new TColgp_HArray1OfPnt(1, nSec);
        for (int i=0; i<nSec; ++i)
            cpts->SetValue(i+1, secs[i].teCamber);
        GeomAPI_Interpolate ci(cpts, false, Precision::Confusion());
        ci.Perform();
        if (!ci.IsDone())
            throw insight::CADException(
                shared_from_this(), _("Naca4Wing: interpolation of the trailing edge camber line failed"));
        Handle(Geom_BSplineCurve) camberTE = ci.Curve();

        double u0, u1, v0, v1;
        upSrf->Bounds(u0, u1, v0, v1);
        teUpSrf = GeomFill::Surface(upSrf->VIso(v1), camberTE);
        loSrf->Bounds(u0, u1, v0, v1);
        teLoSrf = GeomFill::Surface(loSrf->VIso(v1), camberTE);

        namedFaces[TRAILING_EDGE].push_back(makeFace(teUpSrf, tol));
        namedFaces[TRAILING_EDGE].push_back(makeFace(teLoSrf, tol));
    }

    // ===== planar root and tip faces from the boundaries of the other faces
    auto endWire = [&](bool tip)
    {
        BRepBuilderAPI_MakeWire mw;
        mw.Add(uIsoEdge(upSrf, tip));
        if (clipped)
        {
            const auto& sp = tip ? secs.back() : secs.front();
            mw.Add(BRepBuilderAPI_MakeEdge(sp.up.back(), sp.teCamber).Edge());
            mw.Add(BRepBuilderAPI_MakeEdge(sp.teCamber, sp.lo.back()).Edge());
        }
        mw.Add(uIsoEdge(loSrf, tip));
        if (!mw.IsDone() || !mw.Wire().Closed())
            throw insight::CADException(
                shared_from_this(),
                _("Naca4Wing: could not build the closed %s section outline"),
                tip ? "tip" : "root" );
        return mw.Wire();
    };

    TopoDS_Wire rootWire=endWire(false), tipWire=endWire(true);
    for (auto e: { std::make_pair(ROOT, rootWire), std::make_pair(TIP, tipWire) })
    {
        BRepBuilderAPI_MakeFace mf(e.second, true);
        if (!mf.IsDone())
            throw insight::CADException(
                shared_from_this(),
                _("Naca4Wing: could not build the planar %s face"), e.first.c_str() );
        namedFaces[e.first].push_back(mf.Face());
    }

    // ===== sew & make solid
    BRepBuilderAPI_Sewing sew(1e-5*std::max(S, L0));
    for (const auto& nf: namedFaces)
        for (const auto& f: nf.second)
            sew.Add(f);
    sew.Perform();

    TopoDS_Shape sewed = sew.SewedShape();
    TopExp_Explorer exs(sewed, TopAbs_SHELL);
    if (!exs.More())
        throw insight::CADException(
            std::map<std::string,TopoDS_Shape>{{"sewed faces", sewed}},
            _("Naca4Wing: sewing did not produce a shell"));
    TopoDS_Shell shell = TopoDS::Shell(exs.Current());
    exs.Next();
    if (exs.More() || sew.NbFreeEdges()>0)
        throw insight::CADException(
            std::map<std::string,TopoDS_Shape>{{"sewed faces", sewed}},
            _("Naca4Wing: the wing surfaces could not be sewn into a closed shell (%d free edges)"),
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
            std::map<std::string,TopoDS_Shape>{{"wing", solid}},
            _("Naca4Wing: the resulting solid is invalid"));

    setShape(solid);

    // ===== named face sets
    // sewing and fixing keep the underlying surfaces, so identify faces by them
    // (use idx_ directly: faceID() would wait for this build to finish)
    std::map<const Geom_Surface*, std::string> surfName;
    for (const auto& nf: namedFaces)
        for (const auto& f: nf.second)
            surfName[surfaceOf(f).get()] = nf.first;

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
        if (i==ids.end() || i->second.size()!=nf.second.size())
            throw insight::CADException(
                shared_from_this(),
                _("Naca4Wing: face(s) \"%s\" not found in the resulting solid"),
                nf.first.c_str() );
        providedFeatureSets_[nf.first] =
            std::make_shared<FeatureSet>(shared_from_this(), Face, i->second);
    }

    providedSubshapes_["RootSection"]=Import::create(rootWire);
    providedSubshapes_["TipSection"]=Import::create(tipWire);

    // ===== reference data
    refpoints_["root_le"] = secs.front().p_le;
    refpoints_["root_te"] = secs.front().p_te;
    refpoints_["tip_le"] = secs.back().p_le;
    refpoints_["tip_te"] = secs.back().p_te;

    double A=0.;
    for (int i=1; i<nSec; ++i)
        A += 0.5*(chords[i]+chords[i-1])*(ts[i]-ts[i-1])*S;

    refvalues_["span"] = S;
    refvalues_["chord_root"] = chords.front();
    refvalues_["chord_tip"] = chords.back();
    refvalues_["area"] = A;
}




void Naca4Wing::insertrule(parser::ISCADParser& ruleset)
{
    ruleset.modelstepFunctionRules.add
    (
        "Naca4Wing",
        std::make_shared<parser::ISCADParser::ModelstepRule>(
            '(' >
            ((  ruleset.r_string > ','
                > ruleset.r_vectorExpression > ','
                > ruleset.r_vectorExpression > ','
                > ruleset.r_vectorExpression > ','
                > ruleset.r_functionExpression > ','
                > ruleset.r_functionExpression
                > ( (',' >> ruleset.r_scalarExpression) | qi::attr(scalarconst(0.0)) )
                > ( (',' >> parser::kw("clipte") > ruleset.r_scalarExpression) | qi::attr(scalarconst(0.0)) )
                > ')' )
             [ qi::_val = phx::bind(
                  &Naca4Wing::create<const std::string&,
                                     VectorPtr, VectorPtr, VectorPtr,
                                     FunctionPtr, FunctionPtr,
                                     ScalarPtr, ScalarPtr>,
                  qi::_1, qi::_2, qi::_3, qi::_4, qi::_5, qi::_6, qi::_7, qi::_8) ]

             |
             (  qi::repeat(3)[ ruleset.r_scalarExpression > ',' ]
                > ruleset.r_vectorExpression > ','
                > ruleset.r_vectorExpression > ','
                > ruleset.r_vectorExpression > ','
                > ruleset.r_functionExpression > ','
                > ruleset.r_functionExpression
                > ( (',' >> ruleset.r_scalarExpression) | qi::attr(scalarconst(0.0)) )
                > ( (',' >> parser::kw("clipte") > ruleset.r_scalarExpression) | qi::attr(scalarconst(0.0)) )
                > ')' )
             [ qi::_val = phx::bind(
                  &Naca4Wing::createFromProfileParameters,
                  qi::_1, qi::_2, qi::_3, qi::_4, qi::_5, qi::_6, qi::_7, qi::_8) ]
            ))
    );
}




FeatureCmdInfoList Naca4Wing::ruleDocumentation()
{
    return {
        FeatureCmdInfo
        (
            "Naca4Wing",
            "( <string:code> | <scalar:tc>, <scalar:m>, <scalar:p>,\n"
            "  <vector:p0>, <vector:L>, <vector:ez>, <function:chord>, <function:displacement>\n"
            "  [, <scalar:tofs>] [, clipte <scalar:clipte>] )",
            _("Creates the solid of a wing with a NACA four digit section."
              " The profile is given either by the four digit code as a string or by relative thickness tc, max camber m and its location p."
              " The wing span reaches from the root at p0 to the tip at p0+ez."
              " L is the base chord vector (direction and length), it is projected into the plane normal to ez."
              " The functions are evaluated at the normalized span coordinate t=0 (root) ... t=1 (tip):"
              " chord(t) is the local chord length as a factor of |L|,"
              " displacement(t) is the chord-wise displacement of the section, as a fraction of the local chord, relative to the straight line p0+t*ez."
              " Positive values move the section towards the trailing edge (streamwise direction),"
              " i.e. the local leading edge is at p0+t*ez+displacement(t)*chord(t)*L."
              " displacement=0 gives a straight leading edge, -0.25 a straight quarter chord line and -1 a straight trailing edge."
              " tofs is an optional thickness offset, clipte an optional length by which the trailing edge is cut (as in Naca4)."
              " Provided face sets: upper, lower, root, tip and, if clipte>0, trailing_edge."
              " Provided subshapes: RootSection, TipSection."
              " Reference points: root_le, root_te, tip_le, tip_te."
              " Reference values: span, chord_root, chord_tip, area (planform area).")
        )
    };
}



}
}
