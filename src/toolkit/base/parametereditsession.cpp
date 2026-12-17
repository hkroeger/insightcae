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
