#include "parametersetinput.h"
#include "base/parameter.h"
#include "base/parameterset.h"
#include "base/exception.h"
#include "base/warningdispatcher.h"

namespace insight {




ParameterSetInput::ParameterSetInput()
{}




ParameterSetInput::ParameterSetInput(ParameterSetInput &&o)
    : ps_(o.ps_), ownedPs_(o.ownedPs_)
{
    if (o.hasParameters())
    {
        p_=std::move(o.p_);
    }
}




ParameterSetInput::ParameterSetInput(const ParameterSet &ps)
    : ps_(&ps)
{}




ParameterSetInput::ParameterSetInput(
    const ParameterSet* ps,
    std::unique_ptr<insight::ParametersBase>&& p )

    : ps_(ps), p_(std::move(p))
{}




ParameterSetInput::ParameterSetInput(
    std::shared_ptr<const ParameterSet> ps,
    std::unique_ptr<insight::ParametersBase>&& p )

    : ps_(ps.get()), p_(std::move(p)), ownedPs_(ps)
{}




ParameterSetInput::ParameterSetInput(
    const insight::ParametersBase& p )
    : p_(p.clone())
{}




ParameterSetInput& ParameterSetInput::operator=(ParameterSetInput&& o)
{
    ps_=(o.ps_);
    ownedPs_=o.ownedPs_;

    if (o.hasParameters())
    {
        p_=o.moveParameters();
    }

    return *this;
}




bool ParameterSetInput::hasParameters() const
{
    return bool(p_);
}




const ParametersBase &ParameterSetInput::parameters() const
{
    insight::assertion(
        hasParameters(),
        "there have been no parameters stored" );

    return *p_;
}




ParametersBase &ParameterSetInput::tweakParameters()
{
    ps_ = std::observer_ptr<const ParameterSet>(nullptr);
    ownedPs_.reset();
    return *p_;
}




std::unique_ptr<ParametersBase> ParameterSetInput::moveParameters()
{
    insight::assertion(
        hasParameters(),
        "there have been no parameters stored" );

    return std::move(p_);
}




bool ParameterSetInput::hasParameterSet() const
{
    return bool(ps_);
}




const ParameterSet &ParameterSetInput::parameterSet() const
{
    insight::assertion(
        hasParameterSet(),
        "there has been no parameter set stored" );

    return *ps_;
}




std::unique_ptr<ParameterSet> ParameterSetInput::parameterSetCopy() const
{
    auto &ps = parameterSet();

    if (auto* rps=dynamic_cast<const ParameterSet*>(&ps))
        return rps->cloneAs<ParameterSet>();
    else
        return ParameterSet::create(ps.entries(), std::string());
}




std::shared_ptr<const ParameterSet> ParameterSetInput::sharedParameterSet() const
{
    return ownedPs_;
}




ParameterSetInput ParameterSetInput::clone() const
{
    ParameterSetInput r(
        ps_.valid() ? ps_.get() : nullptr,
        p_->clone() );
    r.ownedPs_ = ownedPs_;
    return r;
}




namespace {

void warnAboutModified(
    const hierarchicalData::Element& o,
    const hierarchicalData::Element& m )
{
    if (auto *mp = dynamic_cast<const Parameter*>(&m))
    {
        if (mp->isHidden()) return;
    }

    if (o.isEqual(m)) return;

    auto *os = dynamic_cast<const ParameterSet*>(&o);
    auto *ms = dynamic_cast<const ParameterSet*>(&m);
    if (os && ms && os->nChildren()==ms->nChildren())
    {
        for (int i=0; i<ms->nChildren(); ++i)
        {
            auto name = ms->childElementName(i);
            if (os->hasPath(name))
            {
                warnAboutModified(
                    os->get<hierarchicalData::Element>(name),
                    ms->childElement(i) );
            }
        }
    }
    else
    {
        insight::Warning(
            "parameter %s was modified programmatically, although it is presented to the user."
            " Only hidden parameters (removed by \"= delete\" in PDL) should be modified.",
            m.path().c_str() );
    }
}

}




void ParameterSetInput::warnAboutModifiedPresentedParameters(
    const ParameterSet& original,
    const ParameterSet& modified )
{
    warnAboutModified(original, modified);
}




} // namespace insight
