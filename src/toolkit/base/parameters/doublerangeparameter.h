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

#ifndef DOUBLERANGEPARAMETER_H
#define DOUBLERANGEPARAMETER_H


#include "base/parameters/simpleparameter.h"



namespace insight
{




class DoubleRangeParameter
    : public Parameter
{
public:
    typedef std::set<double> RangeList;

protected:
    RangeList values_;

public:
    typedef RangeList value_type;

    declareType ( "doubleRange" );

    DoubleRangeParameter (const rapidxml::xml_node<> & node);
    DoubleRangeParameter ( const std::string& description,  bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );
    DoubleRangeParameter ( const RangeList& value, const std::string& description,  bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );
    DoubleRangeParameter ( double defaultFrom, double defaultTo, int defaultNum, const std::string& description,  bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );
    ~DoubleRangeParameter() override;

    bool isDifferent(const Parameter& p) const override;

    inline void insertValue ( double v )
    {
        values_.insert ( v );
        triggerValueChanged();
    }

    inline RangeList::const_iterator operator() () const
    {
        return values_.begin();
    }


    void resetValues(const RangeList& nvs);

    inline const RangeList& values() const
    {
        return values_;
    }

    void clear();

    std::string latexRepresentation(
        const std::string& name,
        int documentHierarchyLevel,
        const FileStorageInfo& fsi ) const override;

    std::string plainTextRepresentation(int indent) const override;
    std::string summaryText() const override;

    std::unique_ptr<DoubleParameter> toDoubleParameter ( RangeList::const_iterator i ) const;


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




}


#endif // DOUBLERANGEPARAMETER_H
