#include "discretegeometry.h"

#include "cadfeature.h"
#include "occtools.h"
#include "base/exception.h"

#include "cgalbop.h"

#include "BRep_Builder.hxx"
#include "BRep_Tool.hxx"
#include "BRepTools.hxx"
#include "BRepBuilderAPI_Copy.hxx"
#include "BRepMesh_IncrementalMesh.hxx"
#include "BRepPrimAPI_MakeSphere.hxx"
#include "Bnd_Box.hxx"
#include "BRepBndLib.hxx"
#include "Geom_SphericalSurface.hxx"
#include "gp_Sphere.hxx"
#include "TopExp_Explorer.hxx"
#include "TopoDS.hxx"
#include "TopoDS_Face.hxx"
#include "TopoDS_Compound.hxx"
#include "Precision.hxx"

#include "vtkPoints.h"
#include "vtkCellArray.h"
#include "vtkCell.h"
#include "vtkPolyDataNormals.h"
#include "vtkTriangleFilter.h"
#include "vtkCleanPolyData.h"
#include "vtkFeatureEdges.h"
#include "vtkStaticCellLocator.h"
#include "vtkCellLocator.h"
#include "vtkIdList.h"
#include "vtkTriangle.h"
#include "vtkTransform.h"
#include "vtkTransformPolyDataFilter.h"
#include "vtkPointData.h"
#include "vtkCellData.h"
#include "vtkIdTypeArray.h"

#include <set>
#include <queue>


namespace insight {
namespace cad {




bool isDiscrete(const Feature& feat)
{
  return feat.getDatumScalars().count("isSTLGeometry")>0;
}




vtkSmartPointer<vtkPolyData> discreteSurface(const Feature& feat, double relTol)
{
  if (!TopExp_Explorer(feat.shape(), TopAbs_FACE).More())
  {
    // e.g. empty result of a boolean operation
    return vtkSmartPointer<vtkPolyData>::New();
  }

  if (isDiscrete(feat))
  {
    return feat.triangulationToVTK();
  }

  // B-Rep: mesh a copy, respect face orientation
  TopoDS_Shape s = BRepBuilderAPI_Copy(feat.shape(), Standard_False).Shape();
  BRepTools::Clean(s);

  Bnd_Box bb;
  BRepBndLib::Add(s, bb);
  double defl=relTol;
  if (!bb.IsVoid())
    defl *= std::max(Precision::Confusion(), bb.CornerMax().Distance(bb.CornerMin()));
  BRepMesh_IncrementalMesh mesher(s, defl, Standard_False, 0.5, Standard_True);

  auto pts = vtkSmartPointer<vtkPoints>::New();
  pts->SetDataTypeToDouble();
  auto cells = vtkSmartPointer<vtkCellArray>::New();

  for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next())
  {
    TopoDS_Face f = TopoDS::Face(ex.Current());
    TopLoc_Location loc;
    auto tri = BRep_Tool::Triangulation(f, loc);
    if (tri.IsNull())
    {
      throw insight::Exception("discreteSurface: could not mesh a face of the feature!");
    }
    bool reversed = (f.Orientation()==TopAbs_REVERSED);

    vtkIdType ofs = pts->GetNumberOfPoints();
    for (int i=1; i<=tri->NbNodes(); ++i)
    {
      auto p = tri->Node(i).Transformed(loc);
      pts->InsertNextPoint(p.X(), p.Y(), p.Z());
    }
    for (int i=1; i<=tri->NbTriangles(); ++i)
    {
      int n1, n2, n3;
      tri->Triangle(i).Get(n1, n2, n3);
      if (reversed) std::swap(n2, n3);
      vtkIdType vtx[]={ofs+n1-1, ofs+n2-1, ofs+n3-1};
      cells->InsertNextCell(3, vtx);
    }
  }

  auto pd = vtkSmartPointer<vtkPolyData>::New();
  pd->SetPoints(pts);
  pd->SetPolys(cells);
  return pd;
}




Handle(Poly_Triangulation) toPolyTriangulation(
    vtkSmartPointer<vtkPolyData> pd,
    const gp_Trsf* trsf )
{
  auto split = vtkSmartPointer<vtkPolyDataNormals>::New();
  split->SetInputData(pd);
  split->SplittingOn();
  split->ComputeCellNormalsOn();
  split->ConsistencyOn();

  auto tri = vtkSmartPointer<vtkTriangleFilter>::New();
  tri->SetInputConnection(split->GetOutputPort());
  tri->PassLinesOff(); // only surface cells
  tri->PassVertsOff();
  tri->Update();

  vtkPolyData *mesh = tri->GetOutput();

  Handle(Poly_Triangulation) result =
      new Poly_Triangulation
      (
        mesh->GetNumberOfPoints(),
        mesh->GetNumberOfCells(),
        Standard_False
        );

  for (vtkIdType i = 0; i < mesh->GetNumberOfPoints(); i++)
  {
    double xyz[3];
    mesh->GetPoint(i, xyz);
    gp_Pnt p(xyz[0], xyz[1], xyz[2]);
    if (trsf) p.Transform(*trsf);
    result->SetNode( i+1, p );
  }

  for (vtkIdType i = 0; i < mesh->GetNumberOfCells(); i++)
  {
    vtkCell *c = mesh->GetCell(i);
    insight::assertion(
        c->GetNumberOfPoints()==3,
        "triangulated surface cell needs to have exactly 3 corners");
    result->SetTriangle(
        i+1,
        Poly_Triangle(
            c->GetPointId(0)+1,
            c->GetPointId(1)+1,
            c->GetPointId(2)+1 ) );
  }

  return result;
}




TopoDS_Shape discreteShape(Handle(Poly_Triangulation) tri)
{
  Bnd_Box bb;
  for (int i=1; i<=tri->NbNodes(); i++)
  {
    bb.Add(tri->Node(i));
  }

  if (!bb.IsVoid())
  {
    double r=std::max(Precision::Confusion(), bb.CornerMax().Distance(bb.CornerMin()) /2.);
    gp_Pnt ctr(0.5*(bb.CornerMin().XYZ()+bb.CornerMax().XYZ()));

    TopoDS_Face aFace;
    BRep_Builder aB;
    aB.MakeFace(
        aFace,
        Handle(Geom_Surface)(new Geom_SphericalSurface(gp_Sphere(gp_Ax3(ctr, gp::DZ()), r))),
        Precision::Confusion() );
    aB.UpdateFace(aFace, tri);
    TopLoc_Location nl;
    nl.Identity();
    aFace.Location(nl);
    return aFace;
  }
  else
  {
    // just insert some non-void geometry
    return BRepPrimAPI_MakeSphere(1).Shape();
  }
}




vtkSmartPointer<vtkPolyData> discreteBoolean(
    const Feature& base,
    const Feature& tool,
    DiscreteBooleanOperation op )
{
  auto a = discreteSurface(base);
  auto b = discreteSurface(tool);

  bool bothClosed = ::isClosed(a) && ::isClosed(b);

  try
  {
    switch (op)
    {
      case DiscreteBooleanOperation::Union:
        if (bothClosed)
          return ::booleanUnion(a, b);
        else
          return ::append({a, b});

      case DiscreteBooleanOperation::Intersect:
        if (bothClosed)
          return ::booleanIntersection(a, b);
        else
          return ::clip(a, b, false);

      case DiscreteBooleanOperation::Subtract:
        if (bothClosed)
          return ::booleanDifference(a, b);
        else
          return ::clip(a, b, true);
    }
  }
  catch (const std::runtime_error& e)
  {
    throw insight::Exception(
        std::string("boolean operation on discrete geometry failed: ")+e.what() );
  }

  throw insight::Exception("unhandled discrete boolean operation");
}








namespace {

/**
 * merge coincident points, keep only polygons, triangulate
 */
vtkSmartPointer<vtkPolyData> cleanTriangles(vtkSmartPointer<vtkPolyData> pd)
{
  auto clean = vtkSmartPointer<vtkCleanPolyData>::New();
  clean->SetInputData(pd);
  clean->PointMergingOn();
  auto tri = vtkSmartPointer<vtkTriangleFilter>::New();
  tri->SetInputConnection(clean->GetOutputPort());
  tri->PassLinesOff();
  tri->PassVertsOff();
  tri->Update();
  auto result = vtkSmartPointer<vtkPolyData>::New();
  result->SetPoints(tri->GetOutput()->GetPoints());
  result->SetPolys(tri->GetOutput()->GetPolys());
  return result;
}

arma::mat triNormalArea(vtkPolyData* pd, vtkIdType ci, double& area)
{
  vtkCell* c = pd->GetCell(ci);
  arma::mat n=arma::zeros(3);
  area=0;
  if (c->GetNumberOfPoints()<3) return n;
  double p0[3];
  pd->GetPoint(c->GetPointId(0), p0);
  for (vtkIdType k=1; k+1<c->GetNumberOfPoints(); ++k)
  {
    double p1[3], p2[3];
    pd->GetPoint(c->GetPointId(k), p1);
    pd->GetPoint(c->GetPointId(k+1), p2);
    arma::mat a={p1[0]-p0[0], p1[1]-p0[1], p1[2]-p0[2]};
    arma::mat b={p2[0]-p0[0], p2[1]-p0[1], p2[2]-p0[2]};
    n += 0.5*arma::cross(a.t(), b.t());
  }
  area=arma::norm(n,2);
  if (area>0.) n/=area;
  return n;
}

arma::mat cellCentroid(vtkPolyData* pd, vtkIdType ci)
{
  vtkCell* c = pd->GetCell(ci);
  arma::mat ctr=arma::zeros(3);
  for (vtkIdType k=0; k<c->GetNumberOfPoints(); ++k)
  {
    double p[3];
    pd->GetPoint(c->GetPointId(k), p);
    ctr += arma::mat{p[0], p[1], p[2]}.t();
  }
  return ctr/double(std::max<vtkIdType>(1, c->GetNumberOfPoints()));
}

} // anonymous namespace




bool isClosedSurface(vtkSmartPointer<vtkPolyData> surface)
{
  if (!surface || surface->GetNumberOfCells()==0) return false;
  return ::isClosed(surface);
}

bool isClosedSurface(const Feature& feat)
{
  return isClosedSurface(discreteSurface(feat));
}




vtkSmartPointer<vtkPolyData> appendSurfaces(
    const std::vector<vtkSmartPointer<vtkPolyData> >& parts,
    double absTol )
{
  return ::append(parts, absTol);
}




vtkSmartPointer<vtkPolyData> orientOutward(
    vtkSmartPointer<vtkPolyData> closedSurface )
{
  try
  {
    return ::orientOutward(closedSurface);
  }
  catch (const std::runtime_error& e)
  {
    throw insight::Exception(
        std::string("orienting discrete geometry failed: ")+e.what() );
  }
}




bool overlaps(
    vtkSmartPointer<vtkPolyData> a,
    vtkSmartPointer<vtkPolyData> b )
{
  if (a->GetNumberOfCells()==0 || b->GetNumberOfCells()==0)
    return false;

  // quick rejection by bounding boxes
  double ba[6], bb[6];
  a->GetBounds(ba);
  b->GetBounds(bb);
  for (int i=0; i<3; ++i)
  {
    if (ba[2*i+1]<bb[2*i] || bb[2*i+1]<ba[2*i])
      return false;
  }

  try
  {
    return ::doIntersect(a, b);
  }
  catch (const std::runtime_error& e)
  {
    throw insight::Exception(
        std::string("intersection test of discrete geometry failed: ")+e.what() );
  }
}

bool overlaps(const Feature& a, const Feature& b)
{
  return insight::cad::overlaps(discreteSurface(a), discreteSurface(b));
}




double surfaceArea(vtkSmartPointer<vtkPolyData> surface)
{
  double A=0;
  for (vtkIdType i=0; i<surface->GetNumberOfCells(); ++i)
  {
    double a;
    triNormalArea(surface, i, a);
    A+=a;
  }
  return A;
}




arma::mat discreteAverageNormal(vtkSmartPointer<vtkPolyData> surface)
{
  arma::mat n=arma::zeros(3);
  for (vtkIdType i=0; i<surface->GetNumberOfCells(); ++i)
  {
    double a;
    n+=a*triNormalArea(surface, i, a);
  }
  double l=arma::norm(n,2);
  if (l>0.) n/=l;
  return n;
}

arma::mat discreteAverageNormal(const Feature& feat)
{
  return discreteAverageNormal(discreteSurface(feat));
}




double boundingBoxDiameter(vtkSmartPointer<vtkPolyData> surface)
{
  if (surface->GetNumberOfPoints()==0) return 0.;
  double bb[6];
  surface->GetBounds(bb);
  return std::sqrt(
      std::pow(bb[1]-bb[0],2)
      +std::pow(bb[3]-bb[2],2)
      +std::pow(bb[5]-bb[4],2) );
}




vtkSmartPointer<vtkPolyData> clipByVolume(
    vtkSmartPointer<vtkPolyData> surface,
    vtkSmartPointer<vtkPolyData> closedVolume,
    bool keepInside )
{
  try
  {
    return ::clipByVolume(surface, closedVolume, keepInside);
  }
  catch (const std::runtime_error& e)
  {
    throw insight::Exception(
        std::string("clipping discrete geometry by volume failed: ")+e.what() );
  }
}

vtkSmartPointer<vtkPolyData> clipByVolume(
    const Feature& surface,
    const Feature& closedVolume,
    bool keepInside )
{
  return insight::cad::clipByVolume(
      discreteSurface(surface), discreteSurface(closedVolume), keepInside);
}




std::vector<vtkSmartPointer<vtkPolyData> > splitByIntersection(
    vtkSmartPointer<vtkPolyData> surface,
    vtkSmartPointer<vtkPolyData> splitter )
{
  try
  {
    return ::splitComponents(surface, splitter);
  }
  catch (const std::runtime_error& e)
  {
    throw insight::Exception(
        std::string("splitting discrete geometry failed: ")+e.what() );
  }
}




VertexDistances vertexDistances(
    vtkSmartPointer<vtkPolyData> surface0,
    vtkSmartPointer<vtkPolyData> reference )
{
  auto surface = cleanTriangles(surface0);
  VertexDistances r;

  vtkIdType np=surface->GetNumberOfPoints();
  r.points.resize(np);
  r.distance.resize(np, 0.);
  r.isBoundary.resize(np, false);

  // boundary edges
  surface->BuildLinks();
  for (vtkIdType ci=0; ci<surface->GetNumberOfCells(); ++ci)
  {
    vtkCell* c=surface->GetCell(ci);
    vtkIdType n=c->GetNumberOfPoints();
    for (vtkIdType k=0; k<n; ++k)
    {
      vtkIdType a=c->GetPointId(k), b=c->GetPointId((k+1)%n);
      auto nei=vtkSmartPointer<vtkIdList>::New();
      surface->GetCellEdgeNeighbors(ci, a, b, nei);
      if (nei->GetNumberOfIds()==0)
      {
        r.isBoundary[a]=true;
        r.isBoundary[b]=true;
      }
    }
  }

  auto loc=vtkSmartPointer<vtkStaticCellLocator>::New();
  loc->SetDataSet(reference);
  loc->BuildLocator();

  bool firstB=true, firstI=true;
  for (vtkIdType i=0; i<np; ++i)
  {
    double p[3], cp[3], d2;
    vtkIdType cellId;
    int subId;
    surface->GetPoint(i, p);
    r.points[i]={p[0], p[1], p[2]};
    r.points[i]=r.points[i].t();
    loc->FindClosestPoint(p, cp, cellId, subId, d2);
    double d=std::sqrt(d2);
    r.distance[i]=d;

    if (i==0) { r.minAll=r.maxAll=d; }
    r.minAll=std::min(r.minAll, d);
    r.maxAll=std::max(r.maxAll, d);

    if (r.isBoundary[i])
    {
      if (firstB) { r.minBoundary=r.maxBoundary=d; firstB=false; }
      r.minBoundary=std::min(r.minBoundary, d);
      r.maxBoundary=std::max(r.maxBoundary, d);
      r.nBoundary++;
    }
    else
    {
      if (firstI) { r.minInterior=r.maxInterior=d; firstI=false; }
      r.minInterior=std::min(r.minInterior, d);
      r.maxInterior=std::max(r.maxInterior, d);
      r.nInterior++;
    }
  }

  return r;
}




std::vector<double> rayIntersections(
    vtkSmartPointer<vtkPolyData> surface,
    const arma::mat& p0,
    const arma::mat& dir,
    double maxLength )
{
  arma::mat d=dir/arma::norm(dir,2);
  arma::mat p1=p0+maxLength*d;

  auto loc=vtkSmartPointer<vtkCellLocator>::New();
  loc->SetDataSet(surface);
  loc->BuildLocator();

  double a0[3]={p0(0), p0(1), p0(2)}, a1[3]={p1(0), p1(1), p1(2)};
  auto pts=vtkSmartPointer<vtkPoints>::New();
  auto ids=vtkSmartPointer<vtkIdList>::New();
  // small tolerance, so that rays through common edges are not missed
  // (multiple hits are merged below)
  loc->IntersectWithLine(a0, a1, 1e-9*maxLength, pts, ids);

  std::vector<double> t;
  for (vtkIdType i=0; i<pts->GetNumberOfPoints(); ++i)
  {
    double x[3];
    pts->GetPoint(i, x);
    double ti=arma::dot(arma::mat{x[0],x[1],x[2]}.t()-p0, d);
    if (ti>0.) t.push_back(ti);
  }
  std::sort(t.begin(), t.end());

  // a ray through a common edge or vertex of adjacent triangles
  // is reported once per triangle: merge
  double tol=1e-9*maxLength;
  std::vector<double> result;
  for (double ti: t)
  {
    if (result.empty() || ti-result.back()>tol)
      result.push_back(ti);
  }
  return result;
}




vtkSmartPointer<vtkPolyData> extractCells(
    vtkSmartPointer<vtkPolyData> surface,
    const std::vector<vtkIdType>& cells,
    bool invert )
{
  std::set<vtkIdType> sel(cells.begin(), cells.end());
  auto polys=vtkSmartPointer<vtkCellArray>::New();
  for (vtkIdType ci=0; ci<surface->GetNumberOfCells(); ++ci)
  {
    if ( (sel.count(ci)>0) != invert )
    {
      polys->InsertNextCell(surface->GetCell(ci)->GetPointIds());
    }
  }
  auto pd=vtkSmartPointer<vtkPolyData>::New();
  pd->SetPoints(surface->GetPoints());
  pd->SetPolys(polys);

  auto clean = vtkSmartPointer<vtkCleanPolyData>::New();
  clean->SetInputData(pd);
  clean->Update();
  auto result = vtkSmartPointer<vtkPolyData>::New();
  result->DeepCopy(clean->GetOutput());
  return result;
}




std::vector<PlanarRegion> planarRegions(
    vtkSmartPointer<vtkPolyData> surface0,
    double angleTolerance )
{
  auto surface=cleanTriangles(surface0);
  surface->BuildLinks();

  vtkIdType nc=surface->GetNumberOfCells();
  std::vector<arma::mat> normals(nc);
  std::vector<double> areas(nc);
  for (vtkIdType ci=0; ci<nc; ++ci)
    normals[ci]=triNormalArea(surface, ci, areas[ci]);

  double cosTol=std::cos(angleTolerance*M_PI/180.);

  std::vector<int> regionOf(nc, -1);
  std::vector<PlanarRegion> regions;

  // seeds in order of decreasing triangle size (larger triangles have more reliable normals)
  std::vector<vtkIdType> order(nc);
  for (vtkIdType i=0; i<nc; ++i) order[i]=i;
  std::sort(order.begin(), order.end(),
            [&](vtkIdType a, vtkIdType b) { return areas[a]>areas[b]; });

  for (vtkIdType seed: order)
  {
    if (regionOf[seed]>=0) continue;

    int ri=regions.size();
    PlanarRegion reg;
    reg.area=0;
    reg.normal=normals[seed];
    reg.centroid=arma::zeros(3);

    std::queue<vtkIdType> front;
    front.push(seed);
    regionOf[seed]=ri;
    while (!front.empty())
    {
      vtkIdType ci=front.front(); front.pop();
      reg.cells.push_back(ci);
      reg.area+=areas[ci];
      reg.centroid+=areas[ci]*cellCentroid(surface, ci);

      vtkCell* c=surface->GetCell(ci);
      vtkIdType n=c->GetNumberOfPoints();
      for (vtkIdType k=0; k<n; ++k)
      {
        auto nei=vtkSmartPointer<vtkIdList>::New();
        surface->GetCellEdgeNeighbors(
            ci, c->GetPointId(k), c->GetPointId((k+1)%n), nei);
        for (vtkIdType j=0; j<nei->GetNumberOfIds(); ++j)
        {
          vtkIdType cj=nei->GetId(j);
          if (regionOf[cj]<0
              && (areas[cj]==0. || arma::dot(normals[cj], reg.normal)>=cosTol) )
          {
            regionOf[cj]=ri;
            front.push(cj);
          }
        }
      }
    }
    if (reg.area>0.) reg.centroid/=reg.area;
    regions.push_back(reg);
  }

  for (auto& r: regions)
    r.surface=extractCells(surface, r.cells);

  std::sort(regions.begin(), regions.end(),
            [](const PlanarRegion& a, const PlanarRegion& b) { return a.area>b.area; });

  return regions;
}




DiscreteExtrusion extrudeSurface(
    vtkSmartPointer<vtkPolyData> surface0,
    const arma::mat& L,
    bool centered )
{
  insight::assertion(
      arma::norm(L,2)>0., "extrusion vector must not be zero");

  auto surface=cleanTriangles(surface0);
  insight::assertion(
      surface->GetNumberOfCells()>0,
      "extrusion of discrete geometry: the geometry has no surface");
  insight::assertion(
      !isClosedSurface(surface),
      "extrusion of discrete geometry: the geometry is already a closed surface");

  if (centered)
  {
    auto t=vtkSmartPointer<vtkTransform>::New();
    t->Translate(-0.5*L(0), -0.5*L(1), -0.5*L(2));
    auto tf=vtkSmartPointer<vtkTransformPolyDataFilter>::New();
    tf->SetInputData(surface);
    tf->SetTransform(t);
    tf->Update();
    surface=vtkSmartPointer<vtkPolyData>::New();
    surface->DeepCopy(tf->GetOutput());
  }

  // prism: bottom cap (reversed), top cap and one quad per boundary edge
  vtkIdType np=surface->GetNumberOfPoints();
  auto pts=vtkSmartPointer<vtkPoints>::New();
  pts->SetDataTypeToDouble();
  for (vtkIdType i=0; i<np; ++i)
  {
    double x[3];
    surface->GetPoint(i, x);
    pts->InsertNextPoint(x);
  }
  for (vtkIdType i=0; i<np; ++i)
  {
    double x[3];
    surface->GetPoint(i, x);
    pts->InsertNextPoint(x[0]+L(0), x[1]+L(1), x[2]+L(2));
  }

  auto polys=vtkSmartPointer<vtkCellArray>::New();
  surface->BuildLinks();
  for (vtkIdType ci=0; ci<surface->GetNumberOfCells(); ++ci)
  {
    vtkCell* c=surface->GetCell(ci);
    vtkIdType a=c->GetPointId(0), b=c->GetPointId(1), d=c->GetPointId(2);
    vtkIdType bot[]={a, d, b}, top[]={a+np, b+np, d+np};
    polys->InsertNextCell(3, bot);
    polys->InsertNextCell(3, top);

    vtkIdType e[3][2]={{a,b},{b,d},{d,a}};
    for (auto& ed: e)
    {
      auto nei=vtkSmartPointer<vtkIdList>::New();
      surface->GetCellEdgeNeighbors(ci, ed[0], ed[1], nei);
      if (nei->GetNumberOfIds()==0)
      {
        vtkIdType s1[]={ed[0], ed[1], ed[1]+np};
        vtkIdType s2[]={ed[0], ed[1]+np, ed[0]+np};
        polys->InsertNextCell(3, s1);
        polys->InsertNextCell(3, s2);
      }
    }
  }
  auto prism=vtkSmartPointer<vtkPolyData>::New();
  prism->SetPoints(pts);
  prism->SetPolys(polys);

  auto t=vtkSmartPointer<vtkTransform>::New();
  t->Translate(L(0), L(1), L(2));
  auto tf=vtkSmartPointer<vtkTransformPolyDataFilter>::New();
  tf->SetInputData(surface);
  tf->SetTransform(t);
  tf->Update();

  DiscreteExtrusion r;
  r.body=insight::cad::orientOutward(prism);
  r.frontFace=surface;
  r.backFace=vtkSmartPointer<vtkPolyData>::New();
  r.backFace->DeepCopy(tf->GetOutput());
  return r;
}


} // namespace cad
} // namespace insight


namespace insight {
namespace cad {

void Feature::setDiscreteShape(vtkSmartPointer<vtkPolyData> surface)
{
  if (!surface || surface->GetNumberOfCells()==0)
  {
    // empty result: no proxy geometry (unlike STL)
    TopoDS_Compound empty;
    BRep_Builder().MakeCompound(empty);
    setShape(empty);
  }
  else
  {
    setShape(discreteShape(toPolyTriangulation(surface)));
  }
  refvalues_["isSTLGeometry"]=1;
}

} // namespace cad
} // namespace insight
