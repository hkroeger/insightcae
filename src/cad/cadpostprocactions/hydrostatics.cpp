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

#include "vtkPoints.h"
#include "vtkCellArray.h"
#include "vtkPolyData.h"
#include "vtkPolyDataMapper.h"
#include "vtkActor.h"
#include "vtkProperty.h"
#include "vtkPointData.h"
#include "vtkUnsignedCharArray.h"
#include "vtkCaptionActor2D.h"
#include "vtkTextActor.h"
#include "vtkTextProperty.h"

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


double Hydrostatics::Result::BM() const
{
  return arma::norm(M - B, 2);
}


double Hydrostatics::Result::GM() const
{
  return arma::norm(M - G, 2);
}


const Hydrostatics::Result& Hydrostatics::result() const
{
  checkForBuildDuringAccess();
  return result_;
}


void Hydrostatics::build()
{
  result_.elat=arma::cross(nsurf_->value(), elong_->value());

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

    result_.V = r.V;
    result_.B = r.B;
    result_.I = r.Iwp;
    result_.M = result_.B + (result_.I.min()/result_.V)*(evert_->value());
  }
  else
  {
    std::shared_ptr<Cutaway> submerged_volume = std::dynamic_pointer_cast<Cutaway,Feature>( Cutaway::create(hullvolume_, psurf_, nsurf_) );
    submerged_volume->checkForBuildDuringAccess();
    result_.V=submerged_volume->modelVolume();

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
    result_.I=arma::zeros(3);
    pcp.Moments(result_.I(0), result_.I(1), result_.I(2));
    double BM = result_.I.min()/result_.V;

    result_.B = submerged_volume->modelCoG();
    result_.M = result_.B + BM*(evert_->value());
  }

  // mass and centre of gravity
  if (shipmodel_)
  {
    result_.m=shipmodel_->mass();
    result_.G=shipmodel_->modelCoG();
  }
  else
  {
    if (mass_)
    {
      result_.m=mass_->value();
    }
    else
    {
      // floating equilibrium: mass equals displaced water mass
      result_.m=result_.V*( waterDensity_ ? waterDensity_->value() : defaultWaterDensity );
    }
    result_.G=CoG_->value();
  }
}




void Hydrostatics::write(std::ostream& console) const
{
  console<<"displacement V="<<result_.V<<endl;
  console<<"ship mass m="<<result_.m<<endl;
  console<<"I="<<result_.I<<endl;
  console<<"BM="<<result_.BM()<<endl;
  console<<"G="<<result_.G<<endl;
  console<<"B="<<result_.B<<endl;
  console<<"M="<<result_.M<<endl;
  console<<"GM="<<result_.GM()<<endl;
}




std::vector<vtkSmartPointer<vtkProp> > Hydrostatics::createVTKRepr() const
{
  const auto& r = result();

  std::vector<vtkSmartPointer<vtkProp> > props;

  struct Marker
  {
    const arma::mat& p;
    unsigned char rgb[3];
    std::string label;
    double offset[2]; // caption offset from point [pixels]
  };
  Marker markers[] = {
    { r.G, {220,  40,  40}, str(format("G\nm = %g") % r.m), {10., 10.} },
    { r.B, { 40,  90, 220}, str(format("B\nV = %g") % r.V), {10., -40.} },
    { r.M, { 40, 170,  60}, str(format("M\nBM = %g\nGM = %g") % r.BM() % r.GM()), {10., 10.} }
  };

  // --- point markers
  {
    auto pts = vtkSmartPointer<vtkPoints>::New();
    auto verts = vtkSmartPointer<vtkCellArray>::New();
    auto colors = vtkSmartPointer<vtkUnsignedCharArray>::New();
    colors->SetNumberOfComponents(3);
    colors->SetName("colors");
    for (const auto& m: markers)
    {
      vtkIdType id = pts->InsertNextPoint(m.p(0), m.p(1), m.p(2));
      verts->InsertNextCell(1, &id);
      colors->InsertNextTypedTuple(m.rgb);
    }
    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(pts);
    pd->SetVerts(verts);
    pd->GetPointData()->SetScalars(colors);

    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputData(pd);
    mapper->SetColorModeToDirectScalars();
    mapper->ScalarVisibilityOn();

    auto actor = vtkSmartPointer<vtkActor>::New();
    actor->SetMapper(mapper);
    actor->GetProperty()->SetPointSize(12);
    actor->GetProperty()->RenderPointsAsSpheresOn();
    actor->PickableOff();
    props.push_back(actor);
  }

  // --- lines B-M and G-M
  {
    auto pts = vtkSmartPointer<vtkPoints>::New();
    vtkIdType iG = pts->InsertNextPoint(r.G(0), r.G(1), r.G(2));
    vtkIdType iB = pts->InsertNextPoint(r.B(0), r.B(1), r.B(2));
    vtkIdType iM = pts->InsertNextPoint(r.M(0), r.M(1), r.M(2));
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    vtkIdType bm[2] = {iB, iM}, gm[2] = {iG, iM};
    lines->InsertNextCell(2, bm);
    lines->InsertNextCell(2, gm);
    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(pts);
    pd->SetLines(lines);

    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputData(pd);
    mapper->ScalarVisibilityOff();

    auto actor = vtkSmartPointer<vtkActor>::New();
    actor->SetMapper(mapper);
    actor->GetProperty()->SetColor(0.5, 0.5, 0.5);
    actor->GetProperty()->SetLineWidth(1.5);
    actor->PickableOff();
    props.push_back(actor);
  }

  // --- labels
  for (const auto& m: markers)
  {
    double ap[3] = { m.p(0), m.p(1), m.p(2) };
    double c[3] = { m.rgb[0]/255., m.rgb[1]/255., m.rgb[2]/255. };

    auto caption = vtkSmartPointer<vtkCaptionActor2D>::New();
    caption->SetCaption(m.label.c_str());
    caption->BorderOff();
    caption->SetAttachmentPoint(ap);
    caption->SetPosition(m.offset[0], m.offset[1]);
    caption->GetTextActor()->SetTextScaleModeToNone();
    caption->GetCaptionTextProperty()->SetColor(c);
    caption->GetCaptionTextProperty()->SetFontSize(13);
    caption->GetCaptionTextProperty()->FrameOff();
    caption->GetCaptionTextProperty()->ShadowOff();
    caption->GetCaptionTextProperty()->BoldOff();
    caption->PickableOff();
    props.push_back(caption);
  }

  return props;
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
