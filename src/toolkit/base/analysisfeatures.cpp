#include "base/analysisfeatures.h"

#include "base/exception.h"
#include "base/parameterset.h"
#include "base/parameters/simpleparameter.h"
#include "base/parameters/selectionparameter.h"
#include "base/parameters/selectablesubsetparameter.h"
#include "base/parameters/arrayparameter.h"
#include "base/parameters/labeledarrayparameter.h"
#include "base/parameters/propertylibraryselectionparameter.h"
#include "base/parameters/labeledarraykeyselectionparameter.h"
#include "base/stringconv.h"

#include "boost/algorithm/string.hpp"

#include <algorithm>
#include <iterator>

namespace insight {
namespace analysisfeatures {


const std::vector<std::string> arrayCardinalityValues = { "#0", "#1", "#2" };


std::string featureKindName(FeatureKind k)
{
    switch (k)
    {
    case FeatureKind::Bool: return "bool";
    case FeatureKind::Selection: return "selection";
    case FeatureKind::SelectableSubset: return "selectablesubset";
    case FeatureKind::Array: return "array";
    case FeatureKind::LabeledArray: return "labeledarray";
    }
    return "unknown";
}


bool Condition::operator<(const Condition& o) const
{
    return std::tie(featurePath, values) < std::tie(o.featurePath, o.values);
}

bool Condition::operator==(const Condition& o) const
{
    return featurePath==o.featurePath && values==o.values;
}


const ExtractedFeature* Extraction::feature(const std::string& path) const
{
    for (const auto& f: features)
        if (f.path==path) return &f;
    return nullptr;
}


const ExtractedLeaf* Extraction::leaf(const std::string& path) const
{
    for (const auto& l: leaves)
        if (l.path==path) return &l;
    return nullptr;
}


namespace {

std::string joinPath(const std::string& parent, const std::string& name)
{
    if (parent.empty()) return name;
    return parent+"/"+name;
}

std::string conditionString(const std::vector<Condition>& act)
{
    std::vector<std::string> cs;
    for (const auto& c: act)
    {
        cs.push_back(c.featurePath+"="+boost::join(c.values, "|"));
    }
    return boost::join(cs, " & ");
}


class Extractor
{
public:
    Extraction result;

    void element(
        const hierarchicalData::Element& e,
        const std::string& path,
        const std::vector<Condition>& act )
    {
        auto* p = dynamic_cast<const Parameter*>(&e);
        bool hidden = p ? p->isHidden() : false;
        bool expert = p ? p->isExpert() : false;
        bool necessary = p ? p->isNecessary() : false;

        if (auto* sss = dynamic_cast<const SelectableSubsetParameter*>(&e))
        {
            ExtractedFeature f;
            f.path=path;
            f.kind=FeatureKind::SelectableSubset;
            f.values=sss->selectionKeys();
            f.defaultValue=sss->selection();
            f.hidden=hidden;
            f.expert=expert;
            f.activation=act;
            result.features.push_back(f);

            for (const auto& alt: sss->items())
            {
                auto cact=act;
                cact.push_back(Condition{path, {alt.first}});
                children(*alt.second, joinPath(path, alt.first), cact);
            }
        }
        else if (dynamic_cast<const PropertyLibrarySelectionParameter*>(&e)
                 || dynamic_cast<const LabeledArrayKeySelectionParameter*>(&e) )
        {
            // data dependent selections: no switches
            leaf(e, path, act, hidden, necessary);
        }
        else if (auto* sel = dynamic_cast<const SelectionParameter*>(&e))
        {
            ExtractedFeature f;
            f.path=path;
            f.kind=FeatureKind::Selection;
            f.values=sel->selectionKeys();
            f.defaultValue=sel->selection();
            f.hidden=hidden;
            f.expert=expert;
            f.activation=act;
            result.features.push_back(f);
        }
        else if (auto* b = dynamic_cast<const BoolParameter*>(&e))
        {
            ExtractedFeature f;
            f.path=path;
            f.kind=FeatureKind::Bool;
            f.values={"false", "true"};
            f.defaultValue= b->getAsBoolean() ? "true" : "false";
            f.hidden=hidden;
            f.expert=expert;
            f.activation=act;
            result.features.push_back(f);
        }
        else if (auto* arr = dynamic_cast<const ArrayParameter*>(&e))
        {
            ExtractedFeature f;
            f.path=path;
            f.kind=FeatureKind::Array;
            f.values=arrayCardinalityValues;
            f.defaultValue="#"+std::to_string(arr->size());
            f.hidden=hidden;
            f.expert=expert;
            f.activation=act;
            result.features.push_back(f);

            auto cact=act;
            cact.push_back(Condition{path, {"#1", "#2"}});
            element(arr->defaultValue(), joinPath(path, "0"), cact);
        }
        else if (auto* larr = dynamic_cast<const LabeledArrayParameter*>(&e))
        {
            ExtractedFeature f;
            f.path=path;
            f.kind=FeatureKind::LabeledArray;
            f.values=arrayCardinalityValues;
            f.defaultValue="#"+std::to_string(larr->size());
            f.hidden=hidden;
            f.expert=expert;
            f.activation=act;
            result.features.push_back(f);

            auto cact=act;
            cact.push_back(Condition{path, {"#1", "#2"}});
            element(larr->defaultValue(), joinPath(path, "0"), cact);
        }
        else if (dynamic_cast<const ParameterSet*>(&e))
        {
            children(e, path, act);
        }
        else if (e.nChildren()>0)
        {
            // other compound parameter: treat as a value
            leaf(e, path, act, hidden, necessary);
        }
        else
        {
            leaf(e, path, act, hidden, necessary);
        }
    }

    void leaf(
        const hierarchicalData::Element& e,
        const std::string& path,
        const std::vector<Condition>& act,
        bool hidden, bool necessary )
    {
        ExtractedLeaf l;
        l.path=path;
        l.typeName=e.type();
        l.hidden=hidden;
        l.necessary=necessary;
        l.activation=act;
        result.leaves.push_back(l);
    }

    void children(
        const hierarchicalData::Element& e,
        const std::string& path,
        const std::vector<Condition>& act )
    {
        for (int i=0; i<e.nChildren(); ++i)
        {
            element(
                e.childElement(i),
                joinPath(path, e.childElementName(i)),
                act );
        }
    }
};


void growArray(ArrayParameter& arr, int n);
void growArray(LabeledArrayParameter& larr, int n);

hierarchicalData::Element& resolveImpl(
    hierarchicalData::Element& root,
    const std::string& path,
    bool activate )
{
    std::vector<std::string> segs;
    if (!path.empty())
        boost::split(segs, path, boost::is_any_of("/"));

    hierarchicalData::Element* cur=&root;
    std::string curPath;
    for (const auto& seg: segs)
    {
        if (seg.empty())
            throw insight::Exception("invalid feature path \"%s\"", path.c_str());

        if (auto* sss = dynamic_cast<SelectableSubsetParameter*>(cur))
        {
            auto keys=sss->selectionKeys();
            if (std::find(keys.begin(), keys.end(), seg)==keys.end())
                throw insight::Exception(
                    "feature path \"%s\": \"%s\" is not an alternative of \"%s\"",
                    path.c_str(), seg.c_str(), curPath.c_str() );
            if (sss->selection()!=seg)
            {
                if (activate)
                    sss->setSelection(seg);
                else
                    throw insight::Exception(
                        "feature path \"%s\" is not active (\"%s\" is \"%s\")",
                        path.c_str(), curPath.c_str(), sss->selection().c_str() );
            }
            cur=&(*sss)();
        }
        else if (auto* arr = dynamic_cast<ArrayParameter*>(cur))
        {
            int i=toNumber<int>(seg);
            if (arr->size()<=i)
            {
                if (activate)
                    growArray(*arr, i+1);
                else
                    throw insight::Exception(
                        "feature path \"%s\" is not active (array \"%s\" has %d elements)",
                        path.c_str(), curPath.c_str(), arr->size() );
            }
            cur=&arr->elementRef(i);
        }
        else if (auto* larr = dynamic_cast<LabeledArrayParameter*>(cur))
        {
            int i=toNumber<int>(seg);
            if (larr->size()<=i)
            {
                if (activate)
                    growArray(*larr, i+1);
                else
                    throw insight::Exception(
                        "feature path \"%s\" is not active (array \"%s\" has %d elements)",
                        path.c_str(), curPath.c_str(), larr->size() );
            }
            cur=&larr->childElementRef(i);
        }
        else
        {
            int i=cur->childElementIndex(seg);
            if (i<0)
                throw insight::Exception(
                    "feature path \"%s\": no element \"%s\" in \"%s\"",
                    path.c_str(), seg.c_str(), curPath.c_str() );
            cur=&cur->childElementRef(i);
        }
        curPath=joinPath(curPath, seg);
    }
    return *cur;
}


int parseCardinality(const std::string& value)
{
    if (value.size()<2 || value[0]!='#')
        throw insight::Exception(
            "invalid array cardinality \"%s\" (expected #<n>)", value.c_str());
    return toNumber<int>(value.substr(1));
}


/**
 * Enlarges an array to n elements. New elements are copies of the last
 * existing element (so that necessary inputs like geometry files, which are
 * set in the base parameter set, stay valid), or defaults, if it is empty.
 */
void growArray(ArrayParameter& arr, int n)
{
    while (arr.size()<n)
    {
        if (arr.size()>0)
            arr.appendValue(arr.element(arr.size()-1).cloneAs<Parameter>());
        else
            arr.appendEmpty();
    }
}

void growArray(LabeledArrayParameter& larr, int n)
{
    while (larr.size()<n)
    {
        if (larr.size()>0)
            larr.appendValue(
                larr.childElement(larr.size()-1).cloneAs<Parameter>() );
        else
            larr.appendEmpty();
    }
}

} // anonymous namespace



void Extraction::print(std::ostream& os) const
{
    for (const auto& f: features)
    {
        os << "feature " << f.path
           << " [" << featureKindName(f.kind) << "]"
           << " values: " << boost::join(f.values, " ")
           << " default: " << f.defaultValue;
        if (f.hidden) os << " hidden";
        if (f.expert) os << " expert";
        if (!f.activation.empty())
            os << " if: " << conditionString(f.activation);
        os << "\n";
    }
    for (const auto& l: leaves)
    {
        os << "value   " << l.path << " [" << l.typeName << "]";
        if (l.hidden) os << " hidden";
        if (l.necessary) os << " necessary";
        if (!l.activation.empty())
            os << " if: " << conditionString(l.activation);
        os << "\n";
    }
}




Extraction extractFeatures(const ParameterSet& ps)
{
    Extractor ex;
    ex.children(ps, "", {});

    std::sort(
        ex.result.features.begin(), ex.result.features.end(),
        [](const ExtractedFeature& a, const ExtractedFeature& b)
        { return a.path<b.path; } );
    std::sort(
        ex.result.leaves.begin(), ex.result.leaves.end(),
        [](const ExtractedLeaf& a, const ExtractedLeaf& b)
        { return a.path<b.path; } );

    return ex.result;
}




hierarchicalData::Element& resolveFeaturePath(
    ParameterSet& ps, const std::string& path, bool activate )
{
    return resolveImpl(ps, path, activate);
}




bool isFeaturePathActive(
    const ParameterSet& ps, const std::string& path )
{
    try
    {
        resolveImpl(const_cast<ParameterSet&>(ps), path, false);
        return true;
    }
    catch (const insight::Exception&)
    {
        return false;
    }
}




void applyFeatureValue(
    ParameterSet& ps,
    const std::string& path,
    const std::string& value )
{
    CurrentExceptionContext ex("setting \"%s\" to \"%s\"", path.c_str(), value.c_str());

    auto& e = resolveImpl(ps, path, true);

    if (auto* sel = dynamic_cast<SelectionParameterInterface*>(&e))
    {
        auto keys=sel->selectionKeys();
        if (std::find(keys.begin(), keys.end(), value)==keys.end())
            throw insight::Exception(
                "\"%s\" is not a valid selection for \"%s\" (valid: %s)",
                value.c_str(), path.c_str(), boost::join(keys, " ").c_str() );
        sel->setSelection(value);
    }
    else if (auto* b = dynamic_cast<BoolParameter*>(&e))
    {
        if (value=="true") b->setBoolean(true);
        else if (value=="false") b->setBoolean(false);
        else
            throw insight::Exception(
                "\"%s\" is not a boolean value (true/false)", value.c_str());
    }
    else if (auto* arr = dynamic_cast<ArrayParameter*>(&e))
    {
        int n=parseCardinality(value);
        if (n>arr->size())
            growArray(*arr, n);
        else
            arr->resize(n);
    }
    else if (auto* larr = dynamic_cast<LabeledArrayParameter*>(&e))
    {
        int n=parseCardinality(value);
        growArray(*larr, n);
        while (larr->size()>n)
        {
            auto keys=larr->keys();
            larr->eraseValue(*keys.rbegin());
        }
    }
    else if (e.canSetDataFromString())
    {
        bool ok=true;
        e.setDataFromString(value, &ok);
        if (!ok)
            throw insight::Exception(
                "could not set \"%s\" from \"%s\"", path.c_str(), value.c_str());
    }
    else
    {
        throw insight::Exception(
            "parameter \"%s\" of type %s cannot be set from a string",
            path.c_str(), e.type().c_str() );
    }
}




std::string currentFeatureValue(
    const ParameterSet& ps,
    const std::string& path )
{
    auto& e = resolveImpl(const_cast<ParameterSet&>(ps), path, false);

    if (auto* sel = dynamic_cast<const SelectionParameterInterface*>(&e))
        return sel->selection();
    else if (auto* b = dynamic_cast<const BoolParameter*>(&e))
        return b->getAsBoolean() ? "true" : "false";
    else if (auto* arr = dynamic_cast<const ArrayParameter*>(&e))
        return "#"+std::to_string(arr->size());
    else if (auto* larr = dynamic_cast<const LabeledArrayParameter*>(&e))
        return "#"+std::to_string(larr->size());
    else
    {
        auto s=e.plainTextRepresentation(0);
        boost::trim(s);
        return s;
    }
}


} // namespace analysisfeatures
} // namespace insight
