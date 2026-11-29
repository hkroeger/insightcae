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

#ifndef INSIGHT_CAD_FUNCTIONOPS_H
#define INSIGHT_CAD_FUNCTIONOPS_H

#include "cadparameter.h"

namespace insight {
namespace cad {


/**
 * @brief The ConstantFunction class
 * returns the value of a scalar expression for all arguments.
 * Used to promote scalars in function expressions, e.g. "2*f".
 */
class ConstantFunction
: public Function1D
{
  ScalarPtr c_;
  ConstantFunction(const ConstantFunction& o, TreeCloneMap& tcm);
public:
  declareType("ConstantFunction");
#ifndef SWIG
  DEPENDS((c_));
#endif
  CLONEABLE(ConstantFunction);

  ConstantFunction(ScalarPtr c);

  size_t calcHash() const override;
  double calcValue(double x) const override;
};


#define INSIGHT_CAD_BINARY_FUNCTION_OP(NAME) \
class NAME \
: public Function1D \
{ \
  FunctionPtr f1_, f2_; \
  NAME(const NAME& o, TreeCloneMap& tcm); \
public: \
  declareType(#NAME); \
  DEPENDS((f1_, f2_)); \
  CLONEABLE(NAME); \
  NAME(FunctionPtr f1, FunctionPtr f2); \
  size_t calcHash() const override; \
  double calcValue(double x) const override; \
};

#ifndef SWIG
INSIGHT_CAD_BINARY_FUNCTION_OP(AddedFunction)
INSIGHT_CAD_BINARY_FUNCTION_OP(SubtractedFunction)
INSIGHT_CAD_BINARY_FUNCTION_OP(MultipliedFunction)
INSIGHT_CAD_BINARY_FUNCTION_OP(DividedFunction)
#endif

#undef INSIGHT_CAD_BINARY_FUNCTION_OP


}
}

#endif // INSIGHT_CAD_FUNCTIONOPS_H
