#ifndef FVOPTION_H
#define FVOPTION_H

#include "openfoam/caseelements/openfoamcaseelement.h"
#include "fvoption_pdl.h"

namespace insight {

class fvOption
: public OpenFOAMCaseElement
{
public:
#include FVOPTION_PDL_fvOption
/*
PARAMETERSET>>>
inherits OpenFOAMCaseElement::Parameters

active = bool true "whether the fvOption is active"

createGetter
<<<PARAMETERSET
*/

public:
    declareType ( "fvOption" );
    fvOption(
        OpenFOAMCase& c,
        ParameterSetInput ip = Parameters() );

    /**
     * writes the entry
     *   <name> { type <fvOptionType()>; active ..; <fvOptionType()>Coeffs { <fvOptionCoeffs()> } }
     * into the given fvOptions dictionary.
     * Override only for side effects on other dictionaries (e.g. libs)
     * and call the base implementation.
     */
    virtual void addIntoFvOptionDictionary(
        OFDictData::dict& fvOptionDict,
        OFdicts& dictionaries ) const;

    /**
     * OpenFOAM type name of the fvOption
     */
    virtual std::string fvOptionType() const =0;

    /**
     * contents of the <type>Coeffs subdictionary
     * (incl. the cell selection keywords for cellSet options)
     */
    virtual OFDictData::dict fvOptionCoeffs() const =0;

    void addIntoDictionaries(OFdicts& dictionaries) const override;
    void addIntoCustomFvOptionDictionary(
        OFDictData::dict& fvOptionDict,
        OFdicts& dictionaries ) const;
};


class cellSetFvOption
    : public fvOption
{
public:
#include FVOPTION_PDL_cellSetFvOption
/*
PARAMETERSET>>>
inherits fvOption::Parameters

execution = selectablesubset {{
 everytime set {}
 timeLimited set {
  timeStart = double -1 "start time"
  duration = double 1e99 "time duration in which the option is active"
 }
}} everytime ""

selectionMode = selectablesubset {{
 all set {}
 cellSet set {
  cellSetName  = string "" "name of set of affected cells" *necessary
 }
 cellZone set {
  cellZoneName  = string "" "name of zone of affected cells" *necessary
 }
}} all "selection of affected cells"

createGetter
<<<PARAMETERSET
*/


public:
    declareType ( "cellSetFvOption" );
    cellSetFvOption(
        OpenFOAMCase& c,
        ParameterSetInput ip = Parameters() );

    void addIntoFvOptionDictionary(
        OFDictData::dict& fvOptionDict,
        OFdicts& dictionaries ) const override;

};

} // namespace insight

#endif // FVOPTION_H
