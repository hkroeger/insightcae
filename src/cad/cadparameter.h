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

#ifndef INSIGHT_CAD_PARAMETER_H
#define INSIGHT_CAD_PARAMETER_H

#include "cadtypes.h"
#include "astbase.h"
#include "base/linearalgebra.h"
#include "base/factory.h"

namespace insight {
namespace cad {


class Scalar
    : public ASTBase,
      public DependencySource
{
    double value_;
public:
  declareType("Scalar");

  virtual ~Scalar();

  virtual double calcValue() const =0;

  void build() override;
  inline double value() const
  {
      checkForBuildDuringAccess();
      return value_;
  }

  std::string label() const override;

  operator double() const;
};



class Vector
    : public ASTBase,
      public DependencySource
{
    arma::mat value_;
public:
  declareType("Vector");

  virtual ~Vector();

  virtual arma::mat calcValue() const =0;

  void build() override;
  inline arma::mat value() const
  {
      checkForBuildDuringAccess();
      return value_;
  }

  std::string label() const override;

  operator arma::mat() const;
};



/**
 * @brief The Function1D class
 * is the base of all 1D functions y(x). Unlike a Scalar, a function does not
 * represent a single value but can be evaluated at an arbitrary number of arguments.
 *
 * Usage in a feature:
 * - grammar argument: ruleset.r_functionExpression
 * - member: FunctionPtr f_; DEPENDS((f_)); in calcHash: h+=*f_;
 * - evaluation: f_->value(x), as often as needed
 *
 * Derived classes may precompute data in build(). calcValue() might be
 * called concurrently, so it needs to be thread safe.
 */
class Function1D
    : public ASTBase,
      public DependencySource
{
public:
  declareType("Function1D");

  virtual ~Function1D();

  virtual double calcValue(double x) const =0;

  void build() override;

  inline double value(double x) const
  {
      checkForBuildDuringAccess();
      return calcValue(x);
  }

  std::string label() const override;
};


}
}

#endif // INSIGHT_CAD_PARAMETER_H
