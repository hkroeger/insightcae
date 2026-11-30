#ifndef INSIGHT_CAD_MAXCURVATURERIDGE_H
#define INSIGHT_CAD_MAXCURVATURERIDGE_H

#include <string>
#include <vector>

#include "TopoDS_Face.hxx"
#include "TopoDS_Edge.hxx"
#include "gp_Pnt.hxx"
#include "gp_Pnt2d.hxx"

namespace insight {
namespace cad {


struct MaxCurvatureRidgeSettings
{
  /// lateral resolution of the grid search for the start point (without seed point)
  int nStartGrid = 60;
  /// relative margin to the uv bounds, excluded from start point search
  double startMargin = 0.02;
  /// predictor step length relative to the face's bounding box diagonal
  double relStep = 5e-3;
  /// lateral search width of the corrector relative to the step length
  double lateralWidthFactor = 2.0;
  /// stop, if curvature drops below this fraction of the start curvature
  double minCurvatureFraction = 0.05;
  /// stop, if the direction of minimum curvature turns by more than this angle (degrees) in one step
  double maxTurnAngle = 60.;
  /// the corrector moves to the center of the band where curvature >= (1-plateauTolerance)*maximum
  /// (robust on flat-topped peaks like nearly circular leading edge noses)
  double plateauTolerance = 0.02;
  /// stop, if the corrector moves farther than this factor times the step length
  double maxLateralCorrection = 1.0;
  int maxSteps = 10000;
};


struct MaxCurvatureRidgeResult
{
  /// points of the ridge in the parameter space of the face, ordered
  std::vector<gp_Pnt2d> uv;
  /// maximum curvature magnitude at the start point
  double startCurvature = 0.;
  /// start point of the trace (uv)
  gp_Pnt2d uvStart;
  /// reason, why the trace stopped in negative/positive direction
  std::string stopReason[2];
  /// error description, if no ridge could be traced
  std::string error;

  bool ok() const { return error.empty() && uv.size()>1; }
};


/**
 * Traces the ridge line of maximum principal curvature magnitude on a face
 * (e.g. the leading edge of an airfoil surface).
 *
 * The start point is either the projection of seed onto the face (moved laterally onto the ridge)
 * or the point of maximum curvature magnitude found by a grid search.
 * From the start point, the ridge is followed in both directions by a predictor step
 * along the direction of minimum principal curvature and a corrector, which maximizes
 * the curvature magnitude along the direction of maximum principal curvature.
 */
MaxCurvatureRidgeResult traceMaxCurvatureRidge(
    const TopoDS_Face& face,
    const gp_Pnt* seed = nullptr,
    const MaxCurvatureRidgeSettings& settings = MaxCurvatureRidgeSettings() );


/**
 * Creates an edge on the face by interpolating the uv points of a ridge trace.
 * Returns a null edge, if the interpolation fails.
 */
TopoDS_Edge makeEdgeOnFace(
    const TopoDS_Face& face,
    const std::vector<gp_Pnt2d>& uv );


} // namespace cad
} // namespace insight

#endif // INSIGHT_CAD_MAXCURVATURERIDGE_H
