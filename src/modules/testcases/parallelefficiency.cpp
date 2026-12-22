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

#include "parallelefficiency.h"

#include "base/factory.h"
#include "base/realnp.h"
#include "base/stltools.h"

#include "openfoam/blockmesh.h"
#include "openfoam/snappyhexmesh.h"
#include "openfoam/setfields.h"
#include "openfoam/ofmeshcopy.h"
#include "openfoam/ofmeshquality.h"
#include "openfoam/openfoamtools.h"
#include "openfoam/solveroutputanalyzer.h"

#include "openfoam/caseelements/numerics/meshingnumerics.h"
#include "openfoam/caseelements/numerics/steadyincompressiblenumerics.h"
#include "openfoam/caseelements/numerics/interfoamnumerics.h"
#include "openfoam/caseelements/boundaryconditions/velocityinletbc.h"
#include "openfoam/caseelements/boundaryconditions/pressureoutletbc.h"
#include "openfoam/caseelements/boundaryconditions/simplebc.h"
#include "openfoam/caseelements/boundaryconditions/wallbc.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_multiphase.h"
#include "openfoam/caseelements/basic/singlephasetransportmodel.h"
#include "openfoam/caseelements/basic/twophasetransportproperties.h"
#include "openfoam/caseelements/basic/gravity.h"

#include "base/progressdisplayer/combinedprogressdisplayer.h"
#include "base/resultelements/chart.h"
#include "base/resultelements/tabularresult.h"
#include "base/resultelements/scalarresult.h"
#include "base/resultelements/comment.h"

#include "base/boost_include.h"

#include <chrono>
#include <cstdlib>
#include <limits>
#include <map>
#include <fstream>


using namespace std;
using namespace boost;
using namespace boost::filesystem;


namespace insight
{


namespace
{


/**
 * Records the wall clock time at which each new time step / iteration of a solver
 * is reported by the SolverOutputAnalyzer.
 *
 * The analyzer emits an update for a time step, when the next "Time = ..." line
 * is encountered, i.e. after the step has been completed.
 */
class StepTimingRecorder
    : public ProgressDisplayer
{
public:
  typedef std::chrono::steady_clock clock;

  std::vector<clock::time_point> stepCompleted_;

  void setActionProgressValue(const std::string&, double) override {}
  void setMessageText(const std::string&, const std::string&) override {}
  void finishActionProgress(const std::string&) override {}
  void reset() override { stepCompleted_.clear(); }
  void logMessage(const std::string&) override {}

  void update(const ProgressState&) override
  {
    stepCompleted_.push_back(clock::now());
  }
};


double seconds(
    const StepTimingRecorder::clock::time_point& t0,
    const StepTimingRecorder::clock::time_point& t1 )
{
  return std::chrono::duration<double>(t1-t0).count();
}


/**
 * Counts the linear solver iterations of the pressure equation per time step,
 * excluding the first nSkip steps.
 */
class IterationCountingAnalyzer
    : public SolverOutputAnalyzer
{
  std::string pName_;
  int nSkip_;
  boost::regex time_pattern_, solve_pattern_;

public:
  int step_ = 0;
  int countedSteps_ = 0;
  long iterations_ = 0;

  IterationCountingAnalyzer(
      ProgressDisplayer& pd, double endTime,
      const std::string& pName, int nSkip )
    : SolverOutputAnalyzer(pd, endTime),
      pName_(pName),
      nSkip_(nSkip),
      time_pattern_("^Time = "),
      solve_pattern_("Solving for ([^,]+), .*No Iterations ([0-9]+)")
  {}

  void update(const std::string& line) override
  {
    boost::smatch m;
    if (boost::regex_search(line, m, time_pattern_))
    {
      ++step_;
      if (step_ > nSkip_) ++countedSteps_;
    }
    else if (
        step_ > nSkip_
        && boost::regex_search(line, m, solve_pattern_)
        && m[1].str()==pName_ )
    {
      iterations_ += std::stol(m[2].str());
    }

    SolverOutputAnalyzer::update(line);
  }

  double iterationsPerStep() const
  {
    if (countedSteps_>0)
      return double(iterations_)/double(countedSteps_);
    return std::numeric_limits<double>::quiet_NaN();
  }
};




/**
 * key/value pairs from the output of lscpu
 */
std::map<std::string, std::string> parseLscpu(const path& file)
{
  std::map<std::string, std::string> r;
  std::ifstream f(file.string());
  std::string line;
  while (std::getline(f, line))
  {
    auto i = line.find(':');
    if (i==std::string::npos) continue;
    std::string k = line.substr(0, i), v = line.substr(i+1);
    boost::trim(k); boost::trim(v);
    r[k]=v;
  }
  return r;
}




int physicalCores(const std::map<std::string, std::string>& cpu)
{
  try
  {
    return std::stoi(cpu.at("Socket(s)")) * std::stoi(cpu.at("Core(s) per socket"));
  }
  catch (...)
  {
    return -1;
  }
}


} // anonymous namespace




defineType(ParallelEfficiency);
Analysis::Add<ParallelEfficiency> addParallelEfficiency;




ParallelEfficiency::supplementedInputData::supplementedInputData(
    ParameterSetInput ip,
    const path &workDir,
    ActionProgress &progress )
  : supplementedInputDataDerived<Parameters>( ip.forward<Parameters>(), workDir, progress ),
    L_(6.), W_(2.), H_(2.),
    B_(1.), xB_(3.),
    inletLower_("inlet_lower"),
    inletUpper_("inlet_upper"),
    outlet_("outlet"),
    sides_("sides"),
    top_("top"),
    bottom_("bottom"),
    block_("block")
{
  const auto& bp = p().benchmark;

  if (bp.nCells < 1000)
    throw insight::Exception(
        "The number of cells is too small (%g). Please specify at least 1000 cells.",
        double(bp.nCells) );

  if (bp.nSteps <= bp.nWarmup+1)
    throw insight::Exception(
        "The number of steps (%d) has to be larger than the number of warm-up steps (%d) plus one!",
        int(bp.nSteps), int(bp.nWarmup) );

  if (p().operation.U <= 0.)
    throw insight::Exception("The inflow velocity has to be positive!");

  // base cell size from fluid volume and target cell count
  double Vfluid = L_*W_*H_ - B_*B_*B_;
  delta_ = std::cbrt( Vfluid / double(bp.nCells) );

  nx_ = std::max(1, int(std::round(L_/delta_)));
  ny_ = std::max(1, int(std::round(W_/delta_)));
  nzHalf_ = std::max(1, int(std::round(0.5*H_/delta_)));

  // fixed time step for interFoam: Co=0.3 w.r.t. inflow velocity
  deltaT_ = 0.3*delta_/p().operation.U;

  // processor counts
  int maxNp = realNp(bp.maxNp);
  int nNp = std::max(1, std::min(int(bp.nNp), maxNp));

  std::set<int> nps;
  nps.insert(1);
  nps.insert(maxNp);
  for (int i=1; i<nNp-1; ++i)
  {
    double f = double(i)/double(nNp-1);
    int n;
    if (bp.npSpacing == Parameters::benchmark_type::npSpacing_type::geometric)
    {
      n = int(std::round(std::pow(double(maxNp), f)));
    }
    else
    {
      n = int(std::round(1. + f*double(maxNp-1)));
    }
    nps.insert(std::max(1, std::min(n, maxNp)));
  }
  nps_ = std::vector<int>(nps.begin(), nps.end());

  if (int(nps_.size()) < int(bp.nNp))
  {
    insight::Warning(
        "Only %d distinct processor counts could be selected between 1 and %d (requested: %d).",
        int(nps_.size()), maxNp, int(bp.nNp) );
  }
}




bool ParallelEfficiency::supplementedInputData::isInterFoam() const
{
  return p().benchmark.solver
         == Parameters::benchmark_type::solver_type::interFoam;
}




void ParallelEfficiency::RunTiming::write(const path& file) const
{
  std::ofstream f(file.string());
  f.precision(12);
  f << np << " " << nMeasuredSteps << " " << tStep << " " << tTotal << " " << pIterPerStep << std::endl;
  if (!f.good())
    throw insight::Exception("Could not write timing data to file %s", file.string().c_str());
}




ParallelEfficiency::RunTiming ParallelEfficiency::RunTiming::read(const path& file)
{
  std::ifstream f(file.string());
  RunTiming rt;
  f >> rt.np >> rt.nMeasuredSteps >> rt.tStep >> rt.tTotal;
  if (f.fail())
    throw insight::Exception("Could not read timing data from file %s", file.string().c_str());

  // pressure iterations: not present in files written by older versions
  std::string pit;
  if (f >> pit)
  {
    try { rt.pIterPerStep = std::stod(pit); }
    catch (...) { rt.pIterPerStep = std::numeric_limits<double>::quiet_NaN(); }
  }
  else
  {
    rt.pIterPerStep = std::numeric_limits<double>::quiet_NaN();
  }
  return rt;
}




ParallelEfficiency::ParallelEfficiency(
    const std::shared_ptr<supplementedInputDataBase>& sp )
: OpenFOAMAnalysis(sp)
{}




path ParallelEfficiency::runDirectory(int np) const
{
  return executionPath() / str(format("np_%04d") % np);
}




path ParallelEfficiency::timingFile(const path& runDir)
{
  return runDir / "timing.dat";
}




int ParallelEfficiency::countMeshCells(const OpenFOAMCase& cm, const path& caseDir) const
{
  // the header of the owner file contains a note with the cell count
  path ownerFile = caseDir/"constant"/"polyMesh"/"owner";
  if (exists(ownerFile))
  {
    std::ifstream f(ownerFile.string());
    std::string header(4096, '\0');
    f.read(&header[0], header.size());
    header.resize(f.gcount());

    boost::smatch m;
    if (boost::regex_search(header, m, boost::regex("nCells: *([0-9]+)")))
    {
      return std::stoi(m[1].str());
    }
  }

  // fall back to checkMesh
  auto mq = getMeshQuality(cm, caseDir, {"-constant"});
  if (mq.size()>0)
    return mq.back().ncells;

  insight::Warning("Could not determine the number of cells in the mesh of case %s!",
                   caseDir.string().c_str());
  return -1;
}




void ParallelEfficiency::calcDerivedInputData(ProgressDisplayer& progress)
{
  OpenFOAMAnalysis::calcDerivedInputData(progress);

  reportIntermediateParameter("delta", sp().delta_, "Base cell size", "m");
  reportIntermediateParameter("nx", sp().nx_, "Number of cells in base mesh along x");
  reportIntermediateParameter("ny", sp().ny_, "Number of cells in base mesh along y");
  reportIntermediateParameter("nz", 2*sp().nzHalf_, "Number of cells in base mesh along z");
  if (sp().isInterFoam())
  {
    reportIntermediateParameter("deltaT", sp().deltaT_, "Fixed time step size", "s");
  }
  for (std::size_t i=0; i<sp().nps_.size(); ++i)
  {
    reportIntermediateParameter(
        str(format("np%d") % i), sp().nps_[i],
        str(format("Processor count of run %d") % (i+1)) );
  }
}




void ParallelEfficiency::createMesh(OpenFOAMCase& cm, ProgressDisplayer& progress)
{
  path dir = executionPath();

  cm.insert(new MeshingNumerics(cm, MeshingNumerics::Parameters()
    .set_np(np())
  ));

  using namespace insight::bmd;
  std::unique_ptr<blockMesh> bmd(new blockMesh(cm));
  bmd->setScaleFactor(1.0);
  bmd->setDefaultPatch("walls", "wall");

  double y0=-0.5*sp().W_, y1=0.5*sp().W_;
  double z0=0., zm=0.5*sp().H_, z1=sp().H_;

  Patch& inl=  bmd->addPatch(sp().inletLower_, new Patch());
  Patch& inu=  bmd->addPatch(sp().inletUpper_, new Patch());
  Patch& out=  bmd->addPatch(sp().outlet_, new Patch());
  Patch& sides=bmd->addPatch(sp().sides_, new Patch());
  Patch& top=  bmd->addPatch(sp().top_, new Patch());
  Patch& bot=  bmd->addPatch(sp().bottom_, new Patch());

  auto addLayerBlock = [&](double za, double zb, Patch& inlet, Patch* lower, Patch* upper)
  {
    Block& bl = bmd->addBlock(
        new Block(P_8(
                      vec3(0, y0, za), vec3(sp().L_, y0, za), vec3(sp().L_, y1, za), vec3(0, y1, za),
                      vec3(0, y0, zb), vec3(sp().L_, y0, zb), vec3(sp().L_, y1, zb), vec3(0, y1, zb)
                      ),
                  sp().nx_, sp().ny_, sp().nzHalf_
                  )
        );
    inlet.addFace(bl.face("0473"));
    out.addFace(bl.face("1265"));
    sides.addFace(bl.face("0154"));
    sides.addFace(bl.face("2376"));
    if (lower) lower->addFace(bl.face("0321"));
    if (upper) upper->addFace(bl.face("4567"));
  };

  addLayerBlock(z0, zm, inl, &bot, nullptr);
  addLayerBlock(zm, z1, inu, nullptr, &top);

  cm.insert(bmd.release());

  cm.createOnDisk(dir);

  // obstacle: cube in the centre of the domain
  path stlFile(snappyHexMeshFeats::geometryDir(cm, dir)/(sp().block_+".stl"));
  create_directories(stlFile.parent_path());
  {
    double hb=0.5*sp().B_;
    arma::mat contour = arma::mat({
        { sp().xB_-hb, -hb },
        { sp().xB_+hb, -hb },
        { sp().xB_+hb,  hb },
        { sp().xB_-hb,  hb }
    });
    STLExtruder(contour, 0.5*sp().H_-hb, 0.5*sp().H_+hb, stlFile);
  }

  progress.logMessage("Executing blockMesh");
  cm.executeCommand(dir, "blockMesh");

  snappyHexMeshConfiguration::Parameters shm_cfg;
  shm_cfg
      .set_doAddLayers(false)
      .set_relativeSizes(true)
      ;

  shm_cfg.features.push_back(snappyHexMeshFeats::FeaturePtr(new snappyHexMeshFeats::Geometry(
    snappyHexMeshFeats::Geometry::Parameters()
      .set_minLevel(0)
      .set_maxLevel(0)
      .set_nLayers(0)
      .set_geometry(make_geometryFile(stlFile))
      .set_name(sp().block_)
  )));

  // point inside mesh: close to the inlet, off any mesh face
  shm_cfg.PiM.push_back(vec3(
      0.5*sp().delta_+1e-3*sp().delta_*M_PI,
      y0+0.5*sp().delta_+1e-3*sp().delta_*M_E,
      0.5*sp().delta_+1e-3*sp().delta_*M_SQRT2 ));

  progress.logMessage("Executing snappyHexMesh");
  snappyHexMesh(cm, dir, shm_cfg);
}




void ParallelEfficiency::createRunCase(OpenFOAMCase& cm, const path& caseDir, int np)
{
  const auto& bp = p().benchmark;
  double U = p().operation.U;

  OFDictData::dict boundaryDict;
  cm.parseBoundaryDict(caseDir, boundaryDict);

  std::string alphaName;

  if (sp().isInterFoam())
  {
    interFoamNumerics::Parameters ifp;
    ifp.set_np(np);
    ifp.deltaT = sp().deltaT_;
    ifp.endTime = double(int(bp.nSteps))*sp().deltaT_;
    ifp.writeInterval = double(int(bp.nSteps));
    ifp.purgeWrite = 0;
    ifp.restartWrite = interFoamNumerics::Parameters::restartWrite_none_type();
    ifp.Uinternal = vec3(U, 0, 0);
    ifp.alphainternal = 0.;

    // constant work per time step
    ifp.time_integration.timestep_control =
        MultiphasePIMPLESettings::Parameters::timestep_control_fixed_type();
    MultiphasePIMPLESettings::Parameters::pressure_velocity_coupling_PISO_type piso;
    piso.correctors = 3;
    ifp.time_integration.pressure_velocity_coupling = piso;

    auto *ifn = cm.insert(new interFoamNumerics(cm, ifp));
    alphaName = ifn->alphaFieldName();

    cm.insert(new twoPhaseTransportProperties(cm, twoPhaseTransportProperties::Parameters()));
    cm.insert(new gravity(cm));
  }
  else
  {
    steadyIncompressibleNumerics::Parameters sip;
    sip.set_np(np);
    sip.checkResiduals = false; // always run the prescribed number of iterations
    sip.deltaT = 1.;
    sip.endTime = double(int(bp.nSteps));
    sip.writeInterval = double(int(bp.nSteps));
    sip.purgeWrite = 0;
    sip.restartWrite = steadyIncompressibleNumerics::Parameters::restartWrite_none_type();
    sip.Uinternal = vec3(U, 0, 0);

    cm.insert(new steadyIncompressibleNumerics(cm, sip));
    cm.insert(new singlePhaseTransportProperties(cm,
                singlePhaseTransportProperties::Parameters().set_nu(1e-5) ));
  }

  auto insertInlet = [&](const std::string& patchName, double alpha)
  {
    VelocityInletBC::Parameters ip;
    ip.set_velocity( FieldData::uniformSteady(U, 0, 0) );
    if (!alphaName.empty())
    {
      multiphaseBC::uniformPhases::Parameters upp;
      upp.phaseFractions.insert({alphaName, {alpha, false}});
      ip.set_phasefractions(std::make_shared<multiphaseBC::uniformPhases>(upp));
    }
    cm.insert(new VelocityInletBC(cm, patchName, boundaryDict, ip));
  };

  insertInlet(sp().inletLower_, 1.0); // water below
  insertInlet(sp().inletUpper_, 0.0); // air above

  {
    PressureOutletBC::Parameters op;
    PressureOutletBC::Parameters::behaviour_uniform_type opb;
    opb.pressure.fielddata =
        FieldData::Parameters::fielddata_uniformSteady_type( vec1(0.0) );
    op.behaviour = opb;
    cm.insert(new PressureOutletBC(cm, sp().outlet_, boundaryDict, op));
  }

  cm.insert(new SimpleBC(cm, sp().sides_, boundaryDict, "symmetryPlane"));
  cm.insert(new SimpleBC(cm, sp().top_, boundaryDict, "symmetryPlane"));
  cm.insert(new SimpleBC(cm, sp().bottom_, boundaryDict, "symmetryPlane"));

  cm.addRemainingBCs<WallBC>(boundaryDict, WallBC::Parameters());

  insertTurbulenceModel(cm, p().fluid.turbulenceModel);
}




void ParallelEfficiency::createCase(OpenFOAMCase& cm, ProgressDisplayer&)
{
  createRunCase(cm, executionPath(), np());
}




ParallelEfficiency::RunTiming ParallelEfficiency::executeRun(
    const OFEnvironment& ofe, int np, ProgressDisplayer& progress )
{
  path rd = runDirectory(np);

  CurrentExceptionContext ex(
      "executing benchmark run with %d processors in directory %s",
      np, rd.string().c_str() );

  // incomplete previous run: start over
  if (exists(rd))
    remove_all(rd);
  create_directories(rd);

  progress.logMessage(str(format("Preparing case for %d processors") % np));

  linkPolyMesh(executionPath()/"constant", rd/"constant", &ofe);

  OpenFOAMCase cm(ofe);
  createRunCase(cm, rd, np);
  auto dicts = cm.createDictionaries();
  cm.createOnDisk(rd, dicts);
  cm.modifyCaseOnDisk(rd);

  if (sp().isInterFoam())
  {
    // water in the lower half, air in the upper half
    std::string alphaName =
        cm.getUniqueElement<interFoamNumerics>().alphaFieldName();

    setFieldOps::boxToCellOperator::Parameters bp;
    bp.fieldValues = { "volScalarFieldValue "+alphaName+" 1" };
    bp.min = vec3(-1e10, -1e10, -1e10);
    bp.max = vec3( 1e10,  1e10, 0.5*sp().H_);

    setFields(
        cm, rd,
        { "volScalarFieldValue "+alphaName+" 0" },
        { std::make_shared<setFieldOps::boxToCellOperator>(cm, bp) } );
  }

  if (np>1)
  {
    progress.logMessage("Executing decomposePar");
    cm.executeCommand(rd, "decomposePar");
  }

  std::string solverName;
  double endTime;
  {
    OFDictData::dict controlDict;
    std::ifstream cdf( (rd/"system"/"controlDict").string() );
    readOpenFOAMDict(cdf, controlDict);
    solverName = controlDict.getString("application");
    endTime = controlDict.getDoubleOrInt("endTime");
  }

  StepTimingRecorder recorder;
  CombinedProgressDisplayer cpd(CombinedProgressDisplayer::OR);
  cpd.add(&progress);
  cpd.add(&recorder);

  IterationCountingAnalyzer analyzer(
      cpd, endTime,
      sp().isInterFoam() ? "p_rgh" : "p",
      int(p().benchmark.nWarmup) );

  progress.logMessage(str(format("Executing %s with %d processors") % solverName % np));

  auto t0 = StepTimingRecorder::clock::now();
  cm.runSolver(rd, analyzer, solverName, np);
  auto t1 = StepTimingRecorder::clock::now();

  RunTiming rt;
  rt.np = np;
  rt.tTotal = seconds(t0, t1);
  rt.pIterPerStep = analyzer.iterationsPerStep();

  // stepCompleted_[j]: time, when step j+1 was completed
  const auto& sc = recorder.stepCompleted_;
  int j0 = std::max(0, int(p().benchmark.nWarmup)-1);
  int j1 = int(sc.size())-1;
  if (j1 > j0)
  {
    rt.nMeasuredSteps = j1-j0;
    rt.tStep = seconds(sc[j0], sc[j1]) / double(rt.nMeasuredSteps);
  }
  else
  {
    insight::Warning(
        "Could not measure the individual steps of the run with %d processors "
        "(only %d steps reported). Using the total wall clock time instead.",
        np, int(sc.size()) );
    rt.nMeasuredSteps = 0;
    rt.tStep = rt.tTotal / double(p().benchmark.nSteps);
  }

  rt.write(timingFile(rd));

  progress.logMessage(str(format(
      "Run with %d processors: %g s per step (%d steps measured), %g s total, %g pressure iterations per step")
          % np % rt.tStep % rt.nMeasuredSteps % rt.tTotal % rt.pIterPerStep ));

  return rt;
}




ResultSetPtr ParallelEfficiency::evaluateResults(OpenFOAMCase& cm, ProgressDisplayer& progress)
{
  ResultSetPtr results = OpenFOAMAnalysis::evaluateResults(cm, progress);

  if (timings_.size()<1)
    throw insight::Exception("No timing data available!");

  auto ref = std::find_if(
      timings_.begin(), timings_.end(),
      [](const RunTiming& rt) { return rt.np==1; } );
  if (ref==timings_.end())
    throw insight::Exception("The serial reference run is missing!");
  double t1 = ref->tStep;

  results->insert<ScalarResult>(
      "nCells", nCellsActual_, "Number of cells", "Actual number of cells in the test mesh", "");
  results->insert<ScalarResult>(
      "tStepSerial", t1, "Serial time per step", "Wall clock time per iteration/time step of the serial run", "s");

  int n=timings_.size();
  double it1 = ref->pIterPerStep;
  arma::mat tab = arma::zeros(n, 8);
  for (int i=0; i<n; ++i)
  {
    const auto& rt = timings_[i];
    double S = t1/rt.tStep;
    tab(i,0) = rt.np;
    tab(i,1) = double(nCellsActual_)/double(rt.np);
    tab(i,2) = rt.tStep;
    tab(i,3) = rt.tTotal;
    tab(i,4) = S;
    tab(i,5) = 100.*S/double(rt.np);
    tab(i,6) = rt.pIterPerStep;
    // efficiency per pressure iteration: removes the effect of changed iteration counts
    tab(i,7) = 100.*(t1/it1) / (double(rt.np)*rt.tStep/rt.pIterPerStep);
  }

  results->insert("tableParallelEfficiency",
      std::make_unique<TabularResult>(
          TabularResult::Headings{
              "Processors", "Cells per processor", "Time per step [s]", "Total wall time [s]",
              "Speed-up", "Efficiency [%]",
              "Pressure iterations per step", "Efficiency per pressure iteration [%]" },
          tab,
          "Parallel efficiency",
          str(format("Wall clock time per step of %s, measured over the steps after the first %d warm-up steps."
                     " Speed-up $S_n=t_1/t_n$, efficiency $E_n=S_n/n$."
                     " The efficiency per pressure iteration $E^*_n=E_n\\,i_n/i_1$ uses the mean number $i_n$ of"
                     " linear solver iterations for the pressure per step. If $E^*_n \\gg E_n$, the efficiency loss"
                     " is mainly caused by additional pressure solver iterations in the decomposed case.")
              % (sp().isInterFoam() ? "interFoam" : "simpleFoam")
              % int(p().benchmark.nWarmup) ),
          "" ));

  // hardware information, recorded when the runs were executed
  {
    path cpuFile = executionPath()/"lscpu.txt";
    if (exists(cpuFile))
    {
      auto cpu = parseLscpu(cpuFile);
      auto get = [&](const std::string& k) { return cpu.count(k) ? cpu.at(k) : std::string("?"); };

      results->insert<Comment>(
          "cpu",
          str(format("%s; %s socket(s), %s core(s) per socket, %s thread(s) per core; L3 cache: %s")
              % get("Model name") % get("Socket(s)") % get("Core(s) per socket")
              % get("Thread(s) per core") % get("L3 cache") ),
          "Hardware (from lscpu on the machine, where the solver runs were executed)" );

      int nPhys = physicalCores(cpu);
      int maxNp = *std::max_element(sp().nps_.begin(), sp().nps_.end());
      if (nPhys>0 && maxNp>nPhys)
      {
        insight::Warning(
            "The maximum number of processors (%d) exceeds the number of physical cores (%d).\n"
            "The runs beyond the physical core count share cores (hyperthreading) and the efficiency will be low.",
            maxNp, nPhys );
      }
    }
  }

  arma::mat npv = tab.col(0), S = tab.col(4), E = tab.col(5);

  addPlot
  (
    *results, executionPath(), "chartParallelEfficiency",
    "Number of processors", "Speed-up",
    {
      PlotCurve( npv, npv, "ideal", "w l lt 2 lc 0 t 'ideal speed-up'" ),
      PlotCurve( npv, S, "speedup", "w lp lt 1 lc 1 lw 2 pt 7 t 'speed-up'" ),
      PlotCurve( npv, E, "efficiency", "axes x1y2 w lp lt 1 lc 2 lw 2 pt 5 t 'efficiency'" )
    },
    "Parallel speed-up and efficiency",
    "set key top left; set y2tics; set y2label 'Efficiency / \\%'; set y2range [0:*]; set yrange [0:*]"
  );

  return results;
}




ResultSetPtr ParallelEfficiency::operator()(ProgressDisplayer& progress)
{
  CurrentExceptionContext ex("running parallel efficiency analysis");

  path dir = executionPath();

  OFEnvironment ofe = OFEs::get(p().run.OFEname);
  ofe.setExecutionMachine(p().run.machine);

  const auto& nps = sp().nps_;
  auto prg = progress.forkNewAction(2+nps.size(), "parallel efficiency");

  calcDerivedInputData(progress);

  OpenFOAMCase meshCase(ofe);
  prg->message("Creating mesh");
  if (!p().run.evaluateonly)
  {
    if (!meshCase.meshPresentOnDisk(dir))
    {
      createMesh(meshCase, progress);
    }
    else
    {
      insight::Warning("Mesh is already present in %s, skipping mesh creation.",
                       dir.string().c_str());
    }
  }
  nCellsActual_ = countMeshCells(meshCase, dir);
  progress.logMessage(str(format("Number of cells in mesh: %d") % nCellsActual_));
  ++*prg;

  if (!p().run.evaluateonly)
  {
    std::string machine = p().run.machine;
    if (machine.empty() || machine=="localhost")
    {
      // best effort: record hardware information
      std::string cmd = "LC_ALL=C lscpu > \""+(dir/"lscpu.txt").string()+"\" 2>/dev/null";
      if (std::system(cmd.c_str())!=0)
        remove(dir/"lscpu.txt");
    }
  }

  timings_.clear();
  for (int n: nps)
  {
    prg->message(str(format("Solver run with %d processors") % n));
    path rd = runDirectory(n);
    if (exists(timingFile(rd)))
    {
      progress.logMessage(str(format("Reusing timing data from %s") % timingFile(rd).string()));
      timings_.push_back(RunTiming::read(timingFile(rd)));
    }
    else if (p().run.evaluateonly)
    {
      throw insight::Exception(
          "Evaluation only was requested but there is no timing data for the run with %d processors!", n);
    }
    else
    {
      timings_.push_back(executeRun(ofe, n, progress));
    }
    ++*prg;
  }

  prg->message("Evaluating results");
  auto results = evaluateResults(meshCase, progress);
  ++*prg;

  return results;
}




} // namespace insight
