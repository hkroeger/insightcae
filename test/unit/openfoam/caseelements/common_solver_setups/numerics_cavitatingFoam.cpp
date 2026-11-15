#include "multiphasecase.h"
#include "openfoam/caseelements/numerics/cavitatingfoamnumerics.h"
#include "openfoam/caseelements/thermophysicalcaseelements.h"
#include "openfoam/caseelements/basic/twophasetransportproperties.h"

int main(int argc, char* argv[])
{
    return executeTest([=](){

        assertion( argc==2, "Exactly one command line arguments are required!");

        OpenFOAMCaseWithCylinderMesh<> cm(argv[1]);

        auto p = defaultParametersOf<cavitatingFoamNumerics>();
        p.deltaT=1e-5;
        p.endTime=1e-5;
        p.writeControl=cavitatingFoamNumerics::Parameters::writeControl_type::timeStep;
        p.writeInterval=1;
        p.rhoamb=1000.;
        cm.insert(new cavitatingFoamNumerics(cm, p));

        cm.insert(new cavitatingFoamThermodynamics(cm));
        cm.insert(new twoPhaseTransportProperties(cm, twoPhaseTransportProperties::Parameters()
          .set_nu1(1e-6)
          .set_rho1(1000.)
        ));
        cm.insert(new kOmegaSST_RASModel(cm));

        cm.runTest();
    });
}
