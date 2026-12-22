#include "turbulencemodel.h"
#include "openfoam/openfoamcase.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_turbulence.h"


namespace insight {




defineType(turbulenceModel);
defineFactoryTable(
    turbulenceModel,
    LIST(OpenFOAMCase& ofc, ParameterSetInput&& ip),
    LIST(ofc, std::move(ip))
    );




turbulenceModel::turbulenceModel(OpenFOAMCase& c, ParameterSetInput ip)
: OpenFOAMCaseElement(c, ip.forward<Parameters>())
{}

bool turbulenceModel::isCompressible() const
{
    return OFcase().isCompressible(p().phaseName);
}




void turbulenceModel::finalizeDictionaries(OFdicts& dictionaries) const
{
    OpenFOAMCaseElement::finalizeDictionaries(dictionaries);

    if (!boost::get<Parameters::internalField_inletAverage_type>(&p().internalField))
        return;

    // collect turbulence states of all inlets
    std::vector<turbulenceBC::TurbulenceState> inletStates;
    for (const auto* inlet: OFcase().findElements<turbulenceBC::TurbulentInletState>())
    {
        if (auto s = inlet->inletTurbulenceState())
            inletStates.push_back(*s);
    }

    if (inletStates.empty())
    {
        // e.g. cyclic inflow: fall back to modelDefaults
        insight::Warning(
            "turbulence model %s: initialization of the turbulence fields by inlet average was requested,"
            " but no inlet boundary condition with a defined turbulence state is present in the case."
            " The defaults of the turbulence model are used instead.",
            type().c_str() );
        return;
    }

    // arithmetic mean
    double n=inletStates.size();
    turbulenceBC::TurbulenceState mean{0, 0, 0, 0, 0, arma::zeros(1,6)};
    for (const auto& s: inletStates)
    {
        mean.k+=s.k/n;
        mean.omega+=s.omega/n;
        mean.epsilon+=s.epsilon/n;
        mean.nut+=s.nut/n;
        mean.nuTilda+=s.nuTilda/n;
        mean.R+=s.R/n;
    }

    auto setInternal = [&](const std::string& baseName, const arma::mat& value)
    {
        std::string fn = fieldName(baseName);
        if (OFcase().fields().count(fn))
        {
            dictionaries.lookupDict("0/"+fn)["internalField"]=
                OFDictData::toUniformField(value);
        }
    };

    setInternal("k", arma::mat{mean.k});
    setInternal("omega", arma::mat{mean.omega});
    setInternal("epsilon", arma::mat{mean.epsilon});
    setInternal("nut", arma::mat{mean.nut});
    setInternal("nuTilda", arma::mat{mean.nuTilda});
    setInternal("R", mean.R);
}




} // namespace insight
