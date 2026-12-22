#ifndef INSIGHT_OVERSETCONFIGURATION_H
#define INSIGHT_OVERSETCONFIGURATION_H

#include "openfoam/openfoamcase.h"
#include "openfoam/ofdicts.h"

#include "oversetconfiguration__OversetConfiguration__Parameters_headers.h"

namespace insight {

class OversetConfiguration
{
public:
#include "oversetconfiguration__OversetConfiguration__Parameters.h"
/*
PARAMETERSET>>> OversetConfiguration Parameters

oversetInterpolation = selection (cellVolumeWeight inverseDistance trackingInverseDistance leastSquares) cellVolumeWeight "type of overset interpolation"

oversetAdjustPhi = bool false ""

skipPoissonWallDist = bool false "For overset parallel runs, a inter-zone method of wall distance determination is required. Set this to true to skip it and stick with the incorrect but stable default method."

createGetters
<<<PARAMETERSET
*/

public:
    OversetConfiguration(
            ParameterSetInput ip = Parameters() );

    void addFields( OpenFOAMCase& c ) const;

    void addIntoDictionaries (
            const OpenFOAMCase& c,
            OFdicts& dictionaries,
            const std::string& pName,
            const std::string& fluxName ) const;
};

} // namespace insight

#endif // INSIGHT_OVERSETCONFIGURATION_H
