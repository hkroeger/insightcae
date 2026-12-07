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

#ifndef INSIGHT_PARALLELEFFICIENCY_H
#define INSIGHT_PARALLELEFFICIENCY_H

#include "base/supplementedinputdata.h"
#include "openfoam/openfoamanalysis.h"
#include "parallelefficiency_pdl.h"

namespace insight
{




/**
 * Determines the parallel efficiency of an OpenFOAM solver on the current machine.
 *
 * A simple generic case (rectangular channel with a cubic obstacle in the middle,
 * meshed by snappyHexMesh) of selectable size is created once. Then the selected
 * solver is run for a fixed number of iterations/time steps with an increasing number
 * of processors and the wall clock time per step is measured.
 */
class ParallelEfficiency
    : public OpenFOAMAnalysis
{
public:
#include PARALLELEFFICIENCY_PDL_ParallelEfficiency
/*
PARAMETERSET>>>

inherits OpenFOAMAnalysis::Parameters

benchmark = set
{
 solver = selection ( simpleFoam interFoam ) simpleFoam "Solver, whose parallel efficiency shall be evaluated.
For interFoam, the lower half of the domain is initially filled with water, the upper half with air." *necessary
 nCells = double 1e6 "Approximate total number of cells of the test mesh" *necessary
 maxNp = int 8 "Maximum number of processors to evaluate (<1 means: all available processors)" *necessary
 nNp = int 4 "Number of different processor counts to evaluate between 1 and the maximum number of processors" *necessary
 npSpacing = selection ( geometric linear ) geometric "Distribution of the evaluated processor counts between 1 and the maximum number of processors"
 nSteps = int 100 "Number of iterations (simpleFoam) or time steps (interFoam) per solver run"
 nWarmup = int 10 "Number of initial iterations/time steps, which are excluded from the time measurement"
} "Parameters of the parallel efficiency benchmark. The parameter run/np is only used for mesh generation."

operation = set
{
 U = double 1.0 "[m/s] Inflow velocity"
} "Definition of the operation point"

fluid = set
{
 turbulenceModel = dynamicclassparameters "insight::turbulenceModel" default "kOmegaSST" "Turbulence model"
} "Parameters of the fluid"

<<<PARAMETERSET
*/

  struct supplementedInputData
        : public supplementedInputDataDerived<Parameters>
  {
    supplementedInputData(
        ParameterSetInput ip,
        const boost::filesystem::path& workDir,
        ActionProgress& progress
        );

    // domain dimensions
    double L_, W_, H_;
    // obstacle block dimensions (cube centred in the domain)
    double B_, xB_;
    // base cell size and cell numbers of the base mesh
    double delta_;
    int nx_, ny_, nzHalf_;

    // fixed time step (interFoam only)
    double deltaT_;

    // processor counts to evaluate
    std::vector<int> nps_;

    std::string inletLower_, inletUpper_, outlet_, sides_, top_, bottom_, block_;

    bool isInterFoam() const;
  };

  addParameterMembers_SupplementedInputData(ParallelEfficiency::Parameters);


  /**
   * timing data of a single solver run
   */
  struct RunTiming
  {
    int np;
    int nMeasuredSteps;
    double tStep;  // [s] wall clock time per step (after warm-up)
    double tTotal; // [s] total wall clock time of solver run
    double pIterPerStep; // mean linear solver iterations of the pressure equation per step (after warm-up)

    void write(const boost::filesystem::path& file) const;
    static RunTiming read(const boost::filesystem::path& file);
  };

protected:
  int nCellsActual_ = -1;
  std::vector<RunTiming> timings_;

  boost::filesystem::path runDirectory(int np) const;
  static boost::filesystem::path timingFile(const boost::filesystem::path& runDir);

  int countMeshCells(const OpenFOAMCase& cm, const boost::filesystem::path& caseDir) const;

  void createRunCase(OpenFOAMCase& cm, const boost::filesystem::path& caseDir, int np);
  RunTiming executeRun(const OFEnvironment& ofe, int np, ProgressDisplayer& progress);

public:
  declareType("Parallel Efficiency");

  ParallelEfficiency(
      const std::shared_ptr<supplementedInputDataBase>& sp );

  static std::string category() { return "Validation Cases"; }
  static int galleryOrder() { return 900; }
  static AnalysisDescription description()
  {
    return {
        "Parallel Efficiency",
        "Determines the parallel speed-up and efficiency of simpleFoam or interFoam on a generic test case" };
  }

  void calcDerivedInputData(ProgressDisplayer& progress) override;

  void createMesh(OpenFOAMCase& cm, ProgressDisplayer& progress) override;
  void createCase(OpenFOAMCase& cm, ProgressDisplayer& progress) override;

  ResultSetPtr evaluateResults(OpenFOAMCase& cm, ProgressDisplayer& progress) override;

  ResultSetPtr operator()(ProgressDisplayer& progress = consoleProgressDisplayer) override;
};




}

#endif // INSIGHT_PARALLELEFFICIENCY_H
