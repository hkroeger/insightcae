#include "multiphasecase.h"
#include "openfoam/caseelements/numerics/compressibleinterfoamnumerics.h"
#include "openfoam/caseelements/basic/compressibletwophasethermophysicalproperties.h"

int main(int argc, char* argv[])
{
    return executeTest([=](){

        assertion( argc==2, "Exactly one command line arguments are required!");

        OpenFOAMCaseWithCylinderMesh<> cm(argv[1]);

        auto p = defaultParametersOf<compressibleInterFoamNumerics>();
        setShortRunMultiphaseNumerics(p);
        cm.insert(new compressibleInterFoamNumerics(cm, p));

        cm.insert(new gravity(cm));
        cm.insert(new compressibleTwoPhaseThermophysicalProperties(
            cm, defaultParametersOf<compressibleTwoPhaseThermophysicalProperties>() ));
        cm.insert(new kOmegaSST_RASModel(cm));

        cm.runTest();
    });
}
