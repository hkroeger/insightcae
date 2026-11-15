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

    tc.insert(new source(tc, source::Parameters()
                         .set_fieldName("T")
                         .set_zoneName("wholeDomain")
                         .set_value(source::Parameters::value_scalar_type{1.0, 0.0})
                         .set_name("Tsource") ));

    tc.insert(new source(tc, source::Parameters()
                         .set_fieldName("U")
                         .set_zoneName("wholeDomain")
                         .set_volumeMode(source::Parameters::volumeMode_type::specific)
                         .set_value(source::Parameters::value_vector_type{vec3(0,0,1), 0.0})
                         .set_name("Usource") ));

    tc.runTest();
  });
}
