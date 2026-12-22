
#include <CGAL/Exact_predicates_inexact_constructions_kernel.h>
#include <CGAL/Surface_mesh.h>
#include <CGAL/Polygon_mesh_processing/corefinement.h>
#include <CGAL/Polygon_mesh_processing/clip.h>
#include <CGAL/Polygon_mesh_processing/triangulate_faces.h>
#include <CGAL/Polygon_mesh_processing/repair_degeneracies.h>
#include <CGAL/Polygon_mesh_processing/orientation.h>
#include <CGAL/Polygon_mesh_processing/connected_components.h>
#include <CGAL/Polygon_mesh_processing/intersection.h>
#include <CGAL/Side_of_triangle_mesh.h>
#include <CGAL/Polygon_mesh_processing/self_intersections.h>
#include <CGAL/boost/graph/helpers.h>
#include <CGAL/circulator.h>
#include <fstream>

#include "vtkCleanPolyData.h"
#include "vtkUnstructuredGrid.h"
#include "vtkDataSetSurfaceFilter.h"
#include "vtkAppendPolyData.h"

#include "cgalbop.h"

typedef CGAL::Exact_predicates_inexact_constructions_kernel  K;
typedef CGAL::Surface_mesh<K::Point_3>  Mesh;
namespace PMP = CGAL::Polygon_mesh_processing;


std::shared_ptr<Mesh> vtkPolyDataToMesh(vtkSmartPointer<vtkPolyData> in0)
{
    auto clean = vtkSmartPointer<vtkCleanPolyData>::New();
    clean->SetInputData(in0);
    clean->Update();
    auto pd = clean->GetOutput();

    auto result = std::make_shared<Mesh>();
    auto& tmesh = *result;

    typedef typename boost::property_map<Mesh, CGAL::vertex_point_t>::type VPMap;
    typedef typename boost::property_map_value<Mesh, CGAL::vertex_point_t>::type Point_3;
    typedef typename boost::graph_traits<Mesh>::vertex_descriptor vertex_descriptor;

    VPMap vpmap = get(CGAL::vertex_point, tmesh);
    // get nb of points and cells
    vtkIdType nb_points = pd->GetNumberOfPoints();
    vtkIdType nb_cells = pd->GetNumberOfCells();
    //extract points
    std::vector<vertex_descriptor> vertex_map(nb_points);
    for (vtkIdType i = 0; i<nb_points; ++i)
    {
        double coords[3];
        pd->GetPoint(i, coords);

        vertex_descriptor v = CGAL::add_vertex(tmesh);
        put(vpmap, v, Point_3(coords[0], coords[1], coords[2]));
        vertex_map[i]=v;
    }
    vtkIdType nInvalidCells=0;
    for (vtkIdType i = 0; i<nb_cells; ++i)
    {
      auto cellType=pd->GetCellType(i);
        if( cellType != 5 && cellType != 7 && cellType != 9) //only supported cells are triangles, quads and polygons
        {
          nInvalidCells++;
          std::ostringstream msg;
          msg<<"unsupported cell of type "<<cellType<<" encountered!";
          //throw std::runtime_error(msg.str());
          if (cellType==4 || cellType==3 || cellType==2 || cellType==1)
          {
            // just report
            std::cerr<<msg.str()<<std::endl;
            continue;
          }
          else
          {
            throw std::runtime_error(msg.str());
          }
        }

        vtkCell* cell_ptr = pd->GetCell(i);

        vtkIdType nb_vertices = cell_ptr->GetNumberOfPoints();
        if (nb_vertices < 3)
            throw std::runtime_error("cells with less than 3 vertices are  not supported!");
        std::vector<vertex_descriptor> vr(nb_vertices);
        for (vtkIdType k=0; k<nb_vertices; ++k)
            vr[k]=vertex_map[cell_ptr->GetPointId(k)];

        CGAL::Euler::add_face(vr, tmesh);
    }
    if (nInvalidCells>0)
      std::cerr<<nInvalidCells<<" invalid cell(s) skipped."<<std::endl;

    // the CGAL algorithms require triangles without degeneracies.
    // Results of previous clip operations may contain slivers
    // with collinear corners along the cut lines.
    PMP::triangulate_faces(tmesh);
    PMP::remove_degenerate_faces(tmesh);
    tmesh.collect_garbage();

    return result;
}


//void vtkPolyDataToOFF(vtkSmartPointer<vtkPolyData> in0, ostream& os)
//{
//  auto clean = vtkSmartPointer<vtkCleanPolyData>::New();
//  clean->SetInputData(in0);
//  clean->Update();
//  auto in = clean->GetOutput();

//  os << "OFF\n";
//  os << in->GetNumberOfPoints() << " " << in->GetNumberOfCells() << " 0\n";

//  for (vtkIdType i=0; i < in->GetNumberOfPoints(); i++)
//  {
//    double x[3];
//    in->GetPoint(i, x);
//    os << x[0] << " " << x[1] << " " << x[2] << "\n";
//  }

//  for (vtkIdType i=0; i < in->GetNumberOfCells(); i++)
//  {
//    vtkCell *c = in->GetCell(i);
//    os << c->GetNumberOfPoints();
//    for (vtkIdType j = 0; j < c->GetNumberOfPoints(); j++)
//    {
//      os << " " << c->GetPointId(j);
//    }
//    os << "\n";
//  }
//}



//std::shared_ptr<Mesh> vtkPolyDataToMesh(vtkSmartPointer<vtkPolyData> in)
//{
//  auto out = std::make_shared<Mesh>();

//  std::stringstream os;
//  vtkPolyDataToOFF(in, os);
//  os >> *out;

//  return out;
//}

vtkSmartPointer<vtkUnstructuredGrid> MeshToVtkUnstructuredGrid(const Mesh &pmesh)
{
    typedef typename boost::graph_traits<Mesh>::vertex_descriptor   vertex_descriptor;
    typedef typename boost::graph_traits<Mesh>::face_descriptor     face_descriptor;
    typedef typename boost::graph_traits<Mesh>::halfedge_descriptor halfedge_descriptor;

    typedef typename boost::property_map<Mesh, CGAL::vertex_point_t>::const_type VPMap;
    typedef typename boost::property_map_value<Mesh, CGAL::vertex_point_t>::type Point_3;


    auto vtk_points = vtkSmartPointer<vtkPoints>::New();
    vtk_points->SetDataTypeToDouble(); // don't lose precision
    auto vtk_cells = vtkSmartPointer<vtkCellArray>::New();

    vtk_points->Allocate(num_vertices(pmesh));
    vtk_cells->Allocate(num_faces(pmesh));

    for ( auto iv: pmesh.vertices() )
    {
        auto p = pmesh.point(iv);
        vtk_points->InsertPoint(
            iv.idx(),
            p.x(), p.y(), p.z()
            );
    }

    for(face_descriptor f: pmesh.faces())
    {
        vtkIdList* cell = vtkIdList::New();
        for (auto vi: vertices_around_face(pmesh.halfedge(f), pmesh))
        {
            cell->InsertNextId(vi.idx());
        }
        vtk_cells->InsertNextCell(cell);
        cell->Delete();
    }

    vtkSmartPointer<vtkUnstructuredGrid> usg =
            vtkSmartPointer<vtkUnstructuredGrid>::New();
    usg->SetPoints(vtk_points);
    usg->SetCells(5,vtk_cells);

    return usg;
}


// vtkUnstructuredGrid->vtkPolyData
vtkSmartPointer<vtkPolyData> vtkUnstructuredGridToVtkPolyData(vtkSmartPointer<vtkUnstructuredGrid> ug)
{
    auto surfaceFilter = vtkSmartPointer<vtkDataSetSurfaceFilter>::New();
    surfaceFilter->SetInputData(ug);
    surfaceFilter->Update();
    return surfaceFilter->GetOutput();
}

//vtkSmartPointer<vtkPolyData> OFFToVtkPolyData(istream& input)
//{
//  auto out = vtkSmartPointer<vtkPolyData>::New();

//  std::string line;
//  getline(input, line);
//  if (line!="OFF")
//    throw std::logic_error("Invalid format: "+line);

//  vtkIdType npt, npoly, dummy;
//  input >> npt >> npoly >> dummy;
//  std::cout<<"OFFToVtkPolyData: "<<npt<<" points, "<<npoly<<" polys, "<<dummy<<" dummy."<<std::endl;

//  auto pts = vtkSmartPointer<vtkPoints>::New();
//  pts->SetNumberOfPoints(npt);
//  for (vtkIdType i=0; i < npt; i++)
//  {
//    double x[3];
//    input >> x[0] >> x[1] >> x[2];
//    pts->SetPoint(i, x);
//  }
//  out->SetPoints(pts);

//  auto cells=vtkSmartPointer<vtkCellArray>::New();
//  for (vtkIdType i=0; i < npoly; i++)
//  {
//    vtkIdType nc;
//    input >> nc;
//    if (nc!=3)
//      std::cerr<<"CGALBOP: Warning encountered face with "<<nc<<" corners! This might break subsequent operations."<<std::endl;
//    vtkIdType c[nc];
//    for (vtkIdType j = 0; j < nc; j++)
//    {
//      input >> c[j];
//    }
//    cells->InsertNextCell(nc, c);
//  }
//  out->SetPolys(cells);

//  return out;
//}

vtkSmartPointer<vtkPolyData> MeshToVtkPolyData(const Mesh& in)
{
//  std::stringstream os;
//  os << in;
//  return OFFToVtkPolyData(os);
  return vtkUnstructuredGridToVtkPolyData(MeshToVtkUnstructuredGrid(in));
}






vtkSmartPointer<vtkPolyData> clip(
    vtkSmartPointer<vtkPolyData> vtkinput,
    vtkSmartPointer<vtkPolyData> vtkclipper,
    bool reverseClipper )
{
    auto input = vtkPolyDataToMesh(vtkinput);
    auto clipper = vtkPolyDataToMesh(vtkclipper);
    std::cout<<"clipping mesh with "<<input->num_faces()<<" faces by mesh with "<<clipper->num_faces()<<" faces."
              <<" Tool mesh is "<<(reverseClipper?"":"not ")<<"inversed."<<std::endl;

    if (reverseClipper)
      PMP::reverse_face_orientations(*clipper);


    if (! PMP::clip(
          *input, *clipper,
          CGAL::parameters::default_values(),
          CGAL::parameters::default_values() ))
    {
      throw std::runtime_error("clipping failed!");
    }

    std::cout<<"result mesh has "<<input->num_faces()<<" faces."<<std::endl;

    return MeshToVtkPolyData(*input);
}



vtkSmartPointer<vtkPolyData> split(
    vtkSmartPointer<vtkPolyData> vtkinput,
    vtkSmartPointer<vtkPolyData> vtkclipper )
{
  auto input = vtkPolyDataToMesh(vtkinput);
  auto clipper = vtkPolyDataToMesh(vtkclipper);


  PMP::split(
        *input, *clipper,
        CGAL::parameters::default_values() );

  return MeshToVtkPolyData(*input);
}




namespace {

/**
 * convert to a triangulated CGAL mesh.
 * If requireClosed is set, the mesh is checked to be closed
 * and oriented such, that it bounds a volume (normals pointing outwards).
 */
std::shared_ptr<Mesh> toTriangleMesh(
    vtkSmartPointer<vtkPolyData> pd,
    const char* role,
    bool requireClosed )
{
  auto m = vtkPolyDataToMesh(pd);
  PMP::triangulate_faces(*m);
  if (requireClosed)
  {
    if (!CGAL::is_closed(*m))
      throw std::runtime_error(
          std::string("boolean operation: the ")+role
          +" surface is not closed!" );
    if (PMP::does_self_intersect(*m))
      throw std::runtime_error(
          std::string("boolean operation: the ")+role
          +" surface is self-intersecting!" );
    PMP::orient_to_bound_a_volume(*m);
  }
  return m;
}


vtkSmartPointer<vtkPolyData> toVtk(Mesh& m)
{
  m.collect_garbage();
  return MeshToVtkPolyData(m);
}


enum BooleanOp { Union, Difference, Intersection };

vtkSmartPointer<vtkPolyData> corefineBoolean(
    vtkSmartPointer<vtkPolyData> a,
    vtkSmartPointer<vtkPolyData> b,
    BooleanOp op )
{
  auto ma = toTriangleMesh(a, "first", true);
  auto mb = toTriangleMesh(b, "second", true);

  Mesh result;
  bool ok=false;
  switch (op)
  {
    case Union:
      ok=PMP::corefine_and_compute_union(*ma, *mb, result);
      break;
    case Difference:
      ok=PMP::corefine_and_compute_difference(*ma, *mb, result);
      break;
    case Intersection:
      ok=PMP::corefine_and_compute_intersection(*ma, *mb, result);
      break;
  }
  if (!ok)
    throw std::runtime_error("boolean operation on discrete geometry failed!");

  return toVtk(result);
}

}




bool isClosed(vtkSmartPointer<vtkPolyData> pd)
{
  auto m = vtkPolyDataToMesh(pd);
  return (m->number_of_faces()>0) && CGAL::is_closed(*m);
}




vtkSmartPointer<vtkPolyData> booleanUnion(
    vtkSmartPointer<vtkPolyData> a,
    vtkSmartPointer<vtkPolyData> b )
{
  return corefineBoolean(a, b, Union);
}




vtkSmartPointer<vtkPolyData> booleanDifference(
    vtkSmartPointer<vtkPolyData> a,
    vtkSmartPointer<vtkPolyData> b )
{
  return corefineBoolean(a, b, Difference);
}




vtkSmartPointer<vtkPolyData> booleanIntersection(
    vtkSmartPointer<vtkPolyData> a,
    vtkSmartPointer<vtkPolyData> b )
{
  return corefineBoolean(a, b, Intersection);
}




vtkSmartPointer<vtkPolyData> append(
    const std::vector<vtkSmartPointer<vtkPolyData> >& parts,
    double absTol )
{
  auto app = vtkSmartPointer<vtkAppendPolyData>::New();
  for (const auto& p: parts)
  {
    if (p && p->GetNumberOfCells()>0)
      app->AddInputData(p);
  }
  if (app->GetNumberOfInputConnections(0)==0)
    return vtkSmartPointer<vtkPolyData>::New();

  auto clean = vtkSmartPointer<vtkCleanPolyData>::New();
  clean->SetInputConnection(app->GetOutputPort());
  if (absTol>0.)
  {
    clean->ToleranceIsAbsoluteOn();
    clean->SetAbsoluteTolerance(absTol);
  }
  clean->Update();

  // merging points may collapse degenerate triangles into lines or vertices:
  // keep only the polygons
  auto result = vtkSmartPointer<vtkPolyData>::New();
  result->SetPoints(clean->GetOutput()->GetPoints());
  result->SetPolys(clean->GetOutput()->GetPolys());
  return result;
}




vtkSmartPointer<vtkPolyData> orientOutward(
    vtkSmartPointer<vtkPolyData> closedSurface )
{
  auto m = toTriangleMesh(closedSurface, "oriented", true);
  return toVtk(*m);
}




vtkSmartPointer<vtkPolyData> clipByVolume(
    vtkSmartPointer<vtkPolyData> vtkinput,
    vtkSmartPointer<vtkPolyData> vtkclipper,
    bool keepInside )
{
  auto input = toTriangleMesh(vtkinput, "clipped", false);
  auto clipper = toTriangleMesh(vtkclipper, "clipping", true);

  // PMP::clip keeps the part on the inner (negative) side of the clipper
  if (!keepInside)
    PMP::reverse_face_orientations(*clipper);

  if (! PMP::clip(
        *input, *clipper,
        CGAL::parameters::clip_volume(false),
        CGAL::parameters::default_values() ))
  {
    throw std::runtime_error("clipping by volume failed!");
  }

  return toVtk(*input);
}




std::vector<vtkSmartPointer<vtkPolyData> > splitComponents(
    vtkSmartPointer<vtkPolyData> vtkinput,
    vtkSmartPointer<vtkPolyData> vtksplitter )
{
  auto input = toTriangleMesh(vtkinput, "split", false);
  auto splitter = toTriangleMesh(vtksplitter, "splitting", false);

  PMP::split(
      *input, *splitter,
      CGAL::parameters::default_values(),
      CGAL::parameters::default_values() );

  std::vector<Mesh> components;
  PMP::split_connected_components(*input, components);

  std::vector<vtkSmartPointer<vtkPolyData> > result;
  for (auto& c: components)
  {
    if (c.number_of_faces()>0)
      result.push_back(toVtk(c));
  }
  return result;
}




bool doIntersect(
    vtkSmartPointer<vtkPolyData> a,
    vtkSmartPointer<vtkPolyData> b )
{
  auto ma = vtkPolyDataToMesh(a);
  auto mb = vtkPolyDataToMesh(b);
  if (ma->number_of_faces()==0 || mb->number_of_faces()==0)
    return false;

  if (PMP::do_intersect(*ma, *mb))
    return true;

  // no surface intersection: one may be contained in the other
  // (CGAL's overlap test requires both meshes to be closed, test separately)
  auto contains = [](Mesh& outer, const Mesh& inner)
  {
    if (!CGAL::is_closed(outer)) return false;
    PMP::orient_to_bound_a_volume(outer);
    CGAL::Side_of_triangle_mesh<Mesh, K> inside(outer);
    auto v = *inner.vertices().begin();
    return inside(inner.point(v)) != CGAL::ON_UNBOUNDED_SIDE;
  };

  return contains(*ma, *mb) || contains(*mb, *ma);
}
