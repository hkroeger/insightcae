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
#ifndef INSIGHT_ELEMENTACTION_H
#define INSIGHT_ELEMENTACTION_H

#include <functional>
#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>

namespace insight {

class HierarchicalDataEditSession;


/**
 * @brief The ElementAction struct
 * an action, which a frontend offers for an element of a hierarchical
 * data structure (context menu entry, button in the edit controls).
 *
 * The action knows, which input it needs from the user (a file name or
 * a text). The frontend acquires it in its own way (file dialog or
 * upload/download, input dialog or text field) and calls execute().
 *
 * Actions refer to their element by path, which is resolved on execution.
 * They must not be kept across structure changes of the data.
 *
 * Like all changes of the data, undo states are recorded by the frontend
 * after execution.
 */
struct ElementAction
{
    /**
     * where the frontend should offer the action (bit flags)
     */
    enum Placement
    {
        ContextMenu = 1,
        EditControls = 2,
        Everywhere = ContextMenu|EditControls
    };

    enum class InputNeed
    {
        None,
        OpenFile, ///< an existing file to read
        SaveFile, ///< a file name to write to
        Text      ///< a line of text
    };

    struct FileFilter
    {
        std::string extension;   ///< without dot, e.g. "isp"
        std::string description;
    };

    struct Input
    {
        boost::filesystem::path file;
        std::string text;
    };


    /**
     * stable identifier (e.g. "array.append"), for tests and scripting
     */
    std::string id;

    /**
     * text for menus and buttons
     */
    std::string label;

    int placement = Everywhere;

    /**
     * false, if the action changes the data.
     * The session disables such actions, while editing is disabled.
     */
    bool readOnly = false;

    bool enabled = true;

    InputNeed inputNeed = InputNeed::None;

    /**
     * title of the file dialog or prompt of the text input
     */
    std::string inputPrompt;

    std::vector<FileFilter> fileFilters;

    /**
     * initial value of the text input
     */
    std::string defaultText;

    std::function<void(const Input&)> execute;

    inline bool showInContextMenu() const { return placement & ContextMenu; }
    inline bool showInEditControls() const { return placement & EditControls; }
};

typedef std::vector<ElementAction> ElementActions;




/**
 * @brief The ElementActionRegistry class
 * providers of element actions, registered per element type
 * (hierarchicalData::Element::type()).
 * Add-ons can register providers for their own types
 * or add actions to existing types, without touching the frontends.
 */
class ElementActionRegistry
{
public:
    /**
     * appends the actions for the element at path to the list
     */
    typedef std::function<void(
        HierarchicalDataEditSession& session,
        const std::string& path,
        ElementActions& actions)> Provider;

    /**
     * @brief addProvider
     * provider for elements of the given type
     */
    static void addProvider(
        const std::string& elementTypeName,
        Provider provider );

    /**
     * @brief addChildProvider
     * provider for the children of elements of the given type
     * (e.g. "remove this element" for array elements)
     */
    static void addChildProvider(
        const std::string& parentTypeName,
        Provider provider );

    /**
     * @brief actionsFor
     * collect all actions for the element at path:
     * first those of the parent type for its children,
     * then those of the element's type.
     */
    static ElementActions actionsFor(
        HierarchicalDataEditSession& session,
        const std::string& path );


    /**
     * @brief The Registration struct
     * for static registration in a translation unit
     */
    struct Registration
    {
        Registration(
            const std::string& typeName,
            Provider provider,
            bool forChildren = false );
    };
};


} // namespace insight

#endif // INSIGHT_ELEMENTACTION_H
