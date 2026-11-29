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
#include "featureset.h"
#include "parser.h"

#include "BRepBndLib.hxx"
#include "BRepCheck_Analyzer.hxx"
#include "BRepGProp.hxx"
#include "Bnd_Box.hxx"
#include "GProp_GProps.hxx"
#include "TopExp_Explorer.hxx"
#include "TopoDS.hxx"

#include <cmath>
#include <iostream>

using namespace insight;
using namespace insight::cad;


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}

bool isClose(double a, double b, double tol)
{
    return std::fabs(a-b)<tol;
}


cad::FeaturePtr buildWing(const std::string& args)
{
    std::string scr=
        "taper=SplineFunction(linear, (0, 1) (1, 0.4));\n"
        "sweep=SplineFunction(cubic, (0, 0) (0.5, 0.1) (1, 0.5));\n"
        "wing=Naca4Wing("+args+");\n";

    auto m = std::make_shared<cad::Model>();
    int failloc=-1;
    if (!parseISCADModel(scr, m.get(), &failloc))
        throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());

    auto w = m->lookupModelstep("wing");
    w->shape(); // trigger the build
    return w;
}


double volume(const TopoDS_Shape& s)
{
    GProp_GProps p;
    BRepGProp::VolumeProperties(s, p);
    return p.Mass();
}


int countSubshapes(const TopoDS_Shape& s, TopAbs_ShapeEnum t)
{
    int n=0;
    for (TopExp_Explorer ex(s, t); ex.More(); ex.Next()) ++n;
    return n;
}


// relative area of the symmetric NACA 4 digit profile, integral of 2*t(x) over 0..1
double relativeProfileArea(double tc)
{
    return 10.*tc*(0.2969*2./3. - 0.1260/2. - 0.3516/3. + 0.2843/4. - 0.1015/5.);
}


int main(int, char*[])
{
    try
    {
        // ===== Naca4 section (shares the profile code)
        {
            auto m = std::make_shared<cad::Model>();
            std::string scr=
                "s=Naca4('0012', O, 2*EX, EZ);\n"
                "sc=Naca4(0.12, 0, 0.4, O, 2*EX, EZ, 0, clipte 0.2);\n";
            int failloc=-1;
            if (!parseISCADModel(scr, m.get(), &failloc))
                throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());

            auto area = [&](const std::string& n)
            {
                GProp_GProps p;
                BRepGProp::SurfaceProperties(m->lookupModelstep(n)->shape(), p);
                return p.Mass();
            };
            double A=area("s"), Aref=relativeProfileArea(0.12)*2.*2.;
            std::cout<<"Naca4 area "<<A<<", expected "<<Aref<<std::endl;
            check(isClose(A/Aref, 1., 0.015), "Naca4: section area");
            check(area("sc") < 0.99*A, "Naca4: clipte is applied with scalar profile parameters");
        }

        // ===== straight rectangular wing
        {
            const double c=2., S=5.;
            auto w = buildWing("'0012', O, 2*EX, 5*EZ, 1, 0");
            const TopoDS_Shape& s = w->shape();

            check(BRepCheck_Analyzer(s).IsValid(), "rectangular: valid solid");
            check(countSubshapes(s, TopAbs_SOLID)==1, "rectangular: one solid");
            int nf=countSubshapes(s, TopAbs_FACE);
            check(nf==4, "rectangular: 4 faces (got "+std::to_string(nf)+")");

            for (const char* n: {"upper", "lower", "root", "tip"})
            {
                auto fs = w->providedFeatureSet(n);
                check(fs->data().size()==1, std::string("rectangular: face set ")+n+" has one face");
            }

            double V=volume(s), Vref=relativeProfileArea(0.12)*c*c*S;
            std::cout<<"volume "<<V<<", expected "<<Vref<<std::endl;
            check(isClose(V/Vref, 1., 0.015), "rectangular: volume");

            Bnd_Box bb;
            BRepBndLib::AddOptimal(s, bb, false, false);
            double x0,y0,z0,x1,y1,z1;
            bb.Get(x0,y0,z0,x1,y1,z1);
            std::cout<<"bbox "<<x0<<" "<<y0<<" "<<z0<<" / "<<x1<<" "<<y1<<" "<<z1<<std::endl;
            check(isClose(x0, 0., 1e-3) && isClose(x1, c, 1e-3), "rectangular: chord extent");
            check(isClose(z0, 0., 1e-6) && isClose(z1, S, 1e-6), "rectangular: span extent");
            check(isClose(y1, -y0, 1e-6), "rectangular: symmetric profile");
            check(isClose(y1-y0, 0.12*c, 0.01*0.12*c), "rectangular: thickness");

            check(isClose(w->getDatumScalar("area"), c*S, 1e-9), "rectangular: area");
            check(isClose(w->getDatumScalar("span"), S, 1e-12), "rectangular: span");
        }

        // ===== tapered wing with straight quarter chord line
        {
            const double c=2., S=5.;
            auto w = buildWing("'2412', O, 2*EX, 5*EZ, taper, -0.25");
            check(BRepCheck_Analyzer(w->shape()).IsValid(), "tapered: valid solid");

            check(isClose(w->getDatumScalar("chord_root"), c, 1e-9), "tapered: root chord");
            check(isClose(w->getDatumScalar("chord_tip"), 0.4*c, 1e-9), "tapered: tip chord");
            check(isClose(w->getDatumScalar("area"), 0.5*(1.+0.4)*c*S, 1e-6), "tapered: area");

            arma::mat rle=w->getDatumPoint("root_le"), rte=w->getDatumPoint("root_te");
            arma::mat tle=w->getDatumPoint("tip_le"), tte=w->getDatumPoint("tip_te");
            arma::mat rqc=rle+0.25*(rte-rle), tqc=tle+0.25*(tte-tle);
            check(isClose(rqc(0), 0., 1e-9) && isClose(tqc(0), 0., 1e-9), "tapered: straight quarter chord line");
            check(isClose(tle(0), -0.25*0.4*c, 1e-9), "tapered: tip LE position");
            check(isClose(tle(2), S, 1e-12), "tapered: tip LE at span");
        }

        // ===== swept, cambered, clipped TE, scalar profile parameters
        {
            auto w = buildWing("0.15, 0.04, 0.4, O, 2*EX, 5*EZ, 1.2*taper, sweep, clipte 0.05");
            const TopoDS_Shape& s = w->shape();
            check(BRepCheck_Analyzer(s).IsValid(), "clipped: valid solid");
            auto fs = w->providedFeatureSet("trailing_edge");
            check(fs->data().size()==2, "clipped: two trailing edge faces");
            check(volume(s)>0., "clipped: positive volume");
            check(isClose(w->getDatumPoint("tip_le")(0), 0.5*0.4*1.2*2., 1e-9), "clipped: positive displacement moves the tip towards the TE");
        }

        // ===== span not normal to the chord: chord is projected
        {
            auto w = buildWing("'0012', O, 2*EX+1*EZ, 5*EZ, 1, 0");
            check(BRepCheck_Analyzer(w->shape()).IsValid(), "oblique: valid solid");
            check(isClose(w->getDatumScalar("chord_root"), 2., 1e-9), "oblique: projected chord");
        }

        // ===== invalid input
        {
            bool thrown=false;
            try { buildWing("'0012', O, 2*EX, 5*EZ, taper-0.6, 0"); }
            catch (const std::exception& e) { thrown=true; std::cout<<e.what()<<std::endl; }
            check(thrown, "negative chord is rejected");

            thrown=false;
            try { buildWing("'0012', O, 2*EZ, 5*EZ, 1, 0"); }
            catch (const std::exception& e) { thrown=true; std::cout<<e.what()<<std::endl; }
            check(thrown, "chord parallel to span is rejected");
        }
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
