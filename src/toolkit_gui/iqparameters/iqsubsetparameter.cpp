#include "iqsubsetparameter.h"

#include "iqparametersetmodel.h"

#include "base/tools.h"

#include <QFileDialog>

#include "qtextensions.h"

defineType(IQSubsetParameter);
addToFactoryTable(IQParameter, IQSubsetParameter);

IQSubsetParameter::IQSubsetParameter(
    QObject *parent,
    IQHierarchicalDataModel* hdmodel,
    insight::hierarchicalData::Element* element
    )
: IQSpecializedParameter<insight::ParameterSet>(
          parent, hdmodel, element)
{}



