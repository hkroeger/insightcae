#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/numerics/potentialfreesurfacefoamnumerics.h"
#include "openfoam/caseelements/boundaryconditions/potentialfreesurfacebc.h"
#include "openfoam/caseelements/basic/gravity.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public OpenFOAMCaseWithCylinderMesh<>
    {
    public:
        using OpenFOAMCaseWithCylinderMesh<>::OpenFOAMCaseWithCylinderMesh;

        void createOutletBC(OFDictData::dict& bd) override
        {
            // top of the cylinder (gravity points in -z)
            insert(new PotentialFreeSurfaceBC(*this, "outlet", bd));
        }

        void createCaseElements() override
        {
            potentialFreeSurfaceFoamNumerics::Parameters p;
            p.pinternal=0;
            p.writeControl=potentialFreeSurfaceFoamNumerics::Parameters::timeStep;
            p.writeInterval=1;
            p.deltaT=1e-3;
            p.endTime=1e-3;

            PIMPLESettings::Parameters ti;
            CompressiblePIMPLESettings::Parameters::pressure_velocity_coupling_PIMPLE_type pimple;
            ti.timestep_control=PIMPLESettings::Parameters::timestep_control_fixed_type{};
            pimple.max_nOuterCorrectors=1;
            pimple.nCorrectors=1;
            ti.pressure_velocity_coupling=pimple;
            p.time_integration=ti;

            insert(new potentialFreeSurfaceFoamNumerics(*this, p));
            insert(new gravity(*this));
            insert(new singlePhaseTransportProperties(*this));
            insert(new kOmegaSST_RASModel(*this));
        }
    } tc(argv[1]);

    tc.runTest();
  });
}
