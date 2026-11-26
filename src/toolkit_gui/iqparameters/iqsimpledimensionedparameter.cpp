#include "iqsimpledimensionedparameter.h"


/**
 * register an editor for each instantiation of
 * insight::SimpleDimensionedParameter
 * (see INSIGHT_SCALAR_QUANTITIES in base/units.h)
 */
#define defineIQDimensionedParameter(PT) \
  typedef IQSimpleDimensionedParameter<insight::PT##Parameter> IQ##PT##Parameter; \
  defineTemplateType(IQ##PT##Parameter); \
  addToFactoryTable(IQParameter, IQ##PT##Parameter)


INSIGHT_FOR_EACH_SCALAR_DIMENSIONED_PARAMETER(defineIQDimensionedParameter)
