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
 *
 */

#include "batchscreenshot.h"

#include <cfloat>
#include <cmath>
#include <ostream>

#include "boost/algorithm/string.hpp"

#include "base/exception.h"
#include "base/linearalgebra.h"
#include "base/vtkrendering.h"

#include "cadmodel.h"
#include "cadfeature.h"

#include "vtkActor.h"
#include "vtkCamera.h"
#include "vtkProp.h"
#include "vtkProperty.h"


namespace insight {
namespace cad {


namespace {


double parseNumber(const std::string& s, const std::string& spec)
{
  std::string t=boost::trim_copy(s);
  try
  {
    std::size_t n=0;
    double v=std::stod(t, &n);
    if (n==t.size() && std::isfinite(v))
      return v;
  }
  catch (...)
  {}
  throw insight::Exception(
      "invalid number \"%s\" in screenshot specification \"%s\"",
      s.c_str(), spec.c_str() );
}


arma::mat parseVector(const std::string& s, const std::string& spec)
{
  std::vector<std::string> cmpts;
  boost::split(cmpts, s, boost::is_any_of(":"));
  if (cmpts.size()!=3)
    throw insight::Exception(
        "invalid vector \"%s\" in screenshot specification \"%s\":"
        " expected three components separated by colons (X:Y:Z)",
        s.c_str(), spec.c_str() );
  return vec3(
      parseNumber(cmpts[0], spec),
      parseNumber(cmpts[1], spec),
      parseNumber(cmpts[2], spec) );
}


bool presetView(const std::string& name, arma::mat& vd, arma::mat& up)
{
  // same directions as in the ISCAD assistant's captureView
  const arma::mat
      ex=vec3(1,0,0),
      ey=vec3(0,1,0),
      ez=vec3(0,0,1);

  if (name=="front")       { vd=ey;  up=ez; }
  else if (name=="back")   { vd=-ey; up=ez; }
  else if (name=="top")    { vd=-ez; up=ey; }
  else if (name=="bottom") { vd=ez;  up=-ey; }
  else if (name=="left")   { vd=ex;  up=ez; }
  else if (name=="right")  { vd=-ex; up=ez; }
  else if (name=="iso")
  {
    vd=vec3(-1, 1, -1)/std::sqrt(3.);
    up=vec3(-1, 1, 2)/std::sqrt(6.);
  }
  else
    return false;
  return true;
}


const double palette[][3] = {
    {0.55, 0.70, 0.85},
    {0.90, 0.65, 0.40},
    {0.60, 0.80, 0.55},
    {0.85, 0.55, 0.60},
    {0.75, 0.65, 0.85},
    {0.85, 0.80, 0.50},
    {0.55, 0.80, 0.80},
    {0.70, 0.70, 0.70}
};
const std::size_t nPalette = sizeof(palette)/sizeof(palette[0]);


} // anonymous namespace




ScreenshotRequest parseScreenshotSpec(const std::string& spec)
{
  std::vector<std::string> parts;
  boost::split(parts, spec, boost::is_any_of(","));

  ScreenshotRequest r;
  r.file=boost::trim_copy(parts[0]);
  if (r.file.empty())
    throw insight::Exception(
        "no file name given in screenshot specification \"%s\"",
        spec.c_str() );

  std::string view="iso";
  boost::optional<arma::mat> dir, up;

  for (std::size_t i=1; i<parts.size(); ++i)
  {
    auto eq=parts[i].find('=');
    if (eq==std::string::npos)
      throw insight::Exception(
          "expected key=value instead of \"%s\" in screenshot specification \"%s\"",
          parts[i].c_str(), spec.c_str() );

    std::string key=boost::to_lower_copy(boost::trim_copy(parts[i].substr(0, eq)));
    std::string value=boost::trim_copy(parts[i].substr(eq+1));

    if (key=="view")
      view=boost::to_lower_copy(value);
    else if (key=="dir")
      dir=parseVector(value, spec);
    else if (key=="up")
      up=parseVector(value, spec);
    else if (key=="focus")
      r.focus=parseVector(value, spec);
    else if (key=="scale")
    {
      double s=parseNumber(value, spec);
      if (s<=0.)
        throw insight::Exception(
            "scale has to be positive in screenshot specification \"%s\"",
            spec.c_str() );
      r.parallelScale=s;
    }
    else
      throw insight::Exception(
          "unknown key \"%s\" in screenshot specification \"%s\""
          " (allowed: view, dir, up, focus, scale)",
          key.c_str(), spec.c_str() );
  }

  arma::mat pvd, pup;
  if (!presetView(view, pvd, pup))
    throw insight::Exception(
        "unknown view \"%s\" in screenshot specification \"%s\""
        " (allowed: iso, front, back, top, bottom, left, right)",
        view.c_str(), spec.c_str() );

  r.viewName = (dir||up) ? "custom" : view;

  if (dir)
  {
    double l=arma::norm(*dir, 2);
    if (l<SMALL)
      throw insight::Exception(
          "view direction must not be zero in screenshot specification \"%s\"",
          spec.c_str() );
    r.viewDir=*dir/l;
  }
  else
    r.viewDir=pvd;

  bool upGiven=bool(up);
  if (up)
    r.upDir=*up;
  else if (dir)
  {
    // pick a default up direction
    r.upDir=vec3(0,0,1);
    if (std::fabs(arma::dot(r.upDir, r.viewDir))>0.99)
      r.upDir=vec3(0,1,0);
  }
  else
    r.upDir=pup;

  // make orthogonal to view direction
  r.upDir-=arma::dot(r.upDir, r.viewDir)*r.viewDir;
  double lup=arma::norm(r.upDir, 2);
  if (lup<1e-6)
    throw insight::Exception(
        "the up direction %s to the view direction in screenshot specification \"%s\"",
        upGiven ? "must not be parallel" : "of the view preset is parallel",
        spec.c_str() );
  r.upDir/=lup;

  return r;
}




std::pair<int,int> parseImageSize(const std::string& sizeSpec)
{
  std::vector<std::string> wh;
  std::string s=boost::to_lower_copy(boost::trim_copy(sizeSpec));
  boost::split(wh, s, boost::is_any_of("x"));
  if (wh.size()==2)
  {
    try
    {
      std::size_t n1=0, n2=0;
      int w=std::stoi(wh[0], &n1), h=std::stoi(wh[1], &n2);
      if (n1==wh[0].size() && n2==wh[1].size() && w>0 && h>0)
        return {w, h};
    }
    catch (...)
    {}
  }
  throw insight::Exception(
      "invalid image size \"%s\": expected WIDTHxHEIGHT, e.g. 1920x1440",
      sizeSpec.c_str() );
}




std::vector<std::string> screenshotFeatureNames(
    const Model& model,
    const std::vector<std::string>& selectedFeatures )
{
  std::vector<std::string> names;

  if (!selectedFeatures.empty())
  {
    for (const auto& n: selectedFeatures)
    {
      if (!model.modelsteps().count(n))
        throw insight::Exception(
            "feature \"%s\" selected for screenshots does not exist in the model",
            n.c_str() );
      names.push_back(n);
    }
  }
  else if (!model.components().empty())
  {
    names.assign(model.components().begin(), model.components().end());
  }
  else
  {
    for (const auto& ms: model.modelsteps())
      names.push_back(ms.first);
  }

  return names;
}




void renderModelScreenshots(
    const Model& model,
    const std::vector<ScreenshotRequest>& requests,
    int width, int height,
    const std::vector<std::string>& selectedFeatures,
    std::ostream* log )
{
  if (requests.empty())
    return;

  auto names = screenshotFeatureNames(model, selectedFeatures);
  if (names.empty())
    throw insight::Exception("the model contains no features to display in screenshots");

  VTKOffscreenScene scene;
  scene.setImageSize(width, height);

  double bb[6] = {DBL_MAX, -DBL_MAX, DBL_MAX, -DBL_MAX, DBL_MAX, -DBL_MAX};

  std::size_t ic=0;
  for (const auto& name: names)
  {
    auto feat = model.modelsteps().at(name);
    bool onlyEdges = feat->topologicalProperties().onlyEdges();
    const double* col = palette[ic++ % nPalette];

    for (auto& prop: feat->createVTKActors())
    {
      if (auto* act = vtkActor::SafeDownCast(prop))
      {
        if (onlyEdges)
        {
          act->GetProperty()->SetColor(0, 0, 0);
          act->GetProperty()->SetLineWidth(2);
        }
        else
        {
          act->GetProperty()->SetColor(col[0], col[1], col[2]);
        }
      }
      scene.addActor(prop.Get());

      if (const double* pb = prop->GetBounds())
      {
        if (pb[0]<=pb[1])
        {
          for (int i=0; i<3; ++i)
          {
            bb[2*i]=std::min(bb[2*i], pb[2*i]);
            bb[2*i+1]=std::max(bb[2*i+1], pb[2*i+1]);
          }
        }
      }
    }
  }

  if (bb[0]>bb[1])
    throw insight::Exception("the displayed features have no geometry (empty bounding box)");

  arma::mat ctr=vec3(0.5*(bb[0]+bb[1]), 0.5*(bb[2]+bb[3]), 0.5*(bb[4]+bb[5]));
  double diag=arma::norm(vec3(bb[1]-bb[0], bb[3]-bb[2], bb[5]-bb[4]), 2);
  if (diag<SMALL) diag=1.;
  double aspect=double(width)/double(height);

  for (const auto& r: requests)
  {
    arma::mat focal = r.focus ? *r.focus : ctr;
    arma::mat ex = arma::cross(r.viewDir, r.upDir);

    double scale;
    if (r.parallelScale)
    {
      scale=*r.parallelScale;
    }
    else
    {
      // fit all bounding box corners, seen from the focal point
      double hx=0, hy=0;
      for (int i=0; i<8; ++i)
      {
        arma::mat c=vec3(bb[i&1], bb[2+((i>>1)&1)], bb[4+((i>>2)&1)]) - focal;
        hx=std::max(hx, std::fabs(arma::dot(c, ex)));
        hy=std::max(hy, std::fabs(arma::dot(c, r.upDir)));
      }
      scale=1.05*std::max(hy, hx/aspect);
      if (scale<SMALL) scale=0.5*diag;
    }

    double dist = 2.*diag + arma::norm(focal-ctr, 2);
    arma::mat campos = focal - dist*r.viewDir;

    auto* cam = scene.activeCamera();
    cam->ParallelProjectionOn();
    cam->SetFocalPoint(focal.memptr());
    cam->SetPosition(campos.memptr());
    cam->SetViewUp(r.upDir.memptr());
    cam->SetParallelScale(scale);

    if (log)
      (*log) << "Writing screenshot " << r.file.string()
             << " (" << r.viewName << " view)" << std::endl;

    scene.exportImage(r.file);
  }
}


} // namespace cad
} // namespace insight
