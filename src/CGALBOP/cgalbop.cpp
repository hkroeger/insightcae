
#include <CGAL/Exact_predicates_inexact_constructions_kernel.h>
#include <CGAL/Surface_mesh.h>
#include <CGAL/Polygon_mesh_processing/corefinement.h>
#include <CGAL/Polygon_mesh_processing/clip.h>
#include <CGAL/circulator.h>
#include <fstream>

#include "vtkCleanPolyData.h"
#include "vtkUnstructuredGrid.h"
#include "vtkDataSetSurfaceFilter.h"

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
          CGAL::parameters::all_default(),
          CGAL::parameters::all_default() ))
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
        CGAL::parameters::all_default() );

  return MeshToVtkPolyData(*input);
}
