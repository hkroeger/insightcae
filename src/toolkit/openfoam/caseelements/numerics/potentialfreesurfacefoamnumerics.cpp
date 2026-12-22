#include "potentialfreesurfacefoamnumerics.h"

#include "openfoam/ofdicts.h"
#include "openfoam/openfoamdict.h"
#include "openfoam/openfoamcase.h"

#include "openfoam/caseelements/dynamicmesh/dynamicmesh.h"

namespace insight {

defineType(potentialFreeSurfaceFoamNumerics);
addToOpenFOAMCaseElementFactoryTable(potentialFreeSurfaceFoamNumerics);


potentialFreeSurfaceFoamNumerics::potentialFreeSurfaceFoamNumerics(OpenFOAMCase& c, ParameterSetInput ip)
: unsteadyIncompressibleNumerics(c, ip.forward<Parameters>(), "p_gh")
{
  OFcase().addField("p", FieldInfo(scalarField, 	dimKinPressure, 	FieldValue({0.0}), volField ) );
//  OFcase().addField("p_gh", FieldInfo(scalarField, 	dimKinPressure, 	FieldValue({0.0}), volField ) );
//  OFcase().addField("U", FieldInfo(vectorField, 	dimVelocity, 		FieldValue({0.0,0.0,0.0}), volField ) );

  if (OFversion()<230)
    throw insight::UnsupportedFeature("solver potentialFreeSurfaceFoam not available in selected OpenFOAM version!");
}


void potentialFreeSurfaceFoamNumerics::addIntoDictionaries(OFdicts& dictionaries) const
{
  unsteadyIncompressibleNumerics::addIntoDictionaries(dictionaries);

  // ============ setup controlDict ================================
  if (OFcase().findElements<dynamicMesh>().size()>0)
   setApplicationName(dictionaries, "potentialFreeSurfaceDyMFoam");
  else
   setApplicationName(dictionaries, "potentialFreeSurfaceFoam");

  // the DyM solver corrects the flux (pcorr) before the time loop, i.e.
  // before the faceQualityMarker function object has created the
  // UBlendingFactor field, which the default schemes need
  OFDictData::dict& fvSchemes=dictionaries.lookupDict("system/fvSchemes");
  OFDictData::dict& laplacian=fvSchemes.subDict("laplacianSchemes");
  laplacian["laplacian(rAUf,pcorr)"]="Gauss linear limited 0.66";
  laplacian["laplacian((1|A(U)),pcorr)"]="Gauss linear limited 0.66";
  laplacian["laplacian(pcorr)"]="Gauss linear limited 0.66";
  OFDictData::dict& snGrad=fvSchemes.subDict("snGradSchemes");
  snGrad["snGrad(pcorr)"]="limited 0.66";

}


bool potentialFreeSurfaceFoamNumerics::isCompressible() const
{
  return false;
}

} // namespace insight
