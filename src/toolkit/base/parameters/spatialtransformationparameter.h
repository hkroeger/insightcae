#ifndef INSIGHT_SPATIALTRANSFORMATIONPARAMETER_H
#define INSIGHT_SPATIALTRANSFORMATIONPARAMETER_H

#include "base/parameter.h"
#include "base/spatialtransformation.h"

namespace insight {

class SpatialTransformationParameter
        : public Parameter,
          private SpatialTransformation
{
public:
    declareType ( "spatialTransformation" );

    SpatialTransformationParameter(
        const rapidxml::xml_node<> & node);

    SpatialTransformationParameter(
            const std::string& description,
            bool isHidden=false,
            bool isExpert=false,
            bool isNecessary=false,
            int order=0 );

    SpatialTransformationParameter(
            const SpatialTransformation& trsf,
            const std::string& description,
            bool isHidden=false,
            bool isExpert=false,
            bool isNecessary=false,
            int order=0 );

    bool isDifferent(const Parameter& p) const override;

    void set(const SpatialTransformation& nv)
    {
        SpatialTransformation::operator=(nv);
        triggerValueChanged();
    }

    const SpatialTransformation& operator() () const
    {
        return *this;
    }

    std::string latexRepresentation(
        const std::string& name,
        int documentHierarchyLevel,
        const FileStorageInfo& fsi ) const override;

    std::string plainTextRepresentation(int indent) const override;
    std::string summaryText() const override;

    rapidxml::xml_node<>* appendToNode (
        const std::string& name,
        rapidxml::xml_document<>& doc,
        rapidxml::xml_node<>& node,
        const insight::hierarchicalData::Element::OutputProperties& outProps ) const override;

    const rapidxml::xml_node<>* readFromNode (
            const std::string& name,
            const rapidxml::xml_node<>& node ) override;

protected:
    std::unique_ptr<insight::hierarchicalData::Element> doCloneUninitialized() const override;
public:
    void assignFrom(const Element& p) override;
    bool isEqual(const insight::hierarchicalData::Element& op) const override;

    int nChildren() const override;
};

} // namespace insight

#endif // INSIGHT_GEOMETRYTRANSFORMATIONPARAMETER_H
