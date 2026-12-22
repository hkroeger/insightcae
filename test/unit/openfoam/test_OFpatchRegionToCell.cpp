/*
 * patchRegionToCell topoSet source (src/extensions/openfoam/topoSetSources):
 * selects the connected mesh region(s) attached to a set of patches.
 *
 * Mesh: three unconnected blocks
 *   A1 (4x4x4) with patch inA,
 *   A2 (4x4x4) connected to A1 only through the cyclic patch pair cycA,
 *   B  (3x3x3) with patch inB.
 * The flood fill has to cross the cyclic (coupled boundary exchange),
 * but must not reach B.
 *
 * The controlDict is written by FVNumerics, which loads the library by
 * default. Without the library in controlDict, setSet() has to load it
 * via "-lib" (ESI >= v2112) or refuse commands which need it.
 */

#include "base/exception.h"
#include "base/casedirectory.h"
#include "base/boost_include.h"
#include "base/fileio.h"

#include "openfoam/openfoamcase.h"
#include "openfoam/ofes.h"
#include "openfoam/ofpatchutils.h"
#include "openfoam/blockmesh.h"
#include "openfoam/caseelements/numerics/meshingnumerics.h"
#include "openfoam/caseelements/numerics/steadyincompressiblenumerics.h"

#include "boost/regex.hpp"

using namespace insight;


namespace {

std::string ofeLabel;

const int nA=4, nB=3;
const int nCellsA=2*nA*nA*nA, nCellsB=nB*nB*nB;


bmd::Block* box(double x0, double x1, int n)
{
    using namespace bmd;
    return new Block(
        P_8(
            vec3(x0,0,0), vec3(x1,0,0), vec3(x1,1,0), vec3(x0,1,0),
            vec3(x0,0,1), vec3(x1,0,1), vec3(x1,1,1), vec3(x0,1,1) ),
        n, n, n );
}


void createMesh(const OpenFOAMCase& ofc, const boost::filesystem::path& dir)
{
    using namespace bmd;

    OpenFOAMCase meshCase(ofeLabel);
    meshCase.insert(new MeshingNumerics(meshCase));

    auto *bm = new blockMesh(meshCase);
    bm->setDefaultPatch("walls", "wall");

    auto& a1 = bm->addBlock(box(0, 1, nA));
    auto& a2 = bm->addBlock(box(2, 3, nA));
    auto& b  = bm->addBlock(box(5, 6, nB));

    auto& inA = bm->addPatch("inA", new Patch());
    inA.addFace(a1.face("0473"));

    auto& cycA = bm->addPatch("cycA", new Patch("cyclic"));
    cycA.addFace(a1.face("1265"));
    cycA.addFace(a2.face("0473"));

    auto& inB = bm->addPatch("inB", new Patch());
    inB.addFace(b.face("0473"));

    meshCase.insert(bm);
    meshCase.createOnDisk(dir);
    meshCase.executeCommand(dir, "blockMesh");
}


/**
 * writes system/{controlDict,fvSchemes,fvSolution} through FVNumerics,
 * uncompressed output
 */
void writeSystemDicts(
    const OpenFOAMCase& ofc,
    const boost::filesystem::path& dir,
    bool removeLib )
{
    OpenFOAMCase cm(ofeLabel);
    cm.insert(new steadyIncompressibleNumerics(cm));

    auto dicts = cm.createDictionaries();
    auto& cd = dicts->lookupDict("system/controlDict");
    cd["writeCompression"] = (ofc.OFversion()>=600) ? "off" : "uncompressed";
    cd["writeFormat"] = "ascii";

    auto& libs = cd.getList("libs");
    if (removeLib)
    {
        OFDictData::data l = "\""+std::string(patchRegionToCellLibrary)+"\"";
        libs.erase(std::remove(libs.begin(), libs.end(), l), libs.end());
    }

    cm.createOnDisk(
        dir, dicts,
        std::make_shared<std::vector<boost::filesystem::path> >(
            std::vector<boost::filesystem::path>{
                dir/"system"/"controlDict", dir/"system"/"fvSchemes", dir/"system"/"fvSolution" } ) );
}


int cellSetSize(const boost::filesystem::path& dir, const std::string& name)
{
    auto fn = dir/"constant"/"polyMesh"/"sets"/name;
    insight::assertion(
        boost::filesystem::exists(fn),
        "cellSet file %s was not written", fn.string().c_str() );

    std::string content;
    readFileIntoString(fn, content);

    // skip the FoamFile header
    auto i = content.find("FoamFile");
    if (i!=std::string::npos) i = content.find('}', i);
    if (i==std::string::npos) i=0;

    boost::smatch m;
    std::string body = content.substr(i);
    insight::assertion(
        boost::regex_search(body, m, boost::regex("(\\d+)\\s*\\(")),
        "could not read size of cellSet %s", name.c_str() );
    return boost::lexical_cast<int>(m[1]);
}


void expectSize(const boost::filesystem::path& dir, const std::string& name, int expected)
{
    int n = cellSetSize(dir, name);
    insight::assertion(
        n==expected,
        "cellSet %s: expected %d cells, got %d", name.c_str(), expected, n );
    std::cout << "cellSet " << name << ": " << n << " cells (ok)" << std::endl;
}

}


int main(int argc, char* argv[])
{
    try
    {
        insight::assertion(argc==2, "expected exactly one argument: the OpenFOAM version label");

        ofeLabel = argv[1];
        OpenFOAMCase ofc(ofeLabel);
        CaseDirectory dir(false);

        createMesh(ofc, dir);
        writeSystemDicts(ofc, dir, false);

        insight::assertion(
            OpenFOAMCase::controlDictLoadsLibrary(dir, patchRegionToCellLibrary),
            "FVNumerics did not add %s to the controlDict libs", patchRegionToCellLibrary );

        // regular expressions in patch names are not supported by foam-extend <= 4.0
        std::string allIn = (ofc.OFversion()>=164) ? "\"in.*\"" : "inA inB";

        setSet(ofc, dir, {
            "cellSet a new patchRegionToCell (inA) none",
            "cellSet b new patchRegionToCell (inB) none",
            "cellSet ab new patchRegionToCell ("+allIn+") none",
            "cellSet half new boxToCell (-1 -1 -1) (0.51 2 2)",
            "cellSet aHalf new patchRegionToCell (inA) half",
            "cellSet sub new patchRegionToCell (inA inB) none",
            "cellSet sub delete patchRegionToCell (inB) none"
        });

        expectSize(dir, "a", nCellsA);
        expectSize(dir, "b", nCellsB);
        expectSize(dir, "ab", nCellsA+nCellsB);
        expectSize(dir, "aHalf", nA*nA*nA/2);
        expectSize(dir, "sub", nCellsA);


        // library not in controlDict
        writeSystemDicts(ofc, dir, true);
        insight::assertion(
            !OpenFOAMCase::controlDictLoadsLibrary(dir, patchRegionToCellLibrary),
            "library should have been removed from controlDict" );

        std::vector<std::string> cmds{ "cellSet noLib new patchRegionToCell (inB) none" };
        if (ofc.OFversion()>=655)
        {
            setSet(ofc, dir, cmds); // loaded via -lib
            expectSize(dir, "noLib", nCellsB);
        }
        else
        {
            bool thrown=false;
            try
            {
                setSet(ofc, dir, cmds);
            }
            catch (const insight::Exception& e)
            {
                thrown = true;
                std::cout << "expected exception: " << e.message() << std::endl;
            }
            insight::assertion(thrown, "setSet should refuse patchRegionToCell without the library");
        }

        // unrelated commands still work without the library
        setSet(ofc, dir, { "cellSet box new boxToCell (-1 -1 -1) (0.51 2 2)" });
        expectSize(dir, "box", nA*nA*nA/2);
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
        return -1;
    }

    return 0;
}
