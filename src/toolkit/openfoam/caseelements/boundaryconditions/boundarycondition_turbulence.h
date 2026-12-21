#ifndef BOUNDARYCONDITION_TURBULENCE_H
#define BOUNDARYCONDITION_TURBULENCE_H

#include "base/parameterset.h"
#include "base/resultset.h"
#include "openfoam/openfoamcase.h"

#include <optional>

#include "boundarycondition_turbulence__uniformIntensityAndLengthScale__Parameters_headers.h"
#include "boundarycondition_turbulence__uniformIntensityAndViscosityRatio__Parameters_headers.h"


namespace insight
{


namespace turbulenceBC
{


/**
 * Values of all turbulence quantities, which correspond to a
 * turbulence boundary specification at a given velocity.
 */
struct TurbulenceState
{
    double k, omega, epsilon, nut, nuTilda;
    arma::mat R; ///< symmTensor components (xx xy xz yy yz zz) as row vector
};


/**
 * Returns the kinematic viscosity of the unique
 * singlePhaseTransportProperties element in the case, if present.
 */
std::optional<double> referenceKinematicViscosity(const OpenFOAMCase& c);



class turbulenceBC
{
public:
#include "boundarycondition_turbulence__turbulenceBC__Parameters.h"
/*
PARAMETERSET>>> turbulenceBC Parameters
createGetter
<<<PARAMETERSET
*/
public:
    declareType ( "turbulenceBC" );
    declareDynamicClass(turbulenceBC);

    turbulenceBC(ParameterSetInput ip = Parameters() );
    virtual ~turbulenceBC();


    /**
     * Turbulence quantities at representative velocity U.
     * @param nu kinematic viscosity, a value <=0 means: unknown.
     * Implementations, which require nu, throw if it is unknown.
     */
    virtual TurbulenceState state(double U, double nu=-1) const =0;

    void setDirichletBC_k(OFDictData::dict& BC, double U, double nu=-1) const;
    void setDirichletBC_omega(OFDictData::dict& BC, double U, double nu=-1) const;
    void setDirichletBC_epsilon(OFDictData::dict& BC, double U, double nu=-1) const;
    void setDirichletBC_nuTilda(OFDictData::dict& BC, double U, double nu=-1) const;
    void setDirichletBC_R(OFDictData::dict& BC, double U, double nu=-1) const;
};


typedef std::shared_ptr<turbulenceBC> turbulenceBCPtr;



class uniformIntensityAndLengthScale
: public turbulenceBC
{
public:
#include "boundarycondition_turbulence__uniformIntensityAndLengthScale__Parameters.h"
/*
PARAMETERSET>>> uniformIntensityAndLengthScale Parameters
inherits turbulenceBC::Parameters

I = double 0.05 "Fluctuation intensity as fraction of mean velocity"
l = double 0.1 "Length scale"

createGetter
<<<PARAMETERSET
*/


public:
    declareType("uniformIntensityAndLengthScale");
    uniformIntensityAndLengthScale(ParameterSetInput ip = Parameters() );
    inline static turbulenceBCPtr create(const ParameterSet& ps) { return turbulenceBCPtr(new uniformIntensityAndLengthScale(ps)); }

    TurbulenceState state(double U, double nu=-1) const override;
};




/**
 * k from turbulence intensity, all other quantities from
 * a specified turbulent viscosity ratio nu_t/nu.
 */
class uniformIntensityAndViscosityRatio
: public turbulenceBC
{
public:
#include "boundarycondition_turbulence__uniformIntensityAndViscosityRatio__Parameters.h"
/*
PARAMETERSET>>> uniformIntensityAndViscosityRatio Parameters
inherits turbulenceBC::Parameters

I = double 0.05 "Fluctuation intensity as fraction of mean velocity"
nutByNu = double 10 "Turbulent viscosity ratio nu_t/nu"

nu = selectablesubset {{
 fromCase set {}
 specified set {
  value = double 1e-6 "[m^2/s] Kinematic viscosity"
 }
}} fromCase "Kinematic viscosity. With 'fromCase', it is taken from the single phase transport properties of the case."

createGetter
<<<PARAMETERSET
*/

public:
    declareType("uniformIntensityAndViscosityRatio");
    uniformIntensityAndViscosityRatio(ParameterSetInput ip = Parameters() );
    inline static turbulenceBCPtr create(const ParameterSet& ps) { return turbulenceBCPtr(new uniformIntensityAndViscosityRatio(ps)); }

    TurbulenceState state(double U, double nu=-1) const override;

    /**
     * Spalart-Allmaras working variable nuTilda, which yields nut=nuTilda*fv1(nuTilda/nu)
     */
    static double nuTildaFromNut(double nut, double nu);
};




/**
 * Implemented by boundary conditions, which define the inflow turbulence state.
 * Used e.g. to initialize the internal turbulence fields from the inlet values.
 */
class TurbulentInletState
{
public:
    virtual ~TurbulentInletState();
    virtual std::optional<TurbulenceState> inletTurbulenceState() const =0;
};



}


}

#endif // BOUNDARYCONDITION_TURBULENCE_H
