#include <QHBoxLayout>
#include <QPushButton>


#include "iqarrayelementparameter.h"
#include "iqarrayparameter.h"
#include "iqparametersetmodel.h"

defineType(IQArrayParameter);
addToFactoryTable(IQParameter, IQArrayParameter);

IQArrayParameter::IQArrayParameter
(
    QObject* parent,
    IQHierarchicalDataModel* hdmodel,
    insight::hierarchicalData::Element* element
)
    : IQSpecializedParameter<insight::ArrayParameter>(
          parent, hdmodel, element)
{}






// IQHierarchicalDataElement *IQArrayParameter::createForChild(
//     IQHierarchicalDataModel *model,
//     insight::hierarchicalData::Element *ce )
//
//  ==>> in iqarrayelementparameter.cpp


