/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering 
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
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


#include "parameterset.h"
#include "base/parameters.h"
#include "base/latextools.h"
#include "base/rapidxml.h"
#include "base/tools.h"

#include "rapidxml/rapidxml.hpp"
#include "rapidxml/rapidxml_print.hpp"
#include "boost/foreach.hpp"

#include <fstream>
#include <numeric>

#include "base/analysis.h"


using namespace std;
using namespace rapidxml;

namespace insight
{







ParameterSet_Validator::~ParameterSet_Validator()
{}

void ParameterSet_Validator::update(const ParameterSet& ps)
{
    errors_.clear();
    warnings_.clear();
    ps_=&ps;
}

bool ParameterSet_Validator::isValid() const
{
    return (warnings_.size()==0) && (errors_.size()==0);
}

const ParameterSet_Validator::WarningList& ParameterSet_Validator::ParameterSet_Validator::warnings() const
{
    return warnings_;
}

const ParameterSet_Validator::ErrorList& ParameterSet_Validator::ParameterSet_Validator::errors() const
{
    return errors_;
}




AnalysisParameterSet::AnalysisParameterSet()
{}


AnalysisParameterSet::AnalysisParameterSet(
    const std::string& analysisTypeName )
  : ParameterSet(
          Analysis::defaultParameters()
              .lookup(analysisTypeName)()
          ->entries(),
          "Parameters of "+ analysisTypeName),
    analysisTypeName_(analysisTypeName)
{
    initializeHierarchy();
}



const std::string&
AnalysisParameterSet::analysisTypeName() const
{
    return analysisTypeName_;
}



namespace {

void collectUnmodifiedParameters(
    const ParameterSet& ps,
    const ParameterSet& defaults,
    hierarchicalData::Filter& filter )
{
    for (int i=0; i<ps.nChildren(); ++i)
    {
        auto& p = dynamic_cast<const Parameter&>(ps.childElement(i));
        if (!p.isModified(defaults))
        {
            filter.insert(p.path());
        }
        else if (auto *sps = dynamic_cast<const ParameterSet*>(&p))
        {
            collectUnmodifiedParameters(*sps, defaults, filter);
        }
        // else: write completely
    }
}

}



hierarchicalData::Filter unmodifiedParametersFilter(
    const ParameterSet& ps,
    const ParameterSet& defaults )
{
    hierarchicalData::Filter filter;
    collectUnmodifiedParameters(ps, defaults, filter);
    return filter;
}



void AnalysisParameterSet::readFromRootNode(
    const rapidxml::xml_node<>& rootNode,
    const std::string& startAtSubnode )
{
    if (startAtSubnode.empty())
    {
        auto *analysisnamenode = rootNode.first_node("analysis");
        analysisTypeName_ = getMandatoryAttribute(*analysisnamenode, "name");

        assignFrom(
            *Analysis::defaultParameters()
                 .lookup(analysisTypeName_)() );
    }

    // files saved with only the modified parameters lack the others:
    // they keep their default values silently
    std::unique_ptr<MissingNodesExpected> mne;
    if (auto *an = rootNode.first_node("analysis"))
    {
        if (getOptionalAttributeOrDefault<int>(*an, "onlyModified", 0))
        {
            mne = std::make_unique<MissingNodesExpected>();
        }
    }

    ParameterSet::readFromRootNode(rootNode, startAtSubnode);

    if (startAtSubnode.empty())
    {
        // the complete hierarchy is filled now:
        // re-sync dependent data (e.g. keys of labeled arrays with key source)
        initializeHierarchy();
    }
}




void AnalysisParameterSet::mergeIncompatibleParameterSet(
    const boost::filesystem::path &f,
    boost::optional<ParameterPath_SubNodePath> subset )
{
    XMLDocument doc(f.string());
    if (!subset.is_initialized())
    {
        // 	skip reading analysisTypeName
        ParameterSet::readFromRootNode(*doc.rootNode);
    }
    else
    {
        getByPath(subset->second)
            .readFromRootNode(*doc.rootNode, subset->first);
    }

    initializeHierarchy();
}



rapidxml::xml_node<> *AnalysisParameterSet::appendToNode(
    const std::string &name,
    rapidxml::xml_document<> &doc,
    rapidxml::xml_node<> &node,
    const OutputProperties& outProps) const
{
    rapidxml::xml_node<>* rootNode;
    if (outProps.onlyModifiedParameters)
    {
        auto defaults =
            Analysis::defaultParameters()
                .lookup(analysisTypeName_)();

        auto op = outProps;
        auto f = unmodifiedParametersFilter(*this, *defaults);
        op.filter.insert(f.begin(), f.end());

        rootNode = ParameterSet::appendToNode(
            name, doc, node, op );
    }
    else
    {
        rootNode = ParameterSet::appendToNode(
            name, doc, node, outProps );
    }

    auto& an = appendNode(doc, *rootNode, "analysis").get();
    appendAttribute(doc, an, "name", analysisTypeName_);
    if (outProps.onlyModifiedParameters)
    {
        appendAttribute(doc, an, "onlyModified", std::string("1"));
    }

    return rootNode;
}

void AnalysisParameterSet::assignFrom(const Element &rhs)
{
    auto &ops=dynamic_cast<const ParameterSet&>(rhs);
    ParameterSet::assignFrom(ops);
    if (auto *oaps=dynamic_cast<const AnalysisParameterSet*>(&rhs))
    {
        analysisTypeName_=oaps->analysisTypeName_;
    }
}


std::unique_ptr<hierarchicalData::Element> AnalysisParameterSet::doCloneUninitialized() const
{
    auto res = std::make_unique<AnalysisParameterSet>(analysisTypeName_);
    res->assignFrom(*this);
    return res;
}






}

