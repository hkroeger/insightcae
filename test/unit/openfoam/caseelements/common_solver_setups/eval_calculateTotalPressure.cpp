#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/evaluation/calculatetotalpressure.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SteadyCompressibleOpenFOAMCase<OpenFOAMCaseWithCylinderMesh<> > tc(argv[1]);

    tc.insert(new calculateTotalPressure(tc, calculateTotalPressure::Parameters()
                                         .set_pAmbient(1e5)
                                         .set_name("totalPressure") ));

    tc.runTest();

    assertFieldInLatestTimeDirectory(tc.dir(), "pTotal");
  });
}
