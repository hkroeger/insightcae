#include "multiphasecase.h"
#include "openfoam/caseelements/numerics/interphasechangefoamnumerics.h"
#include "openfoam/caseelements/basic/cavitationtwophasetransportproperties.h"

int main(int argc, char* argv[])
{
    return executeTest([=](){

        assertion( argc==2, "Exactly one command line arguments are required!");

        OpenFOAMCaseWithCylinderMesh<> cm(argv[1]);

        auto p = defaultParametersOf<interPhaseChangeFoamNumerics>();
        setShortRunMultiphaseNumerics(p);
        cm.insert(new interPhaseChangeFoamNumerics(cm, p));

        cm.insert(new gravity(cm));
        // default cavitation model: SchnerrSauer
        cm.insert(new cavitationTwoPhaseTransportProperties(
            cm, defaultParametersOf<cavitationTwoPhaseTransportProperties>() ));
        cm.insert(new kOmegaSST_RASModel(cm));

        cm.runTest();
    });
}
