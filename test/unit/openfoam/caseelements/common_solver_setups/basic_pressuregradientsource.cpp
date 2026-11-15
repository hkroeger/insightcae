#include "openfoamcasewithcylindermesh.h"

#include "openfoam/caseelements/basic/pressuregradientsource.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    CyclicPimpleFoamOpenFOAMCase tc(argv[1]);

    PressureGradientSource::Parameters p;
    p.set_name("meanVelocity");
    p.set_Ubar(vec3( 0., 0., 1. ));
    tc.insert(new PressureGradientSource(tc, p));

    tc.runTest();
  });
}
