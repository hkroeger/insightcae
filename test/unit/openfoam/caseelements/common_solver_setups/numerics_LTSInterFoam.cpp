#include "multiphasecase.h"
#include "openfoam/caseelements/numerics/ltsinterfoamnumerics.h"
#include "openfoam/caseelements/basic/twophasetransportproperties.h"

int main(int argc, char* argv[])
{
    return executeTest([=](){

        assertion( argc==2, "Exactly one command line arguments are required!");

        OpenFOAMCaseWithCylinderMesh<> cm(argv[1]);

        auto p = defaultParametersOf<LTSInterFoamNumerics>();
        setShortRunMultiphaseNumerics(p);
        p.deltaT=1;
        p.endTime=1;
        cm.insert(new LTSInterFoamNumerics(cm, p));

        cm.insert(new gravity(cm));
        cm.insert(new twoPhaseTransportProperties(cm, twoPhaseTransportProperties::Parameters()
          .set_nu1(1e-6)
          .set_rho1(1025.)
        ));
        cm.insert(new kOmegaSST_RASModel(cm));

        cm.runTest();
    });
}
