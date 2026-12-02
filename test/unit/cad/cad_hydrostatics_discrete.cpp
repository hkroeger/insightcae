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

/*
 * Hydrostatics of triangulated (STL) hulls, computed from surface integrals
 * over the triangulation, compared to analytic values and to the BRep path.
 */

#include "base/exception.h"
#include "base/boost_include.h"

#include "cadfeature.h"
#include "cadmodel.h"
#include "parser.h"
#include "discretehydrostatics.h"
#include "cadpostprocactions/hydrostatics.h"

#include <cmath>
#include <fstream>
#include <iostream>

using namespace insight;
using namespace insight::cad;


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}

bool isCloseRel(double a, double b, double rtol, double atol=1e-12)
{
    return std::fabs(a-b) <= rtol*std::max(std::fabs(a), std::fabs(b)) + atol;
}

bool isCloseVec(const arma::mat& a, const arma::mat& b, double tol)
{
    return arma::norm(arma::vectorise(a)-arma::vectorise(b), 2) <= tol;
}


typedef std::array<arma::vec3,3> Tri;


/**
 * outward oriented triangles of an axis parallel box
 */
std::vector<Tri> boxTriangles(const arma::vec3& p0, const arma::vec3& L)
{
    auto c = [&](int i) -> arma::vec3
    {
        return arma::vec3{
            p0(0) + ((i&1)? L(0):0.),
            p0(1) + ((i&2)? L(1):0.),
            p0(2) + ((i&4)? L(2):0.) };
    };
    // outward CCW quads, corner index = ix + 2 iy + 4 iz
    const int q[6][4] = {
        {0,4,6,2}, {1,3,7,5}, {0,1,5,4},
        {2,6,7,3}, {0,2,3,1}, {4,5,7,6} };
    std::vector<Tri> t;
    for (auto& f: q)
    {
        t.push_back({c(f[0]), c(f[1]), c(f[2])});
        t.push_back({c(f[0]), c(f[2]), c(f[3])});
    }
    return t;
}


void writeSTL(const boost::filesystem::path& fn, const std::vector<Tri>& tris)
{
    std::ofstream f(fn.string());
    f.precision(17);
    f<<"solid test\n";
    for (const auto& t: tris)
    {
        arma::vec3 n=arma::cross(t[1]-t[0], t[2]-t[0]);
        n/=arma::norm(n,2);
        f<<" facet normal "<<n(0)<<" "<<n(1)<<" "<<n(2)<<"\n  outer loop\n";
        for (const auto& p: t)
            f<<"   vertex "<<p(0)<<" "<<p(1)<<" "<<p(2)<<"\n";
        f<<"  endloop\n endfacet\n";
    }
    f<<"endsolid test\n";
}


std::vector<Tri> flipped(std::vector<Tri> tris)
{
    for (auto& t: tris) std::swap(t[1], t[2]);
    return tris;
}


struct HS
{
    double V;
    arma::mat B, I, M;
    double m = 0.;
    arma::mat G;
};


/**
 * evaluate Hydrostatics on the given hull expression
 */
HS hydrostatics(
    const std::string& prelude,
    const std::string& hull,
    const std::string& psurf,
    const std::string& nsurf,
    const std::string& massSpec = "1, [0,0,0]" )
{
    std::string scr =
        prelude +
        "Hydrostatics(hs, "+psurf+", "+nsurf+", EX, "+nsurf+") << ("+hull+", "+massSpec+");\n";

    auto m = std::make_shared<cad::Model>();
    int failloc=-1;
    if (!parseISCADModel(scr, m.get(), &failloc))
        throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());

    // post processing actions are stored unnamed
    std::shared_ptr<Hydrostatics> hs;
    for (const auto& ppa: m->postprocActions())
    {
        if ( (hs = std::dynamic_pointer_cast<Hydrostatics>(ppa.second)) ) break;
    }
    check(bool(hs), "Hydrostatics object created");
    hs->checkForBuildDuringAccess();
    hs->write(std::cout);
    const auto& r = hs->result();
    check(hs->createVTKRepr().size()==5, "Hydrostatics VTK representation: 2 actors + 3 labels");
    return { r.V, r.B, r.I, r.M, r.m, r.G };
}


std::string stlExpr(const boost::filesystem::path& fn)
{
    return "STL(\""+fn.string()+"\")";
}


FeaturePtr loadSTL(const boost::filesystem::path& fn)
{
    std::string scr = "s="+stlExpr(fn)+";\n";
    auto m = std::make_shared<cad::Model>();
    int failloc=-1;
    if (!parseISCADModel(scr, m.get(), &failloc))
        throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());
    auto s = m->lookupModelstep("s");
    s->shape();
    return s;
}


void compare(const HS& a, const HS& b, double tol, const std::string& what)
{
    std::cout<<what<<": V "<<a.V<<" / "<<b.V
             <<", B "<<a.B.t()<<" / "<<b.B.t()
             <<", Imin "<<a.I.min()<<" / "<<b.I.min()
             <<", Imax "<<a.I.max()<<" / "<<b.I.max()<<std::endl;
    double Lref=std::cbrt(std::fabs(b.V));
    check(isCloseRel(a.V, b.V, tol), what+": V");
    check(isCloseVec(a.B, b.B, tol*Lref), what+": B");
    check(isCloseRel(a.I.min(), b.I.min(), tol), what+": I min");
    check(isCloseRel(a.I.max(), b.I.max(), tol), what+": I max");
    check(isCloseVec(a.M, b.M, tol*Lref), what+": M");
}


int main(int, char*[])
{
    try
    {
        auto dir = boost::filesystem::temp_directory_path()
                / boost::filesystem::unique_path("cad_hydrostatics_discrete-%%%%%%");
        boost::filesystem::create_directories(dir);

        // box 4 x 2 x 2, waterplane at half height
        const double L=4., B=2., H=2.;
        auto box = boxTriangles({0., -1., -1.}, {L, B, H});

        auto boxstl = dir/"box.stl";
        writeSTL(boxstl, box);
        auto boxinvstl = dir/"box_inward.stl";
        writeSTL(boxinvstl, flipped(box));

        const std::string boxBRep = "b=Box([0,-1,-1], 4*EX, 2*EY, 2*EZ);\n";

        // ===== analytic box, upright
        {
            const double T=1.;
            HS ref;
            ref.V = L*B*T;
            ref.B = arma::vec3{L/2., 0., -T/2.};
            ref.I = arma::vec3{ L*B*B*B/12., B*L*L*L/12., L*B*B*B/12.+B*L*L*L/12. };
            ref.M = ref.B + arma::vec3{0,0,1}*(ref.I.min()/ref.V);

            auto hs = hydrostatics("", stlExpr(boxstl), "[0,0,0]", "EZ");
            compare(hs, ref, 1e-10, "STL box vs analytic");

            auto hsinv = hydrostatics("", stlExpr(boxinvstl), "[0,0,0]", "EZ");
            compare(hsinv, ref, 1e-10, "inward oriented STL box vs analytic");

            auto hsbrep = hydrostatics(boxBRep, "b", "[0,0,0]", "EZ");
            compare(hsbrep, ref, 1e-8, "BRep box vs analytic");
        }

        // ===== mass and CoG specification variants
        {
            const double V=L*B*1.;
            for (const auto& hull: { stlExpr(boxstl), std::string("b") })
            {
                auto hs = hydrostatics(boxBRep, hull, "[0,0,0]", "EZ", "[2,0,0.3]");
                check(isCloseRel(hs.m, 1000.*V, 1e-10), "mass from displacement, default density ("+hull+")");
                check(isCloseVec(hs.G, arma::vec3{2,0,0.3}, 1e-12), "CoG given without mass ("+hull+")");

                hs = hydrostatics(boxBRep, hull, "[0,0,0]", "EZ", "[2,0,0.3], density 1025");
                check(isCloseRel(hs.m, 1025.*V, 1e-10), "mass from displacement, given density ("+hull+")");

                hs = hydrostatics(boxBRep, hull, "[0,0,0]", "EZ", "8500, [2,0,0.3]");
                check(isCloseRel(hs.m, 8500., 1e-12), "mass given directly ("+hull+")");
            }

            // ship model: mass from the feature density (1 by default)
            auto hs = hydrostatics(boxBRep, "b", "[0,0,0]", "EZ", "b");
            check(isCloseRel(hs.m, L*B*H, 1e-8), "mass from ship model");
            check(isCloseVec(hs.G, arma::vec3{2,0,0}, 1e-8), "CoG from ship model");

            for (std::string bad: { "8500, [2,0,0.3], density 1025", "b, density 1025" })
            {
                bool failed=false;
                try { hydrostatics(boxBRep, "b", "[0,0,0]", "EZ", bad); }
                catch (const std::exception& e)
                {
                    failed=true;
                    std::cout<<"rejected as expected: "<<e.what()<<std::endl;
                }
                check(failed, "invalid specification rejected: "+bad);
            }
        }

        // ===== heeled and trimmed box, vs. BRep
        {
            const std::string n = "[0, sin(10*deg), cos(10*deg)]";
            const std::string n2 = "[sin(3*deg), sin(15*deg), 1]";
            for (const auto& nn: {n, n2})
            {
                auto hs = hydrostatics("", stlExpr(boxstl), "[1,0.2,0.3]", nn);
                auto hsbrep = hydrostatics(boxBRep, "b", "[1,0.2,0.3]", nn);
                compare(hs, hsbrep, 1e-8, "heeled STL box vs BRep, n="+nn);
            }
        }

        // ===== catamaran: two boxes in one STL
        {
            auto cat = boxTriangles({0., -3., -1.}, {L, B, H});
            auto b2 = boxTriangles({0., 1., -1.}, {L, B, H});
            cat.insert(cat.end(), b2.begin(), b2.end());
            auto catstl = dir/"cat.stl";
            writeSTL(catstl, cat);

            const double T=1., A1=L*B, yc=2.;
            HS ref;
            ref.V = 2.*L*B*T;
            ref.B = arma::vec3{L/2., 0., -T/2.};
            double Iroll = 2.*(L*B*B*B/12. + A1*yc*yc), Ipitch = 2.*B*L*L*L/12.;
            ref.I = arma::vec3{ std::min(Iroll,Ipitch), std::max(Iroll,Ipitch), Iroll+Ipitch };
            ref.M = ref.B + arma::vec3{0,0,1}*(ref.I.min()/ref.V);

            auto hs = hydrostatics("", stlExpr(catstl), "[0,0,0]", "EZ");
            compare(hs, ref, 1e-10, "STL catamaran vs analytic");
        }

        // ===== curved hull: sphere, BRep vs. its STL export
        {
            auto m = std::make_shared<cad::Model>();
            std::string scr="s=Sphere([0.3,0.1,0], 2);\n";
            int failloc=-1;
            if (!parseISCADModel(scr, m.get(), &failloc))
                throw insight::Exception("Parser failed");
            auto spherestl = dir/"sphere.stl";
            m->lookupModelstep("s")->exportSTL(spherestl, 1e-4);

            auto sr = analyseTriangulatedSurface(loadSTL(spherestl)->shape());
            std::cout<<sr.summary();
            check(sr.pieces.size()==1 && sr.pieces[0].closed(), "sphere STL: one closed piece");

            for (std::string ps: {"[0,0,0]", "[0,0,0.4]", "[0,0,-0.6]"})
            {
                auto hs = hydrostatics("", stlExpr(spherestl), ps, "[0,0.2,1]");
                auto hsbrep = hydrostatics(scr, "s", ps, "[0,0.2,1]");
                compare(hs, hsbrep, 2e-3, "STL sphere vs BRep, psurf="+ps);
            }
        }

        // ===== check for pieces of the triangulated surface
        {
            auto analyse = [&](const std::string& name, const std::vector<Tri>& tris)
            {
                auto fn = dir/(name+".stl");
                writeSTL(fn, tris);
                auto s = loadSTL(fn);
                auto r = analyseTriangulatedSurface(s->shape());
                std::cout<<"== "<<name<<":\n"<<r.summary();
                return std::make_pair(r, fn);
            };
            auto join = [](std::vector<Tri> a, const std::vector<Tri>& b)
            {
                a.insert(a.end(), b.begin(), b.end());
                return a;
            };
            auto hydrostaticsThrows = [&](const boost::filesystem::path& fn)
            {
                try { hydrostatics("", stlExpr(fn), "[0,0,0]", "EZ"); }
                catch (const std::exception& e)
                {
                    std::cout<<"thrown as expected: "<<e.what()<<std::endl;
                    return true;
                }
                return false;
            };

            auto small = boxTriangles({1., -0.5, -0.5}, {1., 1., 1.});

            {
                auto r = analyse("single", box).first;
                check(r.pieces.size()==1, "single box: one piece (split nodes merged)");
                check(r.pieces[0].closed(), "single box: closed");
                check(isCloseRel(r.pieces[0].signedVolume, L*B*H, 1e-12), "single box: volume");
                check(r.validVolumeBoundary(), "single box: valid");
            }
            {
                auto r = analyse("separate",
                                 join(boxTriangles({0., -3., -1.}, {L, B, H}),
                                      boxTriangles({0., 1., -1.}, {L, B, H})) ).first;
                check(r.pieces.size()==2, "catamaran: two pieces");
                check(r.validVolumeBoundary(), "catamaran: valid");
            }
            {
                auto rf = analyse("intersecting",
                                  join(box, boxTriangles({3., -0.5, -0.5}, {3., 1., 1.})) );
                auto& r=rf.first;
                check(r.pieces.size()==2, "intersecting boxes: two pieces");
                check(r.intersectingPieces.size()==1
                      && r.intersectingPieces[0]==std::make_pair(0,1),
                      "intersecting boxes: intersection detected");
                check(!r.validVolumeBoundary(), "intersecting boxes: invalid");
                check(hydrostaticsThrows(rf.second), "intersecting boxes: Hydrostatics throws");
            }
            {
                auto rf = analyse("nested", join(box, small));
                auto& r=rf.first;
                check(r.intersectingPieces.empty(), "nested boxes: no surface intersection");
                check(r.overlappingPieces.size()==1
                      && r.overlappingPieces[0]==std::make_pair(1,0),
                      "nested boxes: double counted volume detected");
                check(hydrostaticsThrows(rf.second), "nested boxes: Hydrostatics throws");
            }
            {
                auto rf = analyse("cavity", join(box, flipped(small)));
                auto& r=rf.first;
                check(r.validVolumeBoundary(), "cavity: valid");

                auto hs = hydrostatics("", stlExpr(rf.second), "[0,0,0]", "EZ");
                const double Vc=0.5; // submerged part of the cavity
                double V=L*B*1.-Vc;
                check(isCloseRel(hs.V, V, 1e-10), "cavity: V");
                arma::vec3 Bref{
                    (L*B*1.*L/2. - Vc*1.5)/V,
                    0.,
                    (L*B*1.*(-0.5) - Vc*(-0.25))/V };
                check(isCloseVec(hs.B, Bref, 1e-10), "cavity: B");
                check(isCloseRel(hs.I.min(), L*B*B*B/12.-1./12., 1e-10), "cavity: I roll");
            }
            {
                auto rf = analyse("inverted_neighbour",
                                  join(box, flipped(boxTriangles({0., 3., -1.}, {L, B, H}))) );
                auto& r=rf.first;
                check(r.overlappingPieces.size()==1
                      && r.overlappingPieces[0]==std::make_pair(1,-1),
                      "inverted piece outside material detected");
                check(hydrostaticsThrows(rf.second), "inverted neighbour: Hydrostatics throws");
            }
            {
                auto open = box;
                open.erase(open.begin()+2);
                auto rf = analyse("openbox", open);
                auto& r=rf.first;
                check(r.pieces.size()==1 && !r.pieces[0].closed()
                      && r.pieces[0].nBoundaryEdges==3, "open box: 3 boundary edges");
                check(r.validVolumeBoundary(), "open box: no piece conflict");
                check(!hydrostaticsThrows(rf.second), "open box: Hydrostatics only warns");
            }
        }

        // ===== error handling
        {
            auto s = loadSTL(boxstl);
            bool thrown=false;
            try { computeDiscreteHydrostatics(s->shape(), arma::vec3{0,0,-5}, arma::vec3{0,0,1}); }
            catch (const insight::Exception& e) { thrown=true; std::cout<<e.what()<<std::endl; }
            check(thrown, "hull above water plane throws");

            auto r = computeDiscreteHydrostatics(s->shape(), arma::vec3{0,0,0}, arma::vec3{0,0,1});
            check(r.closureError < 1e-12, "closed box: closure error zero");
            check(isCloseRel(r.Vtotal, L*B*H, 1e-12), "closed box: total volume");
            check(isCloseRel(r.Awp, L*B, 1e-12), "closed box: waterplane area");

            auto open = box;
            open.erase(open.begin()+2); // remove one triangle of the x=L end face
            auto openstl = dir/"open.stl";
            writeSTL(openstl, open);
            auto so = loadSTL(openstl);
            auto ro = computeDiscreteHydrostatics(so->shape(), arma::vec3{0,0,0}, arma::vec3{0,0,1});
            std::cout<<"open box closure error "<<ro.closureError<<std::endl;
            check(ro.closureError > 1e-3, "open box: closure error detected");
        }

        boost::filesystem::remove_all(dir);
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
