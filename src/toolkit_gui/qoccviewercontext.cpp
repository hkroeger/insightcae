/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering 
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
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
 *
 */

#if !defined _WIN32
#define QT_CLEAN_NAMESPACE         /* avoid definition of INT32 and INT8 */
#endif

#include <QtCore>
#include "qoccinternal.h"
#include "qoccviewercontext.h"

#include <qnamespace.h>

QoccViewerContext::QoccViewerContext(QObject* parent)
  : QObject(parent)
{
  // Create the OCC Viewers
  TCollection_ExtendedString a3DName("Visual3D");
  myViewer = createViewer( "DISPLAY", a3DName.ToExtString(), "", 1000.0 );
#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<6))
  myViewer->Init();
#endif
#if (OCC_VERSION_MAJOR<7)
  myViewer->SetZBufferManagment(Standard_False);
#endif
  myViewer->SetDefaultViewProj( V3d_Zpos );	// Top view

  myContext = new AIS_InteractiveContext( myViewer );

  myGridType       = Aspect_GT_Rectangular;
  myGridMode       = Aspect_GDM_Lines;
  myGridColor      = Quantity_NOC_RED4;
  myGridTenthColor = Quantity_NOC_GRAY90;

#if (OCC_VERSION_MAJOR<7)
  myContext->SetHilightColor(Quantity_NOC_RED) ;
#else
  //myContext->Se
#endif

  setGridOffset (0.0);
  gridXY();
  gridOff();
}


QoccViewerContext::~QoccViewerContext()
{
}

Handle(V3d_Viewer)& QoccViewerContext::getViewer()  
{ 
  return myViewer; 
}

Handle(AIS_InteractiveContext)& QoccViewerContext::getContext() 
{ 
  return myContext; 
}

Handle(V3d_Viewer) QoccViewerContext::createViewer
(
 const Standard_CString aDisplay,
 const Standard_ExtString aName,
 const Standard_CString aDomain,
 const Standard_Real ViewSize 
 )
{
#ifndef WNT
  
#if ((OCC_VERSION_MAJOR>=7)||(OCC_VERSION_MINOR>=6))
  static Handle(OpenGl_GraphicDriver) aGraphicDriver;
#if ((OCC_VERSION_MAJOR>=7)||(OCC_VERSION_MINOR>6))
  if (aGraphicDriver.IsNull())
  {
    Handle(Aspect_DisplayConnection) displayConnection;

    displayConnection = new Aspect_DisplayConnection(OSD_Environment ("DISPLAY").Value());
    aGraphicDriver = new OpenGl_GraphicDriver( displayConnection );
  }
//   Handle(OpenGl_GraphicDriver)::DownCast(defaultdevice)->ChangeOptions().ffpEnable=false; // fix to make clip planes work
#else
  aGraphicDriver = new OpenGl_GraphicDriver(getenv(aDisplay));
#endif
#else
  static Handle(Graphic3d_GraphicDevice) aGraphicDriver;
  
//  if( aGraphicDriver.IsNull() )
//    {
      aGraphicDriver = new Graphic3d_GraphicDevice( getenv(aDisplay) );
//    }
#endif

  Handle(V3d_Viewer) viewer=
//#if (OCC_VERSION_MAJOR>=7)
//      new V3d_Viewer
//          (
//           aGraphicDriver
//        );
//  viewer->SetDefaultViewSize (ViewSize);
//#else
  /*return */ new V3d_Viewer
    (	
     aGraphicDriver,
     aName,
     aDomain,
     ViewSize,
     V3d_XposYnegZpos,
      Quantity_NOC_WHITE,
//      Quantity_NOC_BLACK,
     V3d_ZBUFFER,
     V3d_GOURAUD
    );
//#endif

#else
  static Handle( Graphic3d_WNTGraphicDevice ) aGraphicDriver;
  if( aGraphicDriver.IsNull() )
    {
      aGraphicDriver = new Graphic3d_WNTGraphicDevice();
    }

  Handle(V3d_Viewer) viewer=
  /*return*/ new V3d_Viewer
    (	
     aGraphicDriver,
     aName,
     aDomain,
     ViewSize,
     V3d_XposYnegZpos,
     Quantity_NOC_WHITE,
//      Quantity_NOC_BLACK,
     V3d_ZBUFFER,
     V3d_GOURAUD,
     V3d_WAIT 
    );
#endif  // WNT
        
    return viewer;
}

/*! 
\brief	Deletes all objects.

		This function deletes all dispayed objects from the AIS context.
		No parameters.
*/
void QoccViewerContext::deleteAllObjects()
{
  AIS_ListOfInteractive aList;
  myContext->DisplayedObjects( aList );
  AIS_ListIteratorOfListOfInteractive aListIterator;
  for ( aListIterator.Initialize( aList ); aListIterator.More(); aListIterator.Next() )
  {
    myContext->Remove( aListIterator.Value(), Standard_False);
  }
}
/*! 
\brief	Sets the privileged plane to the XY Axis.  
*/
void QoccViewerContext::gridXY  ( void )
{
  myGridColor      = Quantity_NOC_RED4;
  myViewer->Grid()->SetColors( myGridColor, myGridTenthColor );
  gp_Ax3 aPlane(gp_Pnt( 0., 0., 0. ),gp_Dir(0., 0., 1.));
  myViewer->SetPrivilegedPlane( aPlane );
}
/*!
\brief	Sets the privileged plane to the XZ Axis.

		Note the negative direction of the Y axis.
		This is corrrect for a right-handed co-ordinate set.
*/
void QoccViewerContext::gridXZ  ( void )
{
  myGridColor      = Quantity_NOC_BLUE4;
  myViewer->Grid()->SetColors( myGridColor, myGridTenthColor );
  gp_Ax3 aPlane( gp_Pnt(0., 0., 0.),gp_Dir(0., -1., 0.) );
  myViewer->SetPrivilegedPlane( aPlane );
}
/*! 
\brief	Sets the privileged plane to the XY Axis.
 */
void QoccViewerContext::gridYZ  ( void )
{
  myGridColor      = Quantity_NOC_GREEN4;
  myViewer->Grid()->SetColors( myGridColor, myGridTenthColor );
  gp_Ax3 aPlane( gp_Pnt( 0., 0., 0.), gp_Dir( 1., 0., 0. ) );
  myViewer->SetPrivilegedPlane( aPlane );
}





/*!
\brief	Turn the grid on.
 */
void QoccViewerContext::gridOn  ( void )
{
  myViewer->ActivateGrid( myGridType , myGridMode );
  myViewer->SetGridEcho ( Standard_True );
}

/*! 
\brief	Turn the grid off.
*/
void QoccViewerContext::gridOff ( void )
{
  myViewer->DeactivateGrid();
  myViewer->SetGridEcho( Standard_False );
}

/*!
\brief	Select a rectangular grid
*/
void QoccViewerContext::gridRect ( void )
{
  myGridType = Aspect_GT_Rectangular;
  myViewer->ActivateGrid( myGridType , myGridMode );
  myViewer->Grid()->SetColors( myGridColor, myGridTenthColor );
}
/*! 
\brief	Select a circular grid.
*/
void QoccViewerContext::gridCirc ( void )
{
  myGridType = Aspect_GT_Circular;
  myViewer->ActivateGrid( myGridType , myGridMode );
  myViewer->Grid()->SetColors( myGridColor, myGridTenthColor );
}

void QoccViewerContext::setGridOffset (double offset)
{
  double radius;
  double xSize, ySize;
  double oldOffset;
  
  myViewer->CircularGridGraphicValues( radius, oldOffset );
  myViewer->SetCircularGridGraphicValues( radius, offset);
  
  myViewer->RectangularGridGraphicValues(xSize, ySize, oldOffset);
  myViewer->SetRectangularGridGraphicValues(xSize, ySize, offset);
}

