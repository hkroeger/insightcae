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

#include "splinefunction.h"
#include "parameterlisthash.h"
#include "base/exception.h"
#include "base/linearalgebra.h"

#include <sstream>
#include <iomanip>
#include <limits>
#include <algorithm>

namespace insight {
namespace cad {


defineType(SplineFunction1D);


SplineFunction1D::SplineFunction1D(const SplineFunction1D& o, TreeCloneMap&)
  : points_(o.points_),
    linear_(o.linear_),
    scriptBegin_(o.scriptBegin_),
    scriptEnd_(o.scriptEnd_),
    argsBegin_(o.argsBegin_),
    argsEnd_(o.argsEnd_)
{}


SplineFunction1D::SplineFunction1D(
    bool linear,
    const Points& points,
    std::size_t scriptBegin,
    std::size_t scriptEnd,
    std::size_t argsBegin,
    std::size_t argsEnd )
  : points_(points),
    linear_(linear),
    scriptBegin_(scriptBegin),
    scriptEnd_(scriptEnd),
    argsBegin_(argsBegin),
    argsEnd_(argsEnd)
{}


size_t SplineFunction1D::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=linear_;
  for (const auto& p: points_)
  {
    h+=p.first;
    h+=p.second;
  }
  return h.getHash();
}


void SplineFunction1D::build()
{
  if (points_.size()<2)
  {
    throw insight::Exception(
        "SplineFunction: at least two support points are required (got %d)!",
        int(points_.size()) );
  }

  // the support points shall be given in ascending order,
  // a GUI editor relies on the order in the script
  arma::mat xy(points_.size(), 2);
  for (std::size_t i=0; i<points_.size(); ++i)
  {
    if ( (i>0) && !(points_[i].first > points_[i-1].first) )
    {
      throw insight::Exception(
          "SplineFunction: the x-values of the support points need to be strictly ascending"
          " (point %d: x=%g follows x=%g)!",
          int(i), points_[i].first, points_[i-1].first );
    }
    xy(i,0)=points_[i].first;
    xy(i,1)=points_[i].second;
  }

  interpolator_ = std::make_shared<Interpolator>(xy, linear_);
}


double SplineFunction1D::calcValue(double x) const
{
  std::lock_guard<std::mutex> l(evalMutex_);
  return interpolator_->y(x);
}


std::pair<std::size_t,std::size_t> SplineFunction1D::scriptRange() const
{
  return { scriptBegin_, scriptEnd_ };
}


std::pair<std::size_t,std::size_t> SplineFunction1D::argumentScriptRange() const
{
  return { argsBegin_, argsEnd_ };
}


std::string SplineFunction1D::generatePointsScript(const Points& points)
{
  std::ostringstream os;
  os << std::setprecision(std::numeric_limits<double>::max_digits10-2);
  for (std::size_t i=0; i<points.size(); ++i)
  {
    if (i>0) os<<" ";
    os << "(" << points[i].first << ", " << points[i].second << ")";
  }
  return os.str();
}


std::string SplineFunction1D::generateArgumentsScript(
    bool linear, const Points& points, bool explicitKeyword )
{
  const std::size_t pointsPerLine=4;

  std::string args;
  if (linear) args="linear,";
  else if (explicitKeyword) args="cubic,";

  if (points.size()<=6)
  {
    if (!args.empty()) args+=" ";
    args+=generatePointsScript(points);
  }
  else
  {
    for (std::size_t i=0; i<points.size(); i+=pointsPerLine)
    {
      Points line(
          points.begin()+i,
          points.begin()+std::min(points.size(), i+pointsPerLine) );
      args += "\n  " + generatePointsScript(line);
    }
    args += "\n";
  }

  return "(" + args + ")";
}


}
}
