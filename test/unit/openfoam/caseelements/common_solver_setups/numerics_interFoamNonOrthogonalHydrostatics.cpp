/*
 * Regression test for miscompiled OpenFOAM builds.
 *
 * interFoam of the OpenFOAM-v2112 build compiled with GCC 11 at -O3
 * (auto-vectorization enabled) produces a noisy pressure field and
 * excessive forces, and eventually crashes, on non-orthogonal meshes.
 * Builds with -fno-tree-vectorize are fine. The faulty code is in the
 * solver executable itself; libraries, simpleFoam, and orthogonal meshes
 * (even rotated ones) are not affected, so the case has to be
 * non-orthogonal.
 *
 * Case: closed tank with sheared (non-orthogonal) cells, lower half
 * filled with water, at rest. Exact solution: hydrostatic, U=0. Because
 * the tank is closed, the net pressure force on all walls equals the
 * weight of the contents, independently of the pressure reference.
 *
 * Results of 5 time steps of 1 ms (8000 cells, about 3 s), OFesi2112:
 *  - correct build (-O3 -fno-tree-vectorize): net force within 0.01%
 *    of the weight, max|U| = 0.016 m/s
 *  - miscompiled build (-O3): max|U| = 0.9, 17, 229, 1e4, 7e6 m/s in
 *    time steps 1..5, net force 2000 times the weight (or a floating
 *    point exception in longer runs).
 */

#include "openfoamcasewithcylindermesh.h"
#include "multiphasecase.h"
#include "openfoam/caseelements/analysiscaseelements.h"
#include "openfoam/caseelements/basic/setfieldsconfiguration.h"
#include "openfoam/caseelements/basic/twophasetransportproperties.h"
#include "openfoam/caseelements/turbulencemodels/laminar_rasmodel.h"

using namespace insight;


namespace {

const double L=1., W=1., H=1.;   // tank dimensions (volume L*W*H, unchanged by shearing)
const double shearX=0.5, shearY=0.3; // horizontal displacement of top relative to bottom
const int nx=20, ny=20, nz=20;
const double waterLevel=0.5;     // coincides with a cell face level (nz even)
const double rhoWater=1000., rhoAir=1.;
const double g=9.81;

const int nTimeSteps=5;
const double deltaT=1e-3;

const double tol_force=0.01;     // relative deviation of net wall force from weight (correct build: 1e-4)
const double max_U=0.5;          // [m/s] upper bound for spurious velocities (correct build: 0.02)


/**
 * box mesh with sheared cells: x += shearX*z/H, y += shearY*z/H.
 * Horizontal faces stay horizontal, so the water level coincides
 * with a cell face level. All boundaries are put into patch "walls".
 */
class blockMeshDict_ShearedBox
    : public bmd::blockMeshDict_Box
{
public:
    using bmd::blockMeshDict_Box::blockMeshDict_Box;

    void create_bmd() override
    {
        using namespace bmd;
        this->setDefaultPatch("walls");

        auto pt = [](double x, double y, double z)
        {
            return vec3(x+shearX*z/H, y+shearY*z/H, z);
        };

        this->addBlock(
            new Block(P_8(
                pt(0,0,0), pt(L,0,0), pt(L,W,0), pt(0,W,0),
                pt(0,0,H), pt(L,0,H), pt(L,W,H), pt(0,W,H) ),
            nx, ny, nz ) );
    }
};


class ShearedTankCase
    : public OpenFOAMCaseWithMesh
{
public:
    ShearedTankCase(const std::string& ofe)
        : OpenFOAMCaseWithMesh(
              ofe,
              CaseFeatures{InletBoundaryCondition, OutletBoundaryCondition} )
    {}

    void createMesh() override
    {
        OpenFOAMCase meshCase(ofe());
        meshCase.insert(new MeshingNumerics(meshCase));
        meshCase.insert(new blockMeshDict_ShearedBox(meshCase));
        meshCase.createOnDisk(dir_);
        meshCase.executeCommand(dir_, "blockMesh");
    }

    void createCaseElements() override
    {
        interFoamNumerics::Parameters p;
        setShortRunMultiphaseNumerics(p);
        p.endTime=nTimeSteps*deltaT;
        p.deltaT=deltaT;
        p.writeInterval=nTimeSteps;
        p.phase1Name="water";
        p.phase2Name="air";
        auto& pimple = boost::get<MultiphasePIMPLESettings::Parameters::pressure_velocity_coupling_PIMPLE_type>(
            p.time_integration.pressure_velocity_coupling);
        pimple.nCorrectors=3;
        insert(new interFoamNumerics(*this, p));

        insert(new gravity(*this, gravity::Parameters().set_g(vec3(0, 0, -g))));
        insert(new twoPhaseTransportProperties(*this, twoPhaseTransportProperties::Parameters()
                                                          .set_rho1(rhoWater)
                                                          .set_nu1(1e-6)
                                                          .set_rho2(rhoAir)
                                                          .set_nu2(1.5e-5) ));
        insert(new laminar_RASModel(*this));

        // water in lower half
        typedef setFieldsConfiguration::Parameters SFP;
        SFP sfp;
        sfp.defaultValues = { SFP::defaultValues_default_scalar_type{"alpha.water", 0.0} };
        SFP::regionSelectors_default_box_type box;
        box.p0=vec3(-10, -10, -10);
        box.p1=vec3( 10,  10, waterLevel);
        box.regionValues = { SFP::regionSelectors_default_box_type::regionValues_default_scalar_type{"alpha.water", 1.0} };
        sfp.regionSelectors = { box };
        insert(new setFieldsConfiguration(*this, sfp));

        insert(new forces(*this, forces::Parameters()
                              .set_patches({"walls"})
                              .set_pName("p")
                              .set_rhoName("rhoInf")
                              .set_rhoInf(1.) // p is in Pa in interFoam
                              .set_outputControl("timeStep")
                              .set_name("wallForces") ));

        insert(new fieldMinMax(*this, fieldMinMax::Parameters()
                                   .set_fields({"U"})
                                   .set_outputControl("timeStep")
                                   .set_name("minmax") ));
    }

    void executeSolver() override
    {
        executeCommand(dir_, "setFields");
        OpenFOAMCaseWithMesh::executeSolver();
    }
};


} // anonymous namespace




int main(int argc, char*argv[])
{
    return executeTest([=](){

        insight::assertion(argc==2, "expected exactly one command line argument");

        ShearedTankCase tc(argv[1]);

        try
        {
            tc.runTest();
        }
        catch (const insight::ExternalProcessFailed& ex)
        {
            throw insight::Exception(
                "interFoam failed on the non-orthogonal hydrostatic tank (%s). "
                "A floating point exception here indicates a miscompiled OpenFOAM installation "
                "(GCC>=11 auto-vectorizer, compile with -fno-tree-vectorize).",
                ex.what() );
        }

        // expected: net wall force = weight of contents
        double V=L*W*H;
        double weight = ( waterLevel/H*rhoWater + (1.-waterLevel/H)*rhoAir ) * V * g;

        auto f = forces::readForces(tc, tc.dir(), "wallForces");
        insight::assertion(f.n_rows>0 && f.n_cols>=7, "no or incomplete output from forces");

        // columns: time, pressure force (3), viscous force (3), ...
        arma::uword last=f.n_rows-1;
        arma::mat F = f(last, arma::span(1,3)) + f(last, arma::span(4,6));

        // the reader strips "()", so the field is reported as "magU" (or "U" in older versions)
        auto mm = fieldMinMax::readOutput(tc, tc.dir(), "minmax");
        auto iU = mm.end();
        for (const auto& k: {"magU", "mag(U)", "U"})
        {
            iU = mm.find(k);
            if (iU!=mm.end()) break;
        }
        insight::assertion(
            iU!=mm.end() && iU->second.n_rows>0 && iU->second.n_cols>=6,
            "no or incomplete fieldMinMax output for U" );
        // columns: time, min, location(3), max, location(3)
        double Umax = arma::max(iU->second.col(5));

        std::cout
            << "time steps computed: " << f.n_rows << std::endl
            << "net wall force: (" << F(0) << " " << F(1) << " " << F(2) << ")"
            << ", expected (0 0 " << -weight << ")" << std::endl
            << "max |U| over all time steps: " << Umax << " m/s"
            << " (limit " << max_U << " m/s)" << std::endl;

        double dev = arma::norm( F - arma::mat({{0, 0, -weight}}), 2 ) / weight;
        std::cout << "relative deviation of net wall force from weight: " << dev
                  << " (tolerance " << tol_force << ")" << std::endl;

        insight::assertion(
            (f.n_rows>=nTimeSteps) && (dev<tol_force) && (Umax<max_U),
            "hydrostatic tank on non-orthogonal mesh is not at rest "
            "(force deviation %g, max|U| %g m/s). This indicates a miscompiled OpenFOAM "
            "installation (GCC>=11 auto-vectorizer, compile with -fno-tree-vectorize).",
            dev, Umax );
    });
}
