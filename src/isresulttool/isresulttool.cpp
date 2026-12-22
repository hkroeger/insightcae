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

#include <boost/concept_check.hpp>

#include "base/linearalgebra.h"
#include "base/analysis.h"
#include "base/tools.h"
#include "base/analysislibrary.h"
#include "base/resultset.h"
#include "base/resultsetcomparison.h"
#include "base/resultelements/chart.h"
#include "base/resultelements/scalarresult.h"
#include "base/table.h"
#include "insightcaeapplication.h"

#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include "rapidxml/rapidxml.hpp"
#include "rapidxml/rapidxml_print.hpp"
#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/variables_map.hpp>
#include "boost/format.hpp"
#include "base/cppextensions.h"

#include <QMainWindow>

#include "resultviewwindow.h"

#include <QtCharts>
#include "base/exceptionhandling.h"

using namespace std;
using namespace insight;
using namespace boost;

void listContents(const ResultElementCollection& el, const std::string indent="")
{
  for (const auto& rel: static_cast<const ResultElement&>(el))
  {
    if (const auto* sub = dynamic_cast<const ResultElementCollection*>(&rel))
    {
      cout<<indent<<rel.name()<<"/"<<endl;
      listContents(*sub, indent+"\t");
    }
    else {
      cout<<indent<<rel.name()<<" ("<<rel.type()<<")"<<endl;
      if (const auto* chart = dynamic_cast<const Chart*>(&rel))
      {
          auto* cd=chart->chartData();
          for (const auto& d: cd->plc_)
          {
              cout<<indent<<" - "<<d.plaintextlabel_<<std::endl;
          }
      }
    }
  }
};



const std::vector<unsigned int> colorTable = {
  0xe6194b,
  0x3cb44b,
  0xffe119,
  0x0082c8,
  0xf58231,
  0x911eb4,
  0x46f0f0,
  0xf032e6,
  0xd2f53c,
  0xfabebe,
  0x008080,
  0xe6beff,
  0xaa6e28,
  0xfffac8,
  0x800000,
  0xaaffc3,
  0x808000,
  0xffd8b1,
  0x000080,
  0x808080,
  0xffffff,
  0x000000
};



QColor colorValue(int crvIndex)
{
  auto cv=colorTable[ crvIndex%colorTable.size() ];
  return QColor( (cv&0xff0000)>>16, (cv&0xff00)>>8, cv&0xff );
}




void plotCurves(
    const QString& xlabel,
    const QString& ylabel,
    const std::map<QString, PlotCurve>& curves)
{
  auto chartData = new QChart;
  chartData->legend()->setVisible(true);
  chartData->legend()->setAlignment(Qt::AlignBottom);

  size_t i=0;
  for ( const auto& theCurve: curves )
  {
    auto *series = new QLineSeries();

    series->setName(theCurve.first);

    series->setPen(QPen(QBrush(colorValue(i)), 2));
    for (arma::uword j=0; j<theCurve.second.xy().n_rows; j++)
    {
      series->append(
            theCurve.second.xy()(j,0),
            theCurve.second.xy()(j,1) );
    }
    chartData->addSeries(series);

    ++i;
  }

  chartData->createDefaultAxes();
  chartData->axes(Qt::Horizontal)[0]->setTitleText(xlabel);
  chartData->axes(Qt::Vertical)[0]->setTitleText(ylabel);

  auto* mw = new QMainWindow;
  auto chartView = new QChartView(chartData);
  chartView->setRenderHint(QPainter::Antialiasing);
  mw->setCentralWidget(chartView);
  mw->resize(800, 600);
  mw->show();
}




void addCurveToPlot(ResultSet& results, const std::string& args)
{
    std::vector<std::string> p;
    boost::split(p, args, boost::is_any_of(":"));

    insight::assertion(p.size()>=5,
                       "not enough parameters for add curve command");
    insight::assertion(p.size()<=7,
                       "too many parameters for add curve command");

    auto path=p[0];
    auto file=p[1];
    auto label=p[2];
    auto xcol=toNumber<int>(p[3]);
    auto ycol=toNumber<int>(p[4]);
    int idx=0;
    std::string style="w p";
    if (p.size()>=6)
    {
        idx=toNumber<int>(p[5]);
    }
    if (p.size()>=7)
    {
        style=p[6];
    }

    auto& chart = results.get<Chart>(path);

    insight::assertion(
                boost::filesystem::exists(file),
                "The specified chart data file "+file+" does not exist!" );

    std::vector<insight::Table> ds;
    {
        std::ifstream f(file);
        insight::Table(f).splitIntoDataSets( std::back_inserter(ds) );
    }

    insight::assertion(
                ds.size()>idx,
                str(format("the dataset index %d is outside the number of datasets in the specified chart data file (contains %d datasets)")
                    % idx % ds.size())
                );

    arma::mat xy = ds[idx].xy(xcol, ycol);

    chart.addCurve(PlotCurve(xy, label, style+" t '"+label+"'"));
}



double comparePlotCurves(
        const ResultSet& results,
        const std::string& chartPath,
        const std::string& curveA,
        const std::string& curveB )
{
    double Q=0;

    auto& c = results.get<Chart>(chartPath);
    auto& cA = c.plotCurve(curveA).xy_;
    Interpolator cB(c.plotCurve(curveB).xy_, true);
    for (arma::uword i = 0; i<cA.n_rows; ++i)
    {
        arma::mat r = cA.row(i);
        double x=r(0);
        double y=r(1);
        Q += pow( y - cB.y(x), 2);
    }
    return Q;
}




int main(int argc, char *argv[])
{
//    MyQApplication myqapp;
    QScopedPointer<QCoreApplication> app;

    auto initializeQApp = [&]()
    {
        app.reset(new InsightCAEApplication(argc, argv, "isResultTool"));
    };

    insight::UnhandledExceptionHandling ueh;
    insight::GSLExceptionHandling gsl_errtreatment;

    using namespace rapidxml;
    namespace po = boost::program_options;

    typedef std::vector<string> StringList;

    // Declare the supported options.
    po::options_description desc("Allowed options");
    desc.add_options()
        ("help,h", "produce help message")
        ("analysis,a", po::value< string >(), "analysis type name. Default is none. If not specified, the input parameter set will not be loaded.")
        ("libs", po::value< StringList >(),"Additional libraries with analysis modules to load")
        ("list,l", "List contents of result file")
        ("add-curve", po::value< StringList >(),
                      "Add curve to a plot (e.g. reference data). Will be applied to every result set that is loaded."
                      "Specify (spearated by colons): "
                      "the path to the plot in the result set, "
                      "the file path to the text file containing the curve data to add, "
                      "the label of the added curve, "
                      "the x- and y-column in the data file (1 = first col), "
                      "optionally the dataset index (0 = first dataset) and "
                      "the plot style in gnuplot notation (e.g. 'with lines'; defaults to 'with points'; the 'title' statement is appended automatically).")
        ("saveAs", po::value< string >(),
                      "Save result set to specified file. Will be applied to every loaded set, so make only sense, if a single result set is loaded.")
        ("display,d", "Display each result file in a separate window. "
                      "Without this option, several result files are shown together in a comparison window.")
        ("input-file,f", po::value< StringList >(),"Specifies input file(s).")
        ("compareplot", po::value< string >(), "Compare plots. Specify path to plot. Append name of the curve with ':'.")
        ("compareplotpoints", po::value< string >(),
          "Compare points in plots. Specify path to plot. "
          "Append name of the curve with ':' and finally the plot X value in round brackets."
          "Optionally, append the name of a scalar result or parameter to be used as a x coordinate. "
          "Multiple scalars may be plotted together: give list, separated by comma (without spaces). " )
        ("comparescalar", po::value< string >(),
          "Compare scalar values. Specify path of scalar in result archive. "
          "Multiple scalars may be plotted together: give list, separated by comma (without spaces). "
          "Put optional scale factor after variable name, separated by colon." )
        ("compareplotcurves", po::value< StringList >(),
          "Sum the squared distances of all points in curve A to the Y value at the same X of curve B. "
          "The distance measures of all subsequent \"compareplotcurve\" repetitions are summed. "
          "Specify, separated by colons:"
          " the result set id,"
          " the path to the plot,"
          " the label of curve A and"
          " the label of curve B" )
        ("compareplotcurveoutput", po::value< string >(),
          "Output file for cumulated plot curve comparison. '-' for stdout.")
        ("sort,s", "sort entries in comparison")
        ("compose", po::value< string >(),
                    "Create new result set. "
                    "Specify, separated by colons: "
                    " a) output file path (format will be selected by extension), "
                    " b) new names, index and paths of result elements to "
                    "copy from loaded dataset, separated by comma. "
                    "(e.g. 0/ for the first result set)." )
        ("title", po::value< string >(), "Set title of composed report. Ignored, if --compose is not specified.")
        ("render", "Render into PDF")
        ("renderchart", po::value<StringList>(), "Render chart into bitmap file. Specify either path or regular expression.")
    ;

    po::positional_options_description p;
    p.add("input-file", -1);

    po::variables_map vm;
    try
    {
        po::store(po::command_line_parser(argc, argv).
                  options(desc).positional(p).run(), vm);
        po::notify(vm);
    }
    catch (...)
    {
        cout << "Error in command line!" << endl << desc << endl;
        exit(-1);
    }

    if (vm.count("help"))
    {
        cout << desc << endl;
        exit(-1);
    }

    bool someActionDone=false;
    try
    {

        if (vm.count("libs"))
        {
            StringList libs=vm["libs"].as<StringList>();
            for (const string& l: libs)
            {
                if (!boost::filesystem::exists(l))
                {
                    std::cerr << std::endl
                              << "Error: library file does not exist: "<<l
                              <<std::endl<<std::endl;
                    exit(-1);
                }
                AnalysisLibraryLoader::analysisLibraries().addLibrary(l);
            }
        }



        std::vector<string> fns;
        if (vm.count("input-file"))
            fns=vm["input-file"].as<StringList>();
        std::vector<std::unique_ptr<ResultSet> > results;

        std::unique_ptr<ParameterSet> deflPtr;
        if (vm.count("analysis"))
        {
          deflPtr =
                Analysis::defaultParameters()(
                    vm["analysis"].as<std::string>() );
        }


        // load results
        for (std::string fn: fns)
        {
          boost::filesystem::path inpath(fn);

          insight::assertion( boost::filesystem::exists(inpath),
                              "input file "+inpath.string()+" does not exist!" );

          {
              cout<<"Reading results file "<<inpath<<"..."<<flush;
              auto result=ResultSet::createFromFile(
                  boost::filesystem::path(fn),
                  std::move(deflPtr) );

              results.push_back( std::move(result) );
              cout<<"done."<<endl;
          }
          auto result=results.back().get();

          if (vm.count("list"))
          {
            someActionDone=true;
            cout<<std::string(80, '=')<<endl<<endl;
            cout<<"Result file: "<<inpath<<endl<<endl;
            listContents(*result);
            cout<<endl<<std::string(80, '=')<<endl<<endl;
          }

          if (vm.count("add-curve"))
          {
              auto acs=vm["add-curve"].as<StringList>();
              for (const auto& ac: acs)
              {
                  addCurveToPlot(*result, ac);
              }
          }

          if (vm.count("render"))
          {
              someActionDone=true;
              boost::filesystem::path outpath =
                      inpath.parent_path() / (inpath.filename().stem().string()+".pdf");
              result->generatePDF( outpath );
          }

          if (vm.count("renderchart"))
          {
              someActionDone=true;
              auto selcharts = vm["renderchart"].as<StringList>();
              auto chartpaths = result->contentsOfType<Chart>(true);
//              for(const auto& cl: chartpaths)
//                  std::cout<<cl<<std::endl;
              for( const auto& sc: selcharts)
              {
                  boost::regex re(sc);
                  for (const auto& cp: chartpaths)
                  {
                      if (boost::regex_match(cp, re))
                      {
                          const auto& chart = result->get<Chart>(cp);
                          boost::filesystem::path outFile =
                                  inpath.filename().stem().string()+"_"+
                                  boost::replace_all_copy(cp, "/", "_")+".png";
                          chart.generatePlotImage(outFile);
                      }
                  }
              }
          }

          if (vm.count("saveAs"))
          {
              someActionDone=true;
              result->saveAs( vm["saveAs"].as<std::string>() );
          }
        }

        if (vm.count("compareplotcurves"))
        {
            someActionDone=true;

            double cumulatedDistance = 0;

            auto cpcs = vm["compareplotcurves"].as<StringList>();
            for (const auto& cpc: cpcs)
            {
                std::vector<std::string> cargs;
                boost::split(cargs, cpc, boost::is_any_of(":"));

                insight::assertion(
                            cargs.size()==4,
                            "insufficient number of arguments to compareplotcurves: \""+cpc+"\"" );

                auto idx = toNumber<int>(cargs[0]);
                insight::assertion(
                            idx<results.size(),
                            "index of result set out of range: \""+cargs[0]+"\"" );

                cumulatedDistance += comparePlotCurves(*results[idx], cargs[1], cargs[2], cargs[3]);
            }

            std::unique_ptr<std::ostream> osPtr;
            std::ostream* os = &std::cout;
            if (vm.count("compareplotcurveoutput"))
            {
                osPtr=std::make_unique<std::ofstream>(
                            vm["compareplotcurveoutput"].as<std::string>()
                        );
                os=osPtr.get();
            }
            (*os) << cumulatedDistance << " Q" << std::endl;
        }

        if (vm.count("compose"))
        {
            someActionDone=true;

            auto arglist=vm["compose"].as<std::string>();
            std::vector<std::string> cargs;
            boost::split(cargs, arglist, boost::is_any_of(":"));

            insight::assertion(
                        cargs.size()>=2,
                        "insufficient number of arguments to compose: \""+arglist+"\"" );

            std::string title="Composed Result";
            if (vm.count("title"))
            {
                title=vm["title"].as<std::string>();
            }
            auto r = std::make_shared<ResultSet>(nullptr, title, "");
            hierarchicalData::Ordering o;

            auto i=cargs.begin();
            i+=1;
            for (; i!=cargs.end(); ++i)
            {
                std::vector<std::string> ccargs;
                boost::split(ccargs, *i, boost::is_any_of(","));
                insight::assertion(
                            ccargs.size()==3,
                            "expected tiple (index,result element path,target name), got \""
                            +(*i)+"\"" );

                auto idx = toNumber<int>(ccargs[0]);
                insight::assertion(
                            idx<results.size(),
                            "index of result set out of range: \""+ccargs[0]+"\"" );
                auto path = ccargs[1];

                auto& rr = results[idx]->get<ResultElement>(path);
                r->insert(
                     ccargs[2],
                     rr.cloneAs<ResultElement>()
                     ).setOrder(o.next());
            }

            r->saveAs(cargs[0]);
        }


        if (vm.count("comparescalar"))
        {
          initializeQApp();
          someActionDone=true;

          std::vector<string> varnames;
          boost::split(varnames, vm["comparescalar"].as<string>(), boost::is_any_of(","));
          if (varnames.size()<1)
            throw insight::Exception("At least one variable name has to be specified for comparison!");

          // store scale factors, default to 1
          std::vector<double> sfs;
          for (size_t i=0; i< varnames.size(); i++)
          {
            std::vector<string> ns;
            boost::split(ns, varnames[i], boost::is_any_of(":"));
            if (ns.size()==1)
              sfs.push_back(1.0);
            else if (ns.size()==2)
            {
              varnames[i]=ns[0];
              sfs.push_back(toNumber<double>(ns[1]));
            }
            else
              throw insight::Exception("Invalid syntax: "+vm["comparescalar"].as<string>());
          }

          // sort files by value of first scalar
          typedef std::pair<string,std::vector<double> > NameAndValues;
          std::vector<NameAndValues > sorted_vals;
          for (size_t i=0; i<results.size(); i++)
          {
            std::vector<double> vals;
            for (size_t j=0; j<varnames.size(); j++)
            {
              vals.push_back(results[i]->getScalar(varnames[j])*sfs[j]);
            }
            sorted_vals.push_back(NameAndValues(fns[i], vals));
          }

          if (vm.count("sorted"))
          {
            sort(sorted_vals.begin(), sorted_vals.end(),
                [](const NameAndValues& v1, const NameAndValues& v2)
                {
                  return v1.second[0]<v2.second[0];
                }
            );
          }

          // output
          for (const auto& v: sorted_vals)
          {
            cout<<v.first<<":\t";
            for (size_t i=0; i<varnames.size(); i++)
             cout <<"\t"<<varnames[i]<<" = "<<v.second[i]/sfs[i];
            cout<<endl;
          }


          auto *mw = new QMainWindow();
          auto chartData = new QChart;
          auto chart=new QChartView;
          chart->setChart(chartData);
          mw->setCentralWidget(chart);


          QStringList categories;
          QBarSeries *series = new QBarSeries();
          for ( size_t i = 0; i < varnames.size(); i++ )
          {
            QString label;
            if ( fabs(sfs[i]-1.0)>1e-10) label+=QString("%1 x ").arg(sfs[i]);
            label+=QString::fromStdString(varnames[i]);
            auto bs = new QBarSet(label);

            //bs->setColor( QColor( rand()%255, rand()%255, rand()%255 ) );
            bs->setColor(colorValue(i));
            for (const auto& v: sorted_vals) // through all files
            {
              bs->append( v.second[i] );
              categories.append(QString::fromStdString(v.first));
            }
            series->append(bs);
          }
          chartData->addSeries(series);

          QBarCategoryAxis *axisX = new QBarCategoryAxis();
          axisX->append(categories);
          chartData->addAxis(axisX, Qt::AlignBottom);
          series->attachAxis(axisX);

          QValueAxis *axisY = new QValueAxis();
          QString ylabel;
          for (size_t i=0; i<varnames.size(); i++)
          {
            if (i>0) ylabel+="<br>";
            if ( fabs(sfs[i]-1.0)>1e-10) ylabel+=QString("%1 x ").arg(sfs[i]);
            ylabel+=QString::fromStdString(varnames[i]);
          }
          axisY->setTitleText(ylabel);
          chartData->addAxis(axisY, Qt::AlignLeft);
          series->attachAxis(axisY);

          chartData->legend()->setVisible(true);
          chartData->legend()->setAlignment(Qt::AlignBottom);

          mw->show();
        }

        if (vm.count("compareplot"))
        {
          initializeQApp();

          someActionDone=true;
          std::vector<string> chartAndCurveNames;
          boost::split(chartAndCurveNames, vm["compareplot"].as<string>(), boost::is_any_of(","));
          if (chartAndCurveNames.size()<1)
            throw insight::Exception("At least one variable name has to be specified for comparison!");


          for (size_t j=0; j<chartAndCurveNames.size(); j++)
          {

            std::map<QString,PlotCurve> curves;
            QString xlabel, ylabel;
            for (size_t i=0; i<results.size(); i++)
            {
              std::vector<string> chart_curve;
              boost::split(chart_curve, chartAndCurveNames[j], boost::is_any_of(":"));
              insight::assertion( chart_curve.size()==2,
                                  "a curve name must be specified after each chart name, separated by colon" );

              const auto& chart = results[i]->get<Chart>(chart_curve[0]);

              auto crv = std::find_if( chart.chartData()->plc_.begin(), chart.chartData()->plc_.end(),
                                       [&](const PlotCurve& pc) { return pc.plaintextlabel()==chart_curve[1]; } );
              insight::assertion( crv!=chart.chartData()->plc_.end(),
                                  "no curve of name "+chart_curve[1]+" found in chart "+chart_curve[0]+"!" );

              curves[QString::fromStdString(fns[i])] = *crv;

              if (xlabel.isEmpty())
                xlabel=QString::fromStdString(chart.chartData()->xlabel_);
              if (ylabel.isEmpty())
                ylabel=QString::fromStdString(chart.chartData()->ylabel_);
            }

            plotCurves(xlabel, ylabel, curves);
          }
        }


        if (vm.count("compareplotpoints"))
        {
          initializeQApp();
          someActionDone=true;

          std::vector<string> chartAndCurveNames;
          boost::split(chartAndCurveNames, vm["compareplotpoints"].as<string>(), boost::is_any_of(","));
          if (chartAndCurveNames.size()<1)
            throw insight::Exception("At least one variable name has to be specified for comparison!");

          std::map<QString,PlotCurve> curves;

          for (size_t j=0; j<chartAndCurveNames.size(); j++)
          {
            std::vector<string> chart_curve;
            boost::split(chart_curve, chartAndCurveNames[j], boost::is_any_of(":"));
            insight::assertion( (chart_curve.size()==2)||(chart_curve.size()==3),
                                "a curve name must be specified after each chart name, separated by colon. Optionally, the name of a scalar parameter for the x value may be appended after another colon." );

            boost::regex crv_x("(.*)\\((.*)\\)");
            boost::smatch m;
            if (!boost::regex_search(chart_curve[1], m, crv_x))
            {
              throw insight::Exception("Expected curve name and x coordinate in the form \"<curveName>(<x-value>)\", got "+chart_curve[1]);
            }
            std::string chartName=chart_curve[0], curveName=m[1];
            double xeval = insight::toNumber<double>(m[2]);

            QString ylabel, xlabel = "Result set index";
            std::vector<double> x, y;
            if (chart_curve.size()==3)
            {
              xlabel=QString::fromStdString(chart_curve[2]);
            }
            for (size_t i=0; i<results.size(); i++)
            {

              const auto& chart = results[i]->get<Chart>(chartName);

              auto crv = std::find_if( chart.chartData()->plc_.begin(), chart.chartData()->plc_.end(),
                                       [&](const PlotCurve& pc) { return pc.plaintextlabel()==curveName; } );

              insight::assertion( crv!=chart.chartData()->plc_.end(),
                                  "no curve of name "+curveName+" found in chart "+chartName+"!" );

              if (chart_curve.size()==3)
              {
                std::string xparamname=chart_curve[2];
                try
                {
                  const auto& sr = results[i]->get<ScalarResult>(xparamname);
                  x.push_back(sr());
                }
                catch (const std::exception& e)
                {
                  try
                  {
                    // try parameters
                    auto sp = results[i]->parameters().getDouble(xparamname);
                    x.push_back(sp);
                  }
                  catch (const std::exception& e)
                  {
                    throw insight::Exception(fns[i]+": The desired x value source "+xparamname+" has neither been found in the result set nor in the parameter set");
                  }
                }
              }
              else
              {
                x.push_back(i);
              }
              y.push_back(insight::Interpolator(crv->xy())(xeval)(0));

              if (ylabel.isEmpty())
                ylabel=QString::fromStdString(chart.chartData()->ylabel_);
            }
            curves[QString::fromStdString(chartName)]=
                PlotCurve(x, y, str(format("curve_%d")%j) );

            plotCurves(xlabel, ylabel, curves);
          }

        }


        if (results.size()>1 && !vm.count("display") && !someActionDone)
        {
          initializeQApp();

          std::vector<std::string> fnl(fns.begin(), fns.end());
          QStringList labels;
          for (const auto& l: insight::distinguishingLabels(fnl))
            labels << QString::fromStdString(l);

          auto w=new ComparisonViewWindow();
          w->loadResults(std::move(results), labels);
          w->show();
        }
        else if (vm.count("display") || !someActionDone)
        {
          initializeQApp();

          if (results.size()>0)
          {
              for (size_t i=0; i<results.size(); i++)
              {
                auto& cr=results[i];
                auto w=new ResultViewWindow();
                w->loadResults(std::move(cr));
                w->setWindowTitle(w->windowTitle()+" - "+QString::fromStdString(fns[i]));
                w->show();
              }
          }
          else
          {
              auto w=new ResultViewWindow();
              w->show();
          }
        }


        if (!app.isNull())
            return app->exec();

    }




    catch (...)
    {
        insight::printCurrentException();
        return -1;
    }

    return 0;
}
