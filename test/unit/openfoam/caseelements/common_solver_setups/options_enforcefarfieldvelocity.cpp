#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/options/enforcefarfieldvelocity.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new EnforceFarFieldVelocity(tc, EnforceFarFieldVelocity::Parameters()
                                          .set_farFieldPatches({"walls"})
                                          .set_farFieldVelocityFieldName("zero")
                                          .set_transitionDistance(0.1)
                                          .set_name("farFieldVelocity") ));

    tc.runTest();
  });
}
