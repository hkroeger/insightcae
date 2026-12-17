#include <QHBoxLayout>
#include <QPushButton>

#include "iqlabeledarrayparameter.h"

defineType(IQLabeledArrayParameter);
addToFactoryTable(IQParameter, IQLabeledArrayParameter);

IQLabeledArrayParameter::IQLabeledArrayParameter
    (
        QObject* parent,
        IQHierarchicalDataModel* hdmodel,
        insight::hierarchicalData::Element* element
        ) : IQSpecializedParameter<insight::LabeledArrayParameter>(
          parent, hdmodel, element)
{}






