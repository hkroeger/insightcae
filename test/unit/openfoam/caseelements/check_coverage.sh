#!/bin/bash
#
# Checks, that every OpenFOAM case element, boundary condition and
# sub-model, which is registered in a factory table, is covered by a test
# in test/unit/openfoam (i.e. its class name appears there, either in a
# test or in the list of implicitly covered elements in
# common_solver_setups/openfoamcasewithcylindermesh.h).
#
# Elements, for which no test exists yet, have to be listed in
# NOT_YET_COVERED below. This keeps the gaps visible and makes the check
# fail, when a new element is added without a test.
#
# usage: check_coverage.sh <source root>

SRC=${1:-$(dirname "$0")/../../../..}
TESTDIR=$SRC/test/unit/openfoam

NOT_YET_COVERED="
 chtMultiRegionNumerics chtMultiRegionFluidNumerics chtMultiRegionSolidNumerics CHTCoupledWall
 dynamicOversetFvMesh
 reactingTwoPhaseEulerFoamNumerics thermalPhaseChangeTwoPhaseSystem
 purePhase constantDiameter isothermalDiameter SchillerNaumannDrag sphericalHeatTransfer
 TabulatedSaturation noBlending constantCoefficient
 LaheyKEpsilon_RASModel continuousGasKEpsilon_RASModel
 blockMeshDict_CurvedCylinder blockMeshDict_CylWedge blockMeshDict_CylWedgeOrtho blockMeshDict_TubeMesh
 snappyHexMeshConfiguration Geometry PatchLayers ExplicitFeatureCurve
 RefinementBox RefinementCylinder RefinementSphere RefinementGeometry
 NearSurfaceRefinement NearTemplatePatchRefinement
"
# reasons:
#  - CHT: requires a multi-region mesh fixture
#  - overset: requires an overset mesh fixture (ESI only)
#  - reactingTwoPhaseEuler/thermalPhaseChange and its sub-models: elements are marked as stub
#  - Lahey/continuousGas k-epsilon: only usable with reactingTwoPhaseEulerFoam
#  - blockMesh templates and snappyHexMesh in toolkit_cad: require a fixture linked to toolkit_cad

SOURCES=$(find "$SRC/src/toolkit/openfoam" "$SRC/src/toolkit_cad/openfoam" \
            "$SRC"/src/toolkit_cad/blockmesh_*.cpp -name '*.cpp' 2>/dev/null)

REGISTERED=$( {
  grep -hoE "addToOpenFOAMCaseElementFactoryTable\s*\(\s*\w+" $SOURCES | sed -E 's/.*\(\s*//'
  grep -hoE "addToFactoryTable\s*\(\s*\w+\s*,\s*\w+" $SOURCES | sed -E 's/.*,\s*//'
} | sort -u )

if [ -z "$REGISTERED" ]; then
  echo "no registered case elements found below $SRC/src"
  exit 1
fi

missing=""
stale=""
for n in $REGISTERED; do
  if echo " $NOT_YET_COVERED " | grep -qw "$n"; then
    if grep -rqw --include='*.cpp' "$n" "$TESTDIR"; then
      stale="$stale $n"
    fi
  elif ! grep -rqw --include='*.cpp' --include='*.h' "$n" "$TESTDIR"; then
    missing="$missing $n"
  fi
done

rc=0
if [ -n "$missing" ]; then
  echo "The following registered case elements are not covered by any test in $TESTDIR:"
  for n in $missing; do echo "  $n"; done
  echo "Add a test, or (if it cannot be tested yet) add it to NOT_YET_COVERED in $0"
  rc=1
fi
if [ -n "$stale" ]; then
  echo "The following elements are listed in NOT_YET_COVERED, but appear in a test now. Remove them from the list:"
  for n in $stale; do echo "  $n"; done
  rc=1
fi
[ $rc -eq 0 ] && echo "all $(echo $REGISTERED | wc -w) registered case elements are covered or listed as not yet covered"
exit $rc
