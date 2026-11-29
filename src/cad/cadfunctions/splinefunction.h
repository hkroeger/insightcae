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

#ifndef INSIGHT_CAD_SPLINEFUNCTION_H
#define INSIGHT_CAD_SPLINEFUNCTION_H

#include "cadparameter.h"

#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace insight {

class Interpolator;

namespace cad {


/**
 * @brief The SplineFunction1D class
 * is a 1D function y(x), which is defined by support points
 * given inline in the ISCAD script:
 *
 *   SplineFunction( [linear|cubic,] (x0, y0) (x1, y1) ... )
 *
 * Between the support points, the function is interpolated linearly or by a
 * cubic spline (always linear with only two points). Outside the range of the
 * support points, the end values are returned.
 *
 * The location of the support point list in the script is remembered,
 * so that a GUI editor can replace it (like ParametricSketch).
 */
class SplineFunction1D
: public Function1D
{
public:
  typedef std::vector<std::pair<double,double> > Points;

private:
  Points points_;
  bool linear_;
  std::size_t scriptBegin_, scriptEnd_;
  std::size_t argsBegin_, argsEnd_;

  std::shared_ptr<Interpolator> interpolator_;
  mutable std::mutex evalMutex_; // the interpolator is not thread safe

  SplineFunction1D(const SplineFunction1D& o, TreeCloneMap& tcm);

public:
  declareType("SplineFunction1D");
  CLONEABLE(SplineFunction1D);

  // no dependencies: the support points are constants
  void replaceDependency(const DependencyReplacement&) override {}
  void addDependencies(DependencyList&) const override {}

  SplineFunction1D(
      bool linear,
      const Points& points,
      std::size_t scriptBegin=0,
      std::size_t scriptEnd=0,
      std::size_t argsBegin=0,
      std::size_t argsEnd=0 );

  size_t calcHash() const override;
  void build() override;
  double calcValue(double x) const override;

  inline const Points& points() const { return points_; }
  inline bool isLinear() const { return linear_; }

  /**
   * @brief scriptRange
   * @return byte range of the support point list in the ISCAD script
   * (from the opening bracket of the first point to the closing bracket of the last point)
   */
  std::pair<std::size_t,std::size_t> scriptRange() const;

  /**
   * @brief argumentScriptRange
   * @return byte range of the complete argument list in the ISCAD script
   * (from the opening bracket after "SplineFunction" to the closing bracket,
   * including the optional interpolation keyword)
   */
  std::pair<std::size_t,std::size_t> argumentScriptRange() const;

  /**
   * @brief generatePointsScript
   * @return the script representation of the given support points,
   * as it is expected in the support point list
   */
  static std::string generatePointsScript(const Points& points);

  /**
   * @brief generateArgumentsScript
   * @param linear
   * interpolation type
   * @param points
   * support points
   * @param explicitKeyword
   * if true, the keyword is always written. Otherwise only "linear" is written
   * (cubic is the default).
   * @return the complete argument list including brackets, e.g. "(linear, (0, 0) (1, 1))".
   * Long point lists are wrapped over several lines.
   */
  static std::string generateArgumentsScript(
      bool linear, const Points& points, bool explicitKeyword=false );
};


typedef std::shared_ptr<SplineFunction1D> SplineFunction1DPtr;


}
}

#endif // INSIGHT_CAD_SPLINEFUNCTION_H
