// icon of the numerical wind tunnel in the Qt GUI
// (the parameter set visualizer is in numericalwindtunnel_visualizer.cpp)

#include "numericalwindtunnel.h"
#include "cadparametersetvisualizer.h"

#include <QIcon>

namespace insight
{

insight::CADParameterSetModelVisualizer::IconFunctions::Add<NumericalWindtunnel>
    addNumericalWindtunnelIcon(
        &insight::CADParameterSetModelVisualizer::iconForAnalysis,
        []() {
            return QIcon(":/analysis_numericalwindtunnel.svg");
        } );

}
