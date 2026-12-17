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

#ifndef SUBSETPARAMETER_H
#define SUBSETPARAMETER_H

#include "base/cppextensions.h"
#include "base/parameter.h"



namespace insight
{




class ParameterSet
  : public Parameter
{
// #warning should be removed
  friend class Parameter; // for constructor table

public:
  typedef std::map<std::string, std::unique_ptr<Parameter> > value_type;

  typedef std::map<std::string, std::unique_ptr<Parameter> > Entries;
  typedef std::map<std::string, std::observer_ptr<Parameter> > EntryReferences;

private:
  value_type value_;

    std::key_observer_map<
      Parameter,
      std::shared_ptr<boost::signals2::scoped_connection>
      >
        valueChangedConnections_,
        childValueChangedConnections_;

protected:
    ParameterSet();


    ParameterSet(
        Entries &&defaultValue,
        const std::string& description,
        bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );

    ParameterSet(
        const EntryReferences &defaultValue,
        const std::string& description,
        bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );

    ParameterSet(
        const rapidxml::xml_node<> & node );

    ParameterSet(
        const std::string& description,
        bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );


    /**
   * @brief insertUninitialized
   * this is for insertion during staged construction, i.e. building subset first
   * and then insert them into a parent set
   * @param name
   * @param p
   * @return
   */
    Parameter& insertUninitialized(const std::string &name, std::unique_ptr<Parameter>&& p);

    static std::unique_ptr<ParameterSet> create_uninitialized(
        const std::string& description,
        bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );

    static std::unique_ptr<ParameterSet> create_uninitialized(
        const EntryReferences &defaultValue,
        const std::string& description,
        bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );


public:
  declareType ( "subset" );

  static std::unique_ptr<ParameterSet> finalize(std::unique_ptr<ParameterSet>&& ps);

  static std::unique_ptr<ParameterSet> create();

  static std::unique_ptr<ParameterSet> create(
      const std::string& description,
      bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );

  static std::unique_ptr<ParameterSet> create(
      Entries &&defaultValue,
      const std::string& description,
      bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );

  static std::unique_ptr<ParameterSet> create(
      const EntryReferences &defaultValue,
      const std::string& description,
      bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 );


  static std::unique_ptr<ParameterSet> create(
      const rapidxml::xml_node<> & node );

#ifndef SWIG
  inline Parameter& insertUninitialized(
      ParameterSetBuilder::Key,
      const std::string &name, std::unique_ptr<Parameter>&& p)
  {
      return insertUninitialized(name, std::move(p));
  }

  inline static std::unique_ptr<ParameterSet> create_uninitialized(
      ParameterSetBuilder::Key,
      const std::string& description,
      bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 )
  {
      return create_uninitialized(
          description,
          isHidden, isExpert, isNecessary, order);
  }

  inline static std::unique_ptr<ParameterSet> create_uninitialized(
      ParameterSetBuilder::Key,
      const EntryReferences &defaultValue,
      const std::string& description,
      bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0 )
  {
      return create_uninitialized(
          defaultValue,
          description,
          isHidden, isExpert, isNecessary, order );
  }
#endif

  EntryReferences entries() const;
  Entries copyEntries() const;

  bool isDifferent(const Parameter& p) const override;

#ifndef SWIG
  /**
   * @brief insert
   * the normal insert function
   * @param name
   * @param p
   * @return
   */
  Parameter& insert(const std::string &name, std::unique_ptr<Parameter>&& p);
#endif

  /**
   * @brief insert
   * clone-based overload, usable from Python (unlike the unique_ptr overload above,
   * which SWIG cannot wrap without an ownership-transferring typemap)
   * @param name
   * @param p
   * @return
   */
  Parameter& insert(const std::string &name, const Parameter& p);

  template<class RT, class ...Args>
  RT& insert(
      const std::string& key, Args&&... addArgs )
  {
      return dynamic_cast<RT&>(
          insert(key, std::make_unique<RT>(std::forward<Args>(addArgs)...))
          );
  }

  template<class RT, class ...Args>
  RT& getOrInsert(
      const std::string& key, Args&&... addArgs )
  {
      auto existing=value_.find(key);
      if (existing==value_.end())
      {
          return dynamic_cast<RT&>(
              insert(key, std::make_unique<RT>(std::forward<Args>(addArgs)...))
              );
      }
      else
      {
          return dynamic_cast<RT&>(*existing->second);
      }
  }

  void remove(const std::string& name);

  // for interchangeability in arrays with selectablesubset
  inline ParameterSet& operator() ()
  {
      return *this;
  }
  inline const ParameterSet& operator() () const
  {
      return *this;
  }

  std::string latexRepresentation(
      const std::string& name,
      int documentHierarchyLevel,
      const FileStorageInfo& fsi ) const override;

  std::string plainTextRepresentation(int indent) const override;
  std::string summaryText() const override;

  bool isPacked() const override;
  void pack() override;
  void unpack(const boost::filesystem::path& basePath) override;
  void clearPackedData() override;


  rapidxml::xml_node<>* appendToNode
  (
      const std::string& name,
      rapidxml::xml_document<>& doc,
      rapidxml::xml_node<>& node,
      const insight::hierarchicalData::Element::OutputProperties& outProps
  ) const override;

  const rapidxml::xml_node<>* readFromNode
  (
      const std::string& name,
      const rapidxml::xml_node<>& node
  ) override;



  int nChildren() const override;

  std::string childElementName(
      int i,
      bool redirectArrayElementsToDefault=false ) const override;

  std::string childElementName(
      const Element *p,
      bool redirectArrayElementsToDefault=false ) const override;

  Element& childElementRef ( int i ) override;

  const Element& childElement( int i ) const override;

  size_t size() const;

  template<class T>
  const typename T::value_type& getOrDefault ( const std::string& name, const typename T::value_type& defaultValue ) const
  {
      try
      {
          return this->get<T> ( name ) ();
      }
      catch ( const ElementNotFoundException& /*e*/ )
      {
          return defaultValue;
      }
  }

  bool contains ( const std::string& name ) const;

  std::unique_ptr<std::istream> getFileStream ( const std::string& name );

  ParameterSet& setInt ( const std::string& name, int v );
  ParameterSet& setDouble ( const std::string& name, double v );
  ParameterSet& setBool ( const std::string& name, bool v );
  ParameterSet& setString ( const std::string& name, const std::string& v );
  ParameterSet& setVector ( const std::string& name, const arma::mat& v );
  ParameterSet& setMatrix ( const std::string& name, const arma::mat& m );
  ParameterSet& setOriginalFileName ( const std::string& name, const boost::filesystem::path& fp);

  ParameterSet& getSubset ( const std::string& name );

  const int& getInt ( const std::string& name ) const;
  const double& getDouble ( const std::string& name ) const;
  const bool& getBool ( const std::string& name ) const;
  const std::string& getString ( const std::string& name ) const;
  const arma::mat& getVector ( const std::string& name ) const;
  const boost::filesystem::path getPath ( const std::string& name, const boost::filesystem::path& basePath = "" ) const;
  const ParameterSet& getSubset ( const std::string& name ) const;

  const ParameterSet& operator[] ( const std::string& name ) const;

#ifndef SWIG
  void replace ( const std::string& key, std::unique_ptr<Parameter> newp );
#endif

protected:
  std::unique_ptr<insight::hierarchicalData::Element> doCloneUninitialized() const override;

public:
  void assignFrom( const Element& rhs ) override;
  void copyMatching( const Element& rhs, IgnoredPaths* ignored = nullptr ) override;
  void extend ( const Element& op ) override;
  bool isEqual(const insight::hierarchicalData::Element& op) const override;

  void clear();

#ifndef SWIG
  std::unique_ptr<Parameter> intersection(const Parameter& other) const override;
#endif
};



#ifndef SWIG
std::ostream& operator<<(std::ostream& os, const ParameterSet& ps);
#endif




}

#endif // SUBSETPARAMETER_H
