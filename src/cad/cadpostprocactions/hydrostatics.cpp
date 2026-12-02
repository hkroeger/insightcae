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

#include "hydrostatics.h"
#include "parser.h"
#include "parser_tools.h"
#include "cadfeatures.h"
#include "datum.h"
#include "discretehydrostatics.h"

#include "AIS_Point.hxx"
// #include "AIS_Drawer.hxx"
#include "Prs3d_TextAspect.hxx"
#include "occtools.h"
#include "base/warningdispatcher.h"

using namespace boost;
using namespace std;

namespace insight
{
namespace cad
{

defineType(Hydrostatics);

addToStaticFunctionTable2(
    PostprocAction, InsertRule, insertrule,
    Hydrostatics, &Hydrostatics::insertrule );

size_t Hydrostatics::calcHash() const
{
  ParameterListHash h;
  h+=*hullvolume_;
  if (shipmodel_)
  {
    h+=*shipmodel_;
  }
  else
  {
    if (mass_) h+=*mass_;
    if (waterDensity_) h+=*waterDensity_;
    h+=*CoG_;
  }
  h+=*psurf_;
  h+=*nsurf_;
  h+=*elong_;
  h+=*evert_;
  return h.getHash();
}
  
Hydrostatics::Hydrostatics
(
  FeaturePtr hullvolume, 
  FeaturePtr shipmodel, 
  VectorPtr psurf, 
  VectorPtr nsurf, 
  VectorPtr elong, 
  VectorPtr evert
)
: hullvolume_(hullvolume), shipmodel_(shipmodel),
  psurf_(psurf), nsurf_(nsurf),
  elong_(elong), evert_(evert)
{}


Hydrostatics::Hydrostatics
(
  FeaturePtr hullvolume,
  ScalarPtr mass,
  VectorPtr CoG,
  VectorPtr psurf,
  VectorPtr nsurf,
  VectorPtr elong,
  VectorPtr evert,
  ScalarPtr waterDensity
)
: hullvolume_(hullvolume),
  mass_(mass), CoG_(CoG), waterDensity_(waterDensity),
  psurf_(psurf), nsurf_(nsurf),
  elong_(elong), evert_(evert)
{}


PostprocActionPtr Hydrostatics::createFromParser
(
  const std::vector<VectorPtr>& psurf_nsurf_elong_evert,
  FeaturePtr hullvolume,
  const boost::optional<ScalarPtr>& mass,
  const boost::optional<VectorPtr>& CoG,
  const boost::optional<FeaturePtr>& shipmodel,
  const boost::optional<ScalarPtr>& waterDensity
)
{
  insight::assertion(
        psurf_nsurf_elong_evert.size()==4,
        "Hydrostatics: expected four direction vectors" );
  const auto& v = psurf_nsurf_elong_evert;

  if (shipmodel && !mass && !CoG && !waterDensity)
  {
    return create<FeaturePtr,FeaturePtr,VectorPtr,VectorPtr,VectorPtr,VectorPtr>(
          hullvolume, *shipmodel, v[0], v[1], v[2], v[3] );
  }
  else if (!shipmodel && CoG && !(mass && waterDensity))
  {
    return create<FeaturePtr,ScalarPtr,VectorPtr,VectorPtr,VectorPtr,VectorPtr,VectorPtr,ScalarPtr>(
          hullvolume,
          mass ? *mass : ScalarPtr(), *CoG,
          v[0], v[1], v[2], v[3],
          waterDensity ? *waterDensity : ScalarPtr() );
  }
  else
  {
    throw insight::Exception(
          "Hydrostatics: expected either (hull, shipmodel), (hull, mass, CoG)"
          " or (hull, CoG [, density rho])!" );
  }
}


bool Hydrostatics::isDiscreteHull() const
{
  if (hullvolume_->getDatumScalars().count("isSTLGeometry"))
    return true;

  // no solid, but a triangulation: treat as discrete hull
  TopExp_Explorer ex(hullvolume_->shape(), TopAbs_SOLID);
  return !ex.More() && hullvolume_->hasTriangulation();
}


void Hydrostatics::build()
{
  elat_=arma::cross(nsurf_->value(), elong_->value());

  hullvolume_->checkForBuildDuringAccess();
  if (isDiscreteHull())
  {
    // triangulated hull (e.g. STL): no BRep available,
    // evaluate surface integrals over the triangulation

    // the surface integrals are only valid, if the triangulation
    // is the boundary of a single volume
    auto check = analyseTriangulatedSurface( hullvolume_->shape() );
    if (!check.validVolumeBoundary())
    {
      throw insight::Exception(
            "Hydrostatics: the triangulated hull surface is not the boundary of a volume!\n%s",
            check.summary().c_str() );
    }
    auto open = check.openPieces();
    if (!open.empty())
    {
      insight::Warning(
            "Hydrostatics: %d piece(s) of the triangulated hull surface are not closed."
            " Results are approximate.\n%s",
            int(open.size()), check.summary().c_str() );
    }

    auto r = computeDiscreteHydrostatics(
        hullvolume_->shape(), psurf_->value(), nsurf_->value() );

    V_ = r.V;
    B_ = r.B;
    I_ = r.Iwp;
    M_ = B_ + (I_.min()/V_)*(evert_->value());
  }
  else
  {
    std::shared_ptr<Cutaway> submerged_volume = std::dynamic_pointer_cast<Cutaway,Feature>( Cutaway::create(hullvolume_, psurf_, nsurf_) );
    submerged_volume->checkForBuildDuringAccess();
    V_=submerged_volume->modelVolume();

    FeaturePtr csf = submerged_volume->providedSubshapes().find("CutSurface")->second;
    if (!csf)
      throw insight::Exception("No cut surface present!");

    TopoDS_Shape issh=static_cast<const TopoDS_Shape&>(*csf);

    TopExp_Explorer ex(issh, TopAbs_FACE);
    TopoDS_Face f=TopoDS::Face(ex.Current());
    if (ex.More()) { ex.Next();
    if (ex.More()) insight::Warning("cut surface consists of more than a single face! Using only the first one."); }

    GProp_GProps props;
    BRepGProp::SurfaceProperties(f, props);
    GProp_PrincipalProps pcp = props.PrincipalProperties();
    I_=arma::zeros(3);
    pcp.Moments(I_(0), I_(1), I_(2));
    double BM = I_.min()/V_;

    B_ = submerged_volume->modelCoG();
    M_ = B_ + BM*(evert_->value());
  }

  // mass and centre of gravity
  if (shipmodel_)
  {
    m_=shipmodel_->mass();
    G_=shipmodel_->modelCoG();
  }
  else
  {
    if (mass_)
    {
      m_=mass_->value();
    }
    else
    {
      // floating equilibrium: mass equals displaced water mass
      m_=V_*( waterDensity_ ? waterDensity_->value() : defaultWaterDensity );
    }
    G_=CoG_->value();
  }
}




void Hydrostatics::write(std::ostream& console) const
{
  console<<"displacement V="<<V_<<endl;
  console<<"ship mass m="<<m_<<endl;
  console<<"I="<<I_<<endl;
  console<<"BM="<<arma::norm(M_ - B_, 2)<<endl;
  console<<"G="<<G_<<endl;
  console<<"B="<<B_<<endl;
  console<<"M="<<M_<<endl;
  console<<"GM="<<arma::norm(M_ - G_, 2)<<endl;
}




void Hydrostatics::insertrule(parser::ISCADParser& ruleset)
{
    ruleset.postProcFunctionRules.add
        (
            "Hydrostatics",
            std::make_shared<parser::ISCADParser::PostProcFunctionRule>(
                ( '(' > ruleset.r_identifier                                       // (1)
                 > qi::repeat(4)[ ',' > ruleset.r_vectorExpression ]              // (2) psurf, nsurf, elong, evert
                 > ')'
                 > qi::lit("<<")
                 > '(' > ruleset.r_solidmodel_expression > ','                     // (3) hull
                 // either [(4) mass,] (5) CoG [, (7) density], or (6) ship model
                 > -( ruleset.r_scalarExpression >> ',' )
                 > -( ruleset.r_vectorExpression >> &(qi::lit(',')|')') )
                 > -( ruleset.r_solidmodel_expression >> &(qi::lit(',')|')') )
                 > -( ',' >> parser::kw("density") > ruleset.r_scalarExpression )
                 > ')'
                 > ';' )
                    [ qi::_val = phx::bind(
                     &Hydrostatics::createFromParser,
                     qi::_2, qi::_3, qi::_4, qi::_5, qi::_6, qi::_7) ]
                )
            );
}


}
}
