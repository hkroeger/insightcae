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
 */

#ifndef INSIGHT_CAD_OPENFOAMPATCHES_H
#define INSIGHT_CAD_OPENFOAMPATCHES_H

#include "cadfeatures/stl.h"
#include "openfoam/ofpolymeshreader.h"

#include "boost/optional.hpp"

namespace insight {
namespace cad {


/**
 * @brief The OpenFOAMPatches class
 * reads boundary patches directly from an OpenFOAM polyMesh
 * (no OpenFOAM installation required) and provides them as
 * triangulated surface, like STL. It can be used wherever an STL feature
 * can be used.
 *
 * Each selected patch is also provided as a subshape (OpenFOAMPatches feature) under its patch name.
 *
 * The result is cacheable: the hash includes the size and modification
 * time of the polyMesh files, so that a regenerated mesh is read again.
 */
class OpenFOAMPatches
    : public STL
{
public:
  typedef std::vector<std::string> PatchNamePatterns;

private:
  /**
   * case directory or polyMesh directory
   */
  boost::filesystem::path caseDir_;

  /**
   * regular expressions for patch selection. Empty: all patches.
   */
  PatchNamePatterns patchNamePatterns_;

  std::string regionName_;
  std::string time_;

  /**
   * surface, which was already read (for patch subshapes).
   * If set, it is used instead of reading the mesh files.
   */
  std::shared_ptr<const OFPatchSurface> preloaded_;

  /**
   * the surface read from the mesh (untransformed), build result
   */
  std::shared_ptr<const OFPatchSurface> surface_;

  OFPatchSurface readSurface() const;

  OpenFOAMPatches(const OpenFOAMPatches& o, TreeCloneMap& tcm);

  OpenFOAMPatches(
      const boost::filesystem::path& caseDir,
      const PatchNamePatterns& patchNamePatterns = PatchNamePatterns(),
      const std::string& regionName = std::string(),
      const std::string& time = "constant",
      TransformationSpecification transform = boost::blank(),
      std::shared_ptr<const OFPatchSurface> preloaded = nullptr );

protected:
  size_t calcHash() const override;
  void build() override;
  vtkSmartPointer<vtkPolyData> readGeometry() override;
  void copyResultsFrom(const Feature& o) override;

public:
  declareType("OpenFOAMPatches");
  CREATE_FUNCTION(OpenFOAMPatches);
  CLONEABLE(OpenFOAMPatches);

  /**
   * the polyMesh directory, from which the patches are read:
   * caseDir itself, if it contains a boundary file,
   * <caseDir>/<time>[/<region>]/polyMesh otherwise.
   */
  boost::filesystem::path polyMeshDir() const;

  /**
   * the surface as read from the mesh (original polygon faces, untransformed)
   */
  const OFPatchSurface& surface() const;

  /**
   * the surface with the transformation of this feature applied
   */
  OFPatchSurface transformedSurface() const;

  /**
   * patterns, which are actually used (".*" if none were given)
   */
  PatchNamePatterns effectivePatchNamePatterns() const;

  static FeaturePtr createFromParser(
      const boost::filesystem::path& caseDir,
      const PatchNamePatterns& patchNamePatterns,
      const boost::optional<std::string>& regionName,
      const boost::optional<std::string>& time,
      const boost::optional<FeaturePtr>& transformFeature );

  static void insertrule(parser::ISCADParser& ruleset);
  static FeatureCmdInfoList ruleDocumentation();

  boost::optional<BOMDescriptionData> BOMDescription() const override;
};


}
}

#endif // INSIGHT_CAD_OPENFOAMPATCHES_H
