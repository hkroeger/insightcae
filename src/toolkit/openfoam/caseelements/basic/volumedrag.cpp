#include "volumedrag.h"

#include "openfoam/ofdicts.h"
#include "openfoam/openfoamdict.h"

namespace insight {

defineType(volumeDrag);
addToOpenFOAMCaseElementFactoryTable(volumeDrag);

volumeDrag::volumeDrag( OpenFOAMCase& c, ParameterSetInput ip )
: cellSetFvOption(c, /*"volumeDrag"+ps.getString("name"),*/
                      ip.forward<Parameters>())
{
}


void volumeDrag::addIntoFvOptionDictionary(
    OFDictData::dict& fvOptions,
    OFdicts& dictionaries ) const
{
  OFDictData::dict& controlDict=dictionaries.lookupDict("system/controlDict");
  controlDict.getList("libs").insertNoDuplicate( "\"libvolumeDragfvOption.so\"" );

  cellSetFvOption::addIntoFvOptionDictionary(fvOptions, dictionaries);
}


std::string volumeDrag::fvOptionType() const
{
  return "volumeDrag";
}


OFDictData::dict volumeDrag::fvOptionCoeffs() const
{
  OFDictData::dict vdd;
  vdd["selectionMode"]="cellZone";
  vdd["cellZone"]=name();
  vdd["CD"]=OFDictData::vector3(p().CD);
  return vdd;
}


} // namespace insight
