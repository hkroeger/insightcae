#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new surfaceIntegrate(tc, surfaceIntegrate::Parameters()
                         .set_fields({"p"})
                         .set_domain(surfaceIntegrate::Parameters::domain_patch_type{"inlet"})
                         .set_operation(surfaceIntegrate::Parameters::operation_type::areaAverage)
                         .set_outputControl("timeStep")
                         .set_name("pInlet") ));

    tc.runTest();

    auto r = surfaceIntegrate::readSurfaceIntegrate(tc, tc.dir(), "pInlet");
    insight::assertion(r.n_rows>0 && r.n_cols>1, "no output from surfaceIntegrate");
  });
}
