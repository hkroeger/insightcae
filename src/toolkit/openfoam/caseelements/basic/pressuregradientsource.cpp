#include "pressuregradientsource.h"

#include "openfoam/ofdicts.h"
#include "openfoam/openfoamdict.h"

namespace insight {


defineType(PressureGradientSource);
addToOpenFOAMCaseElementFactoryTable(PressureGradientSource);

PressureGradientSource::PressureGradientSource( OpenFOAMCase& c, ParameterSetInput ip )
: cellSetFvOption(c, /*"PressureGradientSource"+ps.getString("name"),*/
                      ip.forward<Parameters>())
{
}

void PressureGradientSource::addIntoFvOptionDictionary(
    OFDictData::dict& fvOptions,
    OFdicts& dictionaries ) const
{
  if (OFversion()>=220)
  {
    cellSetFvOption::addIntoFvOptionDictionary(fvOptions, dictionaries);
  }
  else
  {
    // for channelFoam:
    OFDictData::dict& transportProperties=dictionaries.lookupDict("constant/transportProperties");
    transportProperties["Ubar"]=OFDictData::dimensionedData(
        "Ubar", dimVelocity, OFDictData::vector3(p().Ubar));
  }
}


std::string PressureGradientSource::fvOptionType() const
{
  if (OFversion()>=300)
    return "meanVelocityForce";
  else
    return "pressureGradientExplicitSource";
}


OFDictData::dict PressureGradientSource::fvOptionCoeffs() const
{
  OFDictData::dict coeffs;
  OFDictData::list flds; flds.push_back("U");
  coeffs["Ubar"]=OFDictData::vector3(p().Ubar);
  coeffs[OFversion()>=400 ? "fields" : "fieldNames"]=flds;
  coeffs["selectionMode"]="all";
  return coeffs;
}


} // namespace insight
