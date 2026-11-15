#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/evaluation/zonebalance.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new zoneBalance(tc, zoneBalance::Parameters()
                              .set_name("balance") ));

    tc.runTest();

    auto b = zoneBalance::readBalance(tc, tc.dir(), "balance");
    insight::assertion(b.n_rows>0, "no output from zoneBalance");
  });
}
