#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/boundaryconditions/overlapggibc.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public PimpleFoamCylinderOpenFOAMCase
    {
    public:
        using PimpleFoamCylinderOpenFOAMCase::PimpleFoamCylinderOpenFOAMCase;

        void createMesh() override
        {
            // OpenFOAM >=2.1 uses cyclicPeriodicAMI, which requires a
            // lateral periodic patch pair, i.e. a sector mesh.
            // There is no sector mesh fixture yet.
            if (OFversion()>=210)
                throw insight::UnsupportedFeature(
                    "OverlapGGIBC test is only implemented for foam-extend (overlapGgi)", false);

            PimpleFoamCylinderOpenFOAMCase::createMesh();
        }

        void createInletBC(OFDictData::dict &boundaryDict) override
        {
          arma::mat ofs = meshParameters_.geometry.L*meshParameters_.geometry.ex;

          // full 360deg, i.e. a single copy
          insert(new OverlapGGIBC(*this, "inlet", boundaryDict, OverlapGGIBC::Parameters()
                                 .set_separationOffset(ofs)
                                 .set_rotationAxis(meshParameters_.geometry.ex)
                                 .set_nCopies(1)
                                 .set_shadowPatch("outlet")
                                 .set_zone("inlet")
                                 ));
          insert(new OverlapGGIBC(*this, "outlet", boundaryDict, OverlapGGIBC::Parameters()
                                 .set_separationOffset(-ofs)
                                 .set_rotationAxis(meshParameters_.geometry.ex)
                                 .set_nCopies(1)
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
