#ifndef INSIGHT_SUPPLEMENTEDQUANTITY_H
#define INSIGHT_SUPPLEMENTEDQUANTITY_H

#include "toolkit_export.h"

#include <memory>
#include <string>
#include <functional>
#include <type_traits>
#include <utility>
#include <sstream>

#include "boost/optional.hpp"
#include "boost/thread.hpp"

#include "base/exception.h"
#include "base/actionprogress.h"

namespace insight {




/**
 * @brief describeException
 * @return
 * a one-line message of the exception stored in ex
 */
std::string describeException(std::exception_ptr ex);




/**
 * @brief The SupplementedQuantityError class
 * is thrown on access to a deferred quantity, whose computation failed.
 * Refers to the quantity, in which the error originally occurred
 * (might be different from the accessed quantity, if the accessed quantity
 * depends on a failed one).
 */
class TOOLKIT_EXPORT SupplementedQuantityError
    : public Exception
{
    std::string quantity_, rootQuantity_, rootMessage_;
    std::exception_ptr rootCause_;

public:
    SupplementedQuantityError(
        const std::string& quantity,
        std::exception_ptr cause );

    /// name of the quantity which was accessed
    const std::string& quantity() const;
    /// name of the quantity, in which the error occurred originally
    const std::string& rootQuantity() const;
    /// error message of the original error
    const std::string& rootMessage() const;
    /// the original exception
    std::exception_ptr rootCause() const;
    /// true, if the error occurred not in the computation of this quantity but in a dependency
    bool isDependencyFailure() const;
};




/**
 * @brief The SupplementedQuantityBase class
 * is the type-independent part of a deferred computation in a supplementedInputData object.
 *
 * The computation is executed at most once, either
 * - by a worker thread, which was launched to compute all quantities in parallel, or
 * - on demand, in the thread which first accesses the value.
 * Concurrent accesses during computation wait for the result.
 * An exception during computation is stored and rethrown on every access.
 */
class TOOLKIT_EXPORT SupplementedQuantityBase
{
public:
    enum Status { Pending, Running, Done, Failed };

    /**
     * creates a progress object for the computation of the named quantity.
     * Provided by the owning supplementedInputData.
     */
    typedef std::function<ActionProgressPtr(const std::string&)> ProgressSource;

    /**
     * receives the warnings, which are issued during the computation of the named quantity.
     * Provided by the owning supplementedInputData.
     */
    typedef std::function<void(const std::string& quantity, const std::string& message)> IssueSink;

private:
    std::string name_;
    ProgressSource progressSource_;
    IssueSink issueSink_;

    mutable boost::mutex mtx_;
    mutable boost::condition_variable cv_;
    Status status_;
    boost::thread::id runningIn_;
    std::exception_ptr error_;

    /**
     * claims the computation for the calling thread.
     * Returns false, if computation was already started.
     */
    bool claim();

    void execute();

protected:
    virtual void compute(ActionProgress& ap) =0;

    /**
     * throws a SupplementedQuantityError, if failed
     */
    void ensureComputed() const;

public:
    SupplementedQuantityBase(
        const std::string& name,
        ProgressSource progressSource,
        IssueSink issueSink = IssueSink() );

    virtual ~SupplementedQuantityBase();

    const std::string& name() const;
    Status status() const;

    /**
     * @brief error
     * @return
     * the stored exception, if failed. Null otherwise.
     */
    std::exception_ptr error() const;

    /**
     * @brief tryRun
     * computes the quantity in the calling thread, if not done or running yet.
     * Never throws (except boost::thread_interrupted).
     * @return
     * true, if the computation was executed by this call
     */
    bool tryRun();

    /**
     * @brief wait
     * blocks until computation has finished (successful or not).
     * Computes in the calling thread, if not started yet. Never throws
     * (except boost::thread_interrupted).
     */
    void wait() const;
};


typedef std::shared_ptr<SupplementedQuantityBase> SupplementedQuantityBasePtr;




template<class T>
class SupplementedQuantity
    : public SupplementedQuantityBase
{
public:
    /**
     * for derived quantities (see supplementedApply):
     * returns true, if all operands have finished (successfully or not),
     * i.e. if the quantity can be evaluated without waiting.
     */
    typedef std::function<bool()> ReadyProbe;

private:
    std::function<T(ActionProgress&)> function_;
    boost::optional<T> value_;
    ReadyProbe readyProbe_;

protected:
    void compute(ActionProgress& ap) override
    {
        value_ = function_(ap);
        function_ = nullptr; // release captures
    }

public:
    SupplementedQuantity(
        const std::string& name,
        ProgressSource progressSource,
        IssueSink issueSink,
        std::function<T(ActionProgress&)> function,
        ReadyProbe readyProbe = ReadyProbe() )
        : SupplementedQuantityBase(name, progressSource, issueSink),
        function_(function),
        readyProbe_(readyProbe)
    {}

    /**
     * evaluates a derived quantity, if it is still pending
     * and all its operands are finished. Does not wait.
     */
    void evaluateIfReady() const
    {
        if (readyProbe_ && status()==Pending && readyProbe_())
            const_cast<SupplementedQuantity*>(this)->tryRun();
    }

    const T& get() const
    {
        ensureComputed();
        return *value_;
    }
};




/**
 * dereferencing behaviour of Supplemented<T>:
 * the value itself for plain types, the pointee for smart pointers.
 * Thus, existing code like "*sp().blocking" or "sp().feature_->..."
 * keeps its meaning, when a shared_ptr member is converted into a Supplemented one.
 */
template<class T>
struct SupplementedDereference
{
    typedef const T& reference;
    typedef const T* pointer;
    static reference deref(const T& v) { return v; }
    static pointer arrow(const T& v) { return &v; }
};

template<class E>
struct SupplementedDereference<std::shared_ptr<E> >
{
    typedef E& reference;
    typedef E* pointer;
    static reference deref(const std::shared_ptr<E>& v)
    {
        if (!v) throw insight::Exception("dereferencing null supplemented quantity");
        return *v;
    }
    static pointer arrow(const std::shared_ptr<E>& v) { return v.get(); }
};




/**
 * tag type for constructing a Supplemented<> with an immediately known value
 * (see Supplemented(SupplementedImmediate, const T&) and immediateValue())
 */
struct SupplementedImmediate {};




/**
 * @brief The Supplemented class
 * is a handle to a deferred quantity of type T.
 * It is intended to be used as a member of supplementedInputData classes
 * in place of plain-typed members.
 * Values are assigned in the constructor of the supplementedInputData by
 *
 *   myQuantity_ = deferred("myQuantity", [this]() { ...; return value; } );
 *
 * Other deferred computations may access the value. Then they wait for,
 * or trigger, the computation.
 *
 * Accessing a value, whose computation failed, throws a SupplementedQuantityError.
 *
 * Access:
 * - implicit conversion to const T& (e.g. arithmetic: 2.*sp().L_)
 * - get(): const T&
 * - operator*, operator->: the value or, for shared_ptr, the pointee
 * - operator() is forwarded (e.g. element access sp().L_(0) for matrices)
 * - begin()/end() for containers (range-based for loops)
 *
 * Combination without deferred(...) boilerplate:
 * - arithmetic operators (+ - * / and unary -) between Supplemented<> of
 *   arithmetic type and/or plain arithmetic values (or values converting
 *   implicitly to arithmetic types, like parameters) return a lazy Supplemented<>:
 *
 *     L2_ = 2.*L_ + dx_;   // nothing is computed here
 *
 *   Caution: an expression not matching these operators is evaluated eagerly
 *   through the implicit conversion to const T& (blocks until the operands are computed).
 *   Assigning such a result to a Supplemented<> of arithmetic type triggers a
 *   deprecation warning. Intended immediate values are assigned by
 *
 *     q_.setImmediate(v);   or   q_ <<= v;   or   q_ = immediateValue(v);
 *
 * - supplementedApply(name, f, a, b, ...) does the same for arbitrary functions/types.
 *
 * Such derived quantities are not registered in the supplementedInputData
 * (not computed by launchAll, not part of complete()/errors(), no progress display).
 * They are evaluated on first access, or, without waiting, as soon as their
 * status is queried and all operands are finished. Errors of operands
 * propagate as dependency failures (SupplementedQuantityError::rootQuantity()).
 */
template<class T>
class Supplemented
{
    std::shared_ptr<const SupplementedQuantity<T> > quantity_;
    std::shared_ptr<const T> value_; // for directly assigned values

public:
    typedef T value_type;

    Supplemented() = default;

    /**
     * a quantity with an immediately known value.
     * This is the intended way to assign a plain value, see also immediateValue().
     */
    Supplemented(SupplementedImmediate, const T& value)
        : value_(std::make_shared<T>(value))
    {}

    /**
     * implicit conversion of a plain arithmetic value.
     * Deprecated, because it is mostly reached unintentionally: if an expression
     * like "q_ = a_ * someWrapper;" does not match the lazy operators,
     * the Supplemented<> operands are converted into plain values, which blocks
     * until they are computed, and the result is assigned through this constructor.
     * Use immediateValue(v) for intentional immediate values.
     */
    template<class U=T, std::enable_if_t<std::is_arithmetic<U>::value, int> = 0>
    [[deprecated("implicit immediate value for Supplemented<> of arithmetic type: "
                 "the right hand side was evaluated eagerly. "
                 "If intended, use q.setImmediate(v), q <<= v or q = immediateValue(v). "
                 "Otherwise make the expression lazy.")]]
    Supplemented(const T& value)
        : Supplemented(SupplementedImmediate(), value)
    {}

    /**
     * a quantity with an immediately known value (non-arithmetic types)
     */
    template<class U=T, std::enable_if_t<!std::is_arithmetic<U>::value, int> = 0>
    Supplemented(const T& value)
        : Supplemented(SupplementedImmediate(), value)
    {}

    Supplemented(std::shared_ptr<const SupplementedQuantity<T> > q)
        : quantity_(q)
    {}

    /**
     * @brief setImmediate
     * assign an immediately known value (intended immediate evaluation,
     * no deprecation warning). Replaces a previously assigned deferred quantity.
     */
    Supplemented& setImmediate(const T& value)
    {
        value_=std::make_shared<T>(value);
        quantity_.reset();
        return *this;
    }

    /**
     * short form of setImmediate(value):
     *
     *   q_ <<= 3.;
     */
    Supplemented& operator<<=(const T& value)
    {
        return setImmediate(value);
    }

    bool isDefined() const
    {
        return bool(quantity_) || bool(value_);
    }

    /**
     * true, if the value was assigned directly (not computed)
     */
    bool hasImmediateValue() const
    {
        return bool(value_);
    }

    /**
     * @brief name
     * @return
     * the name of the deferred quantity, the value of a directly assigned
     * arithmetic value or "value"/"undefined".
     */
    std::string name() const
    {
        if (quantity_) return quantity_->name();
        if (value_)
        {
            if constexpr (std::is_arithmetic<T>::value)
            {
                std::ostringstream os;
                os<<*value_;
                return os.str();
            }
            else
                return "value";
        }
        return "undefined";
    }

    /**
     * @brief ok
     * computes, if needed, but never throws (except boost::thread_interrupted)
     * @return
     * true, if a value is available.
     */
    bool ok() const
    {
        if (value_) return true;
        if (!quantity_) return false;
        quantity_->wait();
        return quantity_->status()==SupplementedQuantityBase::Done;
    }

    /**
     * @brief status
     * non-blocking
     */
    SupplementedQuantityBase::Status status() const
    {
        if (value_) return SupplementedQuantityBase::Done;
        if (!quantity_) return SupplementedQuantityBase::Failed;
        quantity_->evaluateIfReady();
        return quantity_->status();
    }

    /**
     * @brief error
     * non-blocking
     * @return
     * the error, if the computation failed. Null otherwise.
     */
    std::exception_ptr error() const
    {
        if (quantity_)
        {
            quantity_->evaluateIfReady();
            return quantity_->error();
        }
        if (!value_)
            return std::make_exception_ptr(
                insight::Exception("undefined supplemented quantity") );
        return nullptr;
    }

    const T& get() const
    {
        if (value_) return *value_;
        if (!quantity_)
            throw insight::Exception("access to undefined supplemented quantity");
        return quantity_->get();
    }

    typename SupplementedDereference<T>::reference operator*() const
    { return SupplementedDereference<T>::deref(get()); }

    typename SupplementedDereference<T>::pointer operator->() const
    { return SupplementedDereference<T>::arrow(get()); }

    operator const T&() const { return get(); }

    // forward call operator, e.g. element access of matrices: sp().L_(0)
    template<class... Args>
    auto operator()(Args&&... args) const
        -> decltype(std::declval<const T&>()(std::forward<Args>(args)...))
    { return get()(std::forward<Args>(args)...); }

    // allow range-based for loops over containers
    template<class TT=T> auto begin() const -> decltype(std::declval<const TT&>().begin())
    { return get().begin(); }
    template<class TT=T> auto end() const -> decltype(std::declval<const TT&>().end())
    { return get().end(); }
};




template<class T>
struct isSupplemented : std::false_type {};

template<class T>
struct isSupplemented<Supplemented<T> > : std::true_type {};




/**
 * @brief immediateValue
 * @return
 * a Supplemented<> with the immediately known value v
 */
template<class T>
Supplemented<std::decay_t<T> > immediateValue(T&& v)
{
    return Supplemented<std::decay_t<T> >(SupplementedImmediate(), std::forward<T>(v));
}




/**
 * @brief supplementedApply
 * creates a derived quantity f(args...), which is evaluated lazily.
 * If all arguments are already available, f is evaluated immediately
 * and a directly assigned value is returned.
 * f has to be cheap and must not access other supplemented quantities
 * than the arguments, since the evaluation may happen in status().
 * @param name
 * name of the derived quantity (appears in error messages)
 */
template<class F, class... A>
auto supplementedApply(const std::string& name, F f, const Supplemented<A>&... args)
    -> Supplemented<std::decay_t<std::invoke_result_t<F, const A&...> > >
{
    typedef std::decay_t<std::invoke_result_t<F, const A&...> > R;

    bool allDone = ( ... && (args.status()==SupplementedQuantityBase::Done) );
    if (allDone)
    {
        try
        {
            return Supplemented<R>( SupplementedImmediate(), R(f(args.get()...)) );
        }
        catch (const std::exception&)
        {
            // keep the error for access to the result (below)
        }
    }

    auto q = std::make_shared<SupplementedQuantity<R> >(
        name,
        SupplementedQuantityBase::ProgressSource(),
        SupplementedQuantityBase::IssueSink(),
        std::function<R(ActionProgress&)>(
            [f, args...](ActionProgress&) -> R { return R(f(args.get()...)); } ),
        [args...]() -> bool
        {
            return ( ... && [](SupplementedQuantityBase::Status s)
                     { return s==SupplementedQuantityBase::Done
                              || s==SupplementedQuantityBase::Failed; }
                     (args.status()) );
        } );
    return Supplemented<R>(std::shared_ptr<const SupplementedQuantity<R> >(q));
}




namespace detail {

template<class A, class B>
using enableIfArithmetic = std::enable_if_t<
    std::is_arithmetic<A>::value && std::is_arithmetic<B>::value >;

/**
 * arithmetic type, which a plain (non-Supplemented) operand of type B
 * represents: B itself, if arithmetic, or the type it converts to,
 * e.g. double for PrimitiveStaticValueWrap<double>.
 * Determined by unary plus, which applies the implicit conversion.
 */
template<class B, class = void>
struct PlainArithmetic {};

template<class B>
struct PlainArithmetic<B, std::void_t<decltype(+std::declval<const B&>())> >
{
    typedef std::decay_t<decltype(+std::declval<const B&>())> type;
};

template<class B, class = void>
struct isPlainArithmetic : std::false_type {};

template<class B>
struct isPlainArithmetic<B, std::void_t<typename PlainArithmetic<B>::type> >
    : std::integral_constant<bool,
        !isSupplemented<std::decay_t<B> >::value
        && std::is_arithmetic<typename PlainArithmetic<B>::type>::value >
{};

template<class A, class B>
using enableIfArithmeticAndPlain = std::enable_if_t<
    std::is_arithmetic<A>::value && isPlainArithmetic<B>::value >;

template<class B>
using PlainArithmeticType = typename PlainArithmetic<B>::type;

}


/**
 * The plain operand may be an arithmetic value or anything, which converts
 * implicitly into one (e.g. a parameter value PrimitiveStaticValueWrap<double>).
 */
#define INSIGHT_SUPPLEMENTED_BINARY_OPERATOR(OP, FUNCTOR) \
template<class A, class B, class = detail::enableIfArithmetic<A,B> > \
auto operator OP(const Supplemented<A>& a, const Supplemented<B>& b) \
{ return supplementedApply("("+a.name()+#OP+b.name()+")", FUNCTOR(), a, b); } \
\
template<class A, class B, class = detail::enableIfArithmeticAndPlain<A,B> > \
auto operator OP(const Supplemented<A>& a, const B& b) \
{ \
    typedef detail::PlainArithmeticType<B> PB; \
    return a OP Supplemented<PB>(SupplementedImmediate(), PB(+b)); \
} \
\
template<class A, class B, class = detail::enableIfArithmeticAndPlain<B,A> > \
auto operator OP(const A& a, const Supplemented<B>& b) \
{ \
    typedef detail::PlainArithmeticType<A> PA; \
    return Supplemented<PA>(SupplementedImmediate(), PA(+a)) OP b; \
}

INSIGHT_SUPPLEMENTED_BINARY_OPERATOR(+, std::plus<>)
INSIGHT_SUPPLEMENTED_BINARY_OPERATOR(-, std::minus<>)
INSIGHT_SUPPLEMENTED_BINARY_OPERATOR(*, std::multiplies<>)
INSIGHT_SUPPLEMENTED_BINARY_OPERATOR(/, std::divides<>)

#undef INSIGHT_SUPPLEMENTED_BINARY_OPERATOR


template<class A, class = std::enable_if_t<std::is_arithmetic<A>::value> >
auto operator-(const Supplemented<A>& a)
{
    return supplementedApply("(-"+a.name()+")", std::negate<>(), a);
}




} // namespace insight

#endif // INSIGHT_SUPPLEMENTEDQUANTITY_H
