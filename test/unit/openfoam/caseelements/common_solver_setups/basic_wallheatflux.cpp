#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/basic/wallheatflux.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_heat.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public SteadyCompressibleOpenFOAMCase<OpenFOAMCaseWithCylinderMesh<> >
    {
    public:
        using SteadyCompressibleOpenFOAMCase<OpenFOAMCaseWithCylinderMesh<> >::SteadyCompressibleOpenFOAMCase;

        void createWallBC(OFDictData::dict& bd) override
        {
            // heated walls, so that there is some heat flux
            insert(new WallBC(*this, "walls", bd, WallBC::Parameters()
                              .set_heattransfer(
                                  std::make_shared<HeatBC::FixedTemperatureBC>(
                                      HeatBC::FixedTemperatureBC::Parameters()
                                      .set_T(FieldData::uniformSteady(400.)) ) ) ));
        }
    } tc(argv[1]);

    tc.insert(new wallHeatFlux(tc, wallHeatFlux::Parameters()
                               .set_patches({"walls"})
                               .set_outputControl("timeStep")
                               .set_name("whf") ));

    tc.runTest();

    auto q = wallHeatFlux::readWallHeatFlux(tc, tc.dir(), "", "whf");
    insight::assertion(q.size()>0, "no output from wallHeatFlux");
  });
}
