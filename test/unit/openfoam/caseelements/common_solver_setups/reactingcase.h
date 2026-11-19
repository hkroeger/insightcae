#ifndef REACTINGCASE_H
#define REACTINGCASE_H

#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/numerics/reactingfoamnumerics.h"
#include "openfoam/caseelements/numerics/reactingparcelfoamnumerics.h"
#include "openfoam/caseelements/thermophysicalcaseelements.h"


/**
 * reactingFoam case on cylinder mesh with a gas mixture.
 * Default composition is pure N2 (see compressibleMixtureThermophysicalProperties::modifyDefaults)
 */
template<class NumericsT = reactingFoamNumerics>
class ReactingFoamCylinderCase
    : public OpenFOAMCaseWithCylinderMesh<>
{
public:
    std::unique_ptr<ParameterSet> thermoPS_;
    compressibleMixtureThermophysicalProperties::Parameters thermoParameters_;

    ReactingFoamCylinderCase(const std::string& ofe, CaseFeatures exclFeats = {})
        : OpenFOAMCaseWithCylinderMesh<>(ofe, exclFeats),
        thermoPS_(compressibleMixtureThermophysicalProperties::Parameters::makeDefault()),
        thermoParameters_(*thermoPS_)
    {
        // default composition is pure N2 (from modifyDefaults),
        // the inert specie selection is empty by default
        thermoParameters_.inertSpecie="N2";
    }

    void createCaseElements() override
    {
        OpenFOAMCaseWithCylinderMesh<>::createCaseElements();

        if (!exclFeats_.count(Numerics))
        {
            typename NumericsT::Parameters p;
            CompressiblePIMPLESettings::Parameters ti;
            ti.pressure_velocity_coupling=
                CompressiblePIMPLESettings::Parameters::pressure_velocity_coupling_PIMPLE_type
                {1, 1, 1e-3, 1e-3, 0.2, 0.5, 0.5, 0.7, true};
            ti.timestep_control=
                CompressiblePIMPLESettings::Parameters::timestep_control_fixed_type{};
            p.time_integration=ti;
            p.pinternal=1e5;
            p.Tinternal=300;
            p.deltaT=1e-3;
            p.endTime=1e-3;
            p.writeControl=NumericsT::Parameters::writeControl_type::timeStep;
            p.writeInterval=1;
            insert(new NumericsT(*this, p));
        }

        if (!exclFeats_.count(TransportProperties))
        {
            insert(new compressibleMixtureThermophysicalProperties(*this, thermoParameters_));
        }

        if (!exclFeats_.count(TurbulenceModel))
        {
            insert(new kOmegaSST_RASModel(*this));
        }
    }
};

#endif // REACTINGCASE_H
