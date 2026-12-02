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
   * Null, if mass_ and CoG_ are given directly.
   */
  FeaturePtr shipmodel_;
  ScalarPtr mass_;
  VectorPtr CoG_;

  VectorPtr psurf_;
  VectorPtr nsurf_;
  VectorPtr elong_;
  VectorPtr evert_;
    
public:
  /**
   * lateral direction
   */
  arma::mat elat_;
  
  /**
   * mass of ship assembly
   */
  double m_;
  
  /**
   * displaced volume
   */
  double V_;
  
  /**
   * centre of buoyancy
   */
  arma::mat B_;
  
  /**
   * centre of gravity
   */
  arma::mat G_;
  
  /**
   * metacentre
   */
  arma::mat M_;

  /**
   * principal moments of inertia of the waterplane area
   */
  arma::mat I_;
  
  virtual size_t calcHash() const;
  virtual void build();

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
   * alternative: mass and centre of gravity are specified directly
   */
  Hydrostatics
      (
          FeaturePtr hullvolume,
          ScalarPtr mass,
          VectorPtr CoG,
          VectorPtr psurf,
          VectorPtr nsurf,
          VectorPtr elong,
          VectorPtr evert
          );

  /**
   * parser helper: either shipmodel or mass and CoG need to be given
   */
  static PostprocActionPtr createFromParser
      (
          FeaturePtr hullvolume,
          const boost::optional<ScalarPtr>& mass,
          const boost::optional<VectorPtr>& CoG,
          const boost::optional<FeaturePtr>& shipmodel,
          VectorPtr psurf,
          VectorPtr nsurf,
          VectorPtr elong,
          VectorPtr evert
          );

public:
  declareType("Hydrostatics");

  CREATE_FUNCTION(Hydrostatics);
  
//  virtual Handle(AIS_InteractiveObject) createAISRepr() const;
  virtual void write(std::ostream& ) const;

  static void insertrule(parser::ISCADParser& ruleset);
};

}
}

#endif // INSIGHT_CAD_HYDROSTATICS_H
