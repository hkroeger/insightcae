#include <cstdio>
#include <cstring>

#include "iqarrayelementparameter.h"
#include "base/parameters/arrayparameter.h"
#include "cadgeometryparameter.h"
#include "iqintparameter.h"
#include "iqdoubleparameter.h"
#include "iqboolparameter.h"
#include "iqvectorparameter.h"
#include "iqstringparameter.h"
#include "iqpathparameter.h"
#include "iqdirectoryparameter.h"
#include "iqarrayparameter.h"
#include "iqmatrixparameter.h"
#include "iqselectionparameter.h"
#include "iqsubsetparameter.h"
#include "iqselectablesubsetparameter.h"
#include "iqdoublerangeparameter.h"
#include "iqspatialtransformationparameter.h"
#include "iqparametersetmodel.h"
#include "iqcadgeometryparameter.h"



defineType(IQArrayElementParameterBase);




defineFactoryTable
(
    IQArrayElementParameterBase,
      LIST(
        QObject* parent,
        IQHierarchicalDataModel* hdmodel,
        insight::hierarchicalData::Element* element ),
      LIST(parent, hdmodel, element)
);




IQArrayElementParameterBase::IQArrayElementParameterBase(
    QObject *,
    IQHierarchicalDataModel*,
    insight::hierarchicalData::Element *)
{}




#define createIQArrayElement(BaseT, NAME) \
const char BaseT##ArrayElementName[] = NAME; \
typedef IQArrayElementParameter<BaseT,BaseT##ArrayElementName> BaseT##ArrayElement; \
defineTemplateType(BaseT##ArrayElement); \
addToFactoryTable(IQArrayElementParameterBase, BaseT##ArrayElement)




createIQArrayElement(IQParameter, "generic");
createIQArrayElement(IQIntParameter, "int");
createIQArrayElement(IQDoubleParameter, "double");
createIQArrayElement(IQBoolParameter, "bool");
createIQArrayElement(IQVectorParameter, "vector");
createIQArrayElement(IQStringParameter, "string");
createIQArrayElement(IQPathParameter, "path");
createIQArrayElement(IQDirectoryParameter, "directory");
createIQArrayElement(IQArrayParameter, "array");
createIQArrayElement(IQMatrixParameter, "matrix");
createIQArrayElement(IQSelectionParameter, "selection");
createIQArrayElement(IQSubsetParameter, "subset");
createIQArrayElement(IQSelectableSubsetParameter, "selectableSubset");
createIQArrayElement(IQDoubleRangeParameter, "doubleRange");
createIQArrayElement(IQSpatialTransformationParameter, "spatialTransformation");
createIQArrayElement(IQCADGeometryParameter, "cadgeometry");




IQHierarchicalDataElement *IQArrayParameter::createForChild(
    IQHierarchicalDataModel *model,
    insight::hierarchicalData::Element *ce )
{
    IQHierarchicalDataElement *ne{ nullptr };

    if (IQArrayElementParameterBase::has_factory(ce->type()))
    {
        ne =  dynamic_cast<IQParameter*>(
            IQArrayElementParameterBase::lookup(
                ce->type(), this, model, ce)
            );
    }
    else
    {
        ne = dynamic_cast<IQParameter*>(
            new IQParameterArrayElement(
                this, model, ce)
            );
    }

    ne->connectSignals();

    return ne;
}






