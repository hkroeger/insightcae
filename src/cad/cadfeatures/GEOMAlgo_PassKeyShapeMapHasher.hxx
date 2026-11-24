// Copyright (C) 2007-2016  CEA/DEN, EDF R&D, OPEN CASCADE
//
// Copyright (C) 2003-2007  OPEN CASCADE, EADS/CCR, LIP6, CEA/DEN,
// CEDRAT, EDF R&D, LEG, PRINCIPIA R&D, BUREAU VERITAS
//
// This library is free software; you can redistribute it and/or
// modify it under the terms of the GNU Lesser General Public
// License as published by the Free Software Foundation; either
// version 2.1 of the License, or (at your option) any later version.
//
// This library is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
// Lesser General Public License for more details.
//
// You should have received a copy of the GNU Lesser General Public
// License along with this library; if not, write to the Free Software
// Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307 USA
//
// See http://www.salome-platform.org/ or email : webmaster.salome@opencascade.com
//

// File:        GEOMAlgo_PassKeyMapHasher.hxx
// Created:
// Author:      Peter KURNEV
//              <pkv@irinox>
//
#ifndef _GEOMAlgo_PassKeyShapeMapHasher_HeaderFile
#define _GEOMAlgo_PassKeyShapeMapHasher_HeaderFile

#include <Standard.hxx>
#include <Standard_Macro.hxx>
#include <Standard_Integer.hxx>
#include <Standard_Boolean.hxx>
#include <cstddef>
#include "GEOMAlgo_PassKeyShape.hxx"

//=======================================================================
//class    : GEOMAlgo_PassKeyShapeMapHasher
//purpose  :
//=======================================================================
class GEOMAlgo_PassKeyShapeMapHasher
{
 public:
  // hasher interface of NCollection maps (OCCT >= 7.8)
  std::size_t operator()(const GEOMAlgo_PassKeyShape& aPKey) const
  {
    return aPKey.HashCode();
  }

  bool operator()(const GEOMAlgo_PassKeyShape& aPKey1,
                  const GEOMAlgo_PassKeyShape& aPKey2) const
  {
    return aPKey1.IsEqual(aPKey2);
  }
};
#endif
