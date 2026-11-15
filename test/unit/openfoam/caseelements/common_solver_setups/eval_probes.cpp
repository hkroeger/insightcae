#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new probes(tc, probes::Parameters()
                         .set_fields({"U", "p"})
                         .set_probeLocations({vec3(0,0,0.5), vec3(0.2,0,0.3)})
                         .set_outputControl("timeStep")
                         .set_name("testprobes") ));

    tc.runTest();

    auto U = probes::readProbes(tc, tc.dir(), "testprobes", "U");
    insight::assertion(U.n_rows>0, "no probe samples of U found");
    // first column is time
    insight::assertion(U.n_cols==1+2, "expected 2 probe locations, got %d", int(U.n_cols)-1);
    insight::assertion(U.n_slices==3, "expected 3 components of U, got %d", int(U.n_slices));

    auto p = probes::readProbes(tc, tc.dir(), "testprobes", "p");
    insight::assertion(p.n_rows>0, "no probe samples of p found");

    auto loc = probes::readProbesLocations(tc, tc.dir(), "testprobes");
    insight::assertion(loc.n_rows==2, "expected 2 probe locations");
  });
}
