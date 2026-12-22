#ifndef INSIGHT_COVERINGARRAY_H
#define INSIGHT_COVERINGARRAY_H

#include <string>
#include <vector>
#include <set>
#include <map>
#include <cstdint>
#include <functional>

namespace insight {
namespace coveringarray {


/**
 * A factor (= feature) with a discrete set of values.
 * A factor may only be active, if its parent factors have certain values
 * (e.g. a parameter inside a selectable subset alternative).
 */
struct Factor
{
    std::string name;
    std::vector<std::string> values;

    struct Condition
    {
        int parent; // index of parent factor, must be < index of this factor
        std::set<int> values; // allowed value indices of the parent
    };
    std::vector<Condition> conditions;
};


/**
 * An assignment, which must never appear completely in a configuration
 */
struct Exclusion
{
    std::vector<std::pair<int, std::set<int> > > conditions; // factor, allowed values
};


/**
 * a set of factors, whose combinations shall be covered with a higher strength
 */
struct Interaction
{
    std::vector<int> factors;
    /**
     * filter for the combinations of this interaction;
     * if not set, the global filter (see generate) is applied
     */
    std::function<bool(const std::map<int,int>&)> filter;
};


/**
 * value index per factor, -1: inactive
 */
typedef std::vector<int> Configuration;

/**
 * partial assignment: factor -> value index
 */
typedef std::map<int, int> Tuple;


struct Result
{
    std::vector<Configuration> configurations;
    std::vector<Tuple> uncoverable; // required tuples, which could not be covered
    size_t nRequiredTuples = 0;
};


/**
 * Greedy construction of a covering array: every feasible pair of factor
 * values (strength 2) appears in at least one configuration. For the
 * factors of an interaction, all combinations are covered (if there are
 * at most maxExhaustive), otherwise all triples.
 *
 * Deterministic for a given seed (no std distributions are used).
 */
typedef std::function<bool(const Tuple&)> TupleFilter;

/**
 * If a filter is given, only the tuples, for which it returns true,
 * are required (e.g. only the tuples containing a certain value).
 */
Result generate(
    const std::vector<Factor>& factors,
    const std::vector<Exclusion>& exclusions,
    const std::vector<Interaction>& interactions,
    uint32_t seed = 1,
    int maxExhaustive = 64,
    TupleFilter filter = TupleFilter() );


/**
 * complete a partial assignment with the parent values required to make
 * all its factors active. Returns false, if this is not possible.
 */
bool closeActivation(
    const std::vector<Factor>& factors,
    Tuple& t );


bool isActive(
    const std::vector<Factor>& factors,
    const Configuration& c,
    int f );


} // namespace coveringarray
} // namespace insight

#endif // INSIGHT_COVERINGARRAY_H
