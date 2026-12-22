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

#ifndef INSIGHT_CAD_SURFACEQUERIES_H
#define INSIGHT_CAD_SURFACEQUERIES_H

#include "cadtypes.h"
#include "cadpostprocaction.h"
#include "openfoam/ofpolymeshreader.h"

namespace insight {
namespace cad {


/**
 * @brief The MaxRadius class
 * maximum distance of a feature's geometry from an axis.
 * Works on any feature. BRep geometry is sampled with the given relative accuracy.
 */
class MaxRadius
    : public PostprocAction
{
  FeaturePtr feature_;
  VectorPtr p0_, axis_;
  ScalarPtr accuracy_;

  double maxRadius_ = 0.;

  size_t calcHash() const override;

  MaxRadius(FeaturePtr feature, VectorPtr p0, VectorPtr axis, ScalarPtr accuracy = ScalarPtr());

public:
  declareType("MaxRadius");
  CREATE_FUNCTION(MaxRadius);

  void build() override;
  void write(std::ostream& console) const override;

  double maxRadius() const;

  std::vector<vtkSmartPointer<vtkProp> > createVTKRepr() const override;

  static void insertrule(parser::ISCADParser& ruleset);
};




/**
 * @brief The PlaneDistanceRange class
 * minimum and maximum signed distance of a feature's geometry from a plane.
 * Works on any feature. BRep geometry is sampled with the given relative accuracy.
 */
class PlaneDistanceRange
    : public PostprocAction
{
  FeaturePtr feature_;
  VectorPtr p0_, normal_;
  ScalarPtr accuracy_;

  std::pair<double,double> range_ {0., 0.};

  size_t calcHash() const override;

  PlaneDistanceRange(FeaturePtr feature, VectorPtr p0, VectorPtr normal, ScalarPtr accuracy = ScalarPtr());

public:
  declareType("PlaneDistanceRange");
  CREATE_FUNCTION(PlaneDistanceRange);

  void build() override;
  void write(std::ostream& console) const override;

  double minDistance() const;
  double maxDistance() const;

  static void insertrule(parser::ISCADParser& ruleset);
};




/**
 * @brief The FaceSizeStatistics class
 * statistics of the face sizes (sqrt(face area)) of a discrete feature.
 * For OpenFOAMPatches features (and their patch subshapes), the original mesh faces are evaluated,
 * for other discrete (STL-based) features the triangles.
 */
class FaceSizeStatistics
    : public PostprocAction
{
  FeaturePtr feature_;

  OFPatchFaceSizeStatistics statistics_;

  size_t calcHash() const override;

  FaceSizeStatistics(FeaturePtr feature);

public:
  declareType("FaceSizeStatistics");
  CREATE_FUNCTION(FaceSizeStatistics);

  void build() override;
  void write(std::ostream& console) const override;

  const OFPatchFaceSizeStatistics& statistics() const;

  static void insertrule(parser::ISCADParser& ruleset);
};


}
}

#endif // INSIGHT_CAD_SURFACEQUERIES_H
