#ifndef MULTIPHASECASE_H
#define MULTIPHASECASE_H

#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/numerics/interfoamnumerics.h"
#include "openfoam/caseelements/basic/gravity.h"


/**
 * configure an interFoam-type numerics parameter set for a single,
 * short time step (as in numerics_interFoam)
 */
template<class P>
void setShortRunMultiphaseNumerics(P& p)
{
    p.deltaT=1e-3;
    p.endTime=1e-3;
    p.writeControl=P::writeControl_type::timeStep;
    p.writeInterval=1;

    MultiphasePIMPLESettings::Parameters ti;
    MultiphasePIMPLESettings::Parameters::pressure_velocity_coupling_PIMPLE_type pimple;
    pimple.max_nOuterCorrectors=1;
    pimple.nCorrectors=1;
    ti.pressure_velocity_coupling=pimple;
    ti.timestep_control = MultiphasePIMPLESettings::Parameters::timestep_control_fixed_type{};
    p.time_integration=ti;
}


/**
 * construct parameters including the modifications
 * from the PDL "addTo_makeDefault" sections
 */
template<class CE>
typename CE::Parameters defaultParametersOf()
{
    auto ps = CE::Parameters::makeDefault();
    return typename CE::Parameters(*ps);
}


#endif // MULTIPHASECASE_H
