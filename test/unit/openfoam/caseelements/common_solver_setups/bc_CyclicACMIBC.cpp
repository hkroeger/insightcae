#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/boundaryconditions/cyclicacmibc.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public PimpleFoamCylinderOpenFOAMCase
    {
    public:
        using PimpleFoamCylinderOpenFOAMCase::PimpleFoamCylinderOpenFOAMCase;

        CyclicACMIBC::Parameters inletParameters() const
        {
            CyclicACMIBC::Parameters p;
            p.shadowPatch="outlet";
            p.zone="inlet";
            return p;
        }

        CyclicACMIBC::Parameters outletParameters() const
        {
            CyclicACMIBC::Parameters p;
            p.shadowPatch="inlet";
            p.zone="outlet";
            return p;
        }

        void createMesh() override
        {
            PimpleFoamCylinderOpenFOAMCase::createMesh();

            if (OFversion()<230)
                throw insight::UnsupportedFeature("cyclicACMI not available in this OpenFOAM version");

            // creates the ACMI patch pairs incl. the non-overlap patches
            CyclicACMIBC::modifyMesh(
                *this, dir_,
                { {"inlet", inletParameters()}, {"outlet", outletParameters()} } );
        }

        void createInletBC(OFDictData::dict &boundaryDict) override
        {
            insert(new CyclicACMIBC(*this, "inlet", boundaryDict, inletParameters()));
            insert(new CyclicACMIBC(*this, "outlet", boundaryDict, outletParameters()));
        }

        void createOutletBC(OFDictData::dict &) override
        {
            // skip, done in createInletBC
        }

        // the non-overlap patches are handled as walls by the default BCs

    } tc(argv[1]);

    tc.runTest();
  });
}
