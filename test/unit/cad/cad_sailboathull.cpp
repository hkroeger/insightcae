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

#include "BRepAdaptor_Surface.hxx"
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


cad::FeaturePtr buildHull(const std::string& args)
{
    std::string scr=
        "keel=SplineFunction(cubic, (0, 0.6) (0.5, 0) (1, 0.4));\n"
        "beam=SplineFunction(cubic, (0, 2.4) (0.4, 3) (0.8, 2) (1, 0));\n"
        "sheer=SplineFunction(cubic, (0, 2.2) (0.5, 2.1) (1, 2.6));\n"
        "hull=SailboatHull("+args+");\n";

    auto m = std::make_shared<cad::Model>();
    int failloc=-1;
    if (!parseISCADModel(scr, m.get(), &failloc))
        throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());

    auto h = m->lookupModelstep("hull");
    h->shape(); // trigger the build
    return h;
}


double volume(const TopoDS_Shape& s)
{
    GProp_GProps p;
    BRepGProp::VolumeProperties(s, p);
    return p.Mass();
}


int main(int, char*[])
{
    try
    {
        // ===== regular hull
        {
            const double L=10., beta=20., tau=10.;
            auto h = buildHull("10, keel, beam, sheer, 20*deg, 10*deg");
            const TopoDS_Shape& s = h->shape();

            check(BRepCheck_Analyzer(s).IsValid(), "valid solid");
            int nsol=0, nf=0;
            for (TopExp_Explorer ex(s, TopAbs_SOLID); ex.More(); ex.Next()) ++nsol;
            for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) ++nf;
            check(nsol==1, "one solid");
            check(nf==6, "6 faces (got "+std::to_string(nf)+")");

            for (const char* n: {"deck", "transom", "side_starboard", "side_port",
                                 "bottom_starboard", "bottom_port"})
            {
                auto fs = h->providedFeatureSet(n);
                check(fs->data().size()==1, std::string("face set ")+n+" has one face");
            }

            auto tf = h->providedFeatureSet("transom");
            BRepAdaptor_Surface ts(h->face(*tf->data().begin()));
            check(ts.GetType()==GeomAbs_Plane, "transom is planar");
            gp_Dir tn = ts.Plane().Axis().Direction();
            check(isClose(std::fabs(tn.Y()), 0., 1e-9), "transom normal perpendicular to y");
            check(isClose(std::fabs(std::atan2(tn.Z(), tn.X())), tau*M_PI/180., 1e-6)
                  || isClose(std::fabs(std::atan2(-tn.Z(), -tn.X())), tau*M_PI/180., 1e-6),
                  "transom slant");

            arma::mat bt=h->getDatumPoint("bow_top"), bb=h->getDatumPoint("bow_bottom");
            check(isClose(std::atan2(bt(0)-bb(0), bt(2)-bb(2)), beta*M_PI/180., 1e-9), "bow slant");
            check(isClose(bt(0), L, 1e-12), "bow top at L");

            Bnd_Box bb3;
            BRepBndLib::AddOptimal(s, bb3, false, false);
            double x0,y0,z0,x1,y1,z1;
            bb3.Get(x0,y0,z0,x1,y1,z1);
            std::cout<<"bbox "<<x0<<" "<<y0<<" "<<z0<<" / "<<x1<<" "<<y1<<" "<<z1<<std::endl;
            check(isClose(z0, 0., 0.1), "zmin near base plane");
            check(isClose(y1, -y0, 1e-6), "symmetric bbox");
            check(isClose(y1, 0.5*h->getDatumScalar("beam_max"), 2e-2), "max half beam");
            check(isClose(x1, L, 1e-3), "xmax = L");
            check(isClose(x0, 0., 1e-3), "xmin = transom top");

            GProp_GProps p;
            BRepGProp::VolumeProperties(s, p);
            std::cout<<"volume "<<p.Mass()<<" cog "<<p.CentreOfMass().X()
                     <<" "<<p.CentreOfMass().Y()<<" "<<p.CentreOfMass().Z()<<std::endl;
            check(p.Mass()>0., "positive volume");
            check(isClose(p.CentreOfMass().Y(), 0., 1e-6), "symmetric volume");
        }

        // ===== prismatic hull without slant: compare with the analytic section area
        {
            const double L=10., B=2., D=2., zk=0.;
            auto h = buildHull("10, 0, SplineFunction(linear, (0, 2) (0.9, 2) (1, 0)), 2, 0, 0");
            check(BRepCheck_Analyzer(h->shape()).IsValid(), "prismatic: valid solid");
            double b=0.5*B;
            double A = B*(D-zk-b) + 0.5*M_PI*b*b; // rectangle + two quarter circles
            double V = volume(h->shape());
            // constant part 0..0.9L, tapering part roughly 1/3 of it (pyramid-like)
            double Vlow = A*0.9*L, Vhigh = A*0.9*L + A*0.1*L;
            std::cout<<"prismatic volume "<<V<<" in ["<<Vlow<<", "<<Vhigh<<"]"<<std::endl;
            check(V>Vlow && V<Vhigh, "prismatic volume");
        }

        // ===== clamped (shallow) sections
        {
            auto h = buildHull("10, keel, 1.5*beam, sheer-0.8, 20*deg, 0");
            check(BRepCheck_Analyzer(h->shape()).IsValid(), "clamped: valid solid");
            check(volume(h->shape())>0., "clamped: positive volume");
        }

        // ===== reverse transom
        {
            auto h = buildHull("10, keel, beam, sheer, 0, -15*deg");
            check(BRepCheck_Analyzer(h->shape()).IsValid(), "reverse transom: valid solid");
        }

        // ===== invalid input
        {
            bool thrown=false;
            try { buildHull("10, keel, beam, sheer, 85*deg, 85*deg"); }
            catch (const std::exception& e) { thrown=true; std::cout<<e.what()<<std::endl; }
            check(thrown, "crossing sections are rejected");

            thrown=false;
            try { buildHull("10, keel, 2, sheer, 0, 0"); }
            catch (const std::exception& e) { thrown=true; std::cout<<e.what()<<std::endl; }
            check(thrown, "non-zero bow width is rejected");
        }
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
