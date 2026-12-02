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

#include "discretehydrostatics.h"

#include "base/exception.h"

#include "BRep_Tool.hxx"
#include "Poly_Triangulation.hxx"
#include "TopExp_Explorer.hxx"
#include "TopoDS.hxx"
#include "TopoDS_Face.hxx"
#include "TopLoc_Location.hxx"

#include "BRep_Builder.hxx"
#include "BRepExtrema_SelfIntersection.hxx"
#include "Bnd_Box.hxx"
#include "Standard_Version.hxx"
#if OCC_VERSION_MAJOR<8
#include "TColStd_MapIteratorOfPackedMapOfInteger.hxx"
typedef TColStd_MapIteratorOfPackedMapOfInteger PackedMapIterator;
#else
#include "TColStd_PackedMapOfInteger.hxx"
typedef TColStd_PackedMapOfInteger::Iterator PackedMapIterator;
#endif
#include "TopoDS_Compound.hxx"

#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <unordered_map>

namespace insight
{
namespace cad
{


namespace
{

struct P
{
  double x, y, z;
};

P operator-(const P& a, const P& b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
P mid(const P& a, const P& b) { return {0.5*(a.x+b.x), 0.5*(a.y+b.y), 0.5*(a.z+b.z)}; }
P cross(const P& a, const P& b)
{
  return { a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x };
}


/**
 * accumulated surface integrals of f*n_z over the submerged part,
 * in the water plane frame (z=0 is the water plane, z>0 is above water)
 */
struct Sums
{
  double V=0;                  // int z nz dA = V
  double Mx=0, My=0, Mz=0;     // int (xz, yz, z^2/2) nz dA = int (x,y,z) dV
  double S=0;                  // int nz dA = -A_wp
  double Sx=0, Sy=0;           // int (x,y) nz dA = -int (x,y) dA_wp
  double Sxx=0, Syy=0, Sxy=0;  // int (x^2,y^2,xy) nz dA = -int (...) dA_wp

  /**
   * add triangle a,b,c. Integrands are at most quadratic, so the
   * edge-midpoint rule is exact.
   */
  void add(const P& a, const P& b, const P& c)
  {
    double nzA = 0.5*cross(b-a, c-a).z;  // n_z * area
    if (nzA==0.) return;
    double w = nzA/3.;
    for (const P& m: { mid(a,b), mid(b,c), mid(c,a) })
    {
      V += w*m.z;
      Mx += w*m.x*m.z;
      My += w*m.y*m.z;
      Mz += w*0.5*m.z*m.z;
      S += w;
      Sx += w*m.x;
      Sy += w*m.y;
      Sxx += w*m.x*m.x;
      Syy += w*m.y*m.y;
      Sxy += w*m.x*m.y;
    }
  }

  /**
   * add the part of triangle a,b,c with z<=0
   */
  void addClipped(const P& a, const P& b, const P& c)
  {
    std::array<P,3> t{a, b, c};
    std::array<P,4> poly;
    int np=0;
    for (int i=0; i<3; ++i)
    {
      const P& p = t[i];
      const P& q = t[(i+1)%3];
      bool pin = p.z<=0., qin = q.z<=0.;
      if (pin) poly[np++]=p;
      if (pin!=qin)
      {
        double s = p.z/(p.z-q.z);
        poly[np++] = P{ p.x+s*(q.x-p.x), p.y+s*(q.y-p.y), 0. };
      }
    }
    for (int i=1; i+1<np; ++i)
    {
      add(poly[0], poly[i], poly[i+1]);
    }
  }
};




/**
 * all triangles of all face triangulations, in global coordinates,
 * oriented according to the face orientation.
 * Node indices are 0-based, nodes are not merged.
 */
struct TriangleSoup
{
  std::vector<gp_Pnt> nodes;
  std::vector<std::array<int,3> > triangles;
};


TriangleSoup collectTriangles(const TopoDS_Shape& s)
{
  TriangleSoup r;
  for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next())
  {
    const TopoDS_Face& f = TopoDS::Face(ex.Current());
    TopLoc_Location loc;
    Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(f, loc);
    if (tri.IsNull())
    {
      throw insight::Exception(
            "triangulated surface: face without triangulation encountered!" );
    }
    gp_Trsf tr = loc.Transformation();
    bool reversed = (f.Orientation()==TopAbs_REVERSED);

    int ofs = r.nodes.size();
    for (int i=1; i<=tri->NbNodes(); ++i)
    {
      r.nodes.push_back(tri->Node(i).Transformed(tr));
    }

    for (int i=1; i<=tri->NbTriangles(); ++i)
    {
      Standard_Integer n1, n2, n3;
      tri->Triangle(i).Get(n1, n2, n3);
      if (reversed) std::swap(n2, n3);
      r.triangles.push_back({ofs+n1-1, ofs+n2-1, ofs+n3-1});
    }
  }
  return r;
}

}




DiscreteHydrostaticsResult computeDiscreteHydrostatics
(
  const TopoDS_Shape& s,
  const arma::mat& psurf,
  const arma::mat& nsurf
)
{
  // water plane frame
  arma::mat ez = nsurf/arma::norm(nsurf,2);
  arma::mat t = std::fabs(ez(0))<0.9 ? arma::mat{1.,0.,0.} : arma::mat{0.,1.,0.};
  t=arma::vectorise(t);
  arma::mat ex = t - arma::dot(t,ez)*ez;
  ex /= arma::norm(ex,2);
  arma::mat ey = arma::cross(ez, ex);

  auto toLocal = [&](const gp_Pnt& gp) -> P
  {
    double d[3] = { gp.X()-psurf(0), gp.Y()-psurf(1), gp.Z()-psurf(2) };
    return {
      d[0]*ex(0)+d[1]*ex(1)+d[2]*ex(2),
      d[0]*ey(0)+d[1]*ey(1)+d[2]*ey(2),
      d[0]*ez(0)+d[1]*ez(1)+d[2]*ez(2)
    };
  };

  Sums sub;
  double Vtot=0., Atot=0.;
  P Asum{0,0,0};
  size_t nTri=0;

  TriangleSoup soup = collectTriangles(s);

  std::vector<P> nodes(soup.nodes.size());
  for (size_t i=0; i<nodes.size(); ++i)
  {
    nodes[i]=toLocal(soup.nodes[i]);
  }

  {
    for (const auto& t: soup.triangles)
    {
      const P &a=nodes[t[0]], &b=nodes[t[1]], &c=nodes[t[2]];

      P av = cross(b-a, c-a);
      Asum.x+=0.5*av.x; Asum.y+=0.5*av.y; Asum.z+=0.5*av.z;
      Atot += 0.5*std::sqrt(av.x*av.x+av.y*av.y+av.z*av.z);
      // enclosed volume of the complete surface: int z nz dA (exact, linear integrand)
      Vtot += 0.5*av.z*(a.z+b.z+c.z)/3.;

      sub.addClipped(a, b, c);
      ++nTri;
    }
  }

  if (nTri==0)
  {
    throw insight::Exception("discrete hydrostatics: no triangles found!");
  }

  // inward oriented triangulation => flip
  double sgn = Vtot<0. ? -1. : 1.;

  DiscreteHydrostaticsResult r;
  r.nTriangles = nTri;
  r.Vtotal = sgn*Vtot;
  r.closureError =
      std::sqrt(Asum.x*Asum.x+Asum.y*Asum.y+Asum.z*Asum.z) / std::max(Atot, 1e-300);

  r.V = sgn*sub.V;
  if (r.V <= 0.)
  {
    throw insight::Exception(
          "discrete hydrostatics: the hull is not submerged (V=%g)!", r.V );
  }

  auto toGlobal = [&](double x, double y, double z) -> arma::mat
  {
    return psurf + x*ex + y*ey + z*ez;
  };

  r.B = toGlobal( sgn*sub.Mx/r.V, sgn*sub.My/r.V, sgn*sub.Mz/r.V );

  // water plane properties: int_wp g dA = - int_sub g nz dA
  r.Awp = -sgn*sub.S;
  if (r.Awp <= 0.)
  {
    throw insight::Exception(
          "discrete hydrostatics: the hull does not intersect the water plane (A_wp=%g)!", r.Awp );
  }
  double cx = -sgn*sub.Sx/r.Awp, cy = -sgn*sub.Sy/r.Awp;
  r.Cwp = toGlobal(cx, cy, 0.);

  double Jxx = -sgn*sub.Sxx - r.Awp*cx*cx;  // int x'^2 dA about centroid
  double Jyy = -sgn*sub.Syy - r.Awp*cy*cy;
  double Jxy = -sgn*sub.Sxy - r.Awp*cx*cy;

  arma::mat Itens = {
    { Jyy,  -Jxy, 0. },
    { -Jxy, Jxx,  0. },
    { 0.,   0.,   Jxx+Jyy }
  };
  arma::vec ev = arma::eig_sym(Itens);
  r.Iwp = ev;

  return r;
}




bool TriangulatedSurfacePiece::closed() const
{
  return nBoundaryEdges==0 && nNonManifoldEdges==0 && nMisorientedEdges==0;
}




bool TriangulatedSurfaceReport::validVolumeBoundary() const
{
  return intersectingPieces.empty() && overlappingPieces.empty();
}




std::vector<int> TriangulatedSurfaceReport::openPieces() const
{
  std::vector<int> r;
  for (size_t i=0; i<pieces.size(); ++i)
    if (!pieces[i].closed()) r.push_back(i);
  return r;
}




std::string TriangulatedSurfaceReport::summary() const
{
  std::ostringstream os;
  os << pieces.size() << " surface piece(s):\n";
  for (size_t i=0; i<pieces.size(); ++i)
  {
    const auto& p=pieces[i];
    os << "  #" << i
       << ": " << p.nTriangles << " triangles"
       << ", area " << p.area
       << ", volume " << p.signedVolume
       << ", " << (p.closed() ? "closed" : "OPEN");
    if (!p.closed())
    {
      os << " (" << p.nBoundaryEdges << " boundary, "
         << p.nNonManifoldEdges << " non-manifold, "
         << p.nMisorientedEdges << " misoriented edges)";
    }
    os << ", bbox [" << p.bbMin(0) << " " << p.bbMin(1) << " " << p.bbMin(2)
       << "] - [" << p.bbMax(0) << " " << p.bbMax(1) << " " << p.bbMax(2) << "]\n";
  }
  if (nDegenerateTriangles)
  {
    os << nDegenerateTriangles << " degenerate triangles ignored\n";
  }
  for (const auto& ip: intersectingPieces)
  {
    os << "pieces #" << ip.first << " and #" << ip.second
       << " intersect or touch each other\n";
  }
  for (const auto& op: overlappingPieces)
  {
    if (op.second<0)
    {
      os << "piece #" << op.first << " has inverted orientation (cavity),"
            " but is not located inside any material\n";
    }
    else
    {
      os << "piece #" << op.first << " lies inside piece #" << op.second
         << " such that volume is counted twice"
            " (or a cavity is located outside of the material)\n";
    }
  }
  if (!validVolumeBoundary())
  {
    os << "The pieces need to be merged into the boundary of a single volume"
          " (Boolean union). Note that pieces which only touch are also reported.\n";
  }
  return os.str();
}




namespace
{

struct UnionFind
{
  std::vector<int> parent;
  UnionFind(size_t n) : parent(n) { std::iota(parent.begin(), parent.end(), 0); }
  int find(int i)
  {
    while (parent[i]!=i) { parent[i]=parent[parent[i]]; i=parent[i]; }
    return i;
  }
  void unite(int a, int b)
  {
    a=find(a); b=find(b);
    if (a!=b) parent[std::max(a,b)]=std::min(a,b);
  }
};


/**
 * winding number of closed oriented triangle set around point p
 * (sum of signed solid angles / 4pi, Van Oosterom & Strackee)
 */
double windingNumber
(
  const gp_XYZ& p,
  const std::vector<gp_XYZ>& nodes,
  const std::vector<std::array<int,3> >& tris,
  const std::vector<int>& triIdx
)
{
  double omega=0.;
  for (int ti: triIdx)
  {
    const auto& t=tris[ti];
    gp_XYZ a=nodes[t[0]]-p, b=nodes[t[1]]-p, c=nodes[t[2]]-p;
    double la=a.Modulus(), lb=b.Modulus(), lc=c.Modulus();
    double num = a.Dot(b.Crossed(c));
    double den = la*lb*lc + a.Dot(b)*lc + a.Dot(c)*lb + b.Dot(c)*la;
    omega += 2.*std::atan2(num, den);
  }
  return omega/(4.*M_PI);
}

}




TriangulatedSurfaceReport analyseTriangulatedSurface
(
  const TopoDS_Shape& s,
  double relMergeTol
)
{
  TriangulatedSurfaceReport r;

  TriangleSoup soup = collectTriangles(s);
  if (soup.triangles.empty())
  {
    throw insight::Exception("triangulated surface: no triangles found!");
  }

  // ===== merge coincident nodes (spatial hash)
  Bnd_Box bb;
  for (const auto& n: soup.nodes) bb.Add(n);
  const double mergeTol = std::max(
        1e-300, relMergeTol*bb.CornerMax().Distance(bb.CornerMin()) );
  const double cellSize = 2.*mergeTol;

  struct CellHash
  {
    size_t operator()(const std::array<long long,3>& c) const
    {
      return std::hash<long long>()(c[0]*73856093LL ^ c[1]*19349663LL ^ c[2]*83492791LL);
    }
  };
  std::unordered_map<std::array<long long,3>, std::vector<int>, CellHash> grid;
  std::vector<gp_XYZ> nodes;
  std::vector<int> nodeMap(soup.nodes.size());

  for (size_t i=0; i<soup.nodes.size(); ++i)
  {
    const gp_XYZ p=soup.nodes[i].XYZ();
    std::array<long long,3> c{
      (long long)std::floor(p.X()/cellSize),
      (long long)std::floor(p.Y()/cellSize),
      (long long)std::floor(p.Z()/cellSize) };
    int found=-1;
    for (long long di=-1; di<=1 && found<0; ++di)
      for (long long dj=-1; dj<=1 && found<0; ++dj)
        for (long long dk=-1; dk<=1 && found<0; ++dk)
        {
          auto gi=grid.find({c[0]+di, c[1]+dj, c[2]+dk});
          if (gi!=grid.end())
            for (int idx: gi->second)
              if ((nodes[idx]-p).Modulus()<mergeTol) { found=idx; break; }
        }
    if (found<0)
    {
      found=nodes.size();
      nodes.push_back(p);
      grid[c].push_back(found);
    }
    nodeMap[i]=found;
  }

  // ===== merged triangles, drop degenerate ones
  std::vector<std::array<int,3> > tris;
  tris.reserve(soup.triangles.size());
  for (const auto& t: soup.triangles)
  {
    std::array<int,3> m{nodeMap[t[0]], nodeMap[t[1]], nodeMap[t[2]]};
    if (m[0]==m[1] || m[1]==m[2] || m[0]==m[2])
      r.nDegenerateTriangles++;
    else
      tris.push_back(m);
  }

  // ===== edge map: sorted node pair -> (triangle, forward direction)
  std::map<std::pair<int,int>, std::vector<std::pair<int,bool> > > edges;
  for (size_t ti=0; ti<tris.size(); ++ti)
  {
    for (int k=0; k<3; ++k)
    {
      int a=tris[ti][k], b=tris[ti][(k+1)%3];
      edges[{std::min(a,b), std::max(a,b)}].push_back({int(ti), a<b});
    }
  }

  // ===== connected pieces
  UnionFind uf(tris.size());
  for (const auto& e: edges)
  {
    for (size_t j=1; j<e.second.size(); ++j)
      uf.unite(e.second[0].first, e.second[j].first);
  }

  std::map<int,int> rootToPiece;
  std::vector<int> triPiece(tris.size());
  std::vector<std::vector<int> > pieceTris;
  for (size_t ti=0; ti<tris.size(); ++ti)
  {
    int root=uf.find(ti);
    auto ins=rootToPiece.insert({root, int(pieceTris.size())});
    if (ins.second) pieceTris.push_back({});
    triPiece[ti]=ins.first->second;
    pieceTris[triPiece[ti]].push_back(ti);
  }
  const int nPieces=pieceTris.size();
  r.pieces.resize(nPieces);

  for (const auto& e: edges)
  {
    auto& p = r.pieces[triPiece[e.second[0].first]];
    const auto& uses=e.second;
    if (uses.size()==1) p.nBoundaryEdges++;
    else if (uses.size()>2) p.nNonManifoldEdges++;
    else if (uses[0].second==uses[1].second) p.nMisorientedEdges++;
  }

  for (int pi=0; pi<nPieces; ++pi)
  {
    auto& p=r.pieces[pi];
    Bnd_Box pbb;
    for (int ti: pieceTris[pi])
      for (int k=0; k<3; ++k) pbb.Add(gp_Pnt(nodes[tris[ti][k]]));
    double x0,y0,z0,x1,y1,z1;
    pbb.Get(x0,y0,z0,x1,y1,z1);
    p.bbMin=arma::vec3{x0,y0,z0};
    p.bbMax=arma::vec3{x1,y1,z1};
    gp_XYZ ctr(0.5*(x0+x1), 0.5*(y0+y1), 0.5*(z0+z1));

    p.nTriangles=pieceTris[pi].size();
    for (int ti: pieceTris[pi])
    {
      gp_XYZ a=nodes[tris[ti][0]]-ctr, b=nodes[tris[ti][1]]-ctr, c=nodes[tris[ti][2]]-ctr;
      gp_XYZ av=(b-a).Crossed(c-a);
      p.area += 0.5*av.Modulus();
      p.signedVolume += a.Dot(b.Crossed(c))/6.;
    }
  }

  // ===== surface intersections between pieces
  if (nPieces>1)
  {
    BRep_Builder bb;
    TopoDS_Compound comp;
    bb.MakeCompound(comp);
    for (int pi=0; pi<nPieces; ++pi)
    {
      std::map<int,int> localNode;
      for (int ti: pieceTris[pi])
        for (int k=0; k<3; ++k)
          localNode.insert({tris[ti][k], int(localNode.size())+1});

      Handle(Poly_Triangulation) pt =
          new Poly_Triangulation(localNode.size(), pieceTris[pi].size(), Standard_False);
      for (const auto& ln: localNode)
        pt->SetNode(ln.second, gp_Pnt(nodes[ln.first]));
      int i=1;
      for (int ti: pieceTris[pi])
      {
        pt->ChangeTriangle(i++) = Poly_Triangle(
                          localNode[tris[ti][0]],
                          localNode[tris[ti][1]],
                          localNode[tris[ti][2]] );
      }
      TopoDS_Face f;
      bb.MakeFace(f, pt);
      bb.Add(comp, f);
    }

    BRepExtrema_SelfIntersection si(comp, 0.);
    si.Perform();
    if (!si.IsDone())
    {
      throw insight::Exception(
            "triangulated surface: intersection test between surface pieces failed!");
    }
    std::set<std::pair<int,int> > ipairs;
    for (NCollection_DataMap<int, TColStd_PackedMapOfInteger>::Iterator it(si.OverlapElements());
         it.More(); it.Next())
    {
      int a = it.Key();
      for (PackedMapIterator j(it.Value()); j.More(); j.Next())
      {
        int b = j.Key();
        if (a!=b) ipairs.insert({std::min(a,b), std::max(a,b)});
      }
    }
    r.intersectingPieces.assign(ipairs.begin(), ipairs.end());
  }

  // ===== nesting of closed, non-intersecting pieces
  if (nPieces>1)
  {
    std::set<std::pair<int,int> > ipairs(
          r.intersectingPieces.begin(), r.intersectingPieces.end());

    // global orientation, as in the hydrostatics evaluation
    double Vtot=0.;
    for (const auto& p: r.pieces) Vtot+=p.signedVolume;
    double sgn = Vtot<0. ? -1. : 1.;

    auto bbInside = [&](int a, int b)
    {
      const auto &A=r.pieces[a], &B=r.pieces[b];
      for (int k=0; k<3; ++k)
        if (A.bbMin(k)<B.bbMin(k)-mergeTol || A.bbMax(k)>B.bbMax(k)+mergeTol)
          return false;
      return true;
    };

    for (int a=0; a<nPieces; ++a)
    {
      if (!r.pieces[a].closed()) continue;
      const gp_XYZ& pa = nodes[tris[pieceTris[a][0]][0]];

      int depth=0;
      std::vector<int> containers;
      for (int b=0; b<nPieces; ++b)
      {
        if (a==b || !r.pieces[b].closed()) continue;
        if (ipairs.count({std::min(a,b), std::max(a,b)})) continue;
        if (!bbInside(a,b)) continue;

        int w = int(std::lround( sgn*windingNumber(pa, nodes, tris, pieceTris[b]) ));
        if (w!=0)
        {
          depth+=w;
          containers.push_back(b);
        }
      }

      int sa = sgn*r.pieces[a].signedVolume<0. ? -1 : 1;
      auto valid = [](int w) { return w==0 || w==1; };
      if (!valid(depth) || !valid(depth+sa))
      {
        if (containers.empty())
          r.overlappingPieces.push_back({a, -1}); // inverted piece outside of material
        for (int b: containers)
          r.overlappingPieces.push_back({a, b});
      }
    }
  }

  return r;
}


}
}
