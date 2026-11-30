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

#include "functionops.h"
#include "parameterlisthash.h"

namespace insight {
namespace cad {


defineType(ConstantFunction);

ConstantFunction::ConstantFunction(const ConstantFunction& o, TreeCloneMap& tcm)
  : CL(c_)
{}

ConstantFunction::ConstantFunction(ScalarPtr c)
  : c_(c)
{}

size_t ConstantFunction::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=*c_;
  return h.getHash();
}

double ConstantFunction::calcValue(double) const
{
  return c_->value();
}


#define INSIGHT_CAD_BINARY_FUNCTION_OP_IMPL(NAME, OP) \
defineType(NAME); \
NAME::NAME(const NAME& o, TreeCloneMap& tcm) \
  : CL(f1_), CL(f2_) \
{} \
NAME::NAME(FunctionPtr f1, FunctionPtr f2) \
  : f1_(f1), f2_(f2) \
{} \
size_t NAME::calcHash() const \
{ \
  ParameterListHash h; \
  h+=this->type(); \
  h+=*f1_; \
  h+=*f2_; \
  return h.getHash(); \
} \
double NAME::calcValue(double x) const \
{ \
  return f1_->value(x) OP f2_->value(x); \
}

INSIGHT_CAD_BINARY_FUNCTION_OP_IMPL(AddedFunction, +)
INSIGHT_CAD_BINARY_FUNCTION_OP_IMPL(SubtractedFunction, -)
INSIGHT_CAD_BINARY_FUNCTION_OP_IMPL(MultipliedFunction, *)
INSIGHT_CAD_BINARY_FUNCTION_OP_IMPL(DividedFunction, /)

#undef INSIGHT_CAD_BINARY_FUNCTION_OP_IMPL


}
}
