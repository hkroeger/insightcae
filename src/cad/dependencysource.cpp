
#include "dependencysource.h"
#include "treeclonemap.h"
#include "dependencyreplacement.h"
#include <algorithm>
#include <string>
#include <functional>
#include <sstream>
#include <vector>

namespace insight {
namespace cad {



DOT::DOT(std::ostream& os, const std::string& graphAttributes)
    : std::reference_wrapper<std::ostream>(os)
{
    this->get() << "digraph theGraph {" << std::endl;
    if (!graphAttributes.empty())
        this->get() << graphAttributes << std::endl;
}

DOT::~DOT()
{
    this->get() << "}" << std::endl;
}

bool DOT::needsOutput(const void* obj)
{
    return alreadyProcessed_.insert(obj).second;
}

std::string DOT::id(const void* obj)
{
    std::ostringstream os;
    os << "x" << obj;
    return os.str();
}

std::string DOT::escape(const std::string& s)
{
    std::string r;
    r.reserve(s.size());
    for (char c: s)
    {
        switch (c)
        {
        case '"': r+="\\\""; break;
        case '\\': r+="\\\\"; break;
        case '\n': r+="\\n"; break;
        case '\r': break;
        default: r+=c;
        }
    }
    return r;
}

void DOT::node(
    const std::string& id,
    const std::string& label,
    const std::string& attributes )
{
    this->get() << id << "[label=\""<<escape(label)<<"\"";
    if (!attributes.empty()) this->get() << ";" << attributes;
    this->get() << "];\n";
}

void DOT::edge(
    const std::string& from,
    const std::string& to,
    const std::string& label,
    const std::string& attributes )
{
    this->get() << from << " -> " << to;
    std::vector<std::string> a;
    if (!label.empty()) a.push_back("label=\""+escape(label)+"\"");
    if (!attributes.empty()) a.push_back(attributes);
    if (!a.empty())
    {
        this->get() << "[";
        for (size_t i=0; i<a.size(); ++i)
            this->get() << (i>0?";":"") << a[i];
        this->get() << "]";
    }
    this->get() << ";\n";
}




defineType(DependencySource);

std::string DependencySource::label() const
{
    return std::string();
}


DependencySource::~DependencySource()
{}


DependencySource::DependencyList DependencySource::dependencies() const
{
    DependencyList dl;
    addDependencies(dl);
    return dl;
}

bool DependencySource::directlyDependsOn(const std::set<const DependencySource*> &deps2chk) const
{
    auto deps = dependencies();

    return std::any_of(
        deps2chk.begin(), deps2chk.end(),
        [&deps](const DependencySource* ds2chk)
        { return deps.count(ds2chk)>0; });
}

bool DependencySource::indirectlyDependsOn(const std::set<const DependencySource*> &deps2chk) const
{
    if (directlyDependsOn(deps2chk))
        return true;

    auto deps = dependencies();

    return std::any_of(
        deps.begin(), deps.end(),
        [&deps2chk](const decltype(deps)::value_type& dep)
        {
            return
                (dep.first!=nullptr)
              && dep.first->indirectlyDependsOn(deps2chk);
        });
}


void DependencySource::replaceAllDependencies(const TreeCloneMap &tcm)
{
    for (auto& dep: tcm)
    {
        DependencyReplacement dr(dep.first, dep.second);
        this->replaceDependency(dr);
    }
}



DependencySource::DepListInserter::DepListInserter(
    DependencyList &dl, const std::string &label)
    : dl_(dl), label_(label)
{}

void DependencySource::DepListInserter::operator()(const DependencySource& s) const
{
    dl_.emplace(&s, label_);
}

// void DependencySource::printDependency(
//     DOT& dot, const std::string& label, const DependencySource& s) const
// {
//     dot.get() << "x"<<this << " -> " << "x"<<&s << "[label=\""<<label<<"\"];" << std::endl;
//     if (dot.needsOutput(&s)) s.printDependencies(dot);
// }




void DependencySource::printDependencies( DOT& dot ) const
{
    auto lbl=label();
    if (!lbl.empty()) lbl+=" ";
    dot.node(DOT::id(this), lbl+"("+type()+")", "shape=box");

    auto deps=dependencies();
    for (auto& d: deps)
    {
        dot.edge(DOT::id(this), DOT::id(d.first), d.second);
        if (dot.needsOutput(d.first))
        {
            d.first->printDependencies(dot);
        }
    }
}


std::unique_ptr<TreeCloneMap>
DependencySource::createTCM(
    const std::set<const DependencySource*>& deps ) const
{
    auto tcm=std::make_unique<TreeCloneMap>();
    tcm->constrainCloning(deps);
    return tcm;
}


} // namespace cad
} // namespace insight
