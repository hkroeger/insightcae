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

/**
 * Evaluation of the output of OpenFOAM function objects, for which
 * InsightCAE provides a wrapper case element.
 *
 * The evaluators work only with the function object's configuration
 * dictionary (i.e. its entry in system/controlDict) and the files
 * in the case directory. Thus they can be applied to any existing case.
 */

#include "openfoam/caseelements/analysiscaseelements.h"
#include "openfoam/caseelements/basic/wallheatflux.h"
#include "openfoam/caseelements/evaluation/zonebalance.h"
#include "openfoam/caseelements/evaluation/readpostprocessingfiles.h"

#include "openfoam/openfoamcase.h"
#include "openfoam/oftimedirectories.h"
#include "base/latextools.h"
#include "base/linearalgebra.h"
#include "base/resultelements/chart.h"
#include "base/resultelements/comment.h"
#include "base/resultelements/scalarresult.h"
#include "base/resultelements/tabularresult.h"

#include <boost/algorithm/string.hpp>
#include <boost/format.hpp>

using namespace std;
using namespace boost;

namespace insight
{




std::map<std::string, functionObject::OutputEvaluatorInfo>&
functionObject::outputEvaluators()
{
    static std::map<std::string, OutputEvaluatorInfo> evaluators;
    return evaluators;
}




const functionObject::OutputEvaluatorInfo*
functionObject::findOutputEvaluator(const std::string& OFTypeName)
{
    auto& oe = outputEvaluators();
    auto i = oe.find(OFTypeName);
    if (i==oe.end())
        return nullptr;
    return &i->second;
}




functionObject::AddOutputEvaluator::AddOutputEvaluator(
    const std::vector<std::string>& OFTypeNames,
    const std::string& wrapperTypeName,
    OutputEvaluator evaluator )
{
    for (const auto& tn: OFTypeNames)
    {
        outputEvaluators()[tn] = { wrapperTypeName, evaluator };
    }
}




void functionObject::evaluateOutput(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& location,
    ResultElementCollection& results,
    const std::string& foName,
    const OFDictData::dict& foDict,
    const std::string& shortDescription )
{
    auto typeName = foDict.getString("type");
    CurrentExceptionContext ex(
        "evaluating output of function object %s (type %s) in case %s",
        foName.c_str(), typeName.c_str(), location.c_str() );

    auto *e = findOutputEvaluator(typeName);
    if (!e)
        throw insight::Exception(
            "There is no evaluation available for function objects of type %s!",
            typeName.c_str() );

    e->evaluate(cm, location, results, foName, foDict, shortDescription);
}




namespace
{




/**
 * remove enclosing quotes from a string value of a dictionary
 */
std::string unquote(const std::string& s)
{
    return boost::trim_copy_if(s, boost::is_any_of("\""));
}




/**
 * name of the mesh region from FO dict
 * empty for the default region
 */
std::string regionName(const OFDictData::dict& foDict)
{
    auto i = foDict.find("region");
    if (i!=foDict.end())
    {
        if (auto *r = boost::get<std::string>(&i->second))
        {
            auto rn = unquote(*r);
            if (rn!="region0") return rn;
        }
    }
    return std::string();
}




std::vector<std::string> stringList(
    const OFDictData::dict& foDict, const std::string& key )
{
    std::vector<std::string> result;
    auto i = foDict.find(key);
    if (i!=foDict.end())
    {
        if (auto *l = boost::get<OFDictData::list>(&i->second))
        {
            for (const auto& e: *l)
            {
                if (auto *s = boost::get<std::string>(&e))
                    result.push_back(unquote(*s));
            }
        }
        else if (auto *s = boost::get<std::string>(&i->second))
        {
            result.push_back(unquote(*s)); // e.g. single patch name
        }
    }
    return result;
}




/**
 * convert a label into a string, which can be used as a result element name
 */
std::string elementName(const std::string& label)
{
    std::string r;
    for (char c: label)
    {
        r += ( std::isalnum(static_cast<unsigned char>(c)) ? c : '_' );
    }
    return r;
}




std::vector<std::string> componentNames(arma::uword n)
{
    switch (n)
    {
    case 1: return { "" };
    case 3: return { "x", "y", "z" };
    case 6: return { "xx", "xy", "xz", "yy", "yz", "zz" };
    case 9: return { "xx", "xy", "xz", "yx", "yy", "yz", "zx", "zy", "zz" };
    }
    std::vector<std::string> r;
    for (arma::uword i=0; i<n; ++i) r.push_back(lexical_cast<std::string>(i));
    return r;
}




/**
 * A column of a postProcessing table. Vector and tensor values
 * (written in parentheses) occupy several numerical columns.
 */
struct ColumnGroup
{
    std::string label;
    arma::uword firstCol, nCols;

    std::string componentLabel(arma::uword k) const
    {
        if (nCols==1) return label;
        return label+"_"+componentNames(nCols)[k];
    }
};

typedef std::vector<ColumnGroup> ColumnGroups;




/**
 * Directory, which contains the time directories with output of the FO.
 * Same logic as in readAndCombineGroupedTabularFiles.
 */
boost::filesystem::path outputDirectory(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& location,
    const std::string& foName,
    const std::string& regionName )
{
    if ( cm.OFversion() <170 )
    {
        return boost::filesystem::absolute(location) / foName;
    }
    else
    {
        auto fp = boost::filesystem::absolute(location) / "postProcessing";
        if (!regionName.empty()) fp = fp / regionName;
        return fp / foName;
    }
}




/**
 * split a data line of a postProcessing table into the
 * number of numerical values of each entry
 * "0.1 (1 2 3) 4" => [1, 3, 1]
 */
std::vector<std::pair<std::string,arma::uword> >
splitDataLine(const std::string& line)
{
    std::vector<std::pair<std::string,arma::uword> > tokens;
    std::istringstream is(line);
    std::string w;
    std::string cur;
    arma::uword n=0;
    int depth=0;
    while (is>>w)
    {
        std::string wo=w;
        // count parentheses
        for (char c: w)
        {
            if (c=='(') depth++;
            else if (c==')') depth--;
        }
        boost::erase_all(w, "(");
        boost::erase_all(w, ")");
        if (!w.empty()) n++;
        cur += (cur.empty()?"":" ")+wo;
        if (depth<=0)
        {
            tokens.push_back({cur, n});
            cur.clear(); n=0; depth=0;
        }
    }
    return tokens;
}




/**
 * determine the column layout of the newest output file
 * from its header and its first data line
 *
 * @param nDataCols the number of columns of the data read by readAndCombineGroupedTabularFiles
 *  (without group column). If the detected layout does not match, generic labels are returned.
 */
ColumnGroups tabularColumnGroups(
    const boost::filesystem::path& outputDir,
    const std::string& fileName,
    int groupByColumn,
    arma::uword nDataCols )
{
    ColumnGroups cg;

    try
    {
        auto tdl = listTimeDirectories(outputDir);
        if (tdl.size()>0)
        {
            auto newest = newestOutputFile(tdl.rbegin()->second / fileName);
            if (newest)
            {
                std::ifstream f(newest->second.string());
                std::string line;
                std::vector<std::string> header;
                std::vector<std::pair<std::string,arma::uword> > tokens;
                while (getline(f, line))
                {
                    boost::trim(line);
                    if (line.empty()) continue;
                    if (boost::starts_with(line, "#"))
                    {
                        auto hl=line.substr(1);
                        boost::trim(hl);
                        if (!hl.empty())
                        {
                            header.clear();
                            boost::split(header, hl, boost::is_any_of(" \t"), boost::token_compress_on);
                        }
                    }
                    else
                    {
                        tokens=splitDataLine(line);
                        break;
                    }
                }

                if (groupByColumn>=0)
                {
                    if (groupByColumn<int(header.size()))
                        header.erase(header.begin()+groupByColumn);
                    if (groupByColumn<int(tokens.size()))
                        tokens.erase(tokens.begin()+groupByColumn);
                }

                arma::uword c=0;
                for (size_t i=0; i<tokens.size(); ++i)
                {
                    std::string label =
                        i<header.size() ?
                            header[i] : str(format("column%d")%i);
                    cg.push_back({label, c, tokens[i].second});
                    c+=tokens[i].second;
                }
                if (c!=nDataCols)
                {
                    insight::Warning(
                        "could not determine the column layout of %s (found %d columns, expected %d).",
                        newest->second.c_str(), int(c), int(nDataCols));
                    cg.clear();
                }
            }
        }
    }
    catch (...)
    {
        cg.clear();
    }

    if (cg.empty())
    {
        for (arma::uword i=0; i<nDataCols; ++i)
        {
            cg.push_back({ i==0 ? "Time" : str(format("column%d")%i), i, 1 });
        }
    }

    return cg;
}




void insertNoData(
    ResultElementCollection& results,
    const std::string& name,
    const std::string& shortDescription,
    hierarchicalData::Ordering& o )
{
    results.insert<Comment>(
        name,
        "(No data was available for evaluation)",
        shortDescription )
        .setOrder(o.next());
}




/**
 * plot the history of a column group and report its final value(s)
 */
void addHistory(
    ResultElementCollection& results,
    const boost::filesystem::path& location,
    const std::string& name,
    const arma::mat& data,
    const ColumnGroup& g,
    const std::string& shortDescription,
    hierarchicalData::Ordering& o,
    const std::string& xlabel = "Time" )
{
    PlotCurveList pc;
    for (arma::uword k=0; k<g.nCols; ++k)
    {
        auto l = g.componentLabel(k);
        pc.push_back(PlotCurve(
            arma::mat(data.col(0)), arma::mat(data.col(g.firstCol+k)),
            elementName(l),
            "w l t '"+cleanSymbols(l)+"'" ));
    }

    addPlot(
        results, location, name,
        xlabel, cleanSymbols(g.label),
        pc,
        shortDescription+": history of "+g.label )
        .setOrder(o.next());

    arma::uword last = data.n_rows-1;
    for (arma::uword k=0; k<g.nCols; ++k)
    {
        auto l = g.componentLabel(k);
        results.insert<ScalarResult>(
            name+"_final"+(g.nCols>1?"_"+componentNames(g.nCols)[k]:""),
            data(last, g.firstCol+k),
            shortDescription+": final value of "+l,
            str(format("value at t=%g")%data(last,0)),
            "" )
            .setOrder(o.next());
    }
}




/**
 * generic evaluation of tabular output (one table per time directory)
 */
void evaluateTabularOutput(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& location,
    ResultElementCollection& results,
    const std::string& foName,
    const OFDictData::dict& foDict,
    const std::string& shortDescription,
    const std::string& fileName )
{
    hierarchicalData::Ordering o;
    auto rn = regionName(foDict);

    auto data = readAndCombineGroupedTabularFiles(
        cm, location, foName, fileName,
        -1, "()", rn );

    if (data.empty() || data.begin()->second.n_rows<1)
    {
        insertNoData(results, foName, shortDescription, o);
        return;
    }

    const arma::mat& d = data.begin()->second;

    auto cg = tabularColumnGroups(
        outputDirectory(cm, location, foName, rn),
        fileName, -1, d.n_cols );

    for (size_t i=1; i<cg.size(); ++i) // skip time column
    {
        addHistory(
            results, location,
            elementName(cg[i].label),
            d, cg[i],
            shortDescription, o );
    }
}




/**
 * output evaluator for a fixed output file name
 */
functionObject::OutputEvaluator tabularOutputEvaluator(const std::string& fileName)
{
    return [fileName](
               const OpenFOAMCase& cm,
               const boost::filesystem::path& location,
               ResultElementCollection& results,
               const std::string& foName,
               const OFDictData::dict& foDict,
               const std::string& shortDescription )
    {
        evaluateTabularOutput(
            cm, location, results, foName, foDict,
            shortDescription, fileName );
    };
}




// ============================================================================
// probes

void evaluateProbes(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& location,
    ResultElementCollection& results,
    const std::string& foName,
    const OFDictData::dict& foDict,
    const std::string& shortDescription )
{
    hierarchicalData::Ordering o;

    arma::mat locs;
    {
        auto i = foDict.find("probeLocations");
        if (i!=foDict.end())
        {
            if (auto *pl = boost::get<OFDictData::list>(&i->second))
            {
                locs = arma::zeros(pl->size(), 3);
                for (arma::uword j=0; j<pl->size(); ++j)
                {
                    if (auto *row = boost::get<OFDictData::list>(&(*pl)[j]))
                    {
                        for (arma::uword k=0; k<std::min<size_t>(3, row->size()); ++k)
                            locs(j,k) = OFDictData::as_scalar((*row)[k]);
                    }
                }
            }
        }
    }

    for (const auto& field: stringList(foDict, "fields"))
    {
        arma::cube d;
        try
        {
            d = probes::readProbes(cm, location, foName, field);
        }
        catch (const std::exception& e)
        {
            insight::Warning("could not read probe data of field %s: %s", field.c_str(), e.what());
        }

        if (d.n_rows<1 || d.n_cols<2)
        {
            insertNoData(results, elementName(field), shortDescription+", field "+field, o);
            continue;
        }

        arma::uword npts = d.n_cols-1, ncmpt=d.n_slices;
        auto cmptNames = componentNames(ncmpt);

        auto probeLabel = [&](arma::uword j)
        {
            if (j<locs.n_rows)
                return str(format("probe %d (%g %g %g)") % j % locs(j,0) % locs(j,1) % locs(j,2));
            else
                return str(format("probe %d") % j);
        };

        for (arma::uword k=0; k<ncmpt; ++k)
        {
            std::string cl = field + (ncmpt>1 ? "_"+cmptNames[k] : "");

            PlotCurveList pc;
            for (arma::uword j=0; j<npts; ++j)
            {
                pc.push_back(PlotCurve(
                    arma::mat(d.slice(k).col(0)),
                    arma::mat(d.slice(k).col(j+1)),
                    str(format("probe%d")%j),
                    "w l t '"+cleanSymbols(probeLabel(j))+"'" ));
            }

            addPlot(
                results, location, "chart_"+elementName(cl),
                "Time", cleanSymbols(cl),
                pc,
                shortDescription+": history of "+cl+" at probe locations" )
                .setOrder(o.next());
        }

        // table of final values
        TabularResult::Headings h = { "x", "y", "z" };
        for (arma::uword k=0; k<ncmpt; ++k)
            h.push_back( SimpleLatex(field + (ncmpt>1 ? "_"+cmptNames[k] : "")) );

        arma::uword last = d.n_rows-1;
        arma::mat tab = arma::zeros(npts, 3+ncmpt);
        for (arma::uword j=0; j<npts; ++j)
        {
            if (j<locs.n_rows) tab(j, arma::span(0,2)) = locs.row(j);
            for (arma::uword k=0; k<ncmpt; ++k)
                tab(j, 3+k) = d(last, j+1, k);
        }
        results.insert<TabularResult>(
            "final_"+elementName(field),
            h, tab,
            shortDescription+": final values of "+field,
            str(format("values at t=%g")%d(last,0,0)), "" )
            .setOrder(o.next());
    }
}




// ============================================================================
// fieldMinMax

void evaluateFieldMinMax(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& location,
    ResultElementCollection& results,
    const std::string& foName,
    const OFDictData::dict& foDict,
    const std::string& shortDescription )
{
    hierarchicalData::Ordering o;
    auto rn = regionName(foDict);
    std::string fileName="fieldMinMax.dat";

    auto data = readAndCombineGroupedTabularFiles(
        cm, location, foName, fileName,
        1, "()", rn );

    if (data.empty())
    {
        insertNoData(results, foName, shortDescription, o);
        return;
    }

    auto cg = tabularColumnGroups(
        outputDirectory(cm, location, foName, rn),
        fileName, 1, data.begin()->second.n_cols );

    for (const auto& fd: data)
    {
        const auto& field = fd.first;
        const auto& d = fd.second;
        if (d.n_rows<1) continue;

        if (cg.size()<2 || cg.back().firstCol+cg.back().nCols != d.n_cols)
        {
            insight::Warning("unexpected layout in output of fieldMinMax for field %s", field.c_str());
            continue;
        }

        // plot min and max into the same chart
        PlotCurveList pc;
        std::vector<const ColumnGroup*> mima;
        for (const auto& g: cg)
        {
            if ( g.label=="min" || g.label=="max" )
                mima.push_back(&g);
        }

        if (mima.empty())
        {
            // unknown layout: plot all columns
            for (size_t i=1; i<cg.size(); ++i)
                addHistory(results, location,
                           elementName(field+"_"+cg[i].label),
                           d, cg[i], shortDescription+", field "+field, o );
            continue;
        }

        for (const auto* g: mima)
        {
            for (arma::uword k=0; k<g->nCols; ++k)
            {
                auto l = g->componentLabel(k);
                pc.push_back(PlotCurve(
                    arma::mat(d.col(0)), arma::mat(d.col(g->firstCol+k)), elementName(l),
                    "w l t '"+cleanSymbols(l)+"'" ));
            }
        }
        addPlot(
            results, location, "chart_"+elementName(field),
            "Time", cleanSymbols(field),
            pc,
            shortDescription+": history of minimum and maximum of "+field )
            .setOrder(o.next());

        arma::uword last=d.n_rows-1;
        for (const auto* g: mima)
        {
            for (arma::uword k=0; k<g->nCols; ++k)
            {
                results.insert<ScalarResult>(
                    elementName(field+"_"+g->componentLabel(k)),
                    d(last, g->firstCol+k),
                    shortDescription+": final "+g->label+" of "+field
                        + (g->nCols>1 ? " (component "+componentNames(g->nCols)[k]+")" : ""),
                    str(format("value at t=%g")%d(last,0)), "" )
                    .setOrder(o.next());
            }
        }
    }
}




// ============================================================================
// forces

void evaluateForces(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& location,
    ResultElementCollection& results,
    const std::string& foName,
    const OFDictData::dict& foDict,
    const std::string& shortDescription )
{
    hierarchicalData::Ordering o;

    // columns: t, Fp(3), Fv(3), Mp(3), Mv(3)
    arma::mat f = forces::readForces(cm, location, foName);

    if (f.n_rows<1 || f.n_cols<13)
    {
        insertNoData(results, foName, shortDescription, o);
        return;
    }

    std::string patches = boost::join(stringList(foDict, "patches"), ", ");
    std::string desc = shortDescription;
    if (!patches.empty()) desc += " (patches "+patches+")";

    std::string CofR;
    {
        auto i = foDict.find("CofR");
        if (i!=foDict.end()) CofR = OFDictData::toString(i->second);
    }

    const char* cmpt[] = {"x", "y", "z"};
    arma::mat t = f.col(0);
    arma::uword last = f.n_rows-1;

    auto evalQty = [&](
                       const std::string& sym,
                       const std::string& qtyName,
                       arma::uword pCol, arma::uword vCol,
                       const std::string& unit,
                       const std::string& longDesc )
    {
        PlotCurveList pc;
        for (int k=0; k<3; ++k)
        {
            arma::mat tot = f.col(pCol+k)+f.col(vCol+k);
            pc.push_back(PlotCurve(
                t, tot,
                sym+cmpt[k],
                str(format("w l t '$%s_%s$'") % sym % cmpt[k]) ));
            pc.push_back(PlotCurve(
                t, arma::mat(f.col(pCol+k)),
                sym+cmpt[k]+"_p",
                str(format("w l t '$%s_{%s,p}$'") % sym % cmpt[k]) ));
            pc.push_back(PlotCurve(
                t, arma::mat(f.col(vCol+k)),
                sym+cmpt[k]+"_v",
                str(format("w l t '$%s_{%s,v}$'") % sym % cmpt[k]) ));
        }
        addPlot(
            results, location, "chart_"+qtyName,
            "Time", "$"+sym+"$ / "+unit,
            pc,
            desc+": history of "+qtyName+" (total, pressure and viscous contributions)" )
            .setOrder(o.next());

        for (int k=0; k<3; ++k)
        {
            results.insert<ScalarResult>(
                sym+cmpt[k],
                f(last, pCol+k)+f(last, vCol+k),
                desc+": final value of total "+qtyName+" in "+cmpt[k]+" direction",
                str(format("value at t=%g (pressure contribution: %g, viscous contribution: %g)")
                    % f(last,0) % f(last, pCol+k) % f(last, vCol+k))
                    + longDesc,
                unit )
                .setOrder(o.next());
        }
    };

    evalQty("F", "force", 1, 4, "N", "");
    evalQty("M", "moment", 7, 10, "Nm",
            CofR.empty() ? "" : ", moment with respect to center of rotation "+CofR );
}




// ============================================================================
// two-point correlation

void evaluateTwoPointCorrelation(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& location,
    ResultElementCollection& results,
    const std::string& foName,
    const OFDictData::dict& foDict,
    const std::string& shortDescription )
{
    hierarchicalData::Ordering o;
    const int nk=9;
    const char* cmptNames[] = { "xx", "xy", "xz", "yx", "yy", "yz", "zx", "zy", "zz" };

    auto res = twoPointCorrelation::readCorrelations(cm, location, foName);

    if (res.size()<nk+1 || res[0].n_rows<1)
    {
        insertNoData(results, foName, shortDescription, o);
        return;
    }

    double span=1.0;
    std::string spanLabel = "Separation";
    {
        auto i = foDict.find("directionSpan");
        if (i!=foDict.end())
        {
            if (auto *l = boost::get<OFDictData::list>(&i->second))
            {
                arma::mat ds=arma::zeros(3);
                for (arma::uword k=0; k<std::min<size_t>(3, l->size()); ++k)
                    ds(k)=OFDictData::as_scalar((*l)[k]);
                span=arma::norm(ds,2);
                spanLabel+=" [length]";
            }
        }
        else
        {
            spanLabel+=" [fraction of span]";
        }
    }

    PlotCurveList diag, offdiag;
    for (int k=0; k<nk; ++k)
    {
        const arma::mat& rk = res[k+1];
        arma::mat data = arma::join_rows(
            arma::linspace<arma::mat>(0, span, rk.n_cols),
            rk.row(rk.n_rows-1).t() // last output instant
            );
        if (fabs(data(0,1))>0.)
            data.col(1) /= data(0,1); // normalize

        std::string cn(cmptNames[k]);
        bool isDiag = (cn[0]==cn[1]);

        (isDiag ? diag : offdiag).push_back(PlotCurve(
            data, "R"+cn, "w l t '$R_{"+cn+"}$'" ));

        if (isDiag)
        {
            try
            {
                CorrelationFunctionModel m;
                nonlinearRegression(data.col(1), data.col(0), m);
                arma::mat rd = arma::join_rows(data.col(0), m.evaluateObjective(data.col(0)));
                diag.push_back(PlotCurve(
                    rd, "R"+cn+"fit", "w l t '$R_{"+cn+"}$ (fit)'" ));

                results.insert<ScalarResult>(
                    "L"+cn, m.lengthScale(),
                    shortDescription+": correlation length scale $L_{"+cn+"}$",
                    "from fit of a correlation function model to the normalized two-point correlation",
                    "" )
                    .setOrder(o.next());
            }
            catch (const std::exception& e)
            {
                insight::Warning(
                    "could not fit correlation function for component %s of %s: %s",
                    cmptNames[k], foName.c_str(), e.what());
            }
        }
    }

    addPlot(
        results, location, "chart_diag",
        spanLabel, "$\\langle R \\rangle$",
        diag,
        shortDescription+": normalized two-point correlation functions, diagonal components" )
        .setOrder(o.next());

    addPlot(
        results, location, "chart_offdiag",
        spanLabel, "$\\langle R \\rangle$",
        offdiag,
        shortDescription+": normalized two-point correlation functions, off-diagonal components" )
        .setOrder(o.next());
}




// ============================================================================
// wallHeatFlux

void evaluateWallHeatFlux(
    const OpenFOAMCase& cm,
    const boost::filesystem::path& location,
    ResultElementCollection& results,
    const std::string& foName,
    const OFDictData::dict& foDict,
    const std::string& shortDescription )
{
    hierarchicalData::Ordering o;

    // per patch: t, min, max, integral
    auto whf = wallHeatFlux::readWallHeatFlux(
        cm, location, regionName(foDict), foName );

    if (whf.empty())
    {
        insertNoData(results, foName, shortDescription, o);
        return;
    }

    for (const auto& pd: whf)
    {
        const auto& d=pd.second;
        if (d.n_rows<1) continue;

        addHistory(
            results, location,
            elementName(pd.first),
            d, ColumnGroup{"integral", 3, 1},
            shortDescription+", patch "+pd.first, o );

        arma::uword last=d.n_rows-1;
        results.insert<ScalarResult>(
            elementName(pd.first)+"_min", d(last,1),
            shortDescription+", patch "+pd.first+": final minimum of wall heat flux",
            str(format("value at t=%g")%d(last,0)), "W/m^2" )
            .setOrder(o.next());
        results.insert<ScalarResult>(
            elementName(pd.first)+"_max", d(last,2),
            shortDescription+", patch "+pd.first+": final maximum of wall heat flux",
            str(format("value at t=%g")%d(last,0)), "W/m^2" )
            .setOrder(o.next());
    }
}




// ============================================================================
// registration
// key: OpenFOAM function object type, as written by the wrapper's functionObjectDict()

functionObject::AddOutputEvaluator
    addProbesEvaluator(
        {"probes"}, probes::typeName_(),
        &evaluateProbes ),

    addVolumeIntegrateEvaluator(
        {"volFieldValue"}, volumeIntegrate::typeName_(),
        tabularOutputEvaluator("volFieldValue.dat") ),

    addSurfaceIntegrateEvaluator(
        {"surfaceFieldValue"}, surfaceIntegrate::typeName_(),
        tabularOutputEvaluator("surfaceFieldValue.dat") ),

    addFaceSourceEvaluator( // foam-extend
        {"faceSource"}, surfaceIntegrate::typeName_(),
        tabularOutputEvaluator("faceSource.dat") ),

    addFieldMinMaxEvaluator(
        {"fieldMinMax"}, fieldMinMax::typeName_(),
        &evaluateFieldMinMax ),

    addForcesEvaluator(
        {"forces"}, forces::typeName_(),
        &evaluateForces ),

    addExtendedForcesEvaluator(
        {"extendedForces"}, extendedForces::typeName_(),
        &evaluateForces ),

    addTwoPointCorrelationEvaluator(
        {"twoPointCorrelation"}, twoPointCorrelation::typeName_(),
        &evaluateTwoPointCorrelation ),

    addWallHeatFluxEvaluator(
        {"wallHeatFlux"}, wallHeatFlux::typeName_(),
        &evaluateWallHeatFlux ),

    addZoneBalanceEvaluator(
        {"zoneBalance"}, zoneBalance::typeName_(),
        tabularOutputEvaluator("zonebalance.dat") );




} // anonymous namespace

} // namespace insight
