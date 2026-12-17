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
#ifndef INSIGHT_PARAMETEREDITSESSION_H
#define INSIGHT_PARAMETEREDITSESSION_H

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <boost/optional.hpp>

#include "base/hierarchicaldataeditsession.h"
#include "base/parameters/subsetparameter.h"

namespace insight {


/**
 * @brief The ParameterEditSession class
 * GUI-independent state of an editing session on a parameter set.
 * Adds to HierarchicalDataEditSession:
 * - the default values (for marking modified parameters)
 * - display hints of parameters (necessary/hidden/expert/modified, icons),
 *   the modification state is cached
 * - the analysis name and parameter value propositions
 */
class ParameterEditSession
    : public HierarchicalDataEditSession
{
    std::unique_ptr<ParameterSet> defaultParameterSet_;

    struct ModificationEntry
    {
        std::observer_ptr<hierarchicalData::Element> element;
        bool modified;
    };
    mutable std::map<const hierarchicalData::Element*, ModificationEntry>
        modificationStates_;

    std::vector<boost::signals2::scoped_connection> dataConnections_;
    void connectData();

protected:
    void dataWasReset() override;

public:
    /**
     * @param ps
     * the parameter set to edit
     * @param defaultps
     * the default values. If not given, the initial values become the defaults.
     */
    ParameterEditSession(
        std::unique_ptr<ParameterSet>&& ps,
        boost::optional<const ParameterSet&> defaultps = boost::none,
        bool editingDisabled = false );


    // ========== data

    const ParameterSet& parameterSet() const;
    Parameter& parameterRef(const std::string& path);

    /**
     * @brief resetParameterValues
     * assign new values and new defaults.
     * If no defaults are given, the new values become the defaults.
     */
    void resetParameterValues(
        const ParameterSet& ps,
        boost::optional<const ParameterSet&> defaultps = boost::none );

    /**
     * @brief assignParameterValues
     * assign new values (e.g. loaded from file),
     * but keep the current defaults
     */
    void assignParameterValues(const ParameterSet& ps);

    bool hasDefaultParameterSet() const;
    const ParameterSet* defaultParameterSet() const;

    /**
     * @brief analysisName
     * @return
     * the analysis type name, if the data is an AnalysisParameterSet,
     * an empty string otherwise
     */
    std::string analysisName() const;


    // ========== display

    /**
     * @brief isModified
     * @return
     * true, if the element differs from its default value (cached)
     */
    bool isModified(const hierarchicalData::Element& e) const;

    DisplayHints displayHints(const hierarchicalData::Element& e) const override;

    void invalidateCachedStates() override;


    // ========== propositions

    /**
     * @brief propositions
     * proposed values for the parameter at path
     * (only for analysis parameter sets, empty otherwise)
     */
    std::unique_ptr<ParameterSet> propositions(const std::string& path) const;

    /**
     * @brief applyProposition
     * assign the proposition with the given name to the parameter at path
     */
    void applyProposition(
        const std::string& path,
        const ParameterSet& propositions,
        const std::string& propositionName );
};


} // namespace insight

#endif // INSIGHT_PARAMETEREDITSESSION_H
