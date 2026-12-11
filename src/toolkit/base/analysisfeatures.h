#ifndef INSIGHT_ANALYSISFEATURES_H
#define INSIGHT_ANALYSISFEATURES_H

#include <string>
#include <vector>
#include <set>
#include <iostream>

namespace insight {

class ParameterSet;

namespace hierarchicalData { class Element; }

/**
 * Extraction of the switchable "features" of an analysis parameter set
 * and application of feature values to a parameter set.
 *
 * Used by the analysis feature manifests (test/analyses), which describe,
 * which combinations of features of an analysis are tested.
 *
 * Feature paths are parameter paths, with two additions:
 *  - below a selectable subset, the next path segment is the key of the
 *    alternative ("geometry/verticalPlacement/atHeight/height"),
 *  - below an array or labeled array, the next segment is the index of
 *    the element ("mesh/refinementZones/0/geometry"). During extraction,
 *    the array prototype is traversed as element 0.
 *
 * Array features have the values "#0", "#1", "#2" (number of elements).
 */
namespace analysisfeatures {


enum class FeatureKind
{
    Bool,
    Selection,
    SelectableSubset,
    Array,
    LabeledArray
};

std::string featureKindName(FeatureKind k);


/**
 * The parent feature "featurePath" has to have one of the given values,
 * for a feature to be active (i.e. to have an effect).
 */
struct Condition
{
    std::string featurePath;
    std::set<std::string> values;

    bool operator<(const Condition& o) const;
    bool operator==(const Condition& o) const;
};


struct ExtractedFeature
{
    std::string path;
    FeatureKind kind;
    std::vector<std::string> values;
    std::string defaultValue;
    bool hidden = false;
    bool expert = false;
    /**
     * activation conditions, outermost first
     */
    std::vector<Condition> activation;
};


/**
 * a parameter, which is not a switch (number, string, vector, path...)
 */
struct ExtractedLeaf
{
    std::string path;
    std::string typeName;
    bool hidden = false;
    bool necessary = false;
    std::vector<Condition> activation;
};


struct Extraction
{
    std::vector<ExtractedFeature> features; // sorted by path
    std::vector<ExtractedLeaf> leaves; // sorted by path

    const ExtractedFeature* feature(const std::string& path) const;
    const ExtractedLeaf* leaf(const std::string& path) const;

    /**
     * write a human readable listing
     */
    void print(std::ostream& os) const;
};


Extraction extractFeatures(const ParameterSet& ps);

/**
 * The array cardinality values, which are extracted for arrays
 */
extern const std::vector<std::string> arrayCardinalityValues;


/**
 * Returns the parameter at the given feature path.
 * If "activate" is set, selectable subsets on the way are switched to the
 * alternative named in the path and arrays are enlarged as needed
 * (with elements having the default values).
 * Otherwise, an exception is thrown, if the path is not active.
 */
hierarchicalData::Element& resolveFeaturePath(
    ParameterSet& ps, const std::string& path, bool activate );

/**
 * true, if the path is reachable without changing a selection or an array size
 */
bool isFeaturePathActive(
    const ParameterSet& ps, const std::string& path );

/**
 * Sets a feature or value to the given value.
 * The path is activated (see resolveFeaturePath).
 */
void applyFeatureValue(
    ParameterSet& ps,
    const std::string& path,
    const std::string& value );

/**
 * current value of a feature or leaf, in the representation used
 * in feature manifests
 */
std::string currentFeatureValue(
    const ParameterSet& ps,
    const std::string& path );


} // namespace analysisfeatures
} // namespace insight

#endif // INSIGHT_ANALYSISFEATURES_H
