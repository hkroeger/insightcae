#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/basic/mrfzone.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    // the cylinder mesh has all cells in cellZone "wholeDomain"
    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new MRFZone(tc, MRFZone::Parameters()
                          .set_name("wholeDomain")
                          .set_rpm(10.)
                          .set_nonRotatingPatches({"inlet", "outlet"})
                          .set_rotationCentre(vec3(0,0,0))
                          .set_rotationAxis(vec3(0,0,1)) ));

    tc.runTest();
  });
}
