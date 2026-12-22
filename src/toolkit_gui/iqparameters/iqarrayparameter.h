#ifndef IQARRAYPARAMETER_H
#define IQARRAYPARAMETER_H

#include "toolkit_gui_export.h"


#include <iqparameter.h>

#include "base/parameters/arrayparameter.h"

class TOOLKIT_GUI_EXPORT IQArrayParameter
    : public IQSpecializedParameter<insight::ArrayParameter>
{
    Q_OBJECT

public:
    declareType(insight::ArrayParameter::typeName_());

    IQArrayParameter
        (
            QObject* parent,
            IQHierarchicalDataModel* hdmodel,
            insight::hierarchicalData::Element* element
            );



    IQHierarchicalDataElement *createForChild(
        IQHierarchicalDataModel *model,
        insight::hierarchicalData::Element *ce ) override;
};

#endif // IQARRAYPARAMETER_H
