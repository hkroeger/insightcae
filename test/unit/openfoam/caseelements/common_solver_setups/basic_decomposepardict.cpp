#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/basic/decomposepardict.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public SimpleFoamCylinderOpenFOAMCase
    {
    public:
        const int np=2;

        using SimpleFoamCylinderOpenFOAMCase::SimpleFoamCylinderOpenFOAMCase;

        void executeSolver() override
        {
            // check all methods, which are always available
            for (auto method: {
                     decomposeParDict::Parameters::decompositionMethod_type::simple,
                     decomposeParDict::Parameters::decompositionMethod_type::hierarchical,
                     decomposeParDict::Parameters::decompositionMethod_type::scotch } )
            {
                OpenFOAMCase dc(ofe());
                dc.insert(new decomposeParDict(dc, decomposeParDict::Parameters()
                                               .set_np(np)
                                               .set_decompositionMethod(method) ));
                dc.createOnDisk(dir_);
                executeCommand(dir_, "decomposePar", {"-force"});
                insight::assertion(
                    boost::filesystem::is_directory(dir_/"processor1"),
                    "decomposePar did not create processor directories" );
            }

            runAndCheckSolver(readSolverName(dir_), {}, np);
            executeCommand(dir_, "reconstructPar", {"-latestTime"});
        }
    } tc(argv[1]);

    tc.runTest();

    insight::assertion(
        boost::filesystem::is_directory(tc.dir()/"1"),
        "no reconstructed results" );
  });
}
