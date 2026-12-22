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

// element actions of the basic parameter types
// (formerly context menus and buttons of the Qt parameter wrappers)

#include "base/elementaction.h"
#include "base/hierarchicaldataeditsession.h"
#include "base/exception.h"
#include "base/filesystemtools.h"
#include "base/rapidxml.h"

#include "base/parameters/arrayparameter.h"
#include "base/parameters/labeledarrayparameter.h"
#include "base/parameters/subsetparameter.h"
#include "base/parameters/selectablesubsetparameter.h"

namespace insight {

namespace {


template<class T>
T& elementAt(HierarchicalDataEditSession& session, const std::string& path)
{
    return session.dataRef().get<T>(path);
}


/**
 * index of the element at path within its parent
 */
int indexInParent(HierarchicalDataEditSession& session, const std::string& path)
{
    auto& e = elementAt<hierarchicalData::Element>(session, path);
    return e.parent().childElementIndex(&e);
}


std::string parentPath(HierarchicalDataEditSession& session, const std::string& path)
{
    return elementAt<hierarchicalData::Element>(session, path).parent().path();
}




// ========== array

ElementActionRegistry::Registration arrayActions(
    ArrayParameter::typeName_(),
    [](HierarchicalDataEditSession& session, const std::string& path, ElementActions& actions)
    {
        ElementAction append;
        append.id = "array.append";
        append.label = "Append new element";
        append.execute = [&session, path](const ElementAction::Input&)
        {
            elementAt<ArrayParameter>(session, path).appendEmpty();
        };
        actions.push_back(append);

        ElementAction clear;
        clear.id = "array.clear";
        clear.label = "Clear all elements";
        clear.enabled = elementAt<ArrayParameter>(session, path).size()>0;
        clear.execute = [&session, path](const ElementAction::Input&)
        {
            elementAt<ArrayParameter>(session, path).clear();
        };
        actions.push_back(clear);
    }
);


ElementActionRegistry::Registration arrayElementActions(
    ArrayParameter::typeName_(),
    [](HierarchicalDataEditSession& session, const std::string& path, ElementActions& actions)
    {
        ElementAction remove;
        remove.id = "array.element.remove";
        remove.label = "Remove this array element";
        remove.placement = ElementAction::ContextMenu;
        remove.execute = [&session, path](const ElementAction::Input&)
        {
            int i = indexInParent(session, path);
            elementAt<ArrayParameter>(session, parentPath(session, path))
                .eraseValue(i);
        };
        actions.push_back(remove);
    },
    true
);




// ========== labeled array

ElementActionRegistry::Registration labeledArrayActions(
    LabeledArrayParameter::typeName_(),
    [](HierarchicalDataEditSession& session, const std::string& path, ElementActions& actions)
    {
        auto& la = elementAt<LabeledArrayParameter>(session, path);
        if (la.keysAreLocked())
            return; // keys are synchronized with another parameter

        ElementAction append;
        append.id = "labeledarray.append";
        append.label = "Append new element";
        append.execute = [&session, path](const ElementAction::Input&)
        {
            elementAt<LabeledArrayParameter>(session, path).appendEmpty();
        };
        actions.push_back(append);

        ElementAction clear;
        clear.id = "labeledarray.clear";
        clear.label = "Clear all elements";
        clear.enabled = la.size()>0;
        clear.execute = [&session, path](const ElementAction::Input&)
        {
            auto& p = elementAt<LabeledArrayParameter>(session, path);
            for (const auto& k: p.keys())
            {
                p.eraseValue(k);
            }
        };
        actions.push_back(clear);
    }
);


ElementActionRegistry::Registration labeledArrayElementActions(
    LabeledArrayParameter::typeName_(),
    [](HierarchicalDataEditSession& session, const std::string& path, ElementActions& actions)
    {
        auto& la = elementAt<LabeledArrayParameter>(
            session, parentPath(session, path) );
        if (la.keysAreLocked())
            return;

        auto label = la.childElementName(indexInParent(session, path));

        ElementAction remove;
        remove.id = "labeledarray.element.remove";
        remove.label = "Remove this array element";
        remove.placement = ElementAction::ContextMenu;
        remove.execute = [&session, path, label](const ElementAction::Input&)
        {
            elementAt<LabeledArrayParameter>(session, parentPath(session, path))
                .eraseValue(label);
        };
        actions.push_back(remove);

        ElementAction rename;
        rename.id = "labeledarray.element.rename";
        rename.label = "Change label of element";
        rename.placement = ElementAction::ContextMenu;
        rename.inputNeed = ElementAction::InputNeed::Text;
        rename.inputPrompt = "New label:";
        rename.defaultText = label;
        rename.execute = [&session, path, label](const ElementAction::Input& in)
        {
            if (!in.text.empty() && in.text!=label)
            {
                elementAt<LabeledArrayParameter>(session, parentPath(session, path))
                    .changeLabel(label, in.text);
            }
        };
        actions.push_back(rename);
    },
    true
);




// ========== subset

ElementActionRegistry::Registration subsetActions(
    ParameterSet::typeName_(),
    [](HierarchicalDataEditSession& session, const std::string& path, ElementActions& actions)
    {
        ElementAction save;
        save.id = "subset.save";
        save.label = "Save to file...";
        save.placement = ElementAction::ContextMenu;
        save.readOnly = true;
        save.inputNeed = ElementAction::InputNeed::SaveFile;
        save.inputPrompt = "Save subset contents";
        save.fileFilters = { { "isp", "Subset contents" } };
        save.execute = [&session, path](const ElementAction::Input& in)
        {
            elementAt<ParameterSet>(session, path).saveToFile(in.file);
        };
        actions.push_back(save);

        ElementAction load;
        load.id = "subset.load";
        load.label = "Load from file...";
        load.placement = ElementAction::ContextMenu;
        load.inputNeed = ElementAction::InputNeed::OpenFile;
        load.inputPrompt = "Load subset contents";
        load.fileFilters = { { "isp", "Subset contents" } };
        load.execute = [&session, path](const ElementAction::Input& in)
        {
            elementAt<ParameterSet>(session, path).readFromFile(in.file);
        };
        actions.push_back(load);
    }
);




// ========== selectable subset

ElementActionRegistry::Registration selectableSubsetActions(
    SelectableSubsetParameter::typeName_(),
    [](HierarchicalDataEditSession& session, const std::string& path, ElementActions& actions)
    {
        ElementAction save;
        save.id = "selectablesubset.save";
        save.label = "Save to file...";
        save.placement = ElementAction::ContextMenu;
        save.readOnly = true;
        save.inputNeed = ElementAction::InputNeed::SaveFile;
        save.inputPrompt = "Save selectable subset contents";
        save.fileFilters = { { "iss", "Selectable subset contents" } };
        save.execute = [&session, path](const ElementAction::Input& in)
        {
            CurrentExceptionContext ex(
                3, "writing parameter set to file "+in.file.string());
            elementAt<SelectableSubsetParameter>(session, path).saveToFile(in.file);
        };
        actions.push_back(save);

        ElementAction load;
        load.id = "selectablesubset.load";
        load.label = "Load from file...";
        load.placement = ElementAction::ContextMenu;
        load.inputNeed = ElementAction::InputNeed::OpenFile;
        load.inputPrompt = "Load selectable subset contents";
        load.fileFilters = { { "iss", "Selectable subset contents" } };
        load.execute = [&session, path](const ElementAction::Input& in)
        {
            auto file = ensureFileExtension(in.file, "iss");
            CurrentExceptionContext ex(
                3, "reading parameter set from file "+file.string());

            auto& p = elementAt<SelectableSubsetParameter>(session, path);

            XMLDocument doc(file);
            auto *rootnode = doc.first_node(
                SelectableSubsetParameter::typeName_() );
            insight::assertion(
                rootnode!=nullptr,
                "file %s does not contain a selectable subset",
                file.string().c_str() );

            auto name = p.parent().childElementName(
                indexInParent(session, path) );
            p.readFromNode(name, *rootnode);
        };
        actions.push_back(load);
    }
);


} // anonymous namespace
} // namespace insight
