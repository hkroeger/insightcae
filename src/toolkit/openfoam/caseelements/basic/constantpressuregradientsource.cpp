#include "constantpressuregradientsource.h"

#include "openfoam/ofdicts.h"
#include "openfoam/openfoamdict.h"

namespace insight {


defineType(ConstantPressureGradientSource);
addToOpenFOAMCaseElementFactoryTable(ConstantPressureGradientSource);

ConstantPressureGradientSource::ConstantPressureGradientSource(
    OpenFOAMCase& c, ParameterSetInput ip )
    : cellSetFvOption(c, ip.forward<Parameters>())
{}

void ConstantPressureGradientSource::addIntoFvOptionDictionary(
    OFDictData::dict& fvOptions,
    OFdicts& dictionaries ) const
{
  if (OFversion()<230)
  {
    throw insight::UnsupportedFeature(
        "constantPressureGradient unavailable in the selected OF version!" );
  }

  OFDictData::dict& controlDict=dictionaries.lookupDict("system/controlDict");
  controlDict.getList("libs").insertNoDuplicate( "\"libconstantPressureGradient.so\"" );

  cellSetFvOption::addIntoFvOptionDictionary(fvOptions, dictionaries);
}


std::string ConstantPressureGradientSource::fvOptionType() const
{
  return "constantPressureGradientExplicitSource";
}


OFDictData::dict ConstantPressureGradientSource::fvOptionCoeffs() const
{
  OFDictData::dict coeffs;
  OFDictData::list flds; flds.push_back("U");
  coeffs["fieldNames"]=flds;
  coeffs["gradP"]=
      OFDictData::dimensionedData(
         "gradP",
         OFDictData::dimension(0, 1, -2, 0, 0, 0, 0),
         OFDictData::vector3(p().gradp) );
  coeffs["selectionMode"]="all";
  return coeffs;
}


} // namespace insight
