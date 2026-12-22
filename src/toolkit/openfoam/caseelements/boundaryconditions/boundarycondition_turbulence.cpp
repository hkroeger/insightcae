
#include "openfoam/caseelements/boundaryconditions/boundarycondition_turbulence.h"

#include "openfoam/caseelements/basic/singlephasetransportmodel.h"

#include <memory>
#include <cmath>
#include <string>

using namespace std;
using namespace boost;
using namespace boost::filesystem;
using namespace boost::fusion;


namespace insight
{


namespace turbulenceBC
{

defineType(turbulenceBC);
defineDynamicClass(turbulenceBC);


turbulenceBC::turbulenceBC(ParameterSetInput ip)
    : p_(ip.forward<Parameters>())
{}

turbulenceBC::~turbulenceBC()
{
}



namespace
{

const double Cmu=0.09;

double kFromIntensity(double I, double U)
{
    double uprime=I*U;
    // floor: U=0 (e.g. wave inlet) would otherwise give k=0 and divisions by zero in the models
    return std::max(1e-6, 3.*pow(uprime, 2)/2.);
}

arma::mat isotropicR(double k)
{
    double Rii=2.*k/3.; // isotropic: R = 2/3 k I
    return arma::mat{ { Rii, 0, 0, Rii, 0, Rii } };
}

}




std::optional<double> referenceKinematicViscosity(const OpenFOAMCase& c)
{
    auto tms = c.findElements<singlePhaseTransportProperties>();
    if (tms.size()==1)
    {
        return (*tms.begin())->p().nu;
    }
    return std::optional<double>();
}




void turbulenceBC::setDirichletBC_k(OFDictData::dict& BC, double U, double nu) const
{
    double k=state(U, nu).k;
    BC["type"]=OFDictData::data("inletOutlet");
    BC["inletValue"]=OFDictData::toUniformField(k);
    BC["value"]=OFDictData::toUniformField(k);
}

void turbulenceBC::setDirichletBC_omega(OFDictData::dict& BC, double U, double nu) const
{
    double omega=state(U, nu).omega;
    BC["type"]=OFDictData::data("inletOutlet");
    BC["inletValue"]=OFDictData::toUniformField(omega);
    BC["value"]=OFDictData::toUniformField(omega);
}

void turbulenceBC::setDirichletBC_epsilon(OFDictData::dict& BC, double U, double nu) const
{
    double epsilon=state(U, nu).epsilon;
    BC["type"]=OFDictData::data("inletOutlet");
    BC["inletValue"]=OFDictData::toUniformField(epsilon);
    BC["value"]=OFDictData::toUniformField(epsilon);
}

void turbulenceBC::setDirichletBC_nuTilda(OFDictData::dict& BC, double U, double nu) const
{
    double nuTilda=state(U, nu).nuTilda;
    BC["type"]=OFDictData::data("inletOutlet");
    BC["inletValue"]=OFDictData::toUniformField(nuTilda);
    BC["value"]=OFDictData::toUniformField(nuTilda);
}

void turbulenceBC::setDirichletBC_R(OFDictData::dict& BC, double U, double nu) const
{
    arma::mat R=state(U, nu).R;
    BC["type"]=OFDictData::data("inletOutlet");
    BC["inletValue"]=OFDictData::toUniformField(R);
    BC["value"]=OFDictData::toUniformField(R);
}




defineType(uniformIntensityAndLengthScale);
addToFactoryTable(turbulenceBC, uniformIntensityAndLengthScale);
addToStaticFunctionTable(turbulenceBC, uniformIntensityAndLengthScale, defaultParameters);


uniformIntensityAndLengthScale::uniformIntensityAndLengthScale(ParameterSetInput ip)
    : turbulenceBC(ip.forward<Parameters>())
{
}


TurbulenceState uniformIntensityAndLengthScale::state(double U, double) const
{
    TurbulenceState s;
    s.k=kFromIntensity(p().I, U);
    s.omega=sqrt(s.k)/p().l;
    s.epsilon=pow(Cmu, 3./4.)*pow(s.k, 1.5)/p().l;
    s.nut=s.k/s.omega;
    s.nuTilda=sqrt(1.5)*p().I * U * p().l;
    s.R=isotropicR(s.k);
    return s;
}




defineType(uniformIntensityAndViscosityRatio);
addToFactoryTable(turbulenceBC, uniformIntensityAndViscosityRatio);
addToStaticFunctionTable(turbulenceBC, uniformIntensityAndViscosityRatio, defaultParameters);


uniformIntensityAndViscosityRatio::uniformIntensityAndViscosityRatio(ParameterSetInput ip)
    : turbulenceBC(ip.forward<Parameters>())
{
}


TurbulenceState uniformIntensityAndViscosityRatio::state(double U, double nu) const
{
    if (const auto *spec = boost::get<Parameters::nu_specified_type>(&p().nu))
    {
        nu=spec->value;
    }

    insight::assertion(
        nu>0.,
        "uniformIntensityAndViscosityRatio: the kinematic viscosity is unknown."
        " Please specify it explicitly in the turbulence boundary condition parameters." );

    insight::assertion(
        p().nutByNu>0.,
        "uniformIntensityAndViscosityRatio: the turbulent viscosity ratio has to be positive (is %g)",
        p().nutByNu );

    TurbulenceState s;
    s.k=kFromIntensity(p().I, U);
    s.nut=p().nutByNu*nu;
    s.omega=s.k/s.nut;
    s.epsilon=Cmu*pow(s.k, 2)/s.nut;
    s.nuTilda=nuTildaFromNut(s.nut, nu);
    s.R=isotropicR(s.k);
    return s;
}


double uniformIntensityAndViscosityRatio::nuTildaFromNut(double nut, double nu)
{
    // solve nut/nu = r = chi^4/(chi^3+cv1^3) for chi=nuTilda/nu
    const double cv13=pow(7.1, 3);
    double r=nut/nu;
    double chi=std::max(r, 1.0);
    for (int i=0; i<100; ++i)
    {
        double chi3=pow(chi,3);
        double f=chi3*chi/(chi3+cv13) - r;
        double df=chi3*(chi3+4.*cv13)/pow(chi3+cv13, 2);
        double dchi=f/df;
        chi=std::max(0.5*chi, chi-dchi); // f is convex and monotonic for chi>0, limit step for safety
        if (fabs(dchi)<1e-12*chi) break;
    }
    return chi*nu;
}




TurbulentInletState::~TurbulentInletState()
{}



}


}
