#ifndef CGALBOP_H
#define CGALBOP_H

#include "vtkSmartPointer.h"
#include "vtkPolyData.h"

#include <vector>

vtkSmartPointer<vtkPolyData>
clip( vtkSmartPointer<vtkPolyData> input,
      vtkSmartPointer<vtkPolyData> clipper,
      bool reverseClipper = false );


vtkSmartPointer<vtkPolyData>
split( vtkSmartPointer<vtkPolyData> input,
      vtkSmartPointer<vtkPolyData> clipper );


/**
 * true, if the surface is closed, i.e. bounds a volume
 */
bool isClosed(vtkSmartPointer<vtkPolyData> surface);

/**
 * boolean operations between closed surfaces (by corefinement).
 * Both operands have to be closed and free of self-intersections.
 * The operands are oriented outwards before the operation.
 * Throw on failure.
 */
vtkSmartPointer<vtkPolyData>
booleanUnion( vtkSmartPointer<vtkPolyData> a,
              vtkSmartPointer<vtkPolyData> b );

vtkSmartPointer<vtkPolyData>
booleanDifference( vtkSmartPointer<vtkPolyData> a,
                   vtkSmartPointer<vtkPolyData> b );

vtkSmartPointer<vtkPolyData>
booleanIntersection( vtkSmartPointer<vtkPolyData> a,
                     vtkSmartPointer<vtkPolyData> b );

/**
 * concatenate surfaces (coincident points are merged).
 * Points closer than absTol are merged as well.
 */
vtkSmartPointer<vtkPolyData>
append( const std::vector<vtkSmartPointer<vtkPolyData> >& parts,
        double absTol = 0. );

/**
 * orient a closed surface such that it bounds a volume (normals pointing outwards).
 * Throws, if the surface is not closed.
 */
vtkSmartPointer<vtkPolyData>
orientOutward( vtkSmartPointer<vtkPolyData> closedSurface );

/**
 * clip a (possibly open) surface by a closed volume.
 * The clipper is oriented outwards before the operation.
 * keepInside: if true, the part of input inside the clipper volume is returned,
 * otherwise the part outside.
 * The result is an open surface (the clipper surface is not added).
 */
vtkSmartPointer<vtkPolyData>
clipByVolume( vtkSmartPointer<vtkPolyData> input,
              vtkSmartPointer<vtkPolyData> closedClipper,
              bool keepInside );

/**
 * true, if the surfaces a and b intersect or if one of them is closed
 * and contains the other one. Open surfaces are allowed.
 */
bool doIntersect( vtkSmartPointer<vtkPolyData> a,
                  vtkSmartPointer<vtkPolyData> b );

/**
 * split the surface input along its intersection with splitter
 * (which does not need to be closed)
 * and return the connected components of the result.
 */
std::vector<vtkSmartPointer<vtkPolyData> >
splitComponents( vtkSmartPointer<vtkPolyData> input,
                 vtkSmartPointer<vtkPolyData> splitter );

#endif // CGALBOP_H
