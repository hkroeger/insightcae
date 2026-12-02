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

#ifndef INSIGHT_CAD_HYDROSTATICS_H
#define INSIGHT_CAD_HYDROSTATICS_H

#include "cadtypes.h"
#include "cadparameters.h"
#include "cadpostprocaction.h"

namespace insight 
{
namespace cad 
{

class Hydrostatics 
: public insight::cad::PostprocAction
{

  FeaturePtr hullvolume_;

  /**
   * ship assembly, from which mass and CoG are taken.
   * Null, if CoG_ (and optionally mass_) are given directly.
   */
  FeaturePtr shipmodel_;

  /**
   * mass, if given directly. If null (and no shipmodel given),
   * the mass equals the displacement times the water density
   * (floating equilibrium).
   */
  ScalarPtr mass_;
  VectorPtr CoG_;

  /**
   * water density, used for the mass, if no mass is given.
   * If null, defaultWaterDensity is used.
   */
  ScalarPtr waterDensity_;

  VectorPtr psurf_;
  VectorPtr nsurf_;
  VectorPtr elong_;
  VectorPtr evert_;

  /**
   * true, if the hull is only available as triangulation (e.g. STL).
   * Then the properties are computed from surface integrals
   * over the triangulation instead of from the BRep.
   */
  bool isDiscreteHull() const;

public:
  /**
   * water density [kg/m^3], if not specified otherwise
   */
  static constexpr double defaultWaterDensity = 1000.;

  /**
   * results of the hydrostatic evaluation
   */
  struct Result
  {
    /**
     * lateral direction
     */
    arma::mat elat;

    /**
     * mass of ship assembly
     */
    double m = 0.;

    /**
     * displaced volume
     */
    double V = 0.;

    /**
     * centre of buoyancy
     */
    arma::mat B;

    /**
     * centre of gravity
     */
    arma::mat G;

    /**
     * metacentre
     */
    arma::mat M;

    /**
     * principal moments of inertia of the waterplane area
     */
    arma::mat I;

    /**
     * metacentric radius (distance B-M)
     */
    double BM() const;

    /**
     * metacentric height (distance G-M)
     */
    double GM() const;
  };

private:
  Result result_;

public:
  virtual size_t calcHash() const override;
  virtual void build() override;

  /**
   * access the hydrostatic results.
   * Triggers a build, if required.
   */
  const Result& result() const;

  Hydrostatics
      (
          FeaturePtr hullvolume,
          FeaturePtr shipmodel,
          VectorPtr psurf,
          VectorPtr nsurf,
          VectorPtr elong,
          VectorPtr evert
          );

  /**
   * alternative: centre of gravity is specified directly.
   * The mass is specified directly, or, if mass is null,
   * computed from the displacement and the water density
   * (waterDensity, or defaultWaterDensity, if null).
   */
  Hydrostatics
      (
          FeaturePtr hullvolume,
          ScalarPtr mass,
          VectorPtr CoG,
          VectorPtr psurf,
          VectorPtr nsurf,
          VectorPtr elong,
          VectorPtr evert,
          ScalarPtr waterDensity
          );

  /**
   * parser helper: either shipmodel or CoG (and optionally mass
   * or water density) need to be given
   */
  static PostprocActionPtr createFromParser
      (
          const std::vector<VectorPtr>& psurf_nsurf_elong_evert,
          FeaturePtr hullvolume,
          const boost::optional<ScalarPtr>& mass,
          const boost::optional<VectorPtr>& CoG,
          const boost::optional<FeaturePtr>& shipmodel,
          const boost::optional<ScalarPtr>& waterDensity
          );

public:
  declareType("Hydrostatics");

  CREATE_FUNCTION(Hydrostatics);
  
//  virtual Handle(AIS_InteractiveObject) createAISRepr() const;
  virtual void write(std::ostream& ) const override;

  /**
   * markers at G, B and M with labels
   * (displacement, mass, BM, GM)
   */
  std::vector<vtkSmartPointer<vtkProp> > createVTKRepr() const override;

  static void insertrule(parser::ISCADParser& ruleset);
};

}
}

#endif // INSIGHT_CAD_HYDROSTATICS_H
