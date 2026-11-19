#include "reactingcase.h"

using namespace insight;

/*
 * variants of the gas mixture thermodynamics.
 * The default configuration is covered by numerics_reactingFoam
 * Second command line argument selects combustion model: none, EDC or PaSR
 */
int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==3, "expected exactly two command line arguments: <OFE> <combustion model>");

    ReactingFoamCylinderCase<reactingFoamNumerics> tc(argv[1]);

    typedef compressibleMixtureThermophysicalProperties::Parameters P;

    std::string cm(argv[2]);
    if (cm=="none")
        tc.thermoParameters_.combustionModel = P::combustionModel_none_type{};
    else if (cm=="EDC")
        tc.thermoParameters_.combustionModel = P::combustionModel_EDC_type{};
    else if (cm=="PaSR")
        tc.thermoParameters_.combustionModel = P::combustionModel_PaSR_type{1.0};
    else
        throw insight::Exception("unknown combustion model: "+cm);

    tc.runTest();
  });
}
