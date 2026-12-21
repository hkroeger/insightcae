/*
 * Turbulence boundary condition by intensity and turbulent viscosity ratio,
 * and initialization of the internal turbulence fields by the inlet average
 * (turbulenceModel parameter internalField=inletAverage; without inlets, the
 * model defaults are used).
 */

#include <cmath>

#include "base/exception.h"

#include "openfoam/openfoamcase.h"
#include "openfoam/ofes.h"
#include "openfoam/caseelements/numerics/steadyincompressiblenumerics.h"
#include "openfoam/caseelements/basic/singlephasetransportmodel.h"
#include "openfoam/caseelements/turbulencemodels/komegasst_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/kepsilon_rasmodel.h"
#include "openfoam/caseelements/boundaryconditions/velocityinletbc.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_turbulence.h"

using namespace insight;


namespace {

std::string ofe;

const double nu=1e-6;


void checkClose(double v, double ref, const std::string& what, double rtol=1e-10)
{
    insight::assertion(
        std::fabs(v-ref) <= rtol*std::max(std::fabs(ref), 1e-30),
        "%s: got %g, expected %g", what.c_str(), v, ref );
}


turbulenceBC::uniformIntensityAndViscosityRatio::Parameters ivrParameters(
    double I, double r, bool specifyNu )
{
    turbulenceBC::uniformIntensityAndViscosityRatio::Parameters p;
    p.I=I;
    p.nutByNu=r;
    if (specifyNu)
        p.nu=turbulenceBC::uniformIntensityAndViscosityRatio::Parameters::nu_specified_type{nu};
    return p;
}


void testViscosityRatioState()
{
    const double U=3., I=0.02, r=25.;
    turbulenceBC::uniformIntensityAndViscosityRatio tbc(ivrParameters(I, r, false));

    auto s = tbc.state(U, nu);

    checkClose(s.k, 1.5*std::pow(I*U, 2), "k");
    checkClose(s.nut, r*nu, "nut");
    checkClose(s.k/s.omega, r*nu, "k/omega");
    checkClose(0.09*s.k*s.k/s.epsilon, r*nu, "Cmu k^2/epsilon");

    double chi=s.nuTilda/nu, chi3=std::pow(chi,3);
    double fv1=chi3/(chi3+std::pow(7.1,3));
    checkClose(s.nuTilda*fv1, r*nu, "nuTilda*fv1", 1e-8);

    checkClose(s.R(0), 2./3.*s.k, "Rxx");
    checkClose(s.R(1), 0., "Rxy");

    // small viscosity ratio: SA solution must still be consistent
    for (double rr: {1e-3, 0.1, 1., 1e3, 1e5})
    {
        double nt=turbulenceBC::uniformIntensityAndViscosityRatio::nuTildaFromNut(rr*nu, nu);
        double c=nt/nu, c3=std::pow(c,3);
        checkClose(nt*c3/(c3+std::pow(7.1,3)), rr*nu, "nuTilda*fv1 (r="+std::to_string(rr)+")", 1e-8);
    }

    // explicitly specified nu overrides the passed value
    turbulenceBC::uniformIntensityAndViscosityRatio tbcs(ivrParameters(I, r, true));
    checkClose(tbcs.state(U, 1.).nut, r*nu, "nut (specified nu)");

    // unknown nu
    bool thrown=false;
    try { tbc.state(U, -1.); }
    catch (const insight::Exception&) { thrown=true; }
    insight::assertion(thrown, "missing exception for unknown nu");
}


void testLengthScaleStateUnchanged()
{
    const double U=5., I=0.001, l=5e-3;
    turbulenceBC::uniformIntensityAndLengthScale::Parameters p;
    p.I=I; p.l=l;
    turbulenceBC::uniformIntensityAndLengthScale tbc(p);
    auto s=tbc.state(U);

    double k=std::max(1e-6, 1.5*std::pow(I*U,2));
    checkClose(s.k, k, "k (length scale)");
    checkClose(s.omega, std::sqrt(k)/l, "omega (length scale)");
    checkClose(s.epsilon, std::pow(0.09, 0.75)*std::pow(k,1.5)/l, "epsilon (length scale)");
    checkClose(s.nuTilda, std::sqrt(1.5)*I*U*l, "nuTilda (length scale)");

    // BC dict as before
    OFDictData::dict BC;
    tbc.setDirichletBC_k(BC, U);
    insight::assertion(BC.getString("type")=="inletOutlet", "unexpected BC type");
    insight::assertion(
        BC.getString("inletValue")==OFDictData::toUniformField(k),
        "unexpected k inlet value "+BC.getString("inletValue") );
}


std::string internalField(const OFdicts& d, const std::string& field)
{
    return const_cast<OFdicts&>(d).lookupDict("0/"+field).getString("internalField");
}


void testInletAverage(bool inletAverage, bool kEpsilon)
{
    OpenFOAMCase cm(OFEs::get(ofe));
    OFDictData::dict boundaryDict; // no mesh: define the patches by hand
    for (const std::string pn: {"inlet1", "inlet2"})
    {
        OFDictData::dict pd;
        pd["type"]="patch";
        pd["nFaces"]=1;
        pd["startFace"]=(pn=="inlet1" ? 0 : 1);
        boundaryDict[pn]=pd;
    }

    cm.insert(new steadyIncompressibleNumerics(cm));
    cm.insert(new singlePhaseTransportProperties(cm,
        singlePhaseTransportProperties::Parameters().set_nu(nu) ));

    // inlet 1: viscosity ratio, nu from the case
    const double U1=2., I1=0.05, r1=10.;
    turbulenceBC::turbulenceBCPtr t1(
        new turbulenceBC::uniformIntensityAndViscosityRatio(ivrParameters(I1, r1, false)) );
    cm.insert(new VelocityInletBC(cm, "inlet1", boundaryDict, VelocityInletBC::Parameters()
        .set_velocity(FieldData::uniformSteady(U1, 0, 0))
        .set_turbulence(t1) ));

    // inlet 2: length scale
    const double U2=4., I2=0.01, l2=0.1;
    turbulenceBC::uniformIntensityAndLengthScale::Parameters p2;
    p2.I=I2; p2.l=l2;
    turbulenceBC::turbulenceBCPtr t2(new turbulenceBC::uniformIntensityAndLengthScale(p2));
    cm.insert(new VelocityInletBC(cm, "inlet2", boundaryDict, VelocityInletBC::Parameters()
        .set_velocity(FieldData::uniformSteady(0, U2, 0))
        .set_turbulence(t2) ));

    if (kEpsilon)
    {
        kEpsilon_RASModel::Parameters tp;
        if (inletAverage)
            tp.internalField=kEpsilon_RASModel::Parameters::internalField_inletAverage_type();
        else
            tp.internalField=kEpsilon_RASModel::Parameters::internalField_modelDefaults_type();
        cm.insert(new kEpsilon_RASModel(cm, tp));
    }
    else
    {
        kOmegaSST_RASModel::Parameters tp;
        if (inletAverage)
            tp.internalField=kOmegaSST_RASModel::Parameters::internalField_inletAverage_type();
        else
            tp.internalField=kOmegaSST_RASModel::Parameters::internalField_modelDefaults_type();
        cm.insert(new kOmegaSST_RASModel(cm, tp));
    }

    auto d = cm.createDictionaries();

    auto s1=t1->state(U1, nu), s2=t2->state(U2, nu);

    // inlet BCs
    insight::assertion(
        d->lookupDict("0/k").subDict("boundaryField").subDict("inlet1").getString("inletValue")
          == OFDictData::toUniformField(s1.k),
        "unexpected k at inlet1" );

    std::string omegaOrEps = kEpsilon ? "epsilon" : "omega";
    double v1 = kEpsilon ? s1.epsilon : s1.omega;
    double v2 = kEpsilon ? s2.epsilon : s2.omega;
    insight::assertion(
        d->lookupDict("0/"+omegaOrEps).subDict("boundaryField").subDict("inlet1").getString("inletValue")
          == OFDictData::toUniformField(v1),
        "unexpected "+omegaOrEps+" at inlet1" );

    if (inletAverage)
    {
        auto check = [&](const std::string& f, double expected)
        {
            insight::assertion(
                internalField(*d, f)==OFDictData::toUniformField(expected),
                "internal field of %s: got \"%s\", expected \"%s\"",
                f.c_str(), internalField(*d, f).c_str(),
                OFDictData::toUniformField(expected).c_str() );
        };
        check("k", 0.5*(s1.k+s2.k));
        check(omegaOrEps, 0.5*(v1+v2));
        check("nut", 0.5*(s1.nut+s2.nut));
    }
    else
    {
        // model defaults unchanged
        auto dflt = cm.fields().at(kEpsilon ? "epsilon" : "omega");
        insight::assertion(
            internalField(*d, omegaOrEps)
                ==OFDictData::toUniformField(arma::mat(boost::fusion::get<2>(dflt))),
            "internal field of "+omegaOrEps+" changed with modelDefaults" );
    }
}


void testInletAverageWithoutInlet()
{
    OpenFOAMCase cm(OFEs::get(ofe));
    cm.insert(new steadyIncompressibleNumerics(cm));
    cm.insert(new singlePhaseTransportProperties(cm));
    kOmegaSST_RASModel::Parameters tp;
    tp.internalField=kOmegaSST_RASModel::Parameters::internalField_inletAverage_type();
    cm.insert(new kOmegaSST_RASModel(cm, tp));

    // no inlet (e.g. cyclic inflow): falls back to the model defaults
    auto d = cm.createDictionaries();
    for (const std::string f: {"k", "omega", "nut"})
    {
        auto dflt = cm.fields().at(f);
        insight::assertion(
            internalField(*d, f)
                ==OFDictData::toUniformField(arma::mat(boost::fusion::get<2>(dflt))),
            "internal field of "+f+" without inlets: model defaults expected" );
    }
}

}


int main(int argc, char*argv[])
{
    try
    {
        insight::assertion(argc==2, "expected exactly one command line argument: OFE name");
        ofe=argv[1];

        testViscosityRatioState();
        testLengthScaleStateUnchanged();
        testInletAverage(true, false);
        testInletAverage(true, true);
        testInletAverage(false, false);
        testInletAverage(false, true);
        testInletAverageWithoutInlet();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
        return -1;
    }
    std::cout << "all checks passed" << std::endl;
    return 0;
}
