
#include "dependencyreplacement.h"
#include "dependencysource.h"

namespace insight {
namespace cad {

void DependencyReplacement::replaceDependencyIn(DependencySource& ds) const
{
    ds.replaceDependency(*this);
}

bool DependencyReplacement::affects(const DependencySource& ds) const
{
    return ds.indirectlyDependsOn({o});
}

} // namespace cad
} // namespace insight
