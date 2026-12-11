#include "resultsetcomparison.h"

#include "base/hierarchicalelement.h"

#include <algorithm>
#include <set>

#include "boost/filesystem.hpp"

namespace insight {


bool ComparisonNode::presentIn(size_t i) const
{
    return (i<elements.size()) && (elements[i]!=nullptr);
}


size_t ComparisonNode::nPresent() const
{
    return std::count_if(
        elements.begin(), elements.end(),
        [](const hierarchicalData::Element* e) { return e!=nullptr; } );
}


const hierarchicalData::Element* ComparisonNode::firstPresent() const
{
    for (const auto* e: elements)
        if (e) return e;
    return nullptr;
}


int ComparisonNode::indexInParent() const
{
    if (!parent) return 0;
    for (size_t i=0; i<parent->children.size(); ++i)
        if (parent->children[i].get()==this) return int(i);
    return -1;
}




namespace {


struct NamedChild
{
    std::string name;
    const hierarchicalData::Element* element;
};


std::vector<NamedChild> orderedChildren(const hierarchicalData::Element& e)
{
    std::vector<NamedChild> cl;
    int n=e.nChildren();
    for (int i=0; i<n; ++i)
    {
        cl.push_back({ e.childElementName(i), &e.childElement(i) });
    }
    std::stable_sort(
        cl.begin(), cl.end(),
        [](const NamedChild& a, const NamedChild& b)
        {
            return a.element->order() < b.element->order();
        } );
    return cl;
}


void mergeChildren(ComparisonNode& node)
{
    const size_t nSets=node.elements.size();

    for (size_t k=0; k<nSets; ++k)
    {
        const auto* e = node.elements[k];
        if (!e) continue;

        auto cl = orderedChildren(*e);
        std::set<std::string> namesInSet;
        for (const auto& c: cl) namesInSet.insert(c.name);

        int lastPos=-1;
        for (const auto& c: cl)
        {
            auto i = std::find_if(
                node.children.begin(), node.children.end(),
                [&](const std::unique_ptr<ComparisonNode>& n) { return n->name==c.name; } );

            if (i!=node.children.end())
            {
                (*i)->elements[k]=c.element;
                lastPos=std::max<int>(lastPos, int(i-node.children.begin()));
            }
            else
            {
                auto nn=std::make_unique<ComparisonNode>();
                nn->name=c.name;
                nn->path= node.path.empty() ? c.name : (node.path+"/"+c.name);
                nn->elements.resize(nSets, nullptr);
                nn->elements[k]=c.element;
                nn->parent=&node;
                // insert after the last matched sibling, but behind
                // following siblings which do not exist in this set at all
                ++lastPos;
                while ( lastPos<int(node.children.size())
                       && !namesInSet.count(node.children[lastPos]->name) )
                    ++lastPos;
                node.children.insert(node.children.begin()+lastPos, std::move(nn));
            }
        }
    }

    for (auto& c: node.children)
    {
        mergeChildren(*c);
    }
}


}




std::unique_ptr<ComparisonNode> buildComparisonTree(
    const std::vector<const hierarchicalData::Element*>& roots )
{
    auto root = std::make_unique<ComparisonNode>();
    root->elements=roots;
    mergeChildren(*root);
    return root;
}




std::vector<std::string> distinguishingLabels(
    const std::vector<std::string>& filePaths )
{
    namespace fs=boost::filesystem;

    std::vector<std::vector<std::string> > comps; // reversed path components, stem first
    for (const auto& fp: filePaths)
    {
        fs::path p(fp);
        std::vector<std::string> c{ p.stem().string() };
        for (auto pp=p.parent_path(); !pp.empty() && pp.filename()!=pp; pp=pp.parent_path())
        {
            c.push_back(pp.filename().string());
        }
        comps.push_back(c);
    }

    auto makeLabel = [&](size_t i, size_t depth)
    {
        const auto& c=comps[i];
        std::string l=c[0];
        for (size_t j=1; j<=depth && j<c.size(); ++j)
            l=c[j]+"/"+l;
        return l;
    };

    std::vector<size_t> depth(filePaths.size(), 0);
    for (int iter=0; iter<64; ++iter)
    {
        std::vector<bool> conflict(filePaths.size(), false);
        for (size_t i=0; i<filePaths.size(); ++i)
            for (size_t j=i+1; j<filePaths.size(); ++j)
                if (makeLabel(i, depth[i])==makeLabel(j, depth[j]))
                    conflict[i]=conflict[j]=true;

        bool changed=false;
        for (size_t i=0; i<filePaths.size(); ++i)
        {
            if (conflict[i] && depth[i]+1<comps[i].size())
            {
                ++depth[i];
                changed=true;
            }
        }
        if (!changed) break;
    }

    std::vector<std::string> labels;
    std::set<std::string> used;
    for (size_t i=0; i<filePaths.size(); ++i)
    {
        auto l=makeLabel(i, depth[i]);
        // identical paths given twice: number them
        auto ul=l;
        for (int k=2; used.count(ul); ++k) ul=l+" ("+std::to_string(k)+")";
        used.insert(ul);
        labels.push_back(ul);
    }
    return labels;
}


} // namespace insight
