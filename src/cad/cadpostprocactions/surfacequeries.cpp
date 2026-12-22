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

#include "surfacequeries.h"

#include "base/exception.h"
#include "cadfeature.h"
#include "cadparameters.h"
#include "cadparameters/constantscalar.h"
#include "cadfeatures/openfoampatches.h"
#include "cadfeatures/subfeature.h"
#include "parser.h"
#include "parser_tools.h"

#include "vtkActor.h"
#include "vtkCaptionActor2D.h"
#include "vtkPolyDataMapper.h"
#include "vtkProperty.h"
#include "vtkRegularPolygonSource.h"
#include "vtkTextActor.h"
#include "vtkTextProperty.h"

namespace insight {
namespace cad {


namespace {


const double defaultAccuracy = 1e-3;


double accuracyValue(const ScalarPtr& acc)
{
  double a = acc ? acc->value() : defaultAccuracy;
  insight::assertion(a>0., "accuracy must be positive (got %g)", a);
  return a;
}


/**
 * sampled points of the feature (only the points member is filled)
 */
OFPatchSurface sampledSurface(FeaturePtr feature, double accuracy)
{
  OFPatchSurface s;
  s.points = feature->samplePoints(accuracy);
  insight::assertion(
      s.nPoints()>0,
      "the feature %s does not provide any geometry points",
      feature->featureSymbolName().c_str() );
  return s;
}


/**
 * the OpenFOAMPatches feature behind f, if any.
 * Subshape access in ISCAD (feat.name) wraps the subshape into a Subfeature, which is unwrapped here.
 */
std::shared_ptr<const OpenFOAMPatches> asOpenFOAMPatches(ConstFeaturePtr f)
{
  while (auto sf = std::dynamic_pointer_cast<const Subfeature>(f))
  {
    sf->checkForBuildDuringAccess();
    f = sf->baseFeature();
  }
  return std::dynamic_pointer_cast<const OpenFOAMPatches>(f);
}


}




defineType(MaxRadius);

addToStaticFunctionTable2(
    PostprocAction, InsertRule, insertrule,
    MaxRadius, &MaxRadius::insertrule );


MaxRadius::MaxRadius(FeaturePtr feature, VectorPtr p0, VectorPtr axis, ScalarPtr accuracy)
  : feature_(feature), p0_(p0), axis_(axis), accuracy_(accuracy)
{}


size_t MaxRadius::calcHash() const
{
  ParameterListHash h;
  h+=*feature_;
  h+=*p0_;
  h+=*axis_;
  if (accuracy_) h+=*accuracy_;
  return h.getHash();
}


void MaxRadius::build()
{
  arma::mat ax = axis_->value();
  insight::assertion(arma::norm(ax,2)>SMALL, "axis vector must not be zero!");
  maxRadius_ = insight::maxRadius(
      sampledSurface(feature_, accuracyValue(accuracy_)),
      p0_->value(), ax );
}


void MaxRadius::write(std::ostream& console) const
{
  console << "maxRadius = " << maxRadius_ << std::endl;
}


double MaxRadius::maxRadius() const
{
  checkForBuildDuringAccess();
  return maxRadius_;
}


std::vector<vtkSmartPointer<vtkProp> > MaxRadius::createVTKRepr() const
{
  checkForBuildDuringAccess();

  arma::mat p0 = p0_->value();
  arma::mat n = normalized(axis_->value());

  std::vector<vtkSmartPointer<vtkProp> > actors;

  auto circ = vtkSmartPointer<vtkRegularPolygonSource>::New();
  circ->GeneratePolygonOff();
  circ->SetNumberOfSides(64);
  circ->SetCenter(p0.memptr());
  circ->SetNormal(n.memptr());
  circ->SetRadius(maxRadius_);

  auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
  mapper->SetInputConnection(circ->GetOutputPort());
  auto act = vtkSmartPointer<vtkActor>::New();
  act->SetMapper(mapper);
  act->GetProperty()->SetColor(0.5, 0.5, 0.5);
  act->GetProperty()->SetLineWidth(0.5);
  actors.push_back(act);

  // label at the circle
  arma::mat d = arma::cross(n, vec3X(1));
  if (arma::norm(d,2)<SMALL) d=arma::cross(n, vec3Y(1));
  arma::mat pl = p0 + maxRadius_*normalized(d);

  auto caption = vtkSmartPointer<vtkCaptionActor2D>::New();
  caption->BorderOff();
  caption->SetCaption(str(boost::format("r=%g") % maxRadius_ ).c_str());
  caption->SetAttachmentPoint( pl.memptr() );
  caption->GetTextActor()->SetTextScaleModeToNone();
  caption->GetCaptionTextProperty()->SetColor(0,0,0);
  caption->GetCaptionTextProperty()->SetJustificationToCentered();
  caption->GetCaptionTextProperty()->SetFontSize(15);
  caption->GetCaptionTextProperty()->FrameOff();
  caption->GetCaptionTextProperty()->ShadowOff();
  caption->GetCaptionTextProperty()->BoldOff();
  actors.push_back(caption);

  return actors;
}


void MaxRadius::insertrule(parser::ISCADParser& ruleset)
{
    ruleset.postProcFunctionRules.add
        (
            "MaxRadius",
            std::make_shared<parser::ISCADParser::PostProcFunctionRule>(
                ( '(' > ruleset.r_identifier
                  > ',' > ruleset.r_vectorExpression
                  > ',' > ruleset.r_vectorExpression
                  > ( ( ',' >> parser::kw("accuracy") > ruleset.r_scalarExpression ) | qi::attr(ScalarPtr()) )
                  > ')'
                  > qi::lit("<<") > ruleset.r_solidmodel_expression
                  > ';' )
                    [ qi::_val = phx::bind(
                         &MaxRadius::create<FeaturePtr, VectorPtr, VectorPtr, ScalarPtr>,
                         qi::_5, qi::_2, qi::_3, qi::_4) ]
                )
            );
}




defineType(PlaneDistanceRange);

addToStaticFunctionTable2(
    PostprocAction, InsertRule, insertrule,
    PlaneDistanceRange, &PlaneDistanceRange::insertrule );


PlaneDistanceRange::PlaneDistanceRange(FeaturePtr feature, VectorPtr p0, VectorPtr normal, ScalarPtr accuracy)
  : feature_(feature), p0_(p0), normal_(normal), accuracy_(accuracy)
{}


size_t PlaneDistanceRange::calcHash() const
{
  ParameterListHash h;
  h+=*feature_;
  h+=*p0_;
  h+=*normal_;
  if (accuracy_) h+=*accuracy_;
  return h.getHash();
}


void PlaneDistanceRange::build()
{
  arma::mat n = normal_->value();
  insight::assertion(arma::norm(n,2)>SMALL, "normal vector must not be zero!");
  range_ = insight::planeDistanceRange(
      sampledSurface(feature_, accuracyValue(accuracy_)),
      p0_->value(), n );
}


void PlaneDistanceRange::write(std::ostream& console) const
{
  console << "minDistance = " << range_.first << std::endl;
  console << "maxDistance = " << range_.second << std::endl;
}


double PlaneDistanceRange::minDistance() const
{
  checkForBuildDuringAccess();
  return range_.first;
}


double PlaneDistanceRange::maxDistance() const
{
  checkForBuildDuringAccess();
  return range_.second;
}


void PlaneDistanceRange::insertrule(parser::ISCADParser& ruleset)
{
    ruleset.postProcFunctionRules.add
        (
            "PlaneDistanceRange",
            std::make_shared<parser::ISCADParser::PostProcFunctionRule>(
                ( '(' > ruleset.r_identifier
                  > ',' > ruleset.r_vectorExpression
                  > ',' > ruleset.r_vectorExpression
                  > ( ( ',' >> parser::kw("accuracy") > ruleset.r_scalarExpression ) | qi::attr(ScalarPtr()) )
                  > ')'
                  > qi::lit("<<") > ruleset.r_solidmodel_expression
                  > ';' )
                    [ qi::_val = phx::bind(
                         &PlaneDistanceRange::create<FeaturePtr, VectorPtr, VectorPtr, ScalarPtr>,
                         qi::_5, qi::_2, qi::_3, qi::_4) ]
                )
            );
}




defineType(FaceSizeStatistics);

addToStaticFunctionTable2(
    PostprocAction, InsertRule, insertrule,
    FaceSizeStatistics, &FaceSizeStatistics::insertrule );


FaceSizeStatistics::FaceSizeStatistics(FeaturePtr feature)
  : feature_(feature)
{}


size_t FaceSizeStatistics::calcHash() const
{
  ParameterListHash h;
  h+=*feature_;
  return h.getHash();
}


void FaceSizeStatistics::build()
{
  if (auto ofp = asOpenFOAMPatches(feature_))
  {
    // original mesh faces
    statistics_ = faceSizeStatistics(ofp->transformedSurface());
  }
  else if (feature_->getDatumScalars().count("isSTLGeometry"))
  {
    // triangles
    auto mesh = feature_->triangulation();
    insight::assertion(
        !mesh.IsNull() && mesh->NbTriangles()>0,
        "the feature %s has no triangulation",
        feature_->featureSymbolName().c_str() );

    OFPatchSurface s;
    s.points.reserve(3*mesh->NbNodes());
    for (int i=1; i<=mesh->NbNodes(); ++i)
    {
      auto p = mesh->Node(i);
      s.points.push_back(p.X());
      s.points.push_back(p.Y());
      s.points.push_back(p.Z());
    }
    s.faceOffsets.reserve(mesh->NbTriangles()+1);
    s.faceOffsets.push_back(0);
    for (int i=1; i<=mesh->NbTriangles(); ++i)
    {
      int n1, n2, n3;
      mesh->Triangle(i).Get(n1, n2, n3);
      s.faceVerts.push_back(n1-1);
      s.faceVerts.push_back(n2-1);
      s.faceVerts.push_back(n3-1);
      s.faceOffsets.push_back(s.faceVerts.size());
    }

    statistics_ = faceSizeStatistics(s);
  }
  else
  {
    throw insight::Exception(
        "FaceSizeStatistics requires a discrete (STL-based) feature, e.g. STL or OpenFOAMPatches!"
        " The feature %s is a BRep geometry.",
        feature_->featureSymbolName().c_str() );
  }
}


void FaceSizeStatistics::write(std::ostream& console) const
{
  console << "nFaces = " << statistics_.nFaces << std::endl;
  console << "mean = " << statistics_.mean << std::endl;
  console << "min = " << statistics_.min << std::endl;
  console << "max = " << statistics_.max << std::endl;
  console << "median = " << statistics_.median << std::endl;
}


const OFPatchFaceSizeStatistics& FaceSizeStatistics::statistics() const
{
  checkForBuildDuringAccess();
  return statistics_;
}


void FaceSizeStatistics::insertrule(parser::ISCADParser& ruleset)
{
    ruleset.postProcFunctionRules.add
        (
            "FaceSizeStatistics",
            std::make_shared<parser::ISCADParser::PostProcFunctionRule>(
                ( '(' > ruleset.r_identifier > ')'
                  > qi::lit("<<") > ruleset.r_solidmodel_expression
                  > ';' )
                    [ qi::_val = phx::bind(
                         &FaceSizeStatistics::create<FeaturePtr>,
                         qi::_2) ]
                )
            );
}


}
}
