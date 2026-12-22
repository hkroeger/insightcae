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


#include "ofpatchcadfeature.h"
#include "cadfeatures/stl.h"
#include "cadfeatures/openfoampatches.h"

namespace insight {
namespace cad {


FeaturePtr toFeature(const OFPatchSurface& surf)
{
  return STL::create<STL::GeometrySpecification>(
      toVTKPolyData(surf) );
}


FeaturePtr readOpenFOAMPatchAsFeature(
    const boost::filesystem::path& caseDir,
    const std::string& patchNamePattern,
    const std::string& regionName,
    const std::string& time )
{
  return readOpenFOAMPatchesAsFeature(
      caseDir, {patchNamePattern}, regionName, time );
}


FeaturePtr readOpenFOAMPatchesAsFeature(
    const boost::filesystem::path& caseDir,
    const std::vector<std::string>& patchNamePatterns,
    const std::string& regionName,
    const std::string& time )
{
  return OpenFOAMPatches::create(
      caseDir, patchNamePatterns, regionName, time );
}


} // namespace cad
} // namespace insight
