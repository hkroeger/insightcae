#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/boundaryconditions/mixingplaneggibc.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    // the mixing plane interface is only available in foam-extend.
    // Other versions are skipped through UnsupportedFeature from the BC constructor.
    class Case : public PimpleFoamCylinderOpenFOAMCase
    {
    public:
        using PimpleFoamCylinderOpenFOAMCase::PimpleFoamCylinderOpenFOAMCase;

        void createInletBC(OFDictData::dict &boundaryDict) override
        {
          arma::mat ofs = meshParameters_.geometry.L*meshParameters_.geometry.ex;

          insert(new MixingPlaneGGIBC(*this, "inlet", boundaryDict, MixingPlaneGGIBC::Parameters()
                                 .set_separationOffset(ofs)
                                 .set_rotationAxis(meshParameters_.geometry.ex)
                                 .set_shadowPatch("outlet")
                                 .set_zone("inlet")
                                 ));
          insert(new MixingPlaneGGIBC(*this, "outlet", boundaryDict, MixingPlaneGGIBC::Parameters()
                                 .set_separationOffset(-ofs)
                                 .set_rotationAxis(meshParameters_.geometry.ex)
                                 .set_shadowPatch("inlet")
                                 .set_zone("outlet")
                                 ));
        }

        void createOutletBC(OFDictData::dict &) override
        {
          // skip, done in createInletBC
        }

    } tc(argv[1]);

    tc.runTest();
  });
}
