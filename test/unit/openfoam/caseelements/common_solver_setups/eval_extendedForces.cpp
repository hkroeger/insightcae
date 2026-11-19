#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new extendedForces(tc, extendedForces::Parameters()
                         .set_patches({"walls"})
                         .set_rhoInf(1000.)
                         .set_outputControl("timeStep")
                         .set_name("wallForces") ));

    tc.runTest();

    auto f = extendedForces::readForces(tc, tc.dir(), "wallForces");
    insight::assertion(f.n_rows>0 && f.n_cols>=13, "no or incomplete output from extendedForces (got %dx%d)", int(f.n_rows), int(f.n_cols));
  });
}
