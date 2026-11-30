#include "postprocactionvisualizer.h"
#include "base/warningdispatcher.h"

namespace insight {
namespace cad {


defineType(PostProcActionVisualizers);


defineStaticFunctionTableWithArgs(
    PostProcActionVisualizers,
    createAISReprByTypeName,
    Handle(AIS_InteractiveObject),
    LIST(insight::cad::PostprocActionPtr ppa),
    LIST(ppa)
    );



Handle(AIS_InteractiveObject)
PostProcActionVisualizers::createAISReprByTypeName(PostprocActionPtr)
{
  return Handle(AIS_InteractiveObject)(); // nothing to visualize by default
}



Handle(AIS_InteractiveObject)
PostProcActionVisualizers::createAISRepr(PostprocActionPtr ppa)
{
  try
  {
    ppa->checkForBuildDuringAccess();
    return createAISReprByTypeNameFor(ppa->type(), ppa);
  }
  catch (insight::Exception& e)
  {
    insight::Warning(e);
  }

  return PostProcActionVisualizers::createAISReprByTypeName(ppa);
}



PostProcActionVisualizers postProcActionVisualizers;

} // namespace cad
} // namespace insight
