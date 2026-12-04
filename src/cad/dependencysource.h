#ifndef DEPENDENCYSOURCE_H
#define DEPENDENCYSOURCE_H

#include <algorithm>
#include <set>
#include <string>
#include <functional>
#include <stdio.h>

#include "base/boost_include.h"
#include "base/factory.h"
#include "base/exception.h"
#include "base/stringconv.h"

#include "boost/variant/static_visitor.hpp"
#include "boost/variant.hpp"
#include "spirit_fwd.h"

#include "boost/range/adaptor/indexed.hpp"

namespace insight {
namespace cad {




class DependencySource;
class DependencyReplacement;
class TreeCloneMap;




/**
 * @brief The DOT class
 * writes a graphviz digraph. The graph is opened on construction
 * and closed on destruction.
 */
class DOT
    : public std::reference_wrapper<std::ostream>
{
    std::set<const void*> alreadyProcessed_;

public:
    /**
     * @param graphAttributes
     * optional statements, written right after the graph header (e.g. "rankdir=LR;")
     */
    DOT(std::ostream& os, const std::string& graphAttributes = std::string());
    ~DOT();

    /**
     * @brief needsOutput
     * @return true, if the object was not yet seen. Marks it as seen.
     */
    bool needsOutput(const void* obj);

    /**
     * @brief id
     * node identifier derived from an object address
     */
    static std::string id(const void* obj);

    /**
     * @brief escape
     * escape a string for use inside a double-quoted DOT string
     */
    static std::string escape(const std::string& s);

    void node(
        const std::string& id,
        const std::string& label,
        const std::string& attributes = std::string() );

    void edge(
        const std::string& from,
        const std::string& to,
        const std::string& label = std::string(),
        const std::string& attributes = std::string() );
};





class DependencySource
{

public:
    declareType("DependencySource");

    virtual std::string label() const;

    virtual ~DependencySource();

    typedef std::map<const DependencySource*, std::string> DependencyList;

    DependencyList dependencies() const;

    virtual void addDependencies(DependencyList& dl) const =0;
    virtual void replaceDependency(const DependencyReplacement& repl) =0;

    bool directlyDependsOn(const std::set<const DependencySource*> &deps2chk) const;
    bool indirectlyDependsOn(const std::set<const DependencySource*> &deps2chk) const;
    void replaceAllDependencies(const TreeCloneMap& tcm);


    class DepListInserter
        : public boost::static_visitor<void>
    {
        DependencyList& dl_;
        const std::string& label_;

    public:
        DepListInserter(DependencyList& dl, const std::string& label);

        void operator()(const DependencySource& s) const;

        template<class T>
        void operator()(std::shared_ptr<const T> t) const
        {
            if (auto ds=std::dynamic_pointer_cast<const DependencySource>(t))
            {
                (*this)(*ds);
            }
        }

        template<class T>
        void operator()(std::shared_ptr<T> t) const
        {
            if (auto ds=std::dynamic_pointer_cast<DependencySource>(t))
            {
                (*this)(*ds);
            }
        }

        // dispatch functions
        template<typename... Args>
        void operator()(const boost::variant<Args...>& t) const
        {

            t.apply_visitor(*this);
        }

        template<class X, class Y>
        void operator()(const std::pair<X,Y>& p) const
        {
            (*this)(p.first);
            (*this)(p.second);
        }

        template<class X>
        void operator()(const std::vector<X>& v) const
        {
            for (auto x: boost::adaptors::index(v))
            {
                DepListInserter(dl_, label_+"["+toString(x.index())+"]")
                (x.value());
            }
        }

        template<class X, class K=std::string>
        void operator()(const std::map<K, X>& v) const
        {
            std::for_each(
                v.begin(), v.end(),
                [this](const typename std::map<K, X>::value_type& v)
                {
                    DepListInserter(dl_, label_+"."+v.first)(v.second);
                }
                );
        }

        template<class C, class T, class L, class F>
        void operator()(const boost::spirit::qi::symbols<C, T, L, F>& v) const
        {
            v.for_each(
                [this](const std::string& name, const T& v)
                {
                    DepListInserter(dl_, label_+"."+name)(v);
                }
                );
        }

    };



    virtual void printDependencies( DOT& dot ) const;

    virtual std::shared_ptr<DependencySource>
    shallowClone(TreeCloneMap& tcm) const =0;

    std::unique_ptr<TreeCloneMap> createTCM(
        const std::set<const DependencySource*>& deps = {} ) const;

    template<class T=DependencySource>
    std::shared_ptr<T> deepClone(
        const std::set<const DependencySource*>& constrainCloningToDepOn = {} ) const
    {
        auto tcm=createTCM(constrainCloningToDepOn);

        auto sc=shallowClone(*tcm);
        sc->replaceAllDependencies(*tcm);

        auto tp=std::dynamic_pointer_cast<T>(sc);
        insight::assertion(
            bool(tp), "shallow clone return unexpected type");
        return tp;
    }
};


} // namespace cad
} // namespace insight

#endif // DEPENDENCYSOURCE_H
