#ifndef NUMERICALWINDTUNNEL_VISUALIZER_H
#define NUMERICALWINDTUNNEL_VISUALIZER_H

#include "numericalwindtunnel.h"
#include "parametersetvisualizer.h"

namespace insight
{

class NumericalWindtunnel_ParameterSet_Visualizer
    : public AnalysisVisualizer<NumericalWindtunnel>
{
public:
    using AnalysisVisualizer<NumericalWindtunnel>::AnalysisVisualizer;

    void recreateVisualizationElements() override;
};


}

#endif // NUMERICALWINDTUNNEL_VISUALIZER_H
