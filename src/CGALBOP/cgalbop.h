#ifndef CGALBOP_H
#define CGALBOP_H

#include "vtkSmartPointer.h"
#include "vtkPolyData.h"

vtkSmartPointer<vtkPolyData>
clip( vtkSmartPointer<vtkPolyData> input,
      vtkSmartPointer<vtkPolyData> clipper,
      bool reverseClipper = false );


vtkSmartPointer<vtkPolyData>
split( vtkSmartPointer<vtkPolyData> input,
      vtkSmartPointer<vtkPolyData> clipper );

#endif // CGALBOP_H
