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

#ifndef INSIGHT_PARALLELEFFICIENCYSTUDY_H
#define INSIGHT_PARALLELEFFICIENCYSTUDY_H

#include "parallelefficiency.h"
#include "openfoam/openfoamparameterstudy.h"


namespace insight
{




extern RangeParameterList rpl_ParallelEfficiencyStudy;




/**
 * Runs the parallel efficiency benchmark for several mesh sizes
 * (parameter benchmark/nCells is a range) and compares the
 * parallel efficiency of the different mesh sizes.
 *
 * The variants are always executed one after another,
 * since concurrent runs would distort the time measurement.
 */
class ParallelEfficiencyStudy
    : public OpenFOAMParameterStudy<ParallelEfficiency, rpl_ParallelEfficiencyStudy>
{
public:
  typedef OpenFOAMParameterStudy<ParallelEfficiency, rpl_ParallelEfficiencyStudy> Base;

  declareType("Parallel Efficiency vs. Cell Count");

  ParallelEfficiencyStudy(
      const std::shared_ptr<supplementedInputDataBase>& sp );

  static std::unique_ptr<ParameterSet> defaultParameters();

  static AnalysisDescription description()
  {
    return {
        "Parallel Efficiency vs. Cell Count",
        "Determines the parallel efficiency of simpleFoam or interFoam for several mesh sizes" };
  }

  ResultSetPtr operator()(ProgressDisplayer& displayer = consoleProgressDisplayer) override;

  void evaluateCombinedResults(ResultSet& results) override;
};




}

#endif // INSIGHT_PARALLELEFFICIENCYSTUDY_H
