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

#include "parallelefficiencystudy.h"

#include "base/factory.h"
#include "base/parameters/doublerangeparameter.h"
#include "base/resultelements/chart.h"
#include "base/resultelements/tabularresult.h"

#include "base/boost_include.h"

#include <limits>


using namespace std;
using namespace boost;


namespace insight
{




RangeParameterList rpl_ParallelEfficiencyStudy = { "benchmark/nCells" };




defineType(ParallelEfficiencyStudy);
Analysis::Add<ParallelEfficiencyStudy> addParallelEfficiencyStudy;




ParallelEfficiencyStudy::ParallelEfficiencyStudy(
    const std::shared_ptr<supplementedInputDataBase>& sp )
  : Base(sp, true) // the mesh differs between the variants: remesh each one
{}




std::unique_ptr<ParameterSet> ParallelEfficiencyStudy::defaultParameters()
{
  auto dp = Base::defaultParameters();

  dp->get<DoubleRangeParameter>("benchmark/nCells")
      .resetValues({ 1e5, 3e5, 1e6 });

  // concurrent variants would distort the time measurement
  dp->setInt("run/numthread", 1);

  return dp;
}




ResultSetPtr ParallelEfficiencyStudy::operator()(ProgressDisplayer& displayer)
{
  auto& ps = this->parameters();
  if (ps.getInt("run/numthread") != 1)
  {
    insight::Warning(
        "The variants of the parallel efficiency study have to be executed one after another.\n"
        "The parameter run/numthread is reset from %d to 1.",
        ps.getInt("run/numthread") );
    ps.setInt("run/numthread", 1);
  }

  return Base::operator()(displayer);
}




void ParallelEfficiencyStudy::evaluateCombinedResults(ResultSet& results)
{
  struct Variant
  {
    double nCells;
    arma::mat tab; // columns: np, cells/proc, t_step, t_total, S, E, pressure iterations per step, E per pressure iteration
  };

  std::vector<Variant> variants;
  for (const AnalysisInstance& ai: this->queue_.processed())
  {
    if (ai.exception || !ai.results) continue;

    variants.push_back({
        ai.results->getScalar("nCells"),
        ai.results->get<TabularResult>("tableParallelEfficiency").toMat()
    });
  }

  if (variants.empty())
    return;

  std::sort(variants.begin(), variants.end(),
            [](const Variant& a, const Variant& b) { return a.nCells < b.nCells; } );

  // all processor counts present in any variant
  std::set<int> allNps;
  for (const auto& v: variants)
  {
    for (arma::uword r=0; r<v.tab.n_rows; ++r)
      allNps.insert(int(v.tab(r,0)));
  }

  // == table: one row per mesh size, efficiency per processor count
  {
    TabularResult::Headings heads { "Cells", "Serial time per step [s]" };
    for (int n: allNps)
      heads.push_back(str(format("E (%d proc.) [%%]") % n));
    for (int n: allNps)
      heads.push_back(str(format("E* (%d proc.) [%%]") % n));

    arma::mat tab = arma::zeros(variants.size(), heads.size());
    for (std::size_t i=0; i<variants.size(); ++i)
    {
      const auto& v=variants[i];
      tab(i,0) = v.nCells;
      tab(i,1) = std::numeric_limits<double>::quiet_NaN();

      int j=2;
      for (int col: {5, 7})
      {
        for (int n: allNps)
        {
          tab(i,j) = std::numeric_limits<double>::quiet_NaN();
          for (arma::uword r=0; r<v.tab.n_rows; ++r)
          {
            if (int(v.tab(r,0))==n)
            {
              if (col < int(v.tab.n_cols)) tab(i,j) = v.tab(r,col);
              if (n==1) tab(i,1) = v.tab(r,2);
            }
          }
          ++j;
        }
      }
    }

    results.insert("tableEfficiencyVsCellCount",
        std::make_unique<TabularResult>(
            heads, tab,
            "Parallel efficiency vs. cell count",
            "Parallel efficiency $E_n=t_1/(n\\,t_n)$ of each mesh size for each processor count."
            " $E^*_n$ is the efficiency per linear solver iteration of the pressure equation.",
            "" ));
  }

  // == charts
  PlotCurveList cE, cS, cEcpp, cIt;
  int maxNp = *allNps.rbegin();
  cS.push_back(PlotCurve(
      arma::mat({1., double(maxNp)}).t(), arma::mat({1., double(maxNp)}).t(),
      "ideal", "w l lt 2 lc 0 t 'ideal'" ));

  for (std::size_t i=0; i<variants.size(); ++i)
  {
    const auto& v=variants[i];
    std::string title = str(format("%g cells") % v.nCells);
    std::string style = str(format("w lp lt 1 lc %d lw 2 pt 7 t '%s'") % (i+1) % title);
    std::string id = str(format("N%d") % i);

    cE.push_back(PlotCurve(v.tab.col(0), v.tab.col(5), "E_"+id, style));
    cS.push_back(PlotCurve(v.tab.col(0), v.tab.col(4), "S_"+id, style));
    cEcpp.push_back(PlotCurve(v.tab.col(1), v.tab.col(5), "Ecpp_"+id, style));
    if (v.tab.n_cols > 6)
      cIt.push_back(PlotCurve(v.tab.col(0), v.tab.col(6), "it_"+id, style));
  }

  addPlot(
      results, executionPath(), "chartEfficiencyVsNp",
      "Number of processors", "Efficiency / \\%",
      cE,
      "Parallel efficiency vs. number of processors for each mesh size",
      "set key bottom left; set yrange [0:*]" );

  addPlot(
      results, executionPath(), "chartSpeedupVsNp",
      "Number of processors", "Speed-up",
      cS,
      "Parallel speed-up vs. number of processors for each mesh size",
      "set key top left; set yrange [0:*]" );

  addPlot(
      results, executionPath(), "chartEfficiencyVsCellsPerProcessor",
      "Cells per processor", "Efficiency / \\%",
      cEcpp,
      "Parallel efficiency vs. number of cells per processor",
      "set key bottom right; set logscale x; set yrange [0:*]" );

  if (!cIt.empty())
  {
    addPlot(
        results, executionPath(), "chartPressureIterationsVsNp",
        "Number of processors", "Pressure iterations per step",
        cIt,
        "Linear solver iterations of the pressure equation per step vs. number of processors",
        "set key top left; set yrange [0:*]" );
  }
}




}
