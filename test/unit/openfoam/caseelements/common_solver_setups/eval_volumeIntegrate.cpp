#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new volumeIntegrate(tc, volumeIntegrate::Parameters()
                         .set_fields({"p"})
                         .set_operation(volumeIntegrate::Parameters::operation_type::volAverage)
                         .set_outputControl("timeStep")
                         .set_name("pAverage") ));

    tc.insert(new volumeIntegrate(tc, volumeIntegrate::Parameters()
                         .set_fields({"p"})
                         .set_domain(volumeIntegrate::Parameters::domain_cellZone_type{"wholeDomain"})
                         .set_operation(volumeIntegrate::Parameters::operation_type::volIntegrate)
                         .set_outputControl("timeStep")
                         .set_name("pIntegrateZone") ));

    tc.runTest();

    for (const auto& n: {"pAverage", "pIntegrateZone"})
    {
        auto r = volumeIntegrate::readVolumeIntegrals(tc, tc.dir(), n);
        insight::assertion(r.n_rows>0 && r.n_cols>1, "no output from volumeIntegrate %s", n);
    }
  });
}
