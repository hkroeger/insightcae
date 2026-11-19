#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/basic/porouszone.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    // the cylinder mesh has all cells in cellZone "wholeDomain"
    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    porousZoneOption::Parameters p;
    p.set_name("wholeDomain");
    p.set_selectionMode(cellSetFvOption::Parameters::selectionMode_cellZone_type{"wholeDomain"});
    p.porousZone.d=vec3(1e3, 1e3, 1e3);
    p.porousZone.f=vec3(1, 1, 1);
    tc.insert(new porousZoneOption(tc, p));

    tc.runTest();
  });
}
