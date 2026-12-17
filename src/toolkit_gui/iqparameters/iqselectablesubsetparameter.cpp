#include <QHBoxLayout>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QDebug>
#include <QFileDialog>

#include "iqselectablesubsetparameter.h"
#include "base/factory.h"
#include "iqparametersetmodel.h"

#include "base/exception.h"
#include "base/tools.h"

#include "base/rapidxml.h"
#include "rapidxml/rapidxml_print.hpp"
#include "qtextensions.h"



defineTemplateType(IQSelectionParameterBase<insight::SelectableSubsetParameter>);
defineType(IQSelectableSubsetParameter);
addToFactoryTable(IQParameter, IQSelectableSubsetParameter);




addFunctionToStaticFunctionTable(
    IQHierarchicalDataGridViewDelegateEditorWidget, IQSelectableSubsetParameter,
    createDelegate,
    [](QObject* parent) { return new IQSelectionDelegate(parent); }
    );




IQSelectableSubsetParameter::IQSelectableSubsetParameter
(
    QObject* parent,
    IQHierarchicalDataModel* hdmodel,
    insight::hierarchicalData::Element* element
)
  : IQSelectionParameterBase<insight::SelectableSubsetParameter>(
          parent, hdmodel, element)
{}




