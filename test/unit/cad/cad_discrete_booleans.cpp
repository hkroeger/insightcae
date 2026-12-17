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
 * Boolean operations (union, subtract, intersection) on discrete (STL) geometry
 * through the CGAL code path of the cad boolean features,
 * extrusion of discrete geometry and the discrete geometry helper functions.
 */

#include "base/exception.h"
#include "base/boost_include.h"

#include "cadfeatures.h"
#include "cadfeatures/stl.h"
#include "cadparameters/constantvector.h"
#include "cadparameters/constantscalar.h"
#include "cadfeatures/extrusion.h"
#include "discretegeometry.h"
#include "featurecache.h"

#include "vtkMassProperties.h"
#include "vtkTriangleFilter.h"

#include <cmath>
#include <fstream>
#include <iostream>

using namespace insight;
using namespace insight::cad;
namespace fs = boost::filesystem;


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}

bool isClose(double a, double b, double tol)
{
    return std::fabs(a-b) <= tol;
}


typedef std::array<arma::vec3,3> STLTriangle;


/**
 * outward oriented triangles of an axis parallel box
 */
std::vector<STLTriangle> boxTriangles(const arma::vec3& p0, const arma::vec3& L)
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
    std::vector<STLTriangle> t;
    for (auto& f: q)
    {
        t.push_back({c(f[0]), c(f[1]), c(f[2])});
        t.push_back({c(f[0]), c(f[2]), c(f[3])});
    }
    return t;
}


/**
 * horizontal square sheet at height z, normals pointing in +z (or -z, if flipped)
 */
std::vector<STLTriangle> sheetTriangles(double z, double xy0, double xy1, bool flip)
{
    arma::vec3
        a{xy0, xy0, z}, b{xy1, xy0, z},
        c{xy1, xy1, z}, d{xy0, xy1, z};
    std::vector<STLTriangle> t{ {a,b,c}, {a,c,d} };
    if (flip)
        for (auto& tt: t) std::swap(tt[1], tt[2]);
    return t;
}


void writeSTL(const fs::path& fn, const std::vector<STLTriangle>& tris)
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


double volume(FeaturePtr f)
{
    auto tri = vtkSmartPointer<vtkTriangleFilter>::New();
    tri->SetInputData(discreteSurface(*f));
    auto mp = vtkSmartPointer<vtkMassProperties>::New();
    mp->SetInputConnection(tri->GetOutputPort());
    mp->Update();
    return mp->GetVolume();
}


arma::mat bounds(FeaturePtr f)
{
    double b[6];
    auto pd=discreteSurface(*f);
    pd->GetBounds(b);
    std::cout<<"surface with "<<pd->GetNumberOfCells()<<" cells, z range "<<b[4]<<" ... "<<b[5]<<std::endl;
    arma::mat bb(3,2);
    for (int i=0; i<3; ++i)
    {
        bb(i,0)=b[2*i];
        bb(i,1)=b[2*i+1];
    }
    return bb;
}


FeatureCache::Limits retainAll()
{
    auto l=FeatureCache::Limits::fromEnvironment();
    l.minBuildTime=0.;
    l.maxOrphanMemory=1024*1024*1024;
    l.maxOrphans=1000;
    l.maxOrphanAge=0.;
    return l;
}




int main(int, char*[])
{
    try
    {
        auto dir = fs::temp_directory_path()/fs::unique_path("cad_discrete_booleans-%%%%-%%%%");
        fs::create_directories(dir);

        // A: unit cube, B: box protruding from A in x, inside A in y and z
        auto fA = dir/"A.stl", fB = dir/"B.stl";
        writeSTL(fA, boxTriangles({0,0,0}, {1,1,1}));
        writeSTL(fB, boxTriangles({0.5,0.25,0.25}, {1,0.5,0.5}));

        const double VA=1., VB=0.25, VAB=0.125, tol=1e-9;

        {
            auto A=STL::create(fA), B=STL::create(fB);

            check(isClose(volume(A), VA, tol), "volume of A");

            auto U = A | B;
            check(isDiscrete(*U), "union is discrete");
            check(isClose(volume(U), VA+VB-VAB, tol), "volume of union");

            auto D = A - B;
            check(isDiscrete(*D), "difference is discrete");
            check(isClose(volume(D), VA-VAB, tol), "volume of difference");

            auto I = A & B;
            check(isDiscrete(*I), "intersection is discrete");
            check(isClose(volume(I), VAB, tol), "volume of intersection");
        }

        // mixed: discrete minus B-Rep
        {
            auto A=STL::create(fA);
            auto Bbrep = Box::create(
                matconst(vec3(0.5,0.25,0.25)),
                matconst(vec3(1,0,0)),
                matconst(vec3(0,0.5,0)),
                matconst(vec3(0,0,0.5)) );
            auto D = A - Bbrep;
            check(isDiscrete(*D), "mixed difference is discrete");
            check(isClose(volume(D), VA-VAB, 1e-6), "volume of mixed difference");

            // the B-Rep path is not affected
            auto Abrep = Box::create(
                matconst(vec3(0,0,0)),
                matconst(vec3(1,0,0)),
                matconst(vec3(0,1,0)),
                matconst(vec3(0,0,1)) );
            auto Dbrep = Abrep - Bbrep;
            check(!isDiscrete(*Dbrep), "B-Rep difference is not discrete");
            check(isClose(Dbrep->modelVolume(), VA-VAB, 1e-9), "volume of B-Rep difference");
        }

        // clipping a closed surface by an open sheet
        {
            auto fSup = dir/"sheet_up.stl", fSdown = dir/"sheet_down.stl";
            writeSTL(fSup, sheetTriangles(0.4, -1, 2, false));
            writeSTL(fSdown, sheetTriangles(0.4, -1, 2, true));

            auto A=STL::create(fA);
            const double ztol=1e-6; // STL coordinates are single precision
            auto Sup=STL::create(fSup), Sdown=STL::create(fSdown);

            // normals up: inner side is below
            auto b = bounds(A & Sup);
            check(isClose(b(2,0), 0., ztol) && isClose(b(2,1), 0.4, ztol),
                  "intersection with upward sheet keeps lower part");
            b = bounds(A - Sup);
            check(isClose(b(2,0), 0.4, ztol) && isClose(b(2,1), 1., ztol),
                  "subtraction of upward sheet keeps upper part");

            b = bounds(A & Sdown);
            check(isClose(b(2,0), 0.4, ztol) && isClose(b(2,1), 1., ztol),
                  "intersection with downward sheet keeps upper part");
            b = bounds(A - Sdown);
            check(isClose(b(2,0), 0., ztol) && isClose(b(2,1), 0.4, ztol),
                  "subtraction of downward sheet keeps lower part");

            // union of open parts is a concatenation
            auto U = (A & Sup) | (A - Sup);
            check(isClose(bounds(U)(2,0), 0., ztol) && isClose(bounds(U)(2,1), 1., ztol),
                  "union of clipped parts covers the whole box");
        }


        // extrusion of discrete geometry
        {
            auto fS = dir/"sheet_ex.stl";
            writeSTL(fS, sheetTriangles(0.4, -1, 2, false));
            const double ztol=1e-6;

            auto S=STL::create(fS);
            check(!isClosedSurface(*S), "sheet is not closed");

            auto E = Extrusion::create(S, matconst(vec3(0,0,0.5)), false);
            check(isDiscrete(*E), "extrusion of discrete geometry is discrete");
            check(isClosedSurface(*E), "extrusion of discrete geometry is closed");
            check(isClose(volume(E), 9.*0.5, 1e-6), "volume of discrete extrusion");
            auto b=bounds(E);
            check(isClose(b(2,0), 0.4, ztol) && isClose(b(2,1), 0.9, ztol), "z range of discrete extrusion");
            check(isClose(bounds(E->subshape("frontFace"))(2,1), 0.4, ztol), "front face of discrete extrusion");
            check(isClose(bounds(E->subshape("backFace"))(2,0), 0.9, ztol), "back face of discrete extrusion");

            auto Es = Extrusion::create(S, scalarconst(0.5), false);
            b=bounds(Es);
            check(isClose(b(2,0), 0.4, ztol) && isClose(b(2,1), 0.9, ztol), "discrete extrusion along average normal");

            auto Ec = Extrusion::create(S, matconst(vec3(0,0,0.5)), true);
            b=bounds(Ec);
            check(isClose(b(2,0), 0.15, ztol) && isClose(b(2,1), 0.65, ztol), "centered discrete extrusion");
            check(isClose(volume(Ec), 9.*0.5, 1e-6), "volume of centered discrete extrusion");

            // extruded sheet minus box
            auto A=STL::create(fA);
            auto D = A - E;
            check(isClose(volume(D), 1.-0.5, 1e-6), "box minus discrete extrusion");
        }

        // helper functions
        {
            auto fS = dir/"sheet_h.stl";
            writeSTL(fS, sheetTriangles(0.4, -1, 2, false));
            auto S=discreteSurface(*STL::create(fS));
            auto A=discreteSurface(*STL::create(fA));

            check(isClose(surfaceArea(S), 9., 1e-9), "area of sheet");
            check(isClose(arma::norm(discreteAverageNormal(S)-vec3(0,0,1),2), 0., 1e-9), "average normal of sheet");

            check(isClose(surfaceArea(clipByVolume(S, A, true)), 1., 1e-6), "sheet clipped by volume, inner part");
            check(isClose(surfaceArea(clipByVolume(S, A, false)), 8., 1e-6), "sheet clipped by volume, outer part");

            auto pcs = splitByIntersection(A, S);
            check(pcs.size()==2, "box split by open sheet into two pieces");
            check(isClose(surfaceArea(pcs[0])+surfaceArea(pcs[1]), 6., 1e-6), "area of split pieces");

            auto regs = planarRegions(A, 1.);
            check(regs.size()==6, "box has six planar regions");
            check(isClose(regs[0].area, 1., 1e-9), "area of box face region");

            auto vd = vertexDistances(S, A);
            check(vd.nBoundary==4 && vd.nInterior==0, "boundary vertices of sheet");
            check(isClose(vd.maxAll, std::sqrt(2.), 1e-6), "maximum vertex distance of sheet to box");

            auto hits = rayIntersections(A, vec3(0.5,0.5,0.5), vec3(0,0,-1), 10.);
            check(hits.size()==1 && isClose(hits[0], 0.5, 1e-9), "ray intersection with box");
        }

        // overlap test
        {
            auto fC = dir/"C.stl", fI = dir/"I.stl", fS = dir/"sheet_ov.stl";
            writeSTL(fC, boxTriangles({3,0,0}, {1,1,1}));        // disjoint from A
            writeSTL(fI, boxTriangles({0.25,0.25,0.25}, {0.5,0.5,0.5})); // inside A
            writeSTL(fS, sheetTriangles(0.4, -1, 2, false));      // crosses A

            auto A=STL::create(fA), B=STL::create(fB), C=STL::create(fC),
                 I=STL::create(fI), S=STL::create(fS);

            check(!overlaps(*A, *C), "disjoint boxes do not overlap");
            check(overlaps(*A, *B), "intersecting boxes overlap");
            check(overlaps(*A, *I) && overlaps(*I, *A), "contained box overlaps");
            check(overlaps(*A, *S), "sheet crossing a box overlaps");

            auto cyl = Cylinder::create(
                matconst(vec3(0.5,0.5,-1)), matconst(vec3(0.5,0.5,2)),
                scalarconst(0.2), false, false );
            check(overlaps(*A, *cyl), "B-Rep cylinder through a discrete box overlaps");
            auto cyl2 = Cylinder::create(
                matconst(vec3(2,0.5,-1)), matconst(vec3(2,0.5,2)),
                scalarconst(0.2), false, false );
            check(!overlaps(*A, *cyl2), "B-Rep cylinder beside a discrete box does not overlap");
        }

        // caching of discrete booleans
        {
            cache.clear();
            cache.setLimits(retainAll());

            auto D1 = STL::create(fA) - STL::create(fB);
            auto s1 = D1->shape();

            auto D2 = STL::create(fA) - STL::create(fB);
            check(D2->shape().IsSame(s1), "identical discrete boolean is restored from cache");

            // modified input file: the result must be recomputed
            fs::last_write_time(fB, fs::last_write_time(fB)+10);
            auto D3 = STL::create(fA) - STL::create(fB);
            check(!D3->shape().IsSame(s1), "discrete boolean is recomputed after input file change");
        }

        fs::remove_all(dir);
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
