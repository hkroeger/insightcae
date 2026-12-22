#include "cadsketchparameter.h"

#include "base/hierarchicalelement.h"
#include "constrainedsketch.h"
#include "datum.h"
#include "base/rapidxml.h"

#include "cadpostprocactions/pointdistance.h"
#include "base/parameters/simpleparameter.h"
#include <memory>




namespace {

class DynamicLoadingDelegate
    : public insight::cad::ConstrainedSketchParametersDelegate
{
public:
    void changeDefaultParameters(
        insight::cad::ConstrainedSketchEntity& e) const override
    {
        e.setDynamicParameterLoading(true);
    }

    bool useDynamicParameterLoading() const override
    {
        return true;
    }
};


} // anonymous namespace


namespace insight {




defineType(CADSketchParameter);
addParameterFactories(CADSketchParameter);




bool CADSketchParameter::hasReferences() const
{
    return references_.size();
}




void CADSketchParameter::connectSignalsToSketch(
    cad::ConstrainedSketchPtr s )
{
    s->setParentParameter(this);

    cad::ConstrainedSketch::GeometryEditSignal::slot_type befAddSlot_=
        [this](int,int r) {
            DBG_SLOT(beforeGeometryAdded);
            if (!valueChangeSignalBlocked())
            {
                int nlp = static_cast<int>(sketch().layerPropertiesCount());
                beforeChildInsertion(nlp+r, nlp+r);
            }
        };
    cad::ConstrainedSketch::GeometryEditSignal::slot_type addSlot_=
        [this](int,int r) {
            DBG_SLOT(geometryAdded);
            if (!valueChangeSignalBlocked())
            {
                int nlp = static_cast<int>(sketch().layerPropertiesCount());
                childInsertionDone(nlp+r, nlp+r);
            }
        };
    cad::ConstrainedSketch::GeometryEditSignal::slot_type befRemoveSlot_=
        [this](int, int r) {
            DBG_SLOT(beforeGeometryRemoved);
            if (!valueChangeSignalBlocked())
            {
                int nlp = static_cast<int>(sketch().layerPropertiesCount());
                beforeChildRemoval(nlp+r, nlp+r);
            }
        };
    cad::ConstrainedSketch::GeometryEditSignal::slot_type removeSlot_=
        [this](int,int r) {
            DBG_SLOT(geometryRemoved);
            if (!valueChangeSignalBlocked())
            {
                int nlp = static_cast<int>(sketch().layerPropertiesCount());
                childRemovalDone(nlp+r, nlp+r);
            }
        };
    cad::ConstrainedSketch::GeometryEditSignal::slot_type changeSlot_=
        [this](int, int) {
            DBG_SLOT(geometryChanged);
            if (!valueChangeSignalBlocked())
            {
                childValueChanged();
            }
        };

    befAddSlot_.track_foreign(s);
    befAddSlotConn_=s->beforeGeometryInsertion.connect(befAddSlot_);
    addSlot_.track_foreign(s);
    addSlotConn_=s->geometryAdded.connect(addSlot_);

    befRemoveSlot_.track_foreign(s);
    befRemoveSlotConn_=s->beforeGeometryRemoval.connect(befRemoveSlot_);
    removeSlot_.track_foreign(s);
    removeSlotConn_=s->geometryRemoved.connect(removeSlot_);

    changeSlot_.track_foreign(s);
    changeSlotConn_=s->geometryChanged.connect(changeSlot_);

    cad::ConstrainedSketch::LayerEditSignal::slot_type befAddLayerSlot_=
        [this](const std::string&, int r) {
            if (!valueChangeSignalBlocked())
                beforeChildInsertion(r, r);
        };
    cad::ConstrainedSketch::LayerEditSignal::slot_type addLayerSlot_=
        [this](const std::string&, int r) {
            if (!valueChangeSignalBlocked())
                childInsertionDone(r, r);
        };
    cad::ConstrainedSketch::LayerEditSignal::slot_type befRemoveLayerSlot_=
        [this](const std::string&, int r) {
            if (!valueChangeSignalBlocked())
                beforeChildRemoval(r, r);
        };
    cad::ConstrainedSketch::LayerEditSignal::slot_type removeLayerSlot_=
        [this](const std::string&, int r) {
            if (!valueChangeSignalBlocked())
                childRemovalDone(r, r);
        };
    cad::ConstrainedSketch::LayerEditSignal::slot_type changeLayerSlot_=
        [this](const std::string&, int) {
            if (!valueChangeSignalBlocked())
                childValueChanged();
        };

    befAddLayerSlot_.track_foreign(s);
    befAddLayerSlotConn_=s->beforeLayerInsertion.connect(befAddLayerSlot_);
    addLayerSlot_.track_foreign(s);
    addLayerSlotConn_=s->layerAdded.connect(addLayerSlot_);

    befRemoveLayerSlot_.track_foreign(s);
    befRemoveLayerSlotConn_=s->beforeLayerRemoval.connect(befRemoveLayerSlot_);
    removeLayerSlot_.track_foreign(s);
    removeLayerSlotConn_=s->layerRemoved.connect(removeLayerSlot_);

    changeLayerSlot_.track_foreign(s);
    changeLayerSlotConn_=s->layerChanged.connect(changeLayerSlot_);

}



void CADSketchParameter::afterInPlaceSketchUpdate(cad::ConstrainedSketchPtr s)
{
    s->setParentParameter(this);
}



cad::ConstrainedSketchPtr
CADSketchParameter::createSketch(const std::string &script) const
{
    auto newsk=createEmpty();
    std::istringstream is(script);
    newsk->readFromStream(
        is, *entityProperties()
        );
    return newsk;
}



CADSketchParameter::CADSketchParameter(
    const std::string& description,
    bool isHidden, bool isExpert, bool isNecessary, int order
    )
  : CADGeometryParameterBase(description, isHidden, isExpert, isNecessary, order),
    entityProperties_( insight::cad::noParametersDelegate ),
    sketch_(createEmpty())
{
    connectSignalsToSketch(sketch_);
}




CADSketchParameter::CADSketchParameter(
    const std::string& script,
    const std::string& description,
    bool isHidden, bool isExpert, bool isNecessary, int order
    )
  : CADGeometryParameterBase(description, isHidden, isExpert, isNecessary, order),
    entityProperties_( insight::cad::noParametersDelegate ),
    initialScript_(std::make_unique<std::string>(script)),
    sketch_(createEmpty())
{
    connectSignalsToSketch(sketch_);
}


CADSketchParameter::CADSketchParameter(
   const std::string& script,
    std::shared_ptr<insight::cad::ConstrainedSketchParametersDelegate> entityProperties,
    const std::string& presentationDelegateKey,
    const std::map<int, std::string>& references,
   const std::string& description,
   bool isHidden, bool isExpert, bool isNecessary, int order
   )
    : CADGeometryParameterBase(description, isHidden, isExpert, isNecessary, order),
    entityProperties_(
        bool(entityProperties)?
            entityProperties : insight::cad::noParametersDelegate ),
    initialScript_(std::make_unique<std::string>(script)),
    sketch_(createEmpty()),
    presentationDelegateKey_(presentationDelegateKey),
    references_(references)
{
    connectSignalsToSketch(sketch_);
}




CADSketchParameter::~CADSketchParameter()
{}



void CADSketchParameter::initializeHierarchy()
{
    if (initialScript_)
    {
        setScript(*initialScript_);
        initialScript_.reset();

        for (auto& ref: references_)
        {
            try
            {
                auto &r =
                    const_cast<CADSketchParameter&>(*this)
                        .parentSet()
                        .get<CADGeometryParameterBase>(ref.second);

                sketch_->setExternalReference(
                    cad::ExternalReference::create(r.geometry()),
                    ref.first
                    );
            }
            catch (const ElementNotFoundException&)
            {}
        }
    }


    Parameter::initializeHierarchy();
}



std::shared_ptr<insight::cad::ConstrainedSketch>
CADSketchParameter::createEmpty() const
{
    return insight::cad::ConstrainedSketch::create(
        std::make_shared<cad::DatumPlane>(
            cad::vec3const(0,0,0),
            cad::vec3const(0,0,1) ),
        *entityProperties() );
}





std::shared_ptr<insight::cad::ConstrainedSketchParametersDelegate>
CADSketchParameter::entityProperties() const
{
    return entityProperties_;
}




const std::string&
CADSketchParameter::presentationDelegateKey() const
{
    return presentationDelegateKey_;
}



void CADSketchParameter::setScript(const std::string& script)
{
    auto newSk = createSketch(script);
    *sketch_ = *newSk;
    afterInPlaceSketchUpdate(sketch_);

    triggerValueChanged();
}



std::string CADSketchParameter::script() const
{
    std::ostringstream so;
    sketch_->generateScript(so);
    auto s=so.str();
    return s;
}



cad::FeaturePtr CADSketchParameter::geometry() const
{
    return std::const_pointer_cast<cad::Feature>(featureGeometry());
}



const cad::ConstrainedSketch &CADSketchParameter::sketch() const
{
    insight::assertion(bool(sketch_), "attempt to access uninitialized sketch");
    return *sketch_;
}




insight::cad::ConstrainedSketch& CADSketchParameter::sketchRef()
{
    return *sketch_;
}




cad::ConstFeaturePtr CADSketchParameter::featureGeometry() const
{
    insight::assertion(bool(sketch_), "attempt to access uninitialized sketch");
    return sketch_;
}




cad::FeaturePtr CADSketchParameter::featureGeometryRef()
{
    return sketch_;
}



std::string CADSketchParameter::latexRepresentation(
    const std::string&,
    int,
    const FileStorageInfo& ) const
{
    return "(sketched)";
}




std::string CADSketchParameter::summaryText() const
{
    return "(sketch with "+std::to_string(sketch().size())+" entities)";
}

std::string CADSketchParameter::plainTextRepresentation(int indent) const
{
    return "(sketched)";
}



rapidxml::xml_node<>* CADSketchParameter::appendToNode
    (
        const std::string& name,
        rapidxml::xml_document<>& doc,
        rapidxml::xml_node<>& node,
    const OutputProperties& outProps
        ) const
{
    auto n = Parameter::appendToNode(name, doc, node, outProps);
    auto s=script();
    n->value(doc.allocate_string(s.c_str()));
    return n;
}




const rapidxml::xml_node<>* CADSketchParameter::readFromNode
    (
        const std::string& name,
        const rapidxml::xml_node<>& node
        )
{
    using namespace rapidxml;
    auto* child = findNode(node, name, type());
    if (child)
    {
        setScript(child->value());
    }
    return child;
}




CADSketchParameter::CADSketchParameter(
    const rapidxml::xml_node<> &node)
    : CADGeometryParameterBase(node),
      entityProperties_( std::make_shared<DynamicLoadingDelegate>() ),
      sketch_(createEmpty())
{
    connectSignalsToSketch(sketch_);
    setScript(node.value());
}



std::unique_ptr<hierarchicalData::Element> CADSketchParameter::doCloneUninitialized() const
{
    return std::make_unique<CADSketchParameter>(
        script(),
        entityProperties(),
        presentationDelegateKey_,
        references_,
        description().simpleLatex(),
        isHidden(), isExpert(), isNecessary(), order() );
}



void CADSketchParameter::assignFrom(const Element& oe)
{
    auto &op = dynamic_cast<const CADSketchParameter &>(oe);

    entityProperties_ = op.entityProperties_;
    presentationDelegateKey_ = op.presentationDelegateKey_;
    references_ = op.references_;

    sketchRef() = op.sketch();

    Parameter::assignFrom(op);
}



void CADSketchParameter::copyMatching( const Element& rhs, IgnoredPaths* )
{
    CADSketchParameter::assignFrom(rhs);
}

void CADSketchParameter::extend( const Element& op )
{
    CADGeometryParameterBase::extend(op);
}

bool CADSketchParameter::isEqual(const Element &op) const
{
    if (auto *oa = dynamic_cast<const CADSketchParameter*>(&op))
    {
        if (sketch().hash()!=oa->sketch().hash())
            return false;

        return true;
    }
    else
        return false;
}


bool CADSketchParameter::isDifferent(const Parameter & op) const
{
    if (const auto *sp = dynamic_cast<const CADSketchParameter*>(&op))
    {
        return script()!=sp->script();
    }
    else
        return true;
}


int CADSketchParameter::nChildren() const
{
    return sketch().layerPropertiesCount() + sketch().size();
}


std::string CADSketchParameter::childElementName( int i, bool ) const
{
    insight::assertion(
        i>=0 && i<nChildren(),
        "invalid child parameter index %d (must be in range 0...%d)",
        i, nChildren() );

    auto nlp = static_cast<int>(sketch().layerPropertiesCount());
    if (i < nlp)
        return sketch().layerPropertiesName(i);

    return str(boost::format("entity_%d")%(i - nlp));
}


Parameter& CADSketchParameter::childElementRef ( int i )
{
    insight::assertion(
        i>=0 && i<nChildren(),
        "invalid child parameter index %d (must be in range 0...%d)",
        i, nChildren() );

    auto nlp = static_cast<int>(sketch().layerPropertiesCount());
    if (i < nlp)
        return sketchRef().layerPropertiesAt(i);

    auto g = sketch().begin();
    std::advance(g, i - nlp);
    return g->second->parametersRef();
}


const Parameter& CADSketchParameter::childElement( int i ) const
{
    insight::assertion(
        i>=0 && i<nChildren(),
        "invalid child parameter index %d (must be in range 0...%d)",
        i, nChildren() );

    auto nlp = static_cast<int>(sketch().layerPropertiesCount());
    if (i < nlp)
        return sketch().layerPropertiesAt(i);

    auto g = sketch().begin();
    std::advance(g, i - nlp);
    return g->second->parameters();
}


} // namespace insight
