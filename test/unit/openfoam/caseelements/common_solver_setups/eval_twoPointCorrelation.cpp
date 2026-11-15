#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new twoPointCorrelation(tc, twoPointCorrelation::Parameters()
                         .set_p0(vec3(-0.3,0,0.5))
                         .set_directionSpan(vec3(0.6,0,0))
                         .set_homogeneousTranslationUnit(vec3(0,0,0.1))
                         .set_np(10)
                         .set_nph(2)
                         .set_outputControl("timeStep")
                         .set_name("tpc") ));

    tc.runTest();

    auto c = twoPointCorrelation::readCorrelations(tc, tc.dir(), "tpc");
    insight::assertion(c.size()>0, "no output from twoPointCorrelation");
  });
}
