#include "base/exception.h"

#include "cadfeature.h"
#include "cadmodel.h"
#include "parser.h"

#include "cadfeatures/maxcurvatureridge.h"

#include "BRepAdaptor_Curve.hxx"
#include "BRepAdaptor_Surface.hxx"
#include "BRepTools.hxx"
#include "BRep_Builder.hxx"
#include "TopExp_Explorer.hxx"
#include "TopoDS.hxx"

#include <cmath>
#include <sstream>

using namespace insight;
using namespace insight::cad;


// closed NACA 00xx section (sharp TE) in plane z, LE at (0,0,z), chord 1 in +x:
// TE -> suction side -> LE -> pressure side -> TE
std::string nacaSection(double t, double z, int n=41)
{
  std::ostringstream os;
  auto yt=[&](double x)
  { return 5.*t*(0.2969*std::sqrt(x)-0.1260*x-0.3516*x*x+0.2843*x*x*x-0.1036*x*x*x*x); };
  os<<"SplineCurve(";
  bool first=true;
  for (int side=0; side<2; ++side)
  {
    for (int i=0; i<n; ++i)
    {
      if (side==1 && i==0) continue; // LE already added
      double b = (side==0) ? M_PI*(1.-double(i)/(n-1)) : M_PI*double(i)/(n-1);
      double x=0.5*(1.-std::cos(b));
      double y=(side==0 ? 1. : -1.)*yt(x);
      if (!first) os<<", ";
      os<<"["<<x<<", "<<y<<", "<<z<<"]";
      first=false;
    }
  }
  os<<")";
  return os.str();
}


void check(bool cond, const std::string& msg)
{
  if (!cond) throw insight::Exception("check failed: "+msg);
}


void checkLeadingEdge(const cad::Model& m, const std::string& name, double span)
{
  auto le = m.lookupModelstep(name);
  TopoDS_Shape s = le->shape();

  int ne=0;
  for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More(); ex.Next())
  {
    ne++;
    BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
    double zmin=1e10, zmax=-1e10, dmax=0.;
    for (int i=0; i<=100; ++i)
    {
      gp_Pnt p=c.Value(c.FirstParameter()+(c.LastParameter()-c.FirstParameter())*double(i)/100.);
      zmin=std::min(zmin, p.Z());
      zmax=std::max(zmax, p.Z());
      dmax=std::max(dmax, std::hypot(p.X(), p.Y()));
    }
    std::cout<<name<<": z=["<<zmin<<", "<<zmax<<"], max. distance from LE "<<dmax<<std::endl;
    check(zmin < 1e-3*span, name+": curve does not reach the root");
    check(zmax > (1.-1e-3)*span, name+": curve does not reach the tip");
    check(dmax < 1e-3, name+": curve deviates from the leading edge");
  }
  check(ne==1, name+": expected exactly one edge, got "+std::to_string(ne));
}


// ruled B-spline airfoil surface with nearly circular LE nose (flat-topped curvature peak)
// on a C1 knot at u=0.5, LE running from v=0 to v=1
void checkBRepLeadingEdge()
{
  std::string fn=std::string(TEST_DATA_DIR)+"/maxsurfacecurvature_test.brep";
  TopoDS_Shape sh;
  BRep_Builder bb;
  check(BRepTools::Read(sh, fn.c_str(), bb), "could not read "+fn);

  TopExp_Explorer ex(sh, TopAbs_FACE);
  check(ex.More(), "no face in "+fn);
  TopoDS_Face f=TopoDS::Face(ex.Current());

  BRepAdaptor_Surface as(f);
  gp_Pnt seed=as.Value(0.5, 0.5).Translated(gp_Vec(30, 30, 30));

  const gp_Pnt* seeds[] = { nullptr, &seed };
  for (const gp_Pnt* sp: seeds)
  {
    std::string name = sp ? "brep (seeded)" : "brep (unseeded)";
    auto r=traceMaxCurvatureRidge(f, sp);
    std::cout<<name<<": "<<r.uv.size()<<" points, stopped: \""
             <<r.stopReason[0]<<"\" / \""<<r.stopReason[1]<<"\""<<std::endl;
    check(r.ok(), name+": trace failed: "+r.error);

    double vmin=1e10, vmax=-1e10, du=0.;
    for (const auto& p: r.uv)
    {
      vmin=std::min(vmin, p.Y());
      vmax=std::max(vmax, p.Y());
      du=std::max(du, std::fabs(p.X()-0.5));
    }
    std::cout<<name<<": v=["<<vmin<<", "<<vmax<<"], max |u-0.5|="<<du<<std::endl;
    check(vmin<1e-6 && vmax>1.-1e-6, name+": curve does not span the face");
    check(du<1e-3, name+": curve deviates from the leading edge");
    check(!makeEdgeOnFace(f, r.uv).IsNull(), name+": edge creation failed");
  }
}


int main(int, char*[])
{
  try
  {
    const double span=5.;

    std::string scr=
        "s0="+nacaSection(0.12, 0.)+";"
        "s1="+nacaSection(0.12, 0.5*span)+";"
        "s2="+nacaSection(0.12, span)+";"
        "wing=Sweep(s0, s1, s2);"
        "le_auto=MaxSurfaceCurvature(wing?faces('!isPlane'));"
        "le_seed=MaxSurfaceCurvature(wing?faces('!isPlane'), [-0.1, 0.03, 2.]);"
        ;

    auto m = std::make_shared<cad::Model>();

    int failloc=-1;
    if (!parseISCADModel(scr, m.get(), &failloc))
    {
      throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());
    }

    checkLeadingEdge(*m, "le_auto", span);
    checkLeadingEdge(*m, "le_seed", span);

    checkBRepLeadingEdge();
  }
  catch (insight::Exception& e)
  {
    std::cerr<<e.what()<<std::endl;
    return -1;
  }
  return 0;
}
