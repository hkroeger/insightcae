#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/dynamicmesh/velocitytetfemmotionsolver.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    // foam-extend only; other versions are skipped by UnsupportedFeature
    // all boundaries are fixed (PassiveMeshMotion, which is the default mesh motion BC)
    PimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new velocityTetFEMMotionSolver(tc));

    tc.runTest();
  });
}
