#include "maxsurfacecurvature.h"
#include "parser.h"
#include "cadfeature.h"
#include "datum.h"
#include "base/boost_include.h"
#include <boost/spirit/include/qi.hpp>
#include "base/translations.h"

#include "maxcurvatureridge.h"

namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace std;
using namespace boost;

namespace insight {
namespace cad {




defineType(MaxSurfaceCurvature);
//addToFactoryTable(Feature, MaxSurfaceCurvature);
addToStaticFunctionTable(Feature, MaxSurfaceCurvature, insertrule);
addToStaticFunctionTable(Feature, MaxSurfaceCurvature, ruleDocumentation);

size_t MaxSurfaceCurvature::calcHash() const
{
  ParameterListHash h;
  h+=this->type();
  h+=*faces_;
  if (startPoint_) h+=*startPoint_;
  return h.getHash();
}




void MaxSurfaceCurvature::build()
{
  BRep_Builder bb;
  TopoDS_Compound res;
  bb.MakeCompound ( res );

  std::unique_ptr<gp_Pnt> seed;
  if (startPoint_)
    seed.reset(new gp_Pnt(to_Pnt(startPoint_->value())));

  for (const auto f_i: faces_->data())
  {
    TopoDS_Face f = faces_->model()->face(f_i);

    auto r = traceMaxCurvatureRidge(f, seed.get());

    if (!r.ok())
    {
      throw insight::Exception(
            _("MaxSurfaceCurvature: could not trace a curvature ridge on face %d: %s"),
            int(f_i), r.error.c_str() );
    }

    insight::dbg()
        << "MaxSurfaceCurvature: face "<<f_i
        << ": traced "<<r.uv.size()<<" points from uv=("
        << r.uvStart.X()<<", "<<r.uvStart.Y()<<"), max. curvature "<<r.startCurvature
        << ", stopped: \""<<r.stopReason[0]<<"\" / \""<<r.stopReason[1]<<"\""
        << std::endl;

    TopoDS_Edge ec = makeEdgeOnFace(f, r.uv);
    if (ec.IsNull())
    {
      throw insight::Exception(
            _("MaxSurfaceCurvature: building the curve on face %d failed!"), int(f_i));
    }

    bb.Add(res, ec);
  }

  setShape(res);
}



MaxSurfaceCurvature::MaxSurfaceCurvature(
    const MaxSurfaceCurvature&o, TreeCloneMap& tcm)
    : Feature(o, tcm), CL(faces_), CL(startPoint_)
{}



MaxSurfaceCurvature::MaxSurfaceCurvature(FeatureSetPtr faces, VectorPtr startPoint)
: faces_(faces), startPoint_(startPoint)
{
}




void MaxSurfaceCurvature::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
  (
    "MaxSurfaceCurvature",
    std::make_shared<parser::ISCADParser::ModelstepRule>(

    ( '(' > ruleset.r_faceFeaturesExpression
          > ( ( ',' > ruleset.r_vectorExpression ) | qi::attr(VectorPtr()) )
          > ')' )
        [ qi::_val = phx::bind(
                       &MaxSurfaceCurvature::create<FeatureSetPtr, VectorPtr>,
                       qi::_1, qi::_2) ]

    )
  );
}




FeatureCmdInfoList MaxSurfaceCurvature::ruleDocumentation()
{
    return {
        FeatureCmdInfo
        (
            "MaxSurfaceCurvature",

            "( <faceSelection> [, <vector:startPoint>] )",

          _("Traces the ridge line of maximum curvature on each of the selected faces, e.g. the leading edge of an airfoil surface."
            " The trace starts from the point of maximum curvature on the face or, if a start point is given, from the curvature ridge next to the projection of the start point onto the face."
            " It follows the ridge in both directions until it reaches the face boundary or the curvature drops below 5% of the start value."
            " Returns a compound with one edge per face.")
        )
    };
}



}
}

