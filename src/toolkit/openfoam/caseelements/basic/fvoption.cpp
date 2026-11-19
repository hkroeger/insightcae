#include "fvoption.h"
#include "base/exception.h"
#include "openfoam/ofdicts.h"

namespace insight {




defineType(fvOption);




fvOption::fvOption(
    OpenFOAMCase &c,
    ParameterSetInput ip )
    : OpenFOAMCaseElement(c, ip.forward<Parameters>())
{}



void fvOption::addIntoFvOptionDictionary(
    OFDictData::dict &fvOptions,
    OFdicts &dictionaries ) const
{
    insight::assertion(
        !name().empty(),
        "the fvOption name must not be empty" );

    OFDictData::dict fod;
    fod["type"]=fvOptionType();
    fod["active"]=p().active;
    fod[fvOptionType()+"Coeffs"]=fvOptionCoeffs();

    fvOptions[name()]=fod;
}


void fvOption::addIntoDictionaries(OFdicts& dictionaries) const
{
    OFDictData::dict& fvOptions =
        dictionaries.lookupDict("system/fvOptions");
    addIntoFvOptionDictionary(fvOptions, dictionaries);
}


void fvOption::addIntoCustomFvOptionDictionary(
    OFDictData::dict& fvOptionDict,
    OFdicts& dictionaries ) const
{
    addIntoFvOptionDictionary(fvOptionDict, dictionaries);
}








defineType ( cellSetFvOption );




cellSetFvOption::cellSetFvOption(
    OpenFOAMCase& c,
    ParameterSetInput ip )
    : fvOption(c, ip.forward<Parameters>())
{}


void cellSetFvOption::addIntoFvOptionDictionary(
    OFDictData::dict& fvOptions,
    OFdicts& dictionaries ) const
{
    fvOption::addIntoFvOptionDictionary(fvOptions, dictionaries);

    auto& d = fvOptions.subDict(name());
    auto& coeffs = d.subDict(fvOptionType()+"Coeffs");

    if (auto* tl =
        boost::get<Parameters::execution_timeLimited_type>(
            &p().execution))
    {
        coeffs["timeStart"]=tl->timeStart;
        coeffs["duration"]=tl->duration;
    }

    if (boost::get<Parameters::selectionMode_all_type>(&p().selectionMode))
    {
        coeffs["selectionMode"]="all";
    }
    else if (auto *cs = boost::get<Parameters::selectionMode_cellSet_type>(
                   &p().selectionMode) )
    {
        coeffs["selectionMode"]="cellSet";
        coeffs["cellSet"]=cs->cellSetName;
    }
    else if (auto *cz = boost::get<Parameters::selectionMode_cellZone_type>(
                 &p().selectionMode) )
    {
        coeffs["selectionMode"]="cellZone";
        coeffs["cellZone"]=cz->cellZoneName;
    }
    else
        throw insight::UnhandledSelection();

    if (OFversion()<400)
    {
        // OF 2.x/3.x: cellSetOption reads the cell selection
        // and the time limits from the option dict, not from the coeffs
        for (const auto& key: {
                 "selectionMode", "cellZone", "cellSet", "points",
                 "timeStart", "duration" })
        {
            auto i=coeffs.find(key);
            if (i!=coeffs.end())
            {
                d[key]=i->second;
                coeffs.erase(i);
            }
        }
    }
}




} // namespace insight
