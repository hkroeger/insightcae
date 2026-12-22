#include <cstdio>
#include <cstring>

#include "base/hierarchicalelement.h"
#include "base/translations.h"

#include "iqlabeledarrayelementparameter.h"

#include "iqintparameter.h"
#include "iqdoubleparameter.h"
#include "iqboolparameter.h"
#include "iqvectorparameter.h"
#include "iqstringparameter.h"
#include "iqpathparameter.h"
#include "iqsubsetparameter.h"
#include "iqdirectoryparameter.h"

#include "iqlabeledarrayparameter.h"
#include "iqarrayparameter.h"
#include "iqmatrixparameter.h"
#include "iqselectionparameter.h"
#include "iqselectablesubsetparameter.h"
#include "iqdoublerangeparameter.h"
#include "iqspatialtransformationparameter.h"
#include "iqcadgeometryparameter.h"

#include "iqparametersetmodel.h"

#include <QInputDialog>


defineType(IQLabeledArrayElementParameterBase);

defineFactoryTable
    (
        IQLabeledArrayElementParameterBase,
        LIST(
            QObject* parent,
            IQHierarchicalDataModel* psmodel,
            insight::hierarchicalData::Element* parameter ),
        LIST(parent, psmodel, parameter)
        );



IQLabeledArrayElementParameterBase::IQLabeledArrayElementParameterBase(
    QObject *,
    IQHierarchicalDataModel*,
    insight::hierarchicalData::Element *)
{}

#define createIQLabeledArrayElement(BaseT, NAME) \
const char BaseT##LabeledArrayElementName[] = NAME; \
    typedef IQLabeledArrayElementParameter<BaseT,BaseT##LabeledArrayElementName> BaseT##LabeledArrayElement; \
    defineTemplateType(BaseT##LabeledArrayElement); \
    addToFactoryTable(IQLabeledArrayElementParameterBase, BaseT##LabeledArrayElement)


createIQLabeledArrayElement(IQParameter, "generic");
createIQLabeledArrayElement(IQIntParameter, "int");
createIQLabeledArrayElement(IQDoubleParameter, "double");
createIQLabeledArrayElement(IQBoolParameter, "bool");
createIQLabeledArrayElement(IQVectorParameter, "vector");
createIQLabeledArrayElement(IQStringParameter, "string");
createIQLabeledArrayElement(IQPathParameter, "path");
createIQLabeledArrayElement(IQDirectoryParameter, "directory");
createIQLabeledArrayElement(IQArrayParameter, "array");
createIQLabeledArrayElement(IQMatrixParameter, "matrix");
createIQLabeledArrayElement(IQSelectionParameter, "selection");
createIQLabeledArrayElement(IQSubsetParameter, "subset");
createIQLabeledArrayElement(IQSelectableSubsetParameter, "selectableSubset");
createIQLabeledArrayElement(IQDoubleRangeParameter, "doubleRange");
createIQLabeledArrayElement(IQSpatialTransformationParameter, "spatialTransformation");
createIQLabeledArrayElement(IQCADGeometryParameter, "cadgeometry");




IQHierarchicalDataElement *IQLabeledArrayParameter::createForChild(
    IQHierarchicalDataModel *model, insight::hierarchicalData::Element *p)
{
    IQParameter *np;
    if (IQLabeledArrayElementParameterBase::has_factory(p->type()))
    {
        np=dynamic_cast<IQParameter*>(
            IQLabeledArrayElementParameterBase::lookup(p->type(), this, model, p)
            );
    }
    else
    {
        np=dynamic_cast<IQParameter*>(
            new IQParameterLabeledArrayElement(this, model, p)
            );
    }

    np->connectSignals();

    return np;
}

