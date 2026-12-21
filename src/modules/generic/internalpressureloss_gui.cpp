// icons of the generic modules in the Qt GUI
// (the parameter set visualizer is in internalpressureloss_visualizer.cpp)

#include "internalpressureloss.h"
#include "internalpressurelosscharacteristics.h"
#include "filetemplate.h"
#include "cadparametersetvisualizer.h"

#include <QIcon>

namespace insight
{

insight::CADParameterSetModelVisualizer::IconFunctions::Add<InternalPressureLoss>
    addInternalPressureLossIcon(
        &insight::CADParameterSetModelVisualizer::iconForAnalysis,
        []() {
            return QIcon(":/analysis_internalpressureloss.svg");
        } );

insight::CADParameterSetModelVisualizer::IconFunctions::Add<InternalPressureLossCharacteristics>
    addInternalPressureLossCharacteristicsIcon(
        &insight::CADParameterSetModelVisualizer::iconForAnalysis,
        []() {
            return QIcon(":/analysis_internalpressureloss_vs_Q.svg");
        } );

insight::CADParameterSetModelVisualizer::IconFunctions::Add<FileTemplate>
    addFileTemplateIcon(
        &insight::CADParameterSetModelVisualizer::iconForAnalysis,
        []() {
            return QIcon(":/analysis_filetemplate.svg");
        } );

}


struct GenericModulesResInit {
    GenericModulesResInit() {
        Q_INIT_RESOURCE(genericmodules);
    }
    ~GenericModulesResInit() {
        Q_CLEANUP_RESOURCE(genericmodules);
    }
} genericModulesResInit;
