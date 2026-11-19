#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new cuttingPlane(tc, cuttingPlane::Parameters()
                         .set_fields({"U", "p"})
                         .set_basePoint(vec3(0,0,0.5))
                         .set_normal(vec3(0,0,1))
                         .set_outputControl("timeStep")
                         .set_name("midplane") ));

    tc.runTest();

    assertFunctionObjectOutput(tc.dir(), "midplane");
  });
}
