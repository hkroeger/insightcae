/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#ifndef INSIGHT_UNITALTERNATIVES_H
#define INSIGHT_UNITALTERNATIVES_H

#include <cmath>
#include <string>
#include <type_traits>
#include <vector>

#include "base/units.h"

#include <boost/units/systems/si/frequency.hpp>
#include <boost/units/systems/si/power.hpp>
#include <boost/units/systems/si/time.hpp>
#include <boost/units/systems/si/mass.hpp>
#include <boost/units/systems/si/velocity.hpp>
#include <boost/units/base_units/metric/minute.hpp>
#include <boost/units/base_units/metric/day.hpp>
#include <boost/units/base_units/metric/bar.hpp>
#include <boost/units/base_units/metric/liter.hpp>
#include <boost/units/base_units/metric/micron.hpp>
#include <boost/units/base_units/imperial/inch.hpp>
#include <boost/units/base_units/imperial/foot.hpp>
#include <boost/units/base_units/imperial/pound.hpp>

#ifdef WIN32
// <windows.h> (minwindef.h) defines "pascal" as a calling convention macro,
// which breaks boost::units::si::pascal below
#undef pascal
#endif

namespace insight {


/**
 * @brief An alternative unit for entering/displaying a dimensioned value.
 * A value given in this alternative unit is converted into the reference unit by
 * value_in_reference_unit = value_in_alternative * factor
 */
struct UnitAlternative
{
    std::string label;
    double factor;
};


namespace unitalternatives_detail {

template<class Unit>
class Collector
{
    std::vector<UnitAlternative> list_;

public:
    void addFactor(double f, const std::string& label)
    {
        for (const auto& e: list_)
        {
            if ( std::fabs(e.factor-f) <= 1e-12*std::fabs(f) )
                return; // same unit already present
        }
        list_.push_back({label, f});
    }

    // a unit (e.g. si::watt, si::kilo*si::watt)
    template<class U>
    void add(const U&, const std::string& label)
    {
        if constexpr (std::is_same<
                         typename U::dimension_type,
                         typename Unit::dimension_type >::value)
        {
            addFactor(
                boost::units::quantity<Unit, double>( 1.0*U() ).value(),
                label );
        }
    }

    // a quantity, which represents one unit (e.g. si::hp = 745.7 W)
    template<class U, class Y>
    void add(const boost::units::quantity<U, Y>& q, const std::string& label)
    {
        if constexpr (std::is_same<
                         typename U::dimension_type,
                         typename Unit::dimension_type >::value)
        {
            addFactor(
                boost::units::quantity<Unit, double>( q ).value(),
                label );
        }
    }

    std::vector<UnitAlternative> result() const
    {
        // the reference unit itself goes first
        std::vector<UnitAlternative> r;
        for (const auto& e: list_)
        {
            if (std::fabs(e.factor-1.)<1e-12) r.push_back(e);
        }
        if (r.empty())
        {
            r.push_back({boost::units::symbol_string(Unit()), 1.});
        }
        for (const auto& e: list_)
        {
            if (std::fabs(e.factor-1.)>=1e-12) r.push_back(e);
        }
        return r;
    }
};

}


/**
 * @brief alternativeUnits
 * Determines all known units, which have the same physical dimension as Unit.
 * The first entry is always Unit itself (factor 1).
 * To make further units available to all parameters of matching dimension,
 * add them to the candidate list below.
 */
template<class Unit>
std::vector<UnitAlternative> alternativeUnits()
{
    using namespace boost::units;
    namespace bm = boost::units::metric;
    namespace bi = boost::units::imperial;

    const auto hr = bm::hour_base_unit::unit_type();

    unitalternatives_detail::Collector<Unit> c;

    // length
    c.add( si::meter, "m" );
    c.add( bm::micron_base_unit::unit_type(), "µm" );
    c.add( si::milli*si::meter, "mm" );
    c.add( si::centi*si::meter, "cm" );
    c.add( si::kilo*si::meter, "km" );
    c.add( bi::inch_base_unit::unit_type(), "in" );
    c.add( bi::foot_base_unit::unit_type(), "ft" );

    // area
    c.add( si::square_meter, "m²" );
    c.add( (si::milli*si::meter)*(si::milli*si::meter), "mm²" );
    c.add( (si::centi*si::meter)*(si::centi*si::meter), "cm²" );

    // volume
    c.add( si::cubic_meter, "m³" );
    c.add( bm::liter_base_unit::unit_type(), "l" );
    c.add( (si::centi*si::meter)*(si::centi*si::meter)*(si::centi*si::meter), "cm³" );
    c.add( (si::milli*si::meter)*(si::milli*si::meter)*(si::milli*si::meter), "mm³" );

    // time
    c.add( si::second, "s" );
    c.add( si::milli*si::second, "ms" );
    c.add( bm::minute_base_unit::unit_type(), "min" );
    c.add( hr, "h" );
    c.add( bm::day_base_unit::unit_type(), "d" );

    // frequency
    c.add( si::hertz, "Hz" );
    c.add( si::kilo*si::hertz, "kHz" );
    c.add( si::dimensionless()/bm::minute_base_unit::unit_type(), "1/min" );

    // velocity
    c.add( si::meter/si::second, "m/s" );
    c.add( (si::milli*si::meter)/si::second, "mm/s" );
    c.add( (si::kilo*si::meter)/hr, "km/h" );
    c.add( bm::knot_base_unit::unit_type(), "kn" );

    // acceleration
    c.add( si::meter_per_second_squared, "m/s²" );

    // mass
    c.add( si::kilogram, "kg" );
    c.add( cgs::gram, "g" );
    c.add( bm::ton_base_unit::unit_type(), "t" );
    c.add( bi::pound_base_unit::unit_type(), "lb" );

    // density
    c.add( si::kilogram_per_cubic_meter, "kg/m³" );
    c.add( cgs::gram/((si::centi*si::meter)*(si::centi*si::meter)*(si::centi*si::meter)), "g/cm³" );

    // plane angle
    c.add( si::radian, "rad" );
    c.add( degree::degree, "°" );

    // force
    c.add( si::newton, "N" );
    c.add( si::kilo*si::newton, "kN" );
    c.add( si::mega*si::newton, "MN" );

    // pressure
    c.add( si::pascal, "Pa" );
    c.add( si::kilo*si::pascal, "kPa" );
    c.add( bm::bar_base_unit::unit_type(), "bar" );
    c.add( si::mega*si::pascal, "MPa" );

    // energy
    c.add( si::joule, "J" );
    c.add( si::kilo*si::joule, "kJ" );
    c.add( si::mega*si::joule, "MJ" );
    c.add( (si::kilo*si::watt)*hr, "kWh" );

    // power
    c.add( si::watt, "W" );
    c.add( si::kilo*si::watt, "kW" );
    c.add( si::mega*si::watt, "MW" );
    c.add( si::kilo*si::joule/si::hour, "kJ/h" );
    c.add( si::hp, "hp" );
    c.add( si::PS, "PS" );

    // temperature difference
    c.add( si::kelvin, "K" );

    // flow rate
    c.add( si::cubic_meter_per_second, "m³/s" );
    c.add( si::cubic_meter/si::hour, "m³/hr" );
    c.add( bm::liter_base_unit::unit_type()/si::hour, "l/hr" );
    c.add( bm::liter_base_unit::unit_type()/si::second, "l/s" );


    return c.result();
}


} // namespace insight

#endif // INSIGHT_UNITALTERNATIVES_H
