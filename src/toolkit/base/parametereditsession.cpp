/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2026  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */
#include "parametereditsession.h"

#include "base/exception.h"
#include "base/parameterset.h"
#include "base/parameters/selectionparameter.h"
#include "base/analysisparameterpropositions.h"
#include "base/rapidxml.h"
#include "base/parameters/arrayparameter.h"
#include "base/parameters/labeledarrayparameter.h"
#include "base/parameters/selectablesubsetparameter.h"

#include <sstream>

namespace insight {



ParameterEditSession::ParameterEditSession(
    std::unique_ptr<ParameterSet>&& ps,
    boost::optional<const ParameterSet&> defaultps,
    bool editingDisabled )
    : HierarchicalDataEditSession(
          std::move(ps), false, editingDisabled )
{
    if (defaultps)
    {
        defaultParameterSet_ = defaultps->cloneAs<ParameterSet>();
    }
    else if (hasData())
    {
        defaultParameterSet_ = parameterSet().cloneAs<ParameterSet>();
    }

    // the base class constructor did not call our dataWasReset()
    connectData();
}


void ParameterEditSession::connectData()
{
    dataConnections_.clear();
    modificationStates_.clear();

    if (hasData())
    {
        // changes of any element propagate to the root
        // (through childValueChanged).
        // The modification state of the changed element and of all its
        // parents may have changed: simply discard all cached states.
        // Connected before any wrapper of the frontends: the cache is
        // cleared, before the views are notified.
        auto& root = dataRef();
        dataConnections_.emplace_back(
            root.valueChanged.connect(
                [this]() { modificationStates_.clear(); } ) );
        dataConnections_.emplace_back(
            root.childValueChanged.connect(
                [this]() { modificationStates_.clear(); } ) );
    }
}


void ParameterEditSession::dataWasReset()
{
    HierarchicalDataEditSession::dataWasReset();
    connectData();
}




const ParameterSet& ParameterEditSession::parameterSet() const
{
    return dynamic_cast<const ParameterSet&>(data());
}


Parameter& ParameterEditSession::parameterRef(const std::string& path)
{
    return const_cast<Parameter&>(
        parameterSet().get<Parameter>(path) );
}


void ParameterEditSession::resetParameterValues(
    const ParameterSet& ps,
    boost::optional<const ParameterSet&> defaultps )
{
    const ParameterSet& newDefaults = defaultps ? *defaultps : ps;

    if (defaultParameterSet_)
        defaultParameterSet_->assignFrom(newDefaults);
    else
        defaultParameterSet_ = newDefaults.cloneAs<ParameterSet>();

    resetValue(ps);

    // defaults have changed
    invalidateCachedStates();
}


void ParameterEditSession::assignParameterValues(const ParameterSet& ps)
{
    resetValue(ps);
    invalidateCachedStates();
}


bool ParameterEditSession::hasDefaultParameterSet() const
{
    return bool(defaultParameterSet_);
}


const ParameterSet* ParameterEditSession::defaultParameterSet() const
{
    return defaultParameterSet_.get();
}


std::string ParameterEditSession::analysisName() const
{
    if (hasData())
    {
        if (auto *aps = dynamic_cast<const AnalysisParameterSet*>(&data()))
        {
            return aps->analysisTypeName();
        }
    }
    return std::string();
}




bool ParameterEditSession::isModified(const hierarchicalData::Element& e) const
{
    auto i = modificationStates_.find(&e);
    if (i!=modificationStates_.end())
    {
        if (i->second.element.valid())
            return i->second.modified;

        // stale entry of a deleted element at the same address
        modificationStates_.erase(i);
    }

    bool modified = false;
    if (defaultParameterSet_)
    {
        if (auto *p = dynamic_cast<const Parameter*>(&e))
        {
            modified = p->isModified(*defaultParameterSet_);
        }
    }

    modificationStates_.emplace(
        &e,
        ModificationEntry{
            std::observer_ptr<hierarchicalData::Element>(
                const_cast<hierarchicalData::Element*>(&e) ),
            modified } );

    return modified;
}


HierarchicalDataEditSession::DisplayHints
ParameterEditSession::displayHints(const hierarchicalData::Element& e) const
{
    auto dh = HierarchicalDataEditSession::displayHints(e);

    if (auto *p = dynamic_cast<const Parameter*>(&e))
    {
        dh.necessary = p->isNecessary();
        dh.hidden = p->isHidden();
        dh.expert = p->isExpert();
        dh.modified = isModified(e);
    }

    if (auto *sp = dynamic_cast<const SelectionParameterInterface*>(&e))
    {
        dh.iconPath = sp->iconPathForKey(sp->selection());
    }

    return dh;
}


void ParameterEditSession::invalidateCachedStates()
{
    HierarchicalDataEditSession::invalidateCachedStates();
    modificationStates_.clear();
}




// ========== structure edits

void ParameterEditSession::insertArrayElement(
    const std::string& path, const Parameter& elem )
{
    auto& p = parameterRef(path);

    if (auto *ap = dynamic_cast<ArrayParameter*>(&p))
    {
        ap->appendValue(elem.cloneAs<Parameter>());
    }
    else if (auto *ap = dynamic_cast<ArrayParameter*>(&p.parent()))
    {
        ap->insertValue(
            p.parent().childElementIndex(&p),
            elem.cloneAs<Parameter>() );
    }
    else
    {
        throw insight::Exception(
            "%s is neither an array nor an array element", path.c_str());
    }
}


bool ParameterEditSession::canRemoveElement(const std::string& path) const
{
    if (!hasData() || !data().hasPath(path))
        return false;

    auto& e = data().get<hierarchicalData::Element>(path);
    if (!e.hasParent() || &e==&data())
        return false;

    if (dynamic_cast<const ArrayParameter*>(&e.parent()))
        return true;
    if (auto *lap = dynamic_cast<const LabeledArrayParameter*>(&e.parent()))
        return !lap->keysAreLocked();
    return false;
}


void ParameterEditSession::removeElement(const std::string& path)
{
    insight::assertion(
        canRemoveElement(path),
        "element %s can not be removed", path.c_str() );

    auto& e = parameterRef(path);
    auto& parent = e.parent();
    int i = parent.childElementIndex(&e);

    if (auto *ap = dynamic_cast<ArrayParameter*>(&parent))
    {
        ap->eraseValue(i);
    }
    else if (auto *lap = dynamic_cast<LabeledArrayParameter*>(&parent))
    {
        lap->eraseValue(lap->childElementName(i));
    }
}


bool ParameterEditSession::isLabelEditable(const std::string& path) const
{
    if (!hasData() || !data().hasPath(path))
        return false;

    auto& e = data().get<hierarchicalData::Element>(path);
    if (!e.hasParent() || &e==&data())
        return false;

    if (auto *lap = dynamic_cast<const LabeledArrayParameter*>(&e.parent()))
        return !lap->keysAreLocked();
    return false;
}


void ParameterEditSession::changeLabel(
    const std::string& path, const std::string& newLabel )
{
    insight::assertion(
        isLabelEditable(path),
        "the label of %s can not be changed", path.c_str() );

    if (newLabel.empty())
        return;

    auto& e = parameterRef(path);
    auto& lap = dynamic_cast<LabeledArrayParameter&>(e.parent());
    auto label = lap.childElementName(e.parent().childElementIndex(&e));
    if (label!=newLabel)
    {
        lap.changeLabel(label, newLabel);
    }
}




// ========== drag and drop

std::string ParameterEditSession::serializeElements(
    const std::vector<std::string>& paths ) const
{
    XMLDocument doc;

    for (const auto& path: paths)
    {
        auto& e = data().get<hierarchicalData::Element>(path);
        e.appendToNode(
            e.name(),
            doc, *doc.rootNode,
            hierarchicalData::Element::OutputProperties() );
    }

    std::ostringstream os;
    doc.saveToStream(os);
    return os.str();
}


namespace {

struct ParsedDrop
{
    std::unique_ptr<XMLDocument> doc;
    std::string commonType; // empty, if not all elements are of the same type
    int n = 0;
};

ParsedDrop parseDrop(const std::string& xml)
{
    ParsedDrop pd;
    try
    {
        pd.doc = std::make_unique<XMLDocument>(xml.begin(), xml.end());
    }
    catch (...)
    {
        pd.doc.reset();
        return pd;
    }

    if (!pd.doc->rootNode || !pd.doc->rootNode->first_node())
        return pd;

    pd.commonType = pd.doc->rootNode->first_node()->name();
    for (auto *e = pd.doc->rootNode->first_node(); e!=nullptr; e=e->next_sibling())
    {
        pd.n++;
        if (std::string(e->name())!=pd.commonType)
            pd.commonType.clear();
    }
    return pd;
}

const Parameter* containerDefault(const Parameter& p)
{
    if (auto *ap = dynamic_cast<const ArrayParameter*>(&p))
        return &ap->defaultValue();
    if (auto *lap = dynamic_cast<const LabeledArrayParameter*>(&p))
    {
        if (lap->keysAreLocked())
            return nullptr;
        return &lap->defaultValue();
    }
    return nullptr;
}

ParameterEditSession::DropKind classify(
    const Parameter& target, const ParsedDrop& pd )
{
    typedef ParameterEditSession::DropKind DK;

    if (pd.n==0)
        return DK::Incompatible;

    if (auto *defl = containerDefault(target))
    {
        if (pd.commonType==defl->type())
            return DK::IntoContainer;
    }

    bool hasSubset =
        pd.doc->rootNode->first_node(ParameterSet::typeName_()) != nullptr;

    if (dynamic_cast<const ParameterSet*>(&target))
        return hasSubset ? DK::IntoSubset : DK::Incompatible;

    if (dynamic_cast<const SelectableSubsetParameter*>(&target))
        return hasSubset ? DK::IntoSelectableSubset : DK::Incompatible;

    if (target.type()==pd.commonType)
        return DK::SetValue;

    return DK::Incompatible;
}

}


ParameterEditSession::DropKind ParameterEditSession::dropKind(
    const std::string& targetPath, const std::string& xml ) const
{
    if (!hasData() || !data().hasPath(targetPath))
        return DropKind::Incompatible;

    auto *target = dynamic_cast<const Parameter*>(
        &data().get<hierarchicalData::Element>(targetPath) );
    if (!target)
        return DropKind::Incompatible;

    return classify(*target, parseDrop(xml));
}


ParameterEditSession::DropResult ParameterEditSession::drop(
    const std::string& targetPath,
    const std::string& xml,
    int row )
{
    CurrentExceptionContext ex("dropping elements on %s", targetPath.c_str());

    DropResult r;

    if (!editingIsEnabled())
        return r;

    auto& target = parameterRef(targetPath);
    auto pd = parseDrop(xml);
    r.kind = classify(target, pd);

    auto setIntoParameter = [&r](
        const rapidxml::xml_node<>& node, Parameter& p )
    {
        if (!p.readFromNode(std::string(), node))
            r.errors.push_back({ p.path(), "could not set parameter value" });
    };

    auto setIntoSubset = [&](ParameterSet& ss)
    {
        auto *pn = pd.doc->rootNode->first_node(ParameterSet::typeName_());
        for (auto i=ss.begin(); i!=ss.end(); ++i)
        {
            i->readFromNode(i.name(), *pn);
        }
    };

    switch (r.kind)
    {
    case DropKind::IntoContainer:
    {
        auto *defl = containerDefault(target);
        auto *ap = dynamic_cast<ArrayParameter*>(&target);
        auto *lap = dynamic_cast<LabeledArrayParameter*>(&target);

        int pos = row;
        for (auto *e = pd.doc->rootNode->first_node(); e!=nullptr; e=e->next_sibling())
        {
            auto np = defl->cloneAs<Parameter>();
            setIntoParameter(*e, *np);

            if (ap)
            {
                if (pos<0 || pos>=ap->size())
                {
                    ap->appendValue(std::move(np));
                }
                else
                {
                    ap->insertValue(pos, std::move(np));
                    pos++; // keep the order of the dropped elements
                }
            }
            else if (lap)
            {
                if (pos<0 || pos>=lap->size())
                {
                    lap->appendValue(std::move(np));
                }
                else
                {
                    auto lbl=lap->childElementName(pos);
                    int attempts=0;
                    while (lap->hasKey(lbl) && (attempts++)<20)
                        lbl+="_2";

                    if (!lap->hasKey(lbl))
                        lap->insertValue(lbl, std::move(np));
                    else
                        r.errors.push_back({ targetPath, "could not find a unique label" });
                }
            }
        }
        r.sourcesMayBeRemoved = true;
        break;
    }

    case DropKind::IntoSubset:
        setIntoSubset(dynamic_cast<ParameterSet&>(target));
        break;

    case DropKind::IntoSelectableSubset:
        setIntoSubset(dynamic_cast<SelectableSubsetParameter&>(target)());
        break;

    case DropKind::SetValue:
        setIntoParameter(*pd.doc->rootNode->first_node(), target);
        break;

    case DropKind::Incompatible:
        r.errors.push_back({ targetPath, "Parameter types do not match!" });
        break;
    }

    return r;
}


ParameterEditSession::DropResult ParameterEditSession::moveElement(
    const std::string& fromPath,
    const std::string& toContainerPath,
    int row )
{
    auto xml = serializeElements({ fromPath });

    // the source path might change by the insertion: keep the element
    std::observer_ptr<hierarchicalData::Element> src(
        &dataRef().get<hierarchicalData::Element>(fromPath) );

    auto r = drop(toContainerPath, xml, row);

    if (r.sourcesMayBeRemoved && src.valid())
    {
        auto newPath = src->path();
        if (canRemoveElement(newPath))
            removeElement(newPath);
    }

    return r;
}




std::unique_ptr<ParameterSet>
ParameterEditSession::propositions(const std::string& path) const
{
    auto an = analysisName();
    if (an.empty())
        return ParameterSet::create();

    return AnalysisParameterPropositions::getCombinedPropositionsForParameter(
        an, path, parameterSet() );
}


void ParameterEditSession::applyProposition(
    const std::string& path,
    const ParameterSet& propositions,
    const std::string& propositionName )
{
    CurrentExceptionContext ex(
        "applying proposition %s to parameter %s",
        propositionName.c_str(), path.c_str() );

    if (!editingIsEnabled())
        return;

    const auto& prop = propositions.get<Parameter>(propositionName);
    auto& target = parameterRef(path);

    insight::assertion(
        prop.type()==target.type(),
        "proposition %s is of type %s, but parameter %s is of type %s",
        propositionName.c_str(), prop.type().c_str(),
        path.c_str(), target.type().c_str() );

    // undo state is recorded by the frontend (see class documentation)
    target.assignFrom(prop);
}


} // namespace insight
