#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/basic/source.h"
#include "openfoam/caseelements/basic/passivescalar.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    // the cylinder mesh has all cells in cellZone "wholeDomain"
    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new PassiveScalar(tc, PassiveScalar::Parameters()
                                .set_fieldname("T") ));

    const cellSetFvOption::Parameters::selectionMode_cellZone_type
        wholeDomain{"wholeDomain"};

    source::Parameters Tsp;
    Tsp.set_fieldName("T")
       .set_value(source::Parameters::value_scalar_type{1.0, 0.0});
    Tsp.set_selectionMode(wholeDomain)
       .set_name("Tsource");
    tc.insert(new source(tc, Tsp));

    source::Parameters Usp;
    Usp.set_fieldName("U")
       .set_volumeMode(source::Parameters::volumeMode_type::specific)
       .set_value(source::Parameters::value_vector_type{vec3(0,0,1), 0.0});
    Usp.set_selectionMode(wholeDomain)
       .set_name("Usource");
    tc.insert(new source(tc, Usp));

    tc.runTest();
  });
}
