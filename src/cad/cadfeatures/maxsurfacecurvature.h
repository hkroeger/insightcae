#ifndef MAXSURFACECURVATURE_H
#define MAXSURFACECURVATURE_H


#include "cadfeature.h"

namespace insight {
namespace cad {


class MaxSurfaceCurvature
    : public Feature
{
    FeatureSetPtr faces_;
    VectorPtr startPoint_;

    MaxSurfaceCurvature(const MaxSurfaceCurvature&o, TreeCloneMap& tcm);
    MaxSurfaceCurvature(FeatureSetPtr faces, VectorPtr startPoint = VectorPtr());

protected:
    size_t calcHash() const override;
    void build() override;

public:
    declareType("MaxSurfaceCurvature");
#ifndef SWIG
    DEPENDS((faces_, startPoint_));
#endif
    CREATE_FUNCTION(MaxSurfaceCurvature);
    CLONEABLE(MaxSurfaceCurvature);

    static void insertrule(parser::ISCADParser& ruleset) ;
    static FeatureCmdInfoList ruleDocumentation();

};


}
}

#endif // MAXSURFACECURVATURE_H
