#include "ispartofface.h"
#include "cadfeature.h"
#include "datum.h"

#include "occtools.h"
#include "geotest.h"

#include "TopExp_Explorer.hxx"

using namespace std;
using namespace boost;

namespace insight {
namespace cad {


namespace {

void addFaces(const TopoDS_Shape& s, std::vector<TopoDS_Face>& faces)
{
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next())
        faces.push_back(TopoDS::Face(ex.Current()));
}

}


template<EntityType T>
isPartOfFace<T>::isPartOfFace(FeaturePtr m)
{
    addFaces(m->shape(), faces_);
}


template<EntityType T>
const std::vector<TopoDS_Face>& isPartOfFace<T>::faces() const
{
    if (set_)
    {
        if (set_->shape()!=Face)
            throw insight::Exception("isPartOfFace: the argument has to be a face selection");
        for (FeatureID fi: set_->data())
            faces_.push_back(set_->model()->face(fi));
        set_.reset();
    }
    return faces_;
}


template<>
bool isPartOfFace<Edge>::checkMatch(FeatureID feature) const
{
    TopoDS_Edge e1=TopoDS::Edge(model_->edge(feature));
    for (const auto& f: faces())
        if (isPartOf(f, e1))
            return true;
    return false;
}


template<>
bool isPartOfFace<Face>::checkMatch(FeatureID feature) const
{
    TopoDS_Face f1=TopoDS::Face(model_->face(feature));
    for (const auto& f: faces())
        if (isPartOf(f, f1))
            return true;
    return false;
}


template class isPartOfFace<Edge>;
template class isPartOfFace<Face>;


} // namespace cad
} // namespace insight
