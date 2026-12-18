#ifndef PARAMETERSETINPUT_H
#define PARAMETERSETINPUT_H


#include "base/parametersbase.h"
#include "base/cppextensions.h"

namespace insight {


/**
 * @brief The ParameterSetInput class
 * A ParameterSetInput object stores a Parameters object
 * optionally along with a reference to its source.
 */
struct ParameterSetInput
{
private:
    /**
     * @brief ps_
     * optional source of the Parameters object
     */
    std::observer_ptr<const ParameterSet> ps_;

    /**
     * @brief p_
     * storage of the Parameters object
     */
    std::unique_ptr<insight::ParametersBase> p_;

    /**
     * @brief ownedPs_
     * optional ownership of the source parameter set
     * (if it was created by forward with a modification function).
     * ps_ points to it then.
     */
    std::shared_ptr<const ParameterSet> ownedPs_;

    /**
     * issue a warning for each parameter, which differs between
     * the original and the modified parameter set and which is not hidden
     */
    static void warnAboutModifiedPresentedParameters(
        const ParameterSet& original,
        const ParameterSet& modified );

public:

    ParameterSetInput();
    ParameterSetInput(ParameterSetInput&& o);
    ParameterSetInput(const ParameterSet& subs);
    ParameterSetInput(const ParameterSet* ps, std::unique_ptr<insight::ParametersBase>&& p );
    // takes (shared) ownership of the parameter set
    ParameterSetInput(std::shared_ptr<const ParameterSet> ps, std::unique_ptr<insight::ParametersBase>&& p );

    // store a copy of given parameters without source parameter set
    ParameterSetInput( const insight::ParametersBase& p );

    template<class P>
    // std::unique_ptr<insight::ParametersBase>
    std::unique_ptr<insight::ParametersBase>
    create()
    {
        if (p_)
            return std::move(p_);
        else
            return std::make_unique<P>(parameterSet());
    }

    template<class P>
    // std::unique_ptr<insight::ParametersBase>
    ParameterSetInput
    forward()
    {
        ParameterSetInput r(
            ps_.valid()?ps_.get():static_cast<const ParameterSet*>(nullptr),
            create<P>() );
        r.ownedPs_ = ownedPs_;
        return r;
    }

    /**
     * @brief forward
     * like forward(), but modifies the parameters on their way down the
     * object hierarchy. Intended for parameters, which were removed from
     * the user input in a derived parameter set by "path = delete" in PDL
     * (hidden parameters), but whose value is required by the base class.
     * Use it in the initializer list of a derived class (e.g. a derived
     * supplementedInputData), before the base class constructor reads the parameters:
     *
     *   Derived::supplementedInputData::supplementedInputData(
     *       ParameterSetInput ip, const boost::filesystem::path& workDir, ActionProgress& ap )
     *   : supplementedInputDataDerived<Parameters, Base::supplementedInputData>(
     *       ip.forward<Parameters>(
     *         [](Parameters& p) { p.mesh.nlayer = 2*p.mesh.lmsurf; } ),
     *       workDir, ap )
     *   {}
     *
     * If the source parameter set is available, a copy of it is created and
     * updated with the modified parameters, so that both stay consistent.
     * The returned object owns this copy. A warning is issued for each
     * modified parameter, which is not hidden.
     * @param modify
     * function or callable object void(P&)
     */
    template<class P, class F>
    ParameterSetInput
    forward(F&& modify)
    {
        auto p = create<P>();
        modify(dynamic_cast<P&>(*p));

        if (hasParameterSet())
        {
            std::shared_ptr<ParameterSet> ps = parameterSetCopy();
            p->set(*ps);
            warnAboutModifiedPresentedParameters(parameterSet(), *ps);
            return ParameterSetInput(
                std::shared_ptr<const ParameterSet>(ps), std::move(p) );
        }
        else
        {
            return ParameterSetInput(
                static_cast<const ParameterSet*>(nullptr), std::move(p) );
        }
    }

    // void operator=(ParameterSetInput& other);
    ParameterSetInput& operator=(ParameterSetInput&& o);

    bool hasParameters() const;
    const ParametersBase& parameters() const;

    template<class P>
    const P& pAs() const
    {
        return dynamic_cast<const P&>(*p_);
    }

    /**
     * @brief tweakParameters
     * returns a writable reference to the parameters.
     * Invalidates the parameter set pointer, since it is out of sync after modification
     * @return
     * a reference to the parameters
     */
    ParametersBase& tweakParameters();

    std::unique_ptr<insight::ParametersBase> moveParameters();

    bool hasParameterSet() const;
    const ParameterSet& parameterSet() const;

    /**
     * @brief sharedParameterSet
     * @return
     * the owned parameter set, if any (null otherwise)
     */
    std::shared_ptr<const ParameterSet> sharedParameterSet() const;
    std::unique_ptr<ParameterSet> parameterSetCopy() const;

    ParameterSetInput clone() const;

private:
    ParameterSetInput( const ParameterSetInput& o ) = delete;
    ParameterSetInput& operator=( const ParameterSetInput& o ) = delete;
};



} // namespace insight

#endif // PARAMETERSETINPUT_H
