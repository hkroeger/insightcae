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
#include "elementaction.h"

#include "base/hierarchicaldataeditsession.h"
#include "base/exception.h"

#include <map>

namespace insight {


namespace {

typedef std::map<std::string, std::vector<ElementActionRegistry::Provider> >
    ProviderMap;

// function-local statics: safe during static initialization of add-ons
ProviderMap& elementProviders()
{
    static ProviderMap providers;
    return providers;
}

ProviderMap& childProviders()
{
    static ProviderMap providers;
    return providers;
}

void collect(
    const ProviderMap& pm,
    const std::string& typeName,
    HierarchicalDataEditSession& session,
    const std::string& path,
    ElementActions& actions )
{
    auto i = pm.find(typeName);
    if (i!=pm.end())
    {
        for (const auto& provider: i->second)
        {
            provider(session, path, actions);
        }
    }
}

}




void ElementActionRegistry::addProvider(
    const std::string& elementTypeName,
    Provider provider )
{
    elementProviders()[elementTypeName].push_back(provider);
}


void ElementActionRegistry::addChildProvider(
    const std::string& parentTypeName,
    Provider provider )
{
    childProviders()[parentTypeName].push_back(provider);
}


ElementActions ElementActionRegistry::actionsFor(
    HierarchicalDataEditSession& session,
    const std::string& path )
{
    ElementActions actions;

    if (!session.hasData() || !session.data().hasPath(path))
        return actions;

    auto& e = session.data().get<hierarchicalData::Element>(path);

    if (e.hasParent() && &e!=&session.data())
    {
        collect(childProviders(), e.parent().type(), session, path, actions);
    }

    collect(elementProviders(), e.type(), session, path, actions);

    return actions;
}


ElementActionRegistry::Registration::Registration(
    const std::string& typeName,
    Provider provider,
    bool forChildren )
{
    if (forChildren)
        addChildProvider(typeName, provider);
    else
        addProvider(typeName, provider);
}


} // namespace insight
