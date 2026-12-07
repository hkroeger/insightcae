#include "openfoamcasewithcylindermesh.h"

#include "openfoam/caseelements/basic/mrfzone.h"
#include "openfoam/caseelements/dynamicmesh/solidbodymotiondynamicmesh.h"
#include "openfoam/openfoamdict.h"

using namespace insight;


/**
 * Wall, which rotates with an MRF zone, on a moving mesh
 * (WallBC parameter rotatingWithMRFZone):
 * the MRFZone element has to add the wall to its nonRotatingPatches
 * and the wall gets the movingRotatingWallVelocity BC.
 *
 * The MRF zone is inserted before the wall BC on purpose:
 * the result must not depend on the order of the case elements.
 */
class RotatingWallCase
    : public PimpleFoamCylinderOpenFOAMCase
{
public:
    RotatingWallCase(const std::string& OFEname)
        : PimpleFoamCylinderOpenFOAMCase(OFEname)
    {}

    void createWallBC(OFDictData::dict& bd) override
    {
        if (OFversion()<655)
            throw insight::UnsupportedFeature(
                "walls rotating with an MRF zone on a moving mesh"
                " are only supported for OpenFOAM v2112 and newer" );

        // the cylinder mesh has all cells in cellZone "wholeDomain"
        insert(new MRFZone(*this, MRFZone::Parameters()
                              .set_name("wholeDomain")
                              .set_rpm(10.)
                              .set_nonRotatingPatches({"inlet", "outlet"})
                              .set_rotationCentre(vec3(0,0,0))
                              .set_rotationAxis(vec3(0,0,1)) ));

        insert(new WallBC(*this, "walls", bd, WallBC::Parameters()
                              .set_rotatingWithMRFZone("wholeDomain") ));
    }

    void executeSolver() override
    {
        // check the generated dictionaries
        {
            OFDictData::dict U;
            readOpenFOAMDict(dir()/"0"/"U", U);
            const auto& wbc = U.subDict("boundaryField").subDict("walls");
            insight::assertion(
                wbc.getString("type")=="movingRotatingWallVelocity",
                "unexpected U BC type at walls: %s", wbc.getString("type").c_str() );
            insight::assertion(
                wbc.getString("MRFZone")=="wholeDomain",
                "unexpected MRF zone name at walls: %s", wbc.getString("MRFZone").c_str() );
        }
        {
            OFDictData::dict mrf;
            readOpenFOAMDict(dir()/"constant"/"MRFProperties", mrf);
            const auto& nrp = mrf.subDict("wholeDomain").getList("nonRotatingPatches", false);
            std::set<std::string> patches;
            for (const auto& e: nrp)
            {
                patches.insert(OFDictData::toString(e));
            }
            insight::assertion(
                patches==std::set<std::string>({"inlet", "outlet", "walls"}),
                "unexpected list of non-rotating patches in the MRF zone (%d entries)",
                int(patches.size()) );
        }

        PimpleFoamCylinderOpenFOAMCase::executeSolver();
    }
};


int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    RotatingWallCase tc(argv[1]);

    // translate the whole mesh sideways: the walls move normal to themselves
    solidBodyMotionDynamicMesh::Parameters smp;
    smp
        .set_zonename("wholeDomain")
        .set_motion(
            solidBodyMotionDynamicMesh::Parameters::motion_translation_type{
                vec3(0.1,0,0)
            }
            );
    tc.insert(new solidBodyMotionDynamicMesh(tc, smp));

    tc.runTest();
  });
}
