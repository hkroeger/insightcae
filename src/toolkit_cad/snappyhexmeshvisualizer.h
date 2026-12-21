#ifndef SNAPPYHEXMESHVISUALIZER_H
#define SNAPPYHEXMESHVISUALIZER_H

#include "toolkit_cad_export.h"


#include "parametersetvisualizer.h"
#include "openfoam/snappyhexmesh.h"
#include "cadtypes.h"

namespace insight
{


class TOOLKIT_CAD_EXPORT snappyHexMeshConfiguration_ParameterSet_Visualizer
 : public ParameterSetVisualizer
{
public:
    using ParameterSetVisualizer::ParameterSetVisualizer;

    std::shared_ptr<supplementedInputDataBase> computeSupplementedInput() override;
    void recreateVisualizationElements() override;
};


}


#endif // SNAPPYHEXMESHVISUALIZER_H
