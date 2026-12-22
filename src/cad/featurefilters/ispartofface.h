#ifndef INSIGHT_CAD_ISPARTOFFACE_H
#define INSIGHT_CAD_ISPARTOFFACE_H

#include <memory>
#include <vector>

#include "cadfeature.h"
#include "featureset.h"
#include "base/exception.h"


namespace insight {
namespace cad {


/**
 * true for edges/faces, which lie on one of the given faces
 */
template<EntityType T>
class isPartOfFace
    : public Filter, public EnableCreateFunction<isPartOfFace<T> >
{
protected:
    /**
     * the faces, filled from set_ on first use (the selection is evaluated lazily)
     */
    mutable std::vector<TopoDS_Face> faces_;
    mutable std::shared_ptr<FeatureSet> set_;

    isPartOfFace(const std::vector<TopoDS_Face>& faces, std::shared_ptr<FeatureSet> set)
    : faces_(faces), set_(set)
    {}

    const std::vector<TopoDS_Face>& faces() const;

public:
    isPartOfFace(const TopoDS_Face& f)
    : faces_{f}
    {}

    /**
     * all faces of a feature (e.g. a single face feature)
     */
    isPartOfFace(FeaturePtr m);

    /**
     * the faces of a face selection
     */
    isPartOfFace(FeatureSet f)
        : set_(std::make_shared<FeatureSet>(f))
    {}

    bool checkMatch(FeatureID feature) const;

    FilterPtr clone() const
    {
        return FilterPtr(new isPartOfFace(faces_, set_));
    }

};

template<> bool isPartOfFace<Edge>::checkMatch(FeatureID feature) const;
template<> bool isPartOfFace<Face>::checkMatch(FeatureID feature) const;

typedef isPartOfFace<Edge> isPartOfFaceEdge;
typedef isPartOfFace<Face> isPartOfFaceFace;

} // namespace cad
} // namespace insight

#endif // INSIGHT_CAD_ISPARTOFFACE_H
