#ifndef QTBOOSTTYPETRAITS_H
#define QTBOOSTTYPETRAITS_H

/**
 * Qt6 instantiates operator== and operator< of all types, which are
 * registered as meta types (Q_DECLARE_METATYPE, signal/slot arguments),
 * if QTypeTraits::has_operator_equal / has_operator_less_than report them.
 * boost::optional and boost::variant declare these operators unconditionally,
 * so that the check succeeds even if the contained types are not comparable.
 * Forward the check to the contained types, like Qt does for std::optional
 * and std::variant.
 */

#include <QtCore/qttypetraits.h>

#include <type_traits>

#include "boost/optional.hpp"
#include "boost/variant.hpp"

namespace QTypeTraits
{

template<class T>
struct has_operator_equal<boost::optional<T> >
    : has_operator_equal<std::remove_cv_t<std::remove_reference_t<T> > > {};

template<class T>
struct has_operator_less_than<boost::optional<T> >
    : has_operator_less_than<std::remove_cv_t<std::remove_reference_t<T> > > {};

template<class ...T>
struct has_operator_equal<boost::variant<T...> >
    : std::conjunction<has_operator_equal<T>...> {};

template<class ...T>
struct has_operator_less_than<boost::variant<T...> >
    : std::conjunction<has_operator_less_than<T>...> {};

}

#endif // QTBOOSTTYPETRAITS_H
