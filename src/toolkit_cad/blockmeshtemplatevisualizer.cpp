#include "blockmeshtemplatevisualizer.h"

#include "blockmesh_cylwedge.h"
#include "blockmesh_cylwedgeortho.h"
#include "blockmesh_curvedcylinder.h"
#include "blockmesh_tubemesh.h"


namespace insight
{
namespace bmd
{


#define addBlockMeshTemplateVisualizer(BMT) \
addToStaticFunctionTable2( \
    ParameterSetVisualizer, \
    VisualizerFunctions, visualizerForOpenFOAMCaseElement, \
    BMT, &newVisualizer<BlockMeshTemplate_ParameterSet_Visualizer<BMT> >)


addBlockMeshTemplateVisualizer(blockMeshDict_Box);
addBlockMeshTemplateVisualizer(blockMeshDict_Cylinder);
addBlockMeshTemplateVisualizer(blockMeshDict_Sphere);
addBlockMeshTemplateVisualizer(blockMeshDict_CylWedge);
addBlockMeshTemplateVisualizer(blockMeshDict_CylWedgeOrtho);
addBlockMeshTemplateVisualizer(blockMeshDict_CurvedCylinder);
addBlockMeshTemplateVisualizer(blockMeshDict_TubeMesh);




// the icon is registered in toolkit_gui (openfoamcaseelementicons.cpp)



}
}
