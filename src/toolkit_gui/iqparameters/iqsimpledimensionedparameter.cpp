#include "iqsimpledimensionedparameter.h"


/**
 * register an editor for each instantiation of
 * insight::SimpleDimensionedParameter
 * (see declareDimensionedParameters in simpledimensionedparameter.h)
 */
#define defineIQDimensionedParameter(PT) \
  typedef IQSimpleDimensionedParameter<insight::PT##Parameter> IQ##PT##Parameter; \
  defineTemplateType(IQ##PT##Parameter); \
  addToFactoryTable(IQParameter, IQ##PT##Parameter)


defineIQDimensionedParameter(scalarLength);
defineIQDimensionedParameter(scalarVelocity);
