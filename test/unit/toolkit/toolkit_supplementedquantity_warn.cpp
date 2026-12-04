// Compiled with -Werror=deprecated-declarations.
// Each CASE_* define selects an assignment to a Supplemented<> of arithmetic
// type, whose right hand side is evaluated eagerly. It has to be reported
// (deprecation warning, here turned into an error).
// CASE_NONE contains the lazy/intended variants and has to compile.

#include "base/supplementedquantity.h"

#include <memory>
#include <algorithm>

using namespace insight;

namespace {

struct ParameterLike
{
    double value;
    operator const double&() const { return value; }
};

struct NotArithmetic
{
    double value;
};

double operator*(const NotArithmetic& a, double b) { return a.value*b; }

}

void use(const Supplemented<double>& a, const Supplemented<double>& b)
{
    ParameterLike n{2.};
    NotArithmetic na{2.};
    Supplemented<double> r;

#if defined(CASE_NONE)
    r = a * n;                      // lazy
    r = n * a + b;                  // lazy
    r = immediateValue(3.);         // intended immediate value
    r = immediateValue(double(a));  // explicit eager evaluation
    r.setImmediate(3.);             // intended immediate value
    r <<= 3.;                       // short form
    r <<= a * n;                    // eager evaluation, intended by syntax
    Supplemented<std::shared_ptr<int> > p;
    p = std::make_shared<int>(1);   // non-arithmetic: no warning
    (void)na;
#elif defined(CASE_PLAIN_VALUE)
    r = 3.;
#elif defined(CASE_EAGER_CONVERSION)
    r = na * a;                     // a converted to double, evaluated eagerly
#elif defined(CASE_EAGER_FUNCTION)
    r = std::max<double>(a, b);
#else
#error "no test case selected"
#endif
    (void)r;
}
