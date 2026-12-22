#include "coveringarray.h"

#include <random>
#include <algorithm>
#include <stdexcept>

namespace insight {
namespace coveringarray {


bool isActive(
    const std::vector<Factor>& factors,
    const Configuration& c,
    int f )
{
    for (const auto& cond: factors[f].conditions)
    {
        int pv=c[cond.parent];
        if (pv<0 || cond.values.count(pv)==0)
            return false;
    }
    return true;
}




bool closeActivation(
    const std::vector<Factor>& factors,
    Tuple& t )
{
    // process from the highest factor index downwards: parents have lower indices
    std::vector<int> todo;
    for (const auto& e: t) todo.push_back(e.first);

    while (!todo.empty())
    {
        int f=todo.back();
        todo.pop_back();
        for (const auto& cond: factors[f].conditions)
        {
            auto i=t.find(cond.parent);
            if (i!=t.end())
            {
                if (cond.values.count(i->second)==0)
                    return false;
            }
            else
            {
                t[cond.parent]=*cond.values.begin();
                todo.push_back(cond.parent);
            }
        }
    }
    return true;
}




namespace {


bool violates(
    const Exclusion& ex,
    const Tuple& t )
{
    for (const auto& c: ex.conditions)
    {
        auto i=t.find(c.first);
        if (i==t.end() || c.second.count(i->second)==0)
            return false;
    }
    return true;
}


bool violatesAny(
    const std::vector<Exclusion>& exclusions,
    const Tuple& t )
{
    for (const auto& ex: exclusions)
        if (violates(ex, t)) return true;
    return false;
}


bool tupleFeasible(
    const std::vector<Factor>& factors,
    const std::vector<Exclusion>& exclusions,
    Tuple t )
{
    if (!closeActivation(factors, t)) return false;
    return !violatesAny(exclusions, t);
}


bool covers(const Configuration& c, const Tuple& t)
{
    for (const auto& e: t)
        if (c[e.first]!=e.second) return false;
    return true;
}


void addCombinations(
    const std::vector<Factor>& factors,
    const std::vector<Exclusion>& exclusions,
    const std::vector<int>& fs,
    std::set<Tuple>& required,
    const TupleFilter& filter )
{
    std::vector<int> idx(fs.size(), 0);
    while (true)
    {
        Tuple t;
        for (size_t k=0; k<fs.size(); ++k)
            t[fs[k]]=idx[k];
        if ((!filter || filter(t)) && tupleFeasible(factors, exclusions, t))
            required.insert(t);

        size_t k=0;
        for (; k<fs.size(); ++k)
        {
            if (++idx[k] < int(factors[fs[k]].values.size())) break;
            idx[k]=0;
        }
        if (k==fs.size()) break;
    }
}


void addSubsets(
    const std::vector<Factor>& factors,
    const std::vector<Exclusion>& exclusions,
    const std::vector<int>& fs,
    size_t strength,
    std::set<Tuple>& required,
    const TupleFilter& filter )
{
    if (fs.size()<=strength)
    {
        addCombinations(factors, exclusions, fs, required, filter);
        return;
    }
    std::vector<bool> sel(fs.size(), false);
    std::fill(sel.begin(), sel.begin()+strength, true);
    do
    {
        std::vector<int> sub;
        for (size_t i=0; i<fs.size(); ++i)
            if (sel[i]) sub.push_back(fs[i]);
        addCombinations(factors, exclusions, sub, required, filter);
    }
    while (std::prev_permutation(sel.begin(), sel.end()));
}


class Builder
{
    const std::vector<Factor>& factors_;
    const std::vector<Exclusion>& exclusions_;
    std::mt19937 rng_;

    // uncovered tuples containing (factor, value)
    std::map<std::pair<int,int>, std::vector<const Tuple*> > byMember_;

public:
    std::set<Tuple> uncovered;

    Builder(
        const std::vector<Factor>& factors,
        const std::vector<Exclusion>& exclusions,
        uint32_t seed )
        : factors_(factors), exclusions_(exclusions), rng_(seed)
    {}

    void index()
    {
        byMember_.clear();
        for (const auto& t: uncovered)
            for (const auto& e: t)
                byMember_[e].push_back(&t);
    }

    uint32_t random(uint32_t n)
    {
        return rng_() % n;
    }

    /**
     * number of uncovered tuples containing (f,v), whose other members agree
     * with the assignment so far
     */
    int gain(const Configuration& c, int f, int v)
    {
        auto i=byMember_.find({f,v});
        if (i==byMember_.end()) return 0;
        int n=0;
        for (const auto* t: i->second)
        {
            if (!uncovered.count(*t)) continue;
            bool ok=true;
            for (const auto& e: *t)
            {
                if (e.first==f) continue;
                if (c[e.first]!=e.second) { ok=false; break; }
            }
            if (ok) ++n;
        }
        return n;
    }

    bool build(const Tuple& seedTuple, Configuration& c)
    {
        int nf=factors_.size();
        c.assign(nf, -2); // -2: undecided

        Tuple t=seedTuple;
        if (!closeActivation(factors_, t)) return false;
        for (const auto& e: t) c[e.first]=e.second;

        for (int f=0; f<nf; ++f)
        {
            if (c[f]!=-2) continue;

            // parents are decided (lower index)
            bool active=true;
            for (const auto& cond: factors_[f].conditions)
            {
                int pv=c[cond.parent];
                if (pv<0 || cond.values.count(pv)==0) { active=false; break; }
            }
            if (!active) { c[f]=-1; continue; }

            std::vector<int> best;
            int bestGain=-1;
            for (int v=0; v<int(factors_[f].values.size()); ++v)
            {
                c[f]=v;
                Tuple cur;
                for (int k=0; k<nf; ++k) if (c[k]>=0) cur[k]=c[k];
                if (violatesAny(exclusions_, cur)) continue;
                int g=gain(c, f, v);
                if (g>bestGain) { bestGain=g; best={v}; }
                else if (g==bestGain) best.push_back(v);
            }
            if (best.empty())
                return false;
            c[f]=best[random(best.size())];
        }

        // seed members which became inactive cannot happen (closed activation),
        // but check consistency anyway
        for (int f=0; f<nf; ++f)
        {
            if (c[f]>=0 && !isActive(factors_, c, f))
                return false;
        }
        Tuple full;
        for (int k=0; k<nf; ++k) if (c[k]>=0) full[k]=c[k];
        return !violatesAny(exclusions_, full);
    }
};


} // anonymous namespace




Result generate(
    const std::vector<Factor>& factors,
    const std::vector<Exclusion>& exclusions,
    const std::vector<Interaction>& interactions,
    uint32_t seed,
    int maxExhaustive,
    TupleFilter filter )
{
    for (size_t f=0; f<factors.size(); ++f)
    {
        if (factors[f].values.empty())
            throw std::runtime_error("factor "+factors[f].name+" has no values");
        for (const auto& c: factors[f].conditions)
            if (c.parent<0 || c.parent>=int(f))
                throw std::runtime_error("factor "+factors[f].name+": parent factor has to precede it");
    }

    Result res;
    Builder b(factors, exclusions, seed);

    // required tuples
    std::vector<int> all;
    for (size_t f=0; f<factors.size(); ++f) all.push_back(f);
    if (all.size()==1)
        addCombinations(factors, exclusions, all, b.uncovered, filter);
    else
        addSubsets(factors, exclusions, all, 2, b.uncovered, filter);

    for (const auto& ia: interactions)
    {
        TupleFilter f = ia.filter ? ia.filter : filter;
        long n=1;
        for (int fi: ia.factors) n*=factors[fi].values.size();
        if (n<=maxExhaustive)
            addCombinations(factors, exclusions, ia.factors, b.uncovered, f);
        else
            addSubsets(factors, exclusions, ia.factors, 3, b.uncovered, f);
    }

    res.nRequiredTuples=b.uncovered.size();
    if (factors.empty()) return res;

    const int nTrials=25;
    while (!b.uncovered.empty())
    {
        b.index();

        std::vector<const Tuple*> unc;
        for (const auto& t: b.uncovered) unc.push_back(&t);

        Configuration best;
        size_t bestCount=0;
        for (int trial=0; trial<nTrials; ++trial)
        {
            const Tuple& st = trial==0 ? *unc.front() : *unc[b.random(unc.size())];
            Configuration c;
            if (!b.build(st, c)) continue;
            size_t n=0;
            for (const auto* t: unc) if (covers(c, *t)) ++n;
            if (n>bestCount) { bestCount=n; best=c; }
        }

        if (bestCount==0)
        {
            // the first uncovered tuple cannot be covered
            res.uncoverable.push_back(*unc.front());
            b.uncovered.erase(*unc.front());
            continue;
        }

        for (auto i=b.uncovered.begin(); i!=b.uncovered.end(); )
        {
            if (covers(best, *i)) i=b.uncovered.erase(i);
            else ++i;
        }
        res.configurations.push_back(best);
    }

    return res;
}


} // namespace coveringarray
} // namespace insight
