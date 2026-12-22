#include "cadfeature.h"
#include "featurecache.h"
#include "cadexception.h"
#include "datum.h"
#include "base/tools.h"
#include "base/warningdispatcher.h"

#include <algorithm>
#include <cstdlib>

#include <boost/lexical_cast.hpp>

namespace insight {
namespace cad {




namespace
{

template<class T>
T envValue(const char* name, T defaultValue)
{
  if (const char* v=getenv(name))
  {
    try
    {
      return boost::lexical_cast<T>(v);
    }
    catch (...)
    {
      insight::Warning(
            "invalid value of environment variable %s: \"%s\". Using default.",
            name, v );
    }
  }
  return defaultValue;
}

}




FeatureCache::Limits FeatureCache::Limits::fromEnvironment()
{
  Limits l;
  l.maxOrphanMemory = envValue<size_t>("INSIGHT_CAD_CACHE_MAX_MB", 512) *1024*1024;
  l.maxOrphans = envValue<size_t>("INSIGHT_CAD_CACHE_MAX_ORPHANS", 2000);
  l.minBuildTime = envValue<double>("INSIGHT_CAD_CACHE_MIN_BUILD_MS", 10.) *1e-3;
  l.maxOrphanAge = envValue<double>("INSIGHT_CAD_CACHE_MAX_AGE_S", 0.);
  return l;
}




bool FeatureCache::Entry::isOrphan() const
{
  return strong && strong.use_count()==1;
}




double FeatureCache::Entry::priority() const
{
  return baseL + buildTime/double(std::max<size_t>(memory, 1));
}




FeatureCache::FeatureCache()
  : limits_(Limits::fromEnvironment()),
    L_(0.),
    nHits_(0), nMisses_(0), nEvicted_(0)
{}




FeatureCache::~FeatureCache()
{
  // The retained features are intentionally leaked:
  // destroying them would call release() on this cache, while it is destructed,
  // and OCC objects might not survive static destruction anyway.
  auto *leaked = new std::vector<std::shared_ptr<Feature> >;
  {
    std::lock_guard<std::mutex> l(mtx_);
    for (auto& e: entries_)
    {
      if (e.second.strong)
        leaked->push_back(std::move(e.second.strong));
    }
    entries_.clear();
  }
}




std::string FeatureCache::featureInfo(std::shared_ptr<const Feature> fp)
{
  return fp->featureSymbolName() +
      " (type " + fp->type() + ", hash=" + toString(fp->hash()) + ")";
}




void FeatureCache::setLimits(const Limits &l)
{
  std::vector<std::shared_ptr<Feature> > evicted; // before the lock, see lookup()
  std::lock_guard<std::mutex> lck(mtx_);
  limits_=l;
  evictLocked(evicted);
}




FeatureCache::Limits FeatureCache::limits() const
{
  std::lock_guard<std::mutex> l(mtx_);
  return limits_;
}




std::shared_ptr<Feature> FeatureCache::lookup(
    size_t hash, const std::type_info& type,
    double* buildTime )
{
  // declared before the lock: if sp becomes the last reference (another thread released
  // the feature meanwhile), the feature is destroyed after unlocking.
  // Its destructor calls release(), which would deadlock otherwise.
  std::shared_ptr<Feature> sp;
  std::lock_guard<std::mutex> l(mtx_);

  auto i=entries_.find(hash);
  if (i==entries_.end())
  {
    ++nMisses_;
    return nullptr;
  }

  auto& e=i->second;
  sp=e.weak.lock();
  if (!sp)
  {
    entries_.erase(i);
    ++nMisses_;
    return nullptr;
  }

  if (*e.type!=type || typeid(*sp)!=type)
  {
    insight::Warning(
          "hash collision in CAD feature cache: requested type %s, found %s. "
          "Ignoring cache entry.",
          type.name(), featureInfo(sp).c_str() );
    ++nMisses_;
    return nullptr;
  }

  ++nHits_;
  e.lastAccess=Clock::now();
  e.baseL=L_;
  if (buildTime) *buildTime=e.buildTime;

  return sp;
}




void FeatureCache::insert(std::shared_ptr<Feature> p, double buildTime)
{
  size_t h=p->hash();
  {
    std::shared_ptr<Feature> replaced; // before the lock, see lookup()
    std::lock_guard<std::mutex> l(mtx_);

    auto& e=entries_[h];
    replaced=std::move(e.strong);

    e.weak=p;
    e.type=&typeid(*p);
    e.buildTime=buildTime;
    e.memory=0;
    e.baseL=L_;
    e.lastAccess=Clock::now();
    if (buildTime>=limits_.minBuildTime)
    {
      e.strong=std::move(p);
    }
  }
  trim();
}




void FeatureCache::release(size_t hash, const Feature* f)
{
  if (hash==0) return;

  std::shared_ptr<Feature> sp, strong; // before the lock, see lookup()
  std::lock_guard<std::mutex> l(mtx_);

  auto i=entries_.find(hash);
  if (i==entries_.end())
    return;

  sp=i->second.weak.lock();
  if (!sp || sp.get()==f)
  {
    strong=std::move(i->second.strong);
    entries_.erase(i);
  }
}




void FeatureCache::evictLocked(std::vector<std::shared_ptr<Feature> >& evicted)
{
  auto now=Clock::now();

  std::vector<Entries::iterator> orphans;
  size_t orphanMemory=0;

  for (auto i=entries_.begin(); i!=entries_.end(); )
  {
    auto& e=i->second;
    if (!e.strong && e.weak.expired())
    {
      i=entries_.erase(i);
      continue;
    }

    if (e.isOrphan())
    {
      if ( limits_.maxOrphanAge>0. &&
          std::chrono::duration<double>(now-e.lastAccess).count() > limits_.maxOrphanAge )
      {
        evicted.push_back(std::move(e.strong));
        ++nEvicted_;
        i=entries_.erase(i);
        continue;
      }
      orphans.push_back(i);
      orphanMemory+=e.memory;
    }
    ++i;
  }

  if ( orphanMemory<=limits_.maxOrphanMemory &&
       orphans.size()<=limits_.maxOrphans )
    return;

  std::sort(
        orphans.begin(), orphans.end(),
        [](const Entries::iterator& a, const Entries::iterator& b)
        { return a->second.priority() < b->second.priority(); } );

  size_t nOrphans=orphans.size();
  for (auto& i: orphans)
  {
    if ( orphanMemory<=limits_.maxOrphanMemory &&
         nOrphans<=limits_.maxOrphans )
      break;

    auto& e=i->second;
    L_=std::max(L_, e.priority());
    orphanMemory-=e.memory;
    --nOrphans;
    ++nEvicted_;

    evicted.push_back(std::move(e.strong));
    entries_.erase(i);
  }
}




void FeatureCache::trim()
{
  // 1. collect the orphans, whose memory is not yet known
  std::vector<std::pair<size_t, std::shared_ptr<Feature> > > toEstimate;
  {
    std::lock_guard<std::mutex> l(mtx_);
    for (auto& e: entries_)
    {
      if (e.second.isOrphan() && e.second.memory==0)
        toEstimate.push_back({e.first, e.second.strong});
    }
  }

  // 2. estimate outside the lock
  std::vector<size_t> memory;
  for (const auto& f: toEstimate)
  {
    memory.push_back(f.second->resultMemoryEstimate());
  }

  // 3. store and evict
  std::vector<std::shared_ptr<Feature> > evicted; // before the lock, see lookup()
  std::lock_guard<std::mutex> l(mtx_);
  for (size_t j=0; j<toEstimate.size(); ++j)
  {
    auto i=entries_.find(toEstimate[j].first);
    if (i!=entries_.end() && i->second.strong==toEstimate[j].second)
    {
      i->second.memory=memory[j];
      // the entry still holds a reference, so this is never the last one
      toEstimate[j].second.reset();
    }
    // otherwise, the reference is released after unlocking (toEstimate is declared before the lock)
  }
  evictLocked(evicted);
}




void FeatureCache::clear()
{
  Entries removed; // before the lock, see lookup()
  std::lock_guard<std::mutex> l(mtx_);
  std::swap(removed, entries_);
  L_=0.;
}




size_t FeatureCache::size() const
{
  std::lock_guard<std::mutex> l(mtx_);
  return entries_.size();
}




FeatureCache::Statistics FeatureCache::statistics() const
{
  std::lock_guard<std::mutex> l(mtx_);
  Statistics s{entries_.size(), 0, 0, 0, nHits_, nMisses_, nEvicted_};
  for (const auto& e: entries_)
  {
    if (e.second.strong)
    {
      ++s.nRetained;
      if (e.second.isOrphan())
      {
        ++s.nOrphans;
        s.orphanMemory+=e.second.memory;
      }
    }
  }
  return s;
}




void FeatureCache::printSummary(std::ostream& os, bool detailed) const
{
  auto s=statistics();
  os<<"Cache contains "<<s.nEntries<<" entities, "
    <<s.nRetained<<" retained, thereof "<<s.nOrphans<<" orphans "
    <<"(approx. "<<s.orphanMemory/(1024*1024)<<" MB). "
    <<"Hits: "<<s.nHits<<", misses: "<<s.nMisses<<", evicted: "<<s.nEvicted
    <<std::endl;

  if (detailed)
  {
    std::vector<std::shared_ptr<Feature> > keepAlive; // before the lock, see lookup()
    std::lock_guard<std::mutex> l(mtx_);
    for (const auto&i: entries_)
    {
      os << "  " << i.first <<" \t";
      bool orphan=i.second.isOrphan(); // before locking the weak ref
      if (auto fp=i.second.weak.lock())
      {
        keepAlive.push_back(fp);
        os << featureInfo(fp)
           << (i.second.strong ? (orphan?" [orphan":" [retained") : " [weak")
           << ", "<<i.second.buildTime<<" s, "<<i.second.memory<<" B]\n";
      }
      else
      {
        os << "EXPIRED!\n";
      }
    }
  }
}



FeatureCache cache;


} // namespace cad
} // namespace insight
