#include "cadfeatures.h"
#include "postprocactionvisualizer.h"
#include "base/boost_include.h"
#include "cadpostprocactions/hydrostatics.h"

#include "occguitools.h"

using namespace boost;

namespace insight {
namespace cad {


Handle(AIS_InteractiveObject) Hydrostatics_createAISRepr(PostprocActionPtr ppa)
{
  auto h = std::dynamic_pointer_cast<Hydrostatics>(ppa);
  insight::assertion( bool(h), "internal error: expected Hydrostatics object");
  const auto& r = h->result();

  TopoDS_Edge cG = BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(to_Pnt(r.G),gp_Dir(to_Vec(r.elat))), 1));
  Handle(AIS_Shape) aisG = new AIS_Shape(cG);
  TopoDS_Edge cB = BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(to_Pnt(r.B),gp_Dir(to_Vec(r.elat))), 1));
  Handle(AIS_Shape) aisB = new AIS_Shape(cB);
  TopoDS_Edge cM = BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(to_Pnt(r.M),gp_Dir(to_Vec(r.elat))), 1));
  Handle(AIS_Shape) aisM = new AIS_Shape(cM);

  double d_gm=r.GM();

  Handle(AIS_InteractiveObject) aisDim (createLengthDimension(
    BRepBuilderAPI_MakeVertex(to_Pnt(r.G)), BRepBuilderAPI_MakeVertex(to_Pnt(r.M)),
    Handle(Geom_Plane)(new Geom_Plane(gp_Pln(to_Pnt(r.G), to_Vec(vec3(0,1,0))))),
    d_gm,
    str(format("GM = %g")%d_gm).c_str()
  ));

  Handle(AIS_InteractiveObject) aisBLabel (createArrow(
    cB, str(format("B: V_disp = %g, BM = %g") % r.V % r.BM())
  ));
  Handle(AIS_InteractiveObject) aisGLabel (createArrow(
    cG, str(format("G: m = %g") % r.m)
  ));

#warning Needs context in older version
  Handle(AIS_MultipleConnectedInteractive) ais(new AIS_MultipleConnectedInteractive());

  ais->Connect(aisG);
  ais->Connect(aisB);
  ais->Connect(aisM);
  ais->Connect(aisDim);
  ais->Connect(aisGLabel);
  ais->Connect(aisBLabel);

  return ais;
}


addStandaloneFunctionToStaticFunctionTable(
    PostProcActionVisualizers,
    Hydrostatics,
    createAISReprByTypeName,
    Hydrostatics_createAISRepr
    );

} // namespace cad
} // namespace insight
