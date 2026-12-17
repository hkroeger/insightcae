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

#ifndef ARRAYPARAMETER_H
#define ARRAYPARAMETER_H


#include "base/parameter.h"

namespace insight
{




class ArrayParameter
    : public Parameter
{
public:
    typedef std::vector<std::unique_ptr<Parameter> > value_type;

#ifndef SWIG
    boost::signals2::signal<void(std::observer_ptr<Parameter>)> newItemAdded;
#endif

protected:
    std::unique_ptr<Parameter> defaultValue_;
    int defaultSize_;
    value_type value_;
    boost::optional<boost::filesystem::path> baseDirectory_;

    std::key_observer_map<Parameter, std::shared_ptr<boost::signals2::scoped_connection> >
        valueChangedConnections_,
        childValueChangedConnections_;

    void resizeImpl(int newSize, bool init);
    void appendValueImpl( std::unique_ptr<Parameter>&& np, bool initializeHierarchy=true );
    void insertValueImpl( int i, std::unique_ptr<Parameter>&& np, bool initializeHierarchy=true );
    void appendEmptyImpl(bool initializeHierarchy=true);

public:
    declareType ( "array" );

    ArrayParameter( const rapidxml::xml_node<>& node );

    ArrayParameter (
        const std::string& description,
        bool isHidden=false,
        bool isExpert=false,
        bool isNecessary=false,
        int order=0 );

    ArrayParameter (
        const Parameter& defaultValue,
        int size,
        const std::string& description,
        bool isHidden=false,
        bool isExpert=false,
        bool isNecessary=false,
        int order=0 );

    bool isDifferent(const Parameter& p) const override;

    void setDefaultValue ( std::unique_ptr<Parameter>&& defP );
    const Parameter& defaultValue() const;

    int defaultSize() const;
    inline void resize(int newSize) { resizeImpl(newSize, true); }
    void eraseValue ( int i );

    inline void appendValue( std::unique_ptr<Parameter>&& np) { appendValueImpl(std::move(np), true); }
    inline void insertValue( int i, std::unique_ptr<Parameter>&& np ) { insertValueImpl(i, std::move(np), true); }
    inline void appendEmpty() { appendEmptyImpl(true); }

#ifndef SWIG
    inline void appendEmptyUninitialized(ParameterSetBuilder::Key) { appendEmptyImpl(false); }
#endif

    Parameter& operator[] ( int i );
    const Parameter& operator[] ( int i ) const;

    Parameter& elementRef(int i);
    const Parameter& element(int i) const;

    int size() const;

    int nChildren() const override;

    std::string childElementName(
        int i,
        bool redirectArrayElementsToDefault=false ) const override;

    Element& childElementRef ( int i ) override;
    const Element& childElement( int i ) const override;
    int childElementIndex( const std::string& name ) const override;

    void clear();

    std::string latexRepresentation(
        const std::string& name,
        int documentHierarchyLevel,
        const FileStorageInfo& fsi ) const override;
    std::string plainTextRepresentation(int indent=0) const override;
    std::string summaryText() const override;

    void resolveRelativePaths(const boost::filesystem::path& baseDirectory) override;
    bool isPacked() const override;
    void pack() override;
    void unpack(const boost::filesystem::path& basePath) override;
    void clearPackedData() override;


    rapidxml::xml_node<>* appendToNode (
        const std::string& name,
        rapidxml::xml_document<>& doc,
        rapidxml::xml_node<>& node,
        const insight::hierarchicalData::Element::OutputProperties& outProps ) const override;

    const rapidxml::xml_node<>* readFromNode (
        const std::string& name,
        const rapidxml::xml_node<>& node) override;


protected:
    std::unique_ptr<insight::hierarchicalData::Element> doCloneUninitialized() const override;

public:
    void assignFrom( const Element& rhs ) override;
    void copyMatching( const Element& rhs, IgnoredPaths* ignored = nullptr ) override;
    void extend( const Element& op ) override;
    bool isEqual(const insight::hierarchicalData::Element& op) const override;
};



}




#endif // ARRAYPARAMETER_H
