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

#include "cadparameter.h"
#include "base/tools.h"


namespace insight
{
namespace cad
{



defineType(Scalar);

Scalar::~Scalar() {}

void Scalar::build()
{
    value_=calcValue();
}

std::string Scalar::label() const
{
    return "="+insight::toString(static_cast<double>(*this));
}

Scalar::operator double() const
{
  return value();
}




defineType(Vector);

Vector::~Vector() {}

void Vector::build()
{
    value_=calcValue();
}

std::string Vector::label() const
{
    return "=["+insight::toString(static_cast<arma::mat>(*this))+"]";
}

Vector::operator arma::mat() const
{
  return value();
}




defineType(Function1D);

Function1D::~Function1D() {}

void Function1D::build()
{}

std::string Function1D::label() const
{
    return "=f(x)";
}
  
}
}
