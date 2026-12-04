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

#include "openfoampatches.h"
#include "parser.h"
#include "parser_tools.h"
#include "parameterlisthash.h"

#include "openfoam/ofpolymeshreader.h"

#include "base/tools.h"
#include "base/exception.h"
#include "base/boost_include.h"
#include "base/translations.h"

#include <boost/spirit/include/qi.hpp>

namespace qi = boost::spirit::qi;
namespace phx   = boost::phoenix;
namespace fs = boost::filesystem;


namespace insight {
namespace cad {


namespace {

/**
 * escape all special characters of a regular expression
 */
std::string regexEscape(const std::string& s)
{
  static const std::string special = ".^$|()[]{}*+?\\";
  std::string r;
  for (char c: s)
  {
    if (special.find(c)!=std::string::npos)
      r.push_back('\\');
    r.push_back(c);
  }
  return r;
}

}




defineType(OpenFOAMPatches);
addToStaticFunctionTable(Feature, OpenFOAMPatches, insertrule);
addToStaticFunctionTable(Feature, OpenFOAMPatches, ruleDocumentation);




OpenFOAMPatches::OpenFOAMPatches(const OpenFOAMPatches& o, TreeCloneMap& tcm)
  : STL(o, tcm),
    caseDir_(o.caseDir_),
    patchNamePatterns_(o.patchNamePatterns_),
    regionName_(o.regionName_),
    time_(o.time_),
    preloaded_(o.preloaded_)
{}




OpenFOAMPatches::OpenFOAMPatches(
    const boost::filesystem::path& caseDir,
    const PatchNamePatterns& patchNamePatterns,
    const std::string& regionName,
    const std::string& time,
    TransformationSpecification transform,
    std::shared_ptr<const OFPatchSurface> preloaded )
  : STL( vtkSmartPointer<vtkPolyData>(), transform ),
    caseDir_(caseDir),
    patchNamePatterns_(patchNamePatterns),
    regionName_(regionName),
    time_(time),
    preloaded_(preloaded)
{
  // a null transform feature means: no transformation
  if (auto *fp=boost::get<FeaturePtr>(&transform_))
  {
    if (!*fp) transform_=boost::blank();
  }
}




fs::path OpenFOAMPatches::polyMeshDir() const
{
  if ( fs::exists(caseDir_/"boundary")
      || fs::exists(caseDir_/"boundary.gz") )
  {
    return caseDir_;
  }
  return polyMeshDirectory(caseDir_, regionName_, time_);
}




OpenFOAMPatches::PatchNamePatterns
OpenFOAMPatches::effectivePatchNamePatterns() const
{
  if (patchNamePatterns_.empty())
    return { ".*" };
  return patchNamePatterns_;
}




size_t OpenFOAMPatches::calcHash() const
{
  ParameterListHash h;

  h+=this->type();

  auto pmd = polyMeshDir();
  h+=pmd.string();
  for (const auto& p: effectivePatchNamePatterns())
    h+=p;

  // detect changes of the mesh files:
  // include size and modification time of the relevant files
  for (const std::string fn: {"boundary", "faces", "points"})
  {
    for (const auto& f: { pmd/fn, pmd/(fn+".gz") })
    {
      boost::system::error_code ec;
      if (fs::exists(f, ec))
      {
        h+=f.string();
        auto sz = fs::file_size(f, ec);
        h+=size_t(ec ? 0 : sz);
        auto t = fs::last_write_time(f, ec);
        h+=int64_t(ec ? 0 : t);
      }
    }
  }

  addTransformToHash(h);

  return h.getHash();
}




OFPatchSurface OpenFOAMPatches::readSurface() const
{
  auto pmd = polyMeshDir();

  CurrentExceptionContext ex(
      _("reading patches from OpenFOAM mesh in %s"),
      pmd.string().c_str() );

  auto surf = readPolyMeshPatchSurface(
      pmd, effectivePatchNamePatterns() );

  if (surf.nFaces()==0)
  {
    auto patches = readPolyMeshBoundary(pmd);
    std::vector<std::string> pn;
    for (const auto& p: patches)
      pn.push_back(p.first);

    throw insight::Exception(
        _("No faces were selected from the mesh in %s by the patch name pattern(s) %s.\n"
          "Available patches are: %s"),
        pmd.string().c_str(),
        boost::join(effectivePatchNamePatterns(), ", ").c_str(),
        boost::join(pn, ", ").c_str() );
  }

  return surf;
}




void OpenFOAMPatches::build()
{
  ExecTimer t("OpenFOAMPatches::build() ["+featureSymbolName()+"]");

  if (preloaded_)
    surface_ = preloaded_;
  else
    surface_ = std::make_shared<const OFPatchSurface>(readSurface());

  STL::build();

  // provide each patch separately
  CurrentExceptionContext ex(_("creating patch subshapes"));
  for (const auto& pf: surface_->patchFaces)
  {
    std::shared_ptr<const OFPatchSurface> ps;
    if (surface_->patchFaces.size()==1)
    {
      ps = surface_; // the same surface
    }
    else
    {
      auto sub = std::make_shared<OFPatchSurface>(
          subSurface(*surface_, pf.second.first, pf.second.second) );
      sub->patchFaces[pf.first] = { 0, sub->nFaces() };
      ps = sub;
    }

    // equivalent to an OpenFOAMPatches feature selecting only this patch
    providedSubshapes_[pf.first] =
        std::shared_ptr<OpenFOAMPatches>(
          new OpenFOAMPatches(
            caseDir_,
            { regexEscape(pf.first) },
            regionName_, time_,
            transform_,
            ps ) );
  }
}




vtkSmartPointer<vtkPolyData> OpenFOAMPatches::readGeometry()
{
  if (surface_)
    return toVTKPolyData(*surface_);
  else
    return toVTKPolyData(readSurface());
}




void OpenFOAMPatches::copyResultsFrom(const Feature& o)
{
  STL::copyResultsFrom(o);
  if (const auto* op = dynamic_cast<const OpenFOAMPatches*>(&o))
  {
    surface_ = op->surface_;
  }
}




const OFPatchSurface& OpenFOAMPatches::surface() const
{
  checkForBuildDuringAccess();
  insight::assertion(bool(surface_), "internal error: surface not available");
  return *surface_;
}




OFPatchSurface OpenFOAMPatches::transformedSurface() const
{
  OFPatchSurface ts(surface());
  if (auto tr = geometryTransformation())
  {
    for (size_t i=0; i<ts.nPoints(); ++i)
    {
      double* x = &ts.points[3*i];
      gp_Pnt p = gp_Pnt(x[0], x[1], x[2]).Transformed(*tr);
      x[0]=p.X(); x[1]=p.Y(); x[2]=p.Z();
    }
  }
  return ts;
}




FeaturePtr OpenFOAMPatches::createFromParser(
    const boost::filesystem::path& caseDir,
    const PatchNamePatterns& patchNamePatterns,
    const boost::optional<std::string>& regionName,
    const boost::optional<std::string>& time,
    const boost::optional<FeaturePtr>& transformFeature )
{
  TransformationSpecification trsf = boost::blank();
  if (transformFeature && *transformFeature)
    trsf = *transformFeature;

  return OpenFOAMPatches::create(
      caseDir,
      patchNamePatterns,
      regionName ? *regionName : std::string(),
      time ? *time : std::string("constant"),
      trsf );
}




void OpenFOAMPatches::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
      (
        "OpenFOAMPatches",
        std::make_shared<parser::ISCADParser::ModelstepRule>(
           ( '('
              >> ruleset.r_path
              >> *( ',' >> ruleset.r_string )
              >> -( ',' >> parser::kw("region") > ruleset.r_string )
              >> -( ',' >> parser::kw("time") > ruleset.r_string )
              >> -( ',' >> ruleset.r_solidmodel_expression )
              >> ')' )
                  [ qi::_val = phx::bind(
                       &OpenFOAMPatches::createFromParser,
                       qi::_1, qi::_2, qi::_3, qi::_4, qi::_5) ]
          )
      );
}




FeatureCmdInfoList OpenFOAMPatches::ruleDocumentation()
{
  return {
        FeatureCmdInfo
        (
          "OpenFOAMPatches",

          "( <path:case or polyMesh directory> [, <string:patch name regex>, ... ] [, region <string:region name>] [, time <string:time directory>] [, <feature:other transform feature> ] )",

          _("Read boundary patches directly from an OpenFOAM polyMesh (no OpenFOAM installation required) and provide them as a triangulated surface, like STL."
            " All patches, whose names match any of the given regular expressions, are read. If no expression is given, all patches are read."
            " The path can be either the case directory (then the mesh is read from <time>[/<region>]/polyMesh, time defaults to 'constant') or directly a polyMesh directory."
            " The result can only be used for display and in places where STL geometry is accepted (e.g. as hull in Hydrostatics), no modelling operations can be performed on it."
            " Each selected patch is also available separately as subshape, named like the patch (e.g. feat.rotor)."
            " Transformations can be reused from other transform features.")
          )
        };
}




boost::optional<BOMDescriptionData> OpenFOAMPatches::BOMDescription() const
{
  return boost::optional<BOMDescriptionData>();
}




}
}
