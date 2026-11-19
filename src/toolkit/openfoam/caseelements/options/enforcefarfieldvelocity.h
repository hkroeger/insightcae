#ifndef INSIGHT_ENFORCEFARFIELDVELOCITY_H
#define INSIGHT_ENFORCEFARFIELDVELOCITY_H

#include "openfoam/caseelements/basic/fvoption.h"

#include "enforcefarfieldvelocity__EnforceFarFieldVelocity__Parameters_headers.h"

namespace insight {

class EnforceFarFieldVelocity
        : public fvOption
{
public:

#include "enforcefarfieldvelocity__EnforceFarFieldVelocity__Parameters.h"

/*
PARAMETERSET>>> EnforceFarFieldVelocity Parameters
inherits fvOption::Parameters

farFieldPatches = array [
 string "" "patch name or regular expression (if set in quotes)"
] *0 "selection of patches which make up the far field boundary"

farFieldVelocityFieldName = string "zero" "name of the far field value. Reserved name 'zero' enforces a zero field value."

transitionDistance = double 1 "distance within which the value is enforces"

createGetters
<<<PARAMETERSET
*/

public:
    declareType ( "EnforceFarFieldVelocity" );

    EnforceFarFieldVelocity(OpenFOAMCase& c, ParameterSetInput ip = Parameters() );

    void addIntoFvOptionDictionary(
        OFDictData::dict& fvOptions,
        OFdicts& dictionaries ) const override;

    std::string fvOptionType() const override;
    OFDictData::dict fvOptionCoeffs() const override;

    static std::string category() { return "Tweaks"; }
};

} // namespace insight

#endif // INSIGHT_ENFORCEFARFIELDVELOCITY_H
