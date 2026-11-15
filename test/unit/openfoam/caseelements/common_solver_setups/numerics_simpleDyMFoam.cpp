#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/numerics/simpledymfoamnumerics.h"
#include "openfoam/caseelements/dynamicmesh/displacementfvmotionsolver.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public SimpleFoamCylinderOpenFOAMCase
    {
    public:
        Case(const std::string& ofe)
            : SimpleFoamCylinderOpenFOAMCase(ofe, CaseFeatures{CaseFeature::Numerics})
        {}

        void createCaseElements() override
        {
            SimpleFoamCylinderOpenFOAMCase::createCaseElements();

            simpleDyMFoamNumerics::Parameters p;
            p.pinternal=1e5;
            p.endTime=1;
            p.FEMinterval=1;
            insert(new simpleDyMFoamNumerics(*this, p));

            // all boundaries are fixed (PassiveMeshMotion)
            insert(new displacementFvMotionSolver(*this));
        }
    } tc(argv[1]);

    // simpleDyMFoam is a custom solver, which is built for OF-1.6-ext only
    requireExecutable(tc, "simpleDyMFoam");

    tc.runTest();
  });
}
