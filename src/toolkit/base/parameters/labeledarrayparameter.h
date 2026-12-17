#ifndef INSIGHT_LABELEDARRAY_H
#define INSIGHT_LABELEDARRAY_H

#include "base/cppextensions.h"
#include "base/parameter.h"
#include <string>

namespace insight {

class LabeledArrayParameter
    : public Parameter
{
public:
    typedef std::map<std::string, std::unique_ptr<Parameter> > value_type;

#ifndef SWIG
    boost::signals2::signal<void(const std::string& key, std::observer_ptr<Parameter>)> newItemAdded;
    boost::signals2::signal<void(const std::string& key)> itemRemoved;
    boost::signals2::signal<void(const std::string& key, const std::string& newKey)> itemRelabeled;
#endif

protected:
    std::unique_ptr<Parameter> defaultValue_;
    value_type value_;
    boost::optional<boost::filesystem::path> baseDirectory_;

    std::string labelPattern_;

    /**
     * @brief keySourceParameterPath_
     * path to another parameter, to which the keys are synchronized
     */
    std::string keySourceParameterPath_;

    /**
     * @brief excludeKeySourceParameterPath_
     * path to a parameter yielding a single key (selection or string parameter),
     * which is excluded from the keys synchronized from the key source
     */
    std::string excludeKeySourceParameterPath_;
    boost::optional<std::string> currentExcludedKey_; ///< excluded key at last sync

    bool isBound_ = false;
    std::set<boost::signals2::scoped_connection> syncConnections_;

    std::key_observer_map<Parameter, std::shared_ptr<boost::signals2::scoped_connection> >
        valueChangedConnections_,
        childValueChangedConnections_;

    void eraseValueImpl(const std::string& label );
    void insertWithDefaultsImpl(const std::string& label);
    void insertValueImpl(
        const std::string& label,
        std::unique_ptr<Parameter>&& np,
        bool initializeHierarchy = true );
    void changeLabelImpl( const std::string& label, const std::string& newLabel );
    Parameter& getOrInsertDefaultValueImpl( const std::string& label );

    void setKeySourceParameterPathImpl(const std::string& pp, bool initializeHierarchy = true);
    void setExcludeKeySourceParameterPathImpl(const std::string& pp, bool initializeHierarchy = true);

    boost::optional<std::string> excludedKey() const;
    void syncKeysWith(const LabeledArrayParameter& src);

    void initializeHierarchy() override;


public:
    declareType ( "labeledarray" );

    LabeledArrayParameter(const rapidxml::xml_node<> & node);

    LabeledArrayParameter (
        const std::string& description,
        bool isHidden=false,
        bool isExpert=false,
        bool isNecessary=false,
        int order=0 );

    LabeledArrayParameter (
        const Parameter& defaultValue,
        int size,
        const std::string& description,
        bool isHidden=false,
        bool isExpert=false,
        bool isNecessary=false,
        int order=0 );


    bool isDifferent(const Parameter& p) const override;

    void setLabelPattern(const std::string& pat);

    inline void setKeySourceParameterPath(const std::string& pp)
    { setKeySourceParameterPathImpl(pp, true); };

    void unsetKeySourceParameterPath();

    inline void setExcludeKeySourceParameterPath(const std::string& pp)
    { setExcludeKeySourceParameterPathImpl(pp, true); };
    const std::string& excludeKeySourceParameterPath() const;

    bool keysAreLocked() const;

    std::set<std::string> keys() const;
    bool hasKey(const std::string& label) const;
    value_type& value();
    const value_type& value() const;

    void setDefaultValue ( std::unique_ptr<Parameter>&& defP );
    const Parameter& defaultValue() const;

    std::string findUniqueNewKey() const;
    void eraseValue ( const std::string& label );
    void appendValue ( std::unique_ptr<Parameter>&& np );
    void insertValue (
        const std::string& label,
        std::unique_ptr<Parameter>&& np );

    Parameter& getOrInsertDefaultValue ( const std::string& label );

    void appendEmpty();
    void insertWithDefaults(const std::string& label);
    void changeLabel ( const std::string& label, const std::string& newLabel );

    Parameter& operator[] ( const std::string& label);
    const Parameter& operator[] ( const std::string& label ) const;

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
    std::string plainTextRepresentation(int indent) const override;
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
        const rapidxml::xml_node<>& node ) override;

#ifndef SWIG
    void appendEmptyUninitialized(ParameterSetBuilder::Key);

    inline void setKeySourceParameterPathUninitialized(
        ParameterSetBuilder::Key, const std::string& pp)
    { setKeySourceParameterPathImpl(pp, false); };

    inline void setExcludeKeySourceParameterPathUninitialized(
        ParameterSetBuilder::Key, const std::string& pp)
    { setExcludeKeySourceParameterPathImpl(pp, false); };
#endif

protected:
    std::unique_ptr<insight::hierarchicalData::Element> doCloneUninitialized() const override;




public:
    void assignFrom( const Element& rhs ) override;
    void copyMatching( const Element& rhs, IgnoredPaths* ignored = nullptr ) override;
    void extend( const Element& op ) override;
    bool isEqual(const insight::hierarchicalData::Element& op) const override;
};

} // namespace insight

#endif // INSIGHT_LABELEDARRAY_H
