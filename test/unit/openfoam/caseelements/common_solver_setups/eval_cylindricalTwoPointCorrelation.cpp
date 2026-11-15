#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new cylindricalTwoPointCorrelation(tc, cylindricalTwoPointCorrelation::Parameters()
                         .set_ez(vec3(0,0,1))
                         .set_er(vec3(1,0,0))
                         .set_p0(vec3(0,0,0.5))
                         .set_directionSpan(vec3(0.3,0,0))
                         .set_homogeneousTranslationUnit(vec3(0,0,0.1))
                         .set_np(10)
                         .set_nph(2)
                         .set_outputControl("timeStep")
                         .set_name("ctpc") ));

    tc.runTest();

    auto c = twoPointCorrelation::readCorrelations(tc, tc.dir(), "ctpc");
    insight::assertion(c.size()>0, "no output from cylindricalTwoPointCorrelation");
  });
}
