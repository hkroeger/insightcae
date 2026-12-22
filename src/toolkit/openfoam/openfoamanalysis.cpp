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


#include "openfoamanalysis.h"
#include "base/cppextensions.h"
#include <memory>


namespace insight
{


addToAnalysisTypeHierarchy(OpenFOAMAnalysis, "OpenFOAMAnalysis");



void limitNumberOfTimeSteps(OFdicts& dicts, int nTimeSteps)
{
  auto& cd = dicts.lookupDict("system/controlDict");
  if (cd.find("deltaT")==cd.end())
      throw insight::Exception("controlDict has no deltaT: cannot limit the number of time steps");

  double dt = cd.getDoubleOrInt("deltaT");
  double t0 = cd.find("startTime")!=cd.end() ? cd.getDoubleOrInt("startTime") : 0.;
  double te = t0 + nTimeSteps*dt;
  if (cd.find("endTime")!=cd.end() && cd.getDoubleOrInt("endTime")<=te)
      return; // already shorter

  cd["endTime"] = te;

  std::string wc = cd.find("writeControl")!=cd.end() ? cd.getString("writeControl") : "timeStep";
  if (wc=="runTime" || wc=="adjustableRunTime" || wc=="adjustable")
  {
      cd["writeInterval"] = te-t0;
  }
  else
  {
      cd["writeControl"] = "timeStep";
      cd["writeInterval"] = nTimeSteps;
  }
}



turbulenceModel* insertTurbulenceModel(OpenFOAMCase& cm, const SelectableSubsetParameter& ps)
{
  CurrentExceptionContext ex("inserting turbulence model configuration into OpenFOAM case");
  struct P { std::string selection; std::shared_ptr<ParameterSet> parameters; };
  return insertTurbulenceModel(
      cm, P{
            ps.selection(),
            std::dynamic_unique_ptr_cast<ParameterSet>(
                ps().cloneAs<ParameterSet>()) }
      );
}




}

