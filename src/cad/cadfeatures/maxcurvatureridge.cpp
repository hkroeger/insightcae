#include "maxcurvatureridge.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

#include "BRepAdaptor_Surface.hxx"
#include "BRepLProp_SLProps.hxx"
#include "BRep_Tool.hxx"
#include "BRepBndLib.hxx"
#include "BRepBuilderAPI_MakeEdge.hxx"
#include "BRepLib.hxx"
#include "Bnd_Box.hxx"
#include "GeomAPI_ProjectPointOnSurf.hxx"
#include "Geom2dAPI_Interpolate.hxx"
#include "Geom2d_BSplineCurve.hxx"
#include "Geom_Surface.hxx"
#include "Precision.hxx"
#include "Standard_Failure.hxx"
#include "TColgp_HArray1OfPnt2d.hxx"
#include "TopLoc_Location.hxx"
#include "gp_Vec.hxx"
#include "gp_Dir.hxx"
#include "gp_XY.hxx"

namespace insight {
namespace cad {

namespace {


/**
 * Evaluation of curvature properties of a face.
 * All directions are converted from 3D into the parameter space
 * such that a unit length in the returned uv direction corresponds to
 * (approximately) a unit length on the surface.
 */
class FaceCurvature
{
  BRepAdaptor_Surface surf_;
  BRepLProp_SLProps props_;

public:
  double u1, u2, v1, v2;

  FaceCurvature(const FaceCurvature&) = delete;
  FaceCurvature& operator=(const FaceCurvature&) = delete;

  FaceCurvature(const TopoDS_Face& f)
    : surf_(f, true),
      props_(surf_, 2, Precision::Confusion())
  {
    u1=surf_.FirstUParameter();
    u2=surf_.LastUParameter();
    v1=surf_.FirstVParameter();
    v2=surf_.LastVParameter();
  }

  bool inside(const gp_XY& uv) const
  {
    return (uv.X()>=u1) && (uv.X()<=u2) && (uv.Y()>=v1) && (uv.Y()<=v2);
  }

  gp_Pnt value(const gp_XY& uv) const
  {
    return surf_.Value(uv.X(), uv.Y());
  }

  /**
   * Maximum curvature magnitude at uv.
   * Returns a negative value, if the curvature is not defined or uv is outside the bounds.
   */
  double curvature(const gp_XY& uv)
  {
    if (!inside(uv)) return -1.;
    try
    {
      props_.SetParameters(uv.X(), uv.Y());
      if (!props_.IsCurvatureDefined()) return -1.;
      return std::max(std::fabs(props_.MaxCurvature()), std::fabs(props_.MinCurvature()));
    }
    catch (const Standard_Failure&)
    {
      return -1.;
    }
  }

  /**
   * Computes the uv directions of maximum and minimum curvature magnitude at uv
   * (scaled to unit length on the surface) and the 3D direction of minimum curvature.
   * Returns false, if the curvature is undefined.
   */
  bool directions(const gp_XY& uv, gp_XY& uvMax, gp_XY& uvMin, gp_Dir& dirMin3d)
  {
    if (!inside(uv)) return false;
    try
    {
      props_.SetParameters(uv.X(), uv.Y());
      if (!props_.IsCurvatureDefined()) return false;

      gp_Dir dmax, dmin;
      props_.CurvatureDirections(dmax, dmin);
      // CurvatureDirections returns the directions of the algebraic max/min curvature.
      // We need the direction of the largest magnitude.
      if (std::fabs(props_.MinCurvature()) > std::fabs(props_.MaxCurvature()))
        std::swap(dmax, dmin);

      const gp_Vec& su = props_.D1U();
      const gp_Vec& sv = props_.D1V();
      double E=su.Dot(su), F=su.Dot(sv), G=sv.Dot(sv);
      double det=E*G-F*F;
      if (det < 1e-30*std::max(E*G, 1e-300)) return false;

      auto toUV = [&](const gp_Dir& d)
      {
        double a=gp_Vec(d).Dot(su), b=gp_Vec(d).Dot(sv);
        return gp_XY( (G*a-F*b)/det, (E*b-F*a)/det );
      };

      uvMax=toUV(dmax);
      uvMin=toUV(dmin);
      dirMin3d=dmin;
      return true;
    }
    catch (const Standard_Failure&)
    {
      return false;
    }
  }
};




/**
 * Maximizes the curvature along the line uv0 + s*duv, s in [-w, w].
 * First samples the interval, then refines by golden section search around the best sample.
 * Returns false, if no interior maximum was found (i.e. best sample at the interval end,
 * or curvature undefined everywhere).
 * If plateauTol>0, the center of the band with curvature >= (1-plateauTol)*maximum
 * is returned instead of the maximum.
 */
bool lateralMaximum(
    FaceCurvature& fc,
    const gp_XY& uv0, const gp_XY& duv, double w,
    gp_XY& uvBest, double& kBest,
    int nSamples = 21,
    double plateauTol = 0. )
{
  auto k = [&](double s) { return fc.curvature(uv0 + duv*s); };

  int ib=-1;
  double kb=-1.;
  std::vector<double> ks(nSamples);
  for (int i=0; i<nSamples; ++i)
  {
    double s = -w + 2.*w*double(i)/double(nSamples-1);
    ks[i]=k(s);
    if (ks[i]>kb) { kb=ks[i]; ib=i; }
  }

  if (kb<=0.) return false;

  // maximum at the interval end: no ridge inside the search interval,
  // unless the end is the face boundary (then the next sample beyond is undefined)
  if ( (ib==0) || (ib==nSamples-1) )
  {
    return false;
  }

  double ds=2.*w/double(nSamples-1);
  double a=-w+ds*double(ib-1), b=-w+ds*double(ib+1);

  // golden section search (maximization)
  const double gr=0.5*(std::sqrt(5.)-1.);
  double c=b-gr*(b-a), d=a+gr*(b-a);
  double kc=k(c), kd=k(d);
  for (int iter=0; iter<100 && std::fabs(b-a)>1e-10*std::max(1., w); ++iter)
  {
    if (kc>kd)
    {
      b=d; d=c; kd=kc;
      c=b-gr*(b-a); kc=k(c);
    }
    else
    {
      a=c; c=d; kc=kd;
      d=a+gr*(b-a); kd=k(d);
    }
  }
  double s=0.5*(a+b);
  double ks_=k(s);
  if (ks_<kb)
  {
    s=-w+ds*double(ib);
    ks_=kb;
  }

  // Flat-topped peaks (e.g. leading edges with nearly circular nose) have a plateau
  // of almost constant curvature with small ripples. The location of the strict maximum
  // is then ill-defined and jumps between the ripples. Use the center of the band, where
  // the curvature is within plateauTol of the maximum, instead. For a sharp, symmetric
  // peak, this is identical to the maximum.
  if (plateauTol>0.)
  {
    const double thr=(1.-plateauTol)*ks_;
    auto above = [&](double t) { return k(t)>=thr; };

    // locate the crossing between an inner point (above) and an outer point (below or outside)
    auto crossing = [&](double inner, double outer)
    {
      for (int iter=0; iter<40; ++iter)
      {
        double m=0.5*(inner+outer);
        if (above(m)) inner=m; else outer=m;
      }
      return 0.5*(inner+outer);
    };

    // walk outward from the maximum over the samples
    int il=ib, ir=ib;
    while (il>0 && ks[il-1]>=thr) --il;
    while (ir<nSamples-1 && ks[ir+1]>=thr) ++ir;

    // band touches the search window end: band center undefined, keep the maximum
    if ( (il>0) && (ir<nSamples-1) )
    {
      double sl = crossing(std::min(s, -w+ds*double(il)), -w+ds*double(il-1));
      double sr = crossing(std::max(s, -w+ds*double(ir)), -w+ds*double(ir+1));
      double sc=0.5*(sl+sr);
      double kc=k(sc);
      if (kc>=thr)
      {
        s=sc;
        ks_=kc;
      }
    }
  }

  uvBest=uv0+duv*s;
  kBest=ks_;
  return true;
}




/**
 * Moves uv onto the ridge by repeated lateral maximization
 * along the direction of maximum curvature.
 */
bool moveOntoRidge(
    FaceCurvature& fc,
    gp_XY& uv, double& k,
    double w, int nSamples, double plateauTol )
{
  for (int i=0; i<4; ++i)
  {
    gp_XY uvMax, uvMin;
    gp_Dir dmin;
    if (!fc.directions(uv, uvMax, uvMin, dmin)) return false;

    gp_XY uvn;
    double kn;
    if (!lateralMaximum(fc, uv, uvMax, w, uvn, kn, nSamples, plateauTol)) return false;

    double moved=(fc.value(uvn).XYZ()-fc.value(uv).XYZ()).Modulus();
    uv=uvn;
    k=kn;

    if (moved < 1e-3*w) return true;
    w=std::max(w*0.5, 4.*moved);
  }
  return true;
}




/**
 * Intersection of the segment a->b with the uv bounds, b outside.
 */
gp_XY clipToBounds(const FaceCurvature& fc, const gp_XY& a, const gp_XY& b)
{
  double t=1.;
  gp_XY d=b-a;
  auto clip = [&](double x0, double dx, double lo, double hi)
  {
    if (dx>0. && x0+dx>hi) t=std::min(t, (hi-x0)/dx);
    if (dx<0. && x0+dx<lo) t=std::min(t, (lo-x0)/dx);
  };
  clip(a.X(), d.X(), fc.u1, fc.u2);
  clip(a.Y(), d.Y(), fc.v1, fc.v2);
  t=std::max(0., t);
  gp_XY r=a+d*t;
  r.SetX(std::min(fc.u2, std::max(fc.u1, r.X())));
  r.SetY(std::min(fc.v2, std::max(fc.v1, r.Y())));
  return r;
}




std::string str(const gp_XY& uv)
{
  std::ostringstream os;
  os<<"("<<uv.X()<<", "<<uv.Y()<<")";
  return os.str();
}


} // anonymous namespace




MaxCurvatureRidgeResult traceMaxCurvatureRidge(
    const TopoDS_Face& face,
    const gp_Pnt* seed,
    const MaxCurvatureRidgeSettings& s )
{
  MaxCurvatureRidgeResult res;

  FaceCurvature fc(face);

  Bnd_Box bb;
  BRepBndLib::Add(face, bb);
  double L = std::sqrt(bb.SquareExtent());
  if (L<Precision::Confusion())
  {
    res.error="face has zero extent";
    return res;
  }

  const double h = s.relStep*L;           // predictor step length (3D)
  const double wLat = s.lateralWidthFactor*h; // corrector search width (3D)

  // ===== start point
  gp_XY uv0;
  double k0=-1.;
  double du=fc.u2-fc.u1, dv=fc.v2-fc.v1;

  if (seed)
  {
    Handle(Geom_Surface) gs = BRep_Tool::Surface(face); // incl. location
    GeomAPI_ProjectPointOnSurf proj(*seed, gs, fc.u1, fc.u2, fc.v1, fc.v2);
    if (proj.NbPoints()<1)
    {
      res.error="projection of the start point onto the face failed";
      return res;
    }
    double u, v;
    proj.LowerDistanceParameters(u, v);
    uv0=gp_XY(u, v);
    k0=fc.curvature(uv0);
    if (k0<0.)
    {
      res.error="curvature undefined at the projected start point "+str(uv0);
      return res;
    }
  }
  else
  {
    int n=std::max(3, s.nStartGrid);
    for (int i=0; i<n; ++i)
    {
      for (int j=0; j<n; ++j)
      {
        gp_XY uv(
            fc.u1 + du*(s.startMargin + (1.-2.*s.startMargin)*double(i)/double(n-1)),
            fc.v1 + dv*(s.startMargin + (1.-2.*s.startMargin)*double(j)/double(n-1)) );
        double k=fc.curvature(uv);
        if (k>k0) { k0=k; uv0=uv; }
      }
    }
    if (k0<=0.)
    {
      res.error="no point with defined, nonzero curvature found on the face";
      return res;
    }
  }

  // refine: move onto the ridge, search width wide enough to cover
  // the seed point offset or the grid spacing
  {
    double wStart = seed ? 0.1*L : std::max(4.*wLat, 3.*L/double(std::max(3, s.nStartGrid)));
    gp_XY uvr=uv0;
    double kr=k0;
    if (!moveOntoRidge(fc, uvr, kr, wStart, 101, s.plateauTolerance))
    {
      res.error="could not locate a curvature ridge near the start point "+str(uv0);
      return res;
    }
    uv0=uvr;
    k0=kr;
  }

  res.uvStart=gp_Pnt2d(uv0);
  res.startCurvature=k0;

  // ===== trace in both directions
  std::vector<gp_XY> branch[2];
  gp_Dir startDir;
  {
    gp_XY uvMax, uvMin;
    if (!fc.directions(uv0, uvMax, uvMin, startDir))
    {
      res.error="curvature directions undefined at the start point "+str(uv0);
      return res;
    }
  }

  const double cosMaxTurn=std::cos(s.maxTurnAngle*M_PI/180.);

  for (int b=0; b<2; ++b)
  {
    double sgn = (b==0) ? 1. : -1.;
    gp_XY uv=uv0;
    gp_Vec prevDir = gp_Vec(startDir)*sgn;
    std::string& reason = res.stopReason[b];

    for (int step=0; ; ++step)
    {
      if (step>=s.maxSteps)
      {
        reason="maximum number of steps reached";
        break;
      }

      gp_XY uvMax, uvMin;
      gp_Dir dmin;
      if (!fc.directions(uv, uvMax, uvMin, dmin))
      {
        reason="curvature directions undefined at "+str(uv);
        break;
      }

      // consistent orientation
      if (gp_Vec(dmin).Dot(prevDir)<0.)
      {
        dmin.Reverse();
        uvMin.Reverse();
      }
      if (gp_Vec(dmin).Dot(prevDir) < cosMaxTurn)
      {
        reason="tracing direction turns too sharply at "+str(uv);
        break;
      }

      // predictor
      gp_XY uvp = uv + uvMin*h;

      if (!fc.inside(uvp))
      {
        branch[b].push_back(clipToBounds(fc, uv, uvp));
        reason="reached face boundary";
        break;
      }

      // corrector
      gp_XY uvMaxP, uvMinP;
      gp_Dir dminP;
      if (!fc.directions(uvp, uvMaxP, uvMinP, dminP))
      {
        reason="curvature directions undefined at "+str(uvp);
        break;
      }

      gp_XY uvc;
      double kc;
      if (!lateralMaximum(fc, uvp, uvMaxP, wLat, uvc, kc, 21, s.plateauTolerance))
      {
        // the lateral search may hit the face boundary near the ends
        // => accept the predictor point there and stop
        bool nearBoundary =
            !fc.inside(uvp+uvMaxP*wLat) || !fc.inside(uvp-uvMaxP*wLat)
            || !fc.inside(uvp+uvMin*h);
        if (nearBoundary)
        {
          branch[b].push_back(uvp);
          reason="lateral search reached face boundary";
        }
        else
        {
          reason="ridge lost at "+str(uvp);
        }
        break;
      }

      if (kc < s.minCurvatureFraction*k0)
      {
        reason="curvature dropped below threshold at "+str(uvc);
        break;
      }

      gp_Vec stepVec(fc.value(uv), fc.value(uvc));
      if (stepVec.Dot(gp_Vec(dmin)) < 1e-3*h)
      {
        reason="no progress at "+str(uv);
        break;
      }

      // the lateral correction must stay small compared to the step,
      // otherwise the corrector has jumped to another ridge
      double lateral=fc.value(uvp).Distance(fc.value(uvc));
      if (lateral > s.maxLateralCorrection*h)
      {
        reason="ridge lost (lateral jump) at "+str(uvp);
        break;
      }

      branch[b].push_back(uvc);
      // the turn check uses the predictor direction (direction of min. curvature),
      // which is not affected by the lateral corrections
      prevDir=gp_Vec(dmin);
      uv=uvc;
    }
  }

  // ===== assemble: reversed negative branch, start, positive branch
  std::vector<gp_XY> pts;
  for (auto i=branch[1].rbegin(); i!=branch[1].rend(); ++i) pts.push_back(*i);
  pts.push_back(uv0);
  for (const auto& p: branch[0]) pts.push_back(p);

  // remove (nearly) coincident points
  double tol=1e-7*std::sqrt(du*du+dv*dv);
  for (const auto& p: pts)
  {
    if (res.uv.empty() || (p-res.uv.back().XY()).Modulus()>tol)
      res.uv.push_back(gp_Pnt2d(p));
  }

  if (res.uv.size()<2)
  {
    res.error="trace contains less than two points (stopped: \""
                +res.stopReason[0]+"\" / \""+res.stopReason[1]+"\")";
  }

  return res;
}




TopoDS_Edge makeEdgeOnFace(
    const TopoDS_Face& face,
    const std::vector<gp_Pnt2d>& uv )
{
  if (uv.size()<2) return TopoDS_Edge();

  Handle(TColgp_HArray1OfPnt2d) pts(new TColgp_HArray1OfPnt2d(1, int(uv.size())));
  for (size_t i=0; i<uv.size(); i++)
    pts->SetValue(int(i)+1, uv[i]);

  Geom2dAPI_Interpolate ip(pts, false, Precision::PConfusion());
  ip.Perform();
  if (!ip.IsDone()) return TopoDS_Edge();

  TopLoc_Location loc;
  Handle(Geom_Surface) gs = BRep_Tool::Surface(face, loc);

  BRepBuilderAPI_MakeEdge me(ip.Curve(), gs);
  if (!me.IsDone()) return TopoDS_Edge();

  TopoDS_Edge e = me.Edge();
  BRepLib::BuildCurve3d(e);
  if (!loc.IsIdentity())
    e.Move(loc);
  return e;
}


} // namespace cad
} // namespace insight
