#ifndef INSIGHT_CAD_DISCRETEGEOMETRY_H
#define INSIGHT_CAD_DISCRETEGEOMETRY_H

#include "cadtypes.h"

#include "TopoDS_Shape.hxx"
#include "Poly_Triangulation.hxx"
#include "gp_Trsf.hxx"

#include "vtkSmartPointer.h"
#include "vtkPolyData.h"

#include <armadillo>
#include <vector>


namespace insight {
namespace cad {


/**
 * @brief isDiscrete
 * @return
 * true, if the feature represents discrete (triangulated, STL-like) geometry.
 * The shape of such features is only a carrier face with an attached triangulation.
 */
bool isDiscrete(const Feature& feat);


/**
 * @brief discreteSurface
 * triangulated surface of a feature.
 * For discrete features, the stored triangulation is returned.
 * Other (B-Rep) features are meshed.
 * The orientation of the faces is respected,
 * i.e. the triangles of a closed solid are consistently oriented.
 * Features without faces (e.g. empty boolean results) yield an empty surface.
 * @param relTol
 * deflection for meshing B-Rep geometry, relative to the bounding box diagonal
 */
vtkSmartPointer<vtkPolyData> discreteSurface(const Feature& feat, double relTol=1e-3);


/**
 * @brief toPolyTriangulation
 * convert a VTK surface into a triangulation.
 * Polygons are triangulated, normals are made consistent.
 * @param trsf
 * if given, the transformation is applied to the nodes
 */
Handle(Poly_Triangulation) toPolyTriangulation(
    vtkSmartPointer<vtkPolyData> pd,
    const gp_Trsf* trsf = nullptr );


/**
 * @brief discreteShape
 * create the carrier shape for a triangulation
 * (a face with attached triangulation, or a small proxy sphere, if the triangulation is empty).
 */
TopoDS_Shape discreteShape(Handle(Poly_Triangulation) tri);


enum class DiscreteBooleanOperation { Union, Subtract, Intersect };

/**
 * @brief discreteBoolean
 * boolean operation between the surfaces of two features using CGAL.
 * If both surfaces are closed, the volumes are combined by corefinement.
 * Otherwise:
 * - Union: the surfaces are concatenated
 * - Intersect: the base surface is clipped by the tool surface,
 *   the part on the inner side of the tool (opposite to the tool face normals) is kept
 * - Subtract: like Intersect, but the part on the outer side is kept
 */
vtkSmartPointer<vtkPolyData> discreteBoolean(
    const Feature& base,
    const Feature& tool,
    DiscreteBooleanOperation op );



/**
 * @brief isClosedSurface
 * true, if the (triangulated) surface of the feature is closed, i.e. bounds a volume
 */
bool isClosedSurface(const Feature& feat);
bool isClosedSurface(vtkSmartPointer<vtkPolyData> surface);


/**
 * @brief appendSurfaces
 * concatenate surfaces, points closer than absTol are merged
 */
vtkSmartPointer<vtkPolyData> appendSurfaces(
    const std::vector<vtkSmartPointer<vtkPolyData> >& parts,
    double absTol = 0. );


/**
 * @brief orientOutward
 * orient a closed surface such that its normals point outwards.
 * Throws, if the surface is not closed.
 */
vtkSmartPointer<vtkPolyData> orientOutward(
    vtkSmartPointer<vtkPolyData> closedSurface );


/**
 * @brief overlaps
 * true, if the surfaces of the two features intersect or
 * if one of them is a closed volume which contains the other.
 * B-Rep features are meshed (see discreteSurface).
 */
bool overlaps(const Feature& a, const Feature& b);
bool overlaps(
    vtkSmartPointer<vtkPolyData> a,
    vtkSmartPointer<vtkPolyData> b );


/**
 * @brief surfaceArea
 * total area of a surface (polygons only)
 */
double surfaceArea(vtkSmartPointer<vtkPolyData> surface);


/**
 * @brief discreteAverageNormal
 * area weighted average normal of a surface (normalized; zero vector, if it vanishes)
 */
arma::mat discreteAverageNormal(vtkSmartPointer<vtkPolyData> surface);
arma::mat discreteAverageNormal(const Feature& feat);


/**
 * @brief boundingBoxDiameter
 * length of the bounding box diagonal of a surface
 */
double boundingBoxDiameter(vtkSmartPointer<vtkPolyData> surface);


/**
 * @brief clipByVolume
 * clip a (possibly open) surface by a closed volume.
 * Returns the part of the surface inside (keepInside==true)
 * or outside the volume. The result is an open surface.
 */
vtkSmartPointer<vtkPolyData> clipByVolume(
    vtkSmartPointer<vtkPolyData> surface,
    vtkSmartPointer<vtkPolyData> closedVolume,
    bool keepInside );

vtkSmartPointer<vtkPolyData> clipByVolume(
    const Feature& surface,
    const Feature& closedVolume,
    bool keepInside );


/**
 * @brief splitByIntersection
 * split a surface along its intersection curves with another surface
 * (which does not need to be closed). Returns the connected pieces.
 */
std::vector<vtkSmartPointer<vtkPolyData> > splitByIntersection(
    vtkSmartPointer<vtkPolyData> surface,
    vtkSmartPointer<vtkPolyData> splitter );


/**
 * @brief The VertexDistances struct
 * distances of the vertices of a surface to a reference surface
 */
struct VertexDistances
{
  std::vector<arma::mat> points; ///< vertex coordinates (after merging coincident points)
  std::vector<double> distance;
  std::vector<bool> isBoundary; ///< vertex is located on a boundary (free) edge

  double minAll=0, maxAll=0;
  double minBoundary=0, maxBoundary=0; ///< zero, if there are no boundary vertices
  double minInterior=0, maxInterior=0; ///< zero, if there are no interior vertices
  size_t nBoundary=0, nInterior=0;
};

/**
 * @brief vertexDistances
 * compute the distance of each vertex of surface to the reference surface.
 * Coincident points of surface are merged before.
 */
VertexDistances vertexDistances(
    vtkSmartPointer<vtkPolyData> surface,
    vtkSmartPointer<vtkPolyData> reference );


/**
 * @brief rayIntersections
 * distances along the ray p0 + t*dir, 0<t<=maxLength,
 * at which it intersects the surface (sorted ascending).
 * Hits through common edges or vertices of triangles are counted once.
 */
std::vector<double> rayIntersections(
    vtkSmartPointer<vtkPolyData> surface,
    const arma::mat& p0,
    const arma::mat& dir,
    double maxLength );


/**
 * @brief The PlanarRegion struct
 * a connected set of triangles with (nearly) the same normal direction
 */
struct PlanarRegion
{
  vtkSmartPointer<vtkPolyData> surface;
  std::vector<vtkIdType> cells; ///< cell ids in the segmented surface (after merging points and triangulation)
  double area;
  arma::mat normal;
  arma::mat centroid;
};

/**
 * @brief planarRegions
 * segment a surface into connected planar regions.
 * Adjacent triangles are added to a region, if their normal deviates less
 * than angleTolerance (in degrees) from the normal of the region seed.
 * The regions are sorted by decreasing area.
 */
std::vector<PlanarRegion> planarRegions(
    vtkSmartPointer<vtkPolyData> surface,
    double angleTolerance );

/**
 * @brief extractCells
 * the surface, consisting only of the given cells
 * (or, if invert is true, of all other cells)
 */
vtkSmartPointer<vtkPolyData> extractCells(
    vtkSmartPointer<vtkPolyData> surface,
    const std::vector<vtkIdType>& cells,
    bool invert = false );


/**
 * @brief The DiscreteExtrusion struct
 * result of the extrusion of a surface into a closed body
 */
struct DiscreteExtrusion
{
  vtkSmartPointer<vtkPolyData> body; ///< closed, oriented outwards
  vtkSmartPointer<vtkPolyData> frontFace; ///< the (translated) start surface
  vtkSmartPointer<vtkPolyData> backFace; ///< the end surface
};

/**
 * @brief extrudeSurface
 * extrude an open surface along L into a closed body.
 * If centered is true, the body extends from -L/2 to L/2.
 */
DiscreteExtrusion extrudeSurface(
    vtkSmartPointer<vtkPolyData> surface,
    const arma::mat& L,
    bool centered = false );


} // namespace cad
} // namespace insight

#endif // INSIGHT_CAD_DISCRETEGEOMETRY_H
