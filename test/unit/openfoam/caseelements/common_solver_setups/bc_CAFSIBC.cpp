#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/dynamicmesh/velocitytetfemmotionsolver.h"
#include "openfoam/caseelements/dynamicmesh/displacementfvmotionsolver.h"
#include "openfoam/caseelements/boundaryconditions/wallbc.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_meshmotion.h"

using namespace insight;

/*
 * The Code_Aster FSI coupling BC would wait for Code_Aster at runtime.
 * Therefore, only the case setup is checked here: the case is written
 * and the boundary condition entry is verified.
 */
int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public PimpleFoamCylinderOpenFOAMCase
    {
    public:
        using PimpleFoamCylinderOpenFOAMCase::PimpleFoamCylinderOpenFOAMCase;

        bool isFoamExtend() const { return OFversion()<170; }

        std::string motionFieldName() const
        {
            return isFoamExtend() ? "motionU" : "pointDisplacement";
        }

        void createWallBC(OFDictData::dict& bd) override
        {
            insert(new WallBC(*this, "walls", bd, WallBC::Parameters()
                              .set_meshmotion(
                                  std::make_shared<MeshMotionBC::CAFSIBC>(
                                      MeshMotionBC::CAFSIBC::Parameters()
                                      // must be absolute; never accessed, since the solver is not run
                                      .set_FEMScratchDir(make_filepath(
                                          boost::filesystem::absolute(dir_/"FEMScratch"))) ) ) ));
        }

        void executeSolver() override
        {
            // check BC entry instead of running the solver
            OFDictData::dict motion;
            readOpenFOAMDict(dir_/"0"/motionFieldName(), motion);
            auto& bc = motion.subDict("boundaryField").subDict("walls");
            insight::assertion(
                bc.getString("type")=="FEMDisplacement",
                "unexpected BC type for CAFSIBC: %s", bc.getString("type").c_str() );
        }
    } tc(argv[1]);

    if (tc.isFoamExtend())
        tc.insert(new velocityTetFEMMotionSolver(tc));
    else
        tc.insert(new displacementFvMotionSolver(tc));

    tc.runTest();
  });
}
