#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new fieldAveraging(tc, fieldAveraging::Parameters()
                                 .set_fields({"U", "p"})
                                 .set_outputControl("timeStep")
                                 .set_name("averaging") ));

    tc.runTest();

    assertFieldInLatestTimeDirectory(tc.dir(), "UMean");
    assertFieldInLatestTimeDirectory(tc.dir(), "pMean");
  });
}
