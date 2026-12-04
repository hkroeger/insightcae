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

#ifndef STL_H
#define STL_H

#include "cadfeature.h"
#include "parameterlisthash.h"
#include "MeshVS_Mesh.hxx"

#include "boost/variant.hpp"
#include "vtkSmartPointer.h"
#include "vtkPolyData.h"

namespace insight {
namespace cad {


/**
 * @brief The STL class
 * loads and displays a triangulated surface.
 * The surfaces cannot be modified.
 */
class STL
    : public Feature
{
public:

  typedef boost::variant<
    boost::filesystem::path,
    vtkSmartPointer<vtkPolyData>
  > GeometrySpecification;

  typedef boost::variant<
    boost::blank,
    gp_Trsf,
    FeaturePtr
  > TransformationSpecification;

private:
  GeometrySpecification geometry_;

protected:
  TransformationSpecification transform_;

  STL(const STL&o, TreeCloneMap& tcm);
  STL(GeometrySpecification geometry);

  STL(GeometrySpecification geometry,
      TransformationSpecification transform);

  /**
   * hash contribution of the transformation specification
   */
  void addTransformToHash(ParameterListHash& h) const;

  /**
   * the transformation to apply to the geometry, null if none
   */
  std::unique_ptr<gp_Trsf> geometryTransformation() const;

  /**
   * provides the surface to triangulate.
   * Derived classes may override this to read their geometry from other sources.
   */
  virtual vtkSmartPointer<vtkPolyData> readGeometry();

protected:
    Handle(Poly_Triangulation) aSTLMesh_;

    size_t calcHash() const override;
    void build() override;
    bool isCacheable() const override { return true; }

public:
    declareType("STL");
    void replaceDependency(const DependencyReplacement& repl) override;
    void addDependencies(DependencyList& dl) const override;
    CREATE_FUNCTION(STL);
    CLONEABLE(STL);

    static void insertrule(parser::ISCADParser& ruleset);
    static FeatureCmdInfoList ruleDocumentation();

    boost::optional<BOMDescriptionData> BOMDescription() const override;
};


}
}

#endif // STL_H
