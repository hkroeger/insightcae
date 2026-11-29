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

#include "base/exception.h"

#include "cadfeature.h"
#include "cadmodel.h"
#include "cadfunctions.h"
#include "parser.h"

#include <cmath>

using namespace insight;
using namespace insight::cad;


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
}

bool isClose(double a, double b)
{
    return std::fabs(a-b)<1e-10;
}


int main(int, char*[])
{
    try
    {
        const std::string pts="(0, 0) (1, 1) (2, 0)";
        std::string scr=
            "x=0.5;\n"
            "lin=SplineFunction(linear, "+pts+");\n"
            "cub=SplineFunction(cubic, (0, 0) (1, 1) (2, 0));\n"
            "def=SplineFunction((0, 3) (1, 1));\n"
            "one=1;\n"
            "g=2*lin+0.5;\n"
            "h=lin*def-(-lin);\n"
            "q=lin/def;\n"
            "lin2=lin;\n"
            "v=lin(x)*10;\n"
            "vi=SplineFunction(linear, (0,0) (1,2))(x);\n"
            "vn=lin(cub(1)+0.5);\n"
            "bad=SplineFunction((0, 0) (2, 1) (1, 0));\n"
            "sub: { r=law(0.5); s: Sphere(O, r); };\n"
            "rs=sub$r;\n"
            ;
        // the submodel needs "law"
        scr.insert(scr.find("sub:"), "law=def;\n");

        auto m = std::make_shared<cad::Model>();
        parser::SyntaxElementDirectoryPtr sd;
        int failloc=-1;
        if (!parseISCADModel(scr, m.get(), &failloc, &sd))
        {
            throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());
        }

        // symbol tables: scalars stay scalars, function expressions are functions
        check(m->scalars().count("one") && !m->functions().count("one"), "t=1 is a scalar");
        for (const char* fn: {"lin", "cub", "def", "g", "h", "q", "lin2", "law"})
            check(m->functions().count(fn)>0, std::string(fn)+" is a function");
        for (const char* sn: {"v", "vi", "vn", "rs"})
            check(m->scalars().count(sn)>0, std::string(sn)+" is a scalar");

        // one function object, evaluated at many arguments
        auto lin=m->lookupFunction("lin");
        check(isClose(lin->value(0.0), 0.0), "lin(0)");
        check(isClose(lin->value(0.5), 0.5), "lin(0.5)");
        check(isClose(lin->value(1.0), 1.0), "lin(1)");
        check(isClose(lin->value(1.5), 0.5), "lin(1.5)");
        check(isClose(lin->value(-3.), 0.0), "clamped below range");
        check(isClose(lin->value(10.), 0.0), "clamped above range");

        auto cub=m->lookupFunction("cub");
        check(isClose(cub->value(1.0), 1.0), "cubic at support point");
        check(cub->value(0.5) > 0.5, "cubic spline above linear interpolation");

        auto def=m->lookupFunction("def");
        check(isClose(def->value(0.25), 2.5), "two points: linear");

        // algebra
        check(isClose(m->lookupFunction("g")->value(0.5), 1.5), "2*f+0.5");
        check(isClose(m->lookupFunction("h")->value(0.5), 0.5*2.0+0.5), "f*g-(-f)");
        check(isClose(m->lookupFunction("q")->value(1.0), 1.0), "f/g");
        check(m->lookupFunction("lin2")==lin, "plain function assignment");

        // function values in scalar expressions
        check(isClose(m->lookupScalar("v")->value(), 5.0), "f(x)*10");
        check(isClose(m->lookupScalar("vi")->value(), 1.0), "inline SplineFunction(...)(x)");
        check(isClose(m->lookupScalar("vn")->value(), 0.5), "nested evaluation");

        // validation
        bool failed=false;
        try { m->lookupFunction("bad")->value(0.5); }
        catch (const insight::Exception&) { failed=true; }
        check(failed, "non-ascending x-values are rejected");

        // passing into an in-situ submodel
        check(isClose(m->lookupScalar("rs")->value(), 2.0), "function evaluated in submodel");

        // script range of the support points
        auto lins = std::dynamic_pointer_cast<SplineFunction1D>(lin);
        check(bool(lins), "result is a SplineFunction1D");
        check(lins->isLinear(), "linear keyword");
        check(lins->points().size()==3, "number of points");
        auto r=lins->scriptRange();
        check(scr.substr(r.first, r.second-r.first)==pts,
              "script range is \""+scr.substr(r.first, r.second-r.first)+"\"");
        check(SplineFunction1D::generatePointsScript(lins->points())==pts,
              "generated script is \""+SplineFunction1D::generatePointsScript(lins->points())+"\"");

        auto ar=lins->argumentScriptRange();
        check(scr.substr(ar.first, ar.second-ar.first)=="(linear, "+pts+")",
              "argument range is \""+scr.substr(ar.first, ar.second-ar.first)+"\"");
        check(SplineFunction1D::generateArgumentsScript(true, lins->points())=="(linear, "+pts+")",
              "generated arguments (linear)");
        check(SplineFunction1D::generateArgumentsScript(false, lins->points())=="("+pts+")",
              "generated arguments (cubic, implicit)");
        check(SplineFunction1D::generateArgumentsScript(false, lins->points(), true)=="(cubic, "+pts+")",
              "generated arguments (cubic, explicit)");
        {
            SplineFunction1D::Points many;
            for (int i=0; i<9; ++i) many.push_back({double(i), double(i*i)});
            auto ms=SplineFunction1D::generateArgumentsScript(true, many);
            check(ms=="(linear,\n  (0, 0) (1, 1) (2, 4) (3, 9)\n  (4, 16) (5, 25) (6, 36) (7, 49)\n  (8, 64)\n)",
                  "wrapped arguments: "+ms);
        }

        // lookup from a script position
        check(sd->findSplineFunction(long(r.first)+1)==lins, "lookup by position");
        check(!sd->findSplineFunction(1), "no spline function at the beginning");
        auto vipos=long(scr.find("(linear, (0,0) (1,2))"))+2;
        auto vif=sd->findSplineFunction(vipos);
        check(vif && vif->isLinear() && vif->points().size()==2
                && isClose(vif->points()[1].second, 2.),
              "inline function found by position");
    }
    catch (insight::Exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
