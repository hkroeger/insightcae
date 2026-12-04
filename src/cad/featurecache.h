#ifndef INSIGHT_CAD_FEATURECACHE_H
#define INSIGHT_CAD_FEATURECACHE_H

#include <map>
#include <memory>
#include <mutex>
#include <chrono>
#include <typeinfo>
#include <iostream>

#include "base/exception.h"

namespace insight {
namespace cad {

class Feature;


/**
 * Registry of built features, indexed by their input hash.
 *
 * When a new feature with an identical hash is built, its results
 * are copied from the registered feature (see Feature::restoreFromCache)
 * and the new feature takes over the entry.
 *
 * There are two kinds of entries:
 *
 * - weak entries: the cache does not keep the feature alive.
 *   Used for features, whose build is cheap (see Limits::minBuildTime).
 *
 * - retained entries: the cache holds a strong reference.
 *   As long as some other object refers to the feature as well, the entry is
 *   "live" and costs no extra memory. Once the cache holds the only
 *   reference, the entry is an "orphan": it is kept for later reuse
 *   (e.g. by the next rebuild of a model or of supplemented input data),
 *   but the orphans are limited in their total estimated memory and number.
 *   Live entries are never evicted.
 *
 * Orphans are evicted by GreedyDual-Size priority:
 * H = L + buildTime/memory, where L is the priority of the last evicted
 * entry at the time of the last access to the entry. Entries, which were
 * expensive to build per byte, and those, which were used recently,
 * are kept preferably.
 *
 * All member functions are thread-safe.
 */
class FeatureCache
{
public:
  typedef std::chrono::steady_clock Clock;

  struct Limits
  {
    /// maximum total estimated memory of all orphans in bytes
    size_t maxOrphanMemory;

    /// maximum number of orphans
    size_t maxOrphans;

    /// features with a shorter build time (s) are not retained (weak entries only)
    double minBuildTime;

    /// orphans not accessed within this time (s) are removed. Disabled, if <=0.
    double maxOrphanAge;

    /**
     * defaults, which can be overridden by the environment variables
     * INSIGHT_CAD_CACHE_MAX_MB, INSIGHT_CAD_CACHE_MAX_ORPHANS,
     * INSIGHT_CAD_CACHE_MIN_BUILD_MS and INSIGHT_CAD_CACHE_MAX_AGE_S
     */
    static Limits fromEnvironment();
  };

  struct Statistics
  {
    size_t nEntries, nRetained, nOrphans;
    size_t orphanMemory;
    size_t nHits, nMisses, nEvicted;
  };

private:
  struct Entry
  {
    std::weak_ptr<Feature> weak;
    std::shared_ptr<Feature> strong; // null for weak entries
    const std::type_info* type;

    double buildTime;
    size_t memory; // estimate, 0 = not yet determined
    double baseL; // inflation value at last access
    Clock::time_point lastAccess;

    bool isOrphan() const;
    double priority() const;
  };

  typedef std::map<size_t, Entry> Entries;

  mutable std::mutex mtx_;
  Entries entries_;

  Limits limits_;
  double L_;
  size_t nHits_, nMisses_, nEvicted_;

  /**
   * removes orphans exceeding the limits.
   * Called with mtx_ locked; the removed features are moved into evicted
   * and must be destroyed after unlocking (their destructors access the cache).
   */
  void evictLocked(std::vector<std::shared_ptr<Feature> >& evicted);

public:
  FeatureCache();
  ~FeatureCache();

  static std::string featureInfo(std::shared_ptr<const Feature>);

  void setLimits(const Limits& l);
  Limits limits() const;

  /**
   * returns the feature registered for hash, if it is of the given type.
   * Returns null otherwise. Expired entries are removed.
   * If buildTime is given, the build time of the cached feature is stored there.
   */
  std::shared_ptr<Feature> lookup(
      size_t hash, const std::type_info& type,
      double* buildTime=nullptr );

  /**
   * registers p under its hash. An existing entry is replaced.
   * The entry is retained, if buildTime exceeds Limits::minBuildTime.
   */
  void insert(std::shared_ptr<Feature> p, double buildTime);

  /**
   * removes the entry for hash, but only if it refers to f or is expired.
   * Entries of other live features with the same hash are kept.
   */
  void release(size_t hash, const Feature* f);

  /**
   * determines the memory of new orphans and evicts orphans exceeding the limits.
   * Called automatically on insert.
   */
  void trim();

  void clear();
  size_t size() const;
  Statistics statistics() const;

  void printSummary(std::ostream& os, bool detailed=false) const;
};


extern FeatureCache cache;


} // namespace cad
} // namespace insight

#endif // INSIGHT_CAD_FEATURECACHE_H
