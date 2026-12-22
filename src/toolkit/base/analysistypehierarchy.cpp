#include "analysistypehierarchy.h"

namespace insight {


AnalysisTypeHierarchy::AnalysisTypeHierarchy()
{}




AnalysisTypeHierarchy &AnalysisTypeHierarchy::global()
{
    static AnalysisTypeHierarchy theHierarchy;
    return theHierarchy;
}




void AnalysisTypeHierarchy::registerType(
    const std::string &typeName,
    const std::type_info &pointerType,
    Thrower thrower,
    Catcher catcher )
{
    pointerTypes_[typeName]=&pointerType;
    throwers_[typeName]=thrower;
    catchers_[typeName]=catcher;
}




bool AnalysisTypeHierarchy::isRegistered(const std::string &typeName) const
{
    return throwers_.count(typeName)>0;
}




bool AnalysisTypeHierarchy::isDerivedFrom(
    const std::string &analysisName,
    const std::string &baseTypeName ) const
{
    if (analysisName==baseTypeName)
        return true;

#ifdef __GLIBCXX__
    // same check as done by the unwinder for "catch (Base*)"
    // when "Derived*" was thrown, but without throwing
    auto d = pointerTypes_.find(analysisName);
    auto b = pointerTypes_.find(baseTypeName);
    if ( d==pointerTypes_.end() || b==pointerTypes_.end() )
        return false;

    void *obj = nullptr;
    return b->second->__do_catch(d->second, &obj, 1);
#else
    auto t = throwers_.find(analysisName);
    auto c = catchers_.find(baseTypeName);
    if ( t==throwers_.end() || c==catchers_.end() )
        return false;

    return c->second(t->second);
#endif
}


} // namespace insight
