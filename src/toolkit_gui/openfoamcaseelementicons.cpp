// icons of OpenFOAM case elements in the Qt GUI.
// The visualizers themselves are in toolkit_cad (no Qt).

#include "cadparametersetvisualizer.h"

#include "openfoam/blockmesh_templates.h"
#include "openfoam/snappyhexmesh.h"

#include <QIcon>

namespace insight
{

namespace bmd
{

addToStaticFunctionTable2(
    CADParameterSetModelVisualizer,
    IconFunctions, iconForOpenFOAMCaseElement,
    blockMeshDict_Cylinder, [](){ return QIcon(":symbole/bmd_cyl.svg"); });

}


addToStaticFunctionTable2(
    CADParameterSetModelVisualizer,
    IconFunctions, iconForOpenFOAMCaseElement,
    snappyHexMeshConfiguration, [](){ return QIcon(":symbole/sHM-cfg.svg"); });

}
