/*
 * Baseline tests: run the plain test fixtures from
 * openfoamcasewithcylindermesh.h without any additional case element.
 *
 * These cover all case elements, which are implicitly used by every
 * other test (see list at the top of openfoamcasewithcylindermesh.h).
 * When bringing up a new OpenFOAM version, run these first:
 *
 *   ctest -R unit_openfoam_base_
 *
 * If they fail, the problem is in one of the fixture elements and not
 * in the element under test of the other tests.
 */

#include "openfoamcasewithcylindermesh.h"
#include "openfoam/oftimedirectories.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==3, "expected exactly two command line arguments: <OFE> <fixture>");

    std::string ofe(argv[1]), fixture(argv[2]);

    std::unique_ptr<OpenFOAMTestCase> tc;

    if (fixture=="simpleFoam_cylinder")
        tc.reset(new SimpleFoamCylinderOpenFOAMCase(ofe));
    else if (fixture=="simpleFoam_box")
        tc.reset(new SimpleFoamBoxOpenFOAMCase(ofe));
    else if (fixture=="pimpleFoam_cylinder")
        tc.reset(new PimpleFoamCylinderOpenFOAMCase(ofe));
    else if (fixture=="pimpleFoam_box")
        tc.reset(new PimpleFoamBoxOpenFOAMCase(ofe));
    else if (fixture=="rhoSimpleFoam_box")
        tc.reset(new SteadyCompressibleOpenFOAMCase<OpenFOAMCaseWithBoxMesh<> >(ofe));
    else if (fixture=="rhoSimpleFoam_cylinder")
        tc.reset(new SteadyCompressibleOpenFOAMCase<OpenFOAMCaseWithCylinderMesh<> >(ofe));
    else if (fixture=="cyclicPimpleFoam")
        tc.reset(new CyclicPimpleFoamOpenFOAMCase(ofe));
    else
        throw insight::Exception("unknown fixture: "+fixture);

    tc->runTest();

    insight::assertion(
        listTimeDirectories(tc->dir()).size()>1,
        "solver did not write any results" );
  });
}
