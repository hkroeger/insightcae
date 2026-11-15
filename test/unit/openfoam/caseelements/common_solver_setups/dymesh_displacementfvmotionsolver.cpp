#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/dynamicmesh/displacementfvmotionsolver.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    // all boundaries are fixed (PassiveMeshMotion, which is the default mesh motion BC)
    PimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new displacementFvMotionSolver(tc));

    tc.runTest();

    assertFieldInLatestTimeDirectory(tc.dir(), "pointDisplacement");
  });
}
