#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/basic/mirrormesh.h"
#include "openfoam/ofpolymeshreader.h"

using namespace insight;


int countCells(const boost::filesystem::path& dir)
{
    // read nCells from the note in the owner file header
    std::string content = readCaseFile(dir/"constant"/"polyMesh"/"owner");
    boost::regex re("nCells:\\s*([0-9]+)");
    boost::smatch m;
    if (boost::regex_search(content, m, re))
        return boost::lexical_cast<int>(m[1]);
    throw insight::Exception("could not determine number of cells");
}


int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public SimpleFoamBoxOpenFOAMCase
    {
    public:
        int nCellsBefore=-1, nCellsAfter=-1;

        using SimpleFoamBoxOpenFOAMCase::SimpleFoamBoxOpenFOAMCase;

        void executeSolver() override
        {
            nCellsBefore=countCells(dir_);
            // mirror at the lower Y wall: lower walls become internal faces
            executeCommand(dir_, "mirrorMesh", {"-overwrite"});
            nCellsAfter=countCells(dir_);
            SimpleFoamBoxOpenFOAMCase::executeSolver();
        }
    } tc(argv[1]);

    tc.insert(new mirrorMesh(tc, mirrorMesh::Parameters()
                             .set_plane(mirrorMesh::Parameters::plane_pointAndNormal_type{
                                 vec3(0,0,0), vec3(0,1,0) }) ));

    tc.runTest();

    insight::assertion(
        tc.nCellsAfter == 2*tc.nCellsBefore,
        "expected the number of cells to double by mirroring (before: %d, after: %d)",
        tc.nCellsBefore, tc.nCellsAfter );
  });
}
