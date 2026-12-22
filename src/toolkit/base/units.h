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

#ifndef UNITS_H
#define UNITS_H


#ifdef WIN32
// <windows.h> (minwindef.h) defines "pascal" as a calling convention macro,
// which breaks boost::units::si::pascal
#undef pascal
#endif
#include <boost/units/systems/si/energy.hpp>
#include <boost/units/systems/si/plane_angle.hpp>
#include <boost/units/systems/angle/degrees.hpp>
#include <boost/units/systems/si/force.hpp>
#include <boost/units/systems/si/length.hpp>
#include <boost/units/systems/si/area.hpp>
#include <boost/units/systems/si/mass_density.hpp>
#include <boost/units/systems/si/volume.hpp>
#include <boost/units/systems/si/electric_potential.hpp>
#include <boost/units/systems/si/current.hpp>
#include <boost/units/systems/si/resistance.hpp>
#include <boost/units/systems/si/temperature.hpp>
#include <boost/units/systems/temperature/celsius.hpp>
#include <boost/units/systems/si/io.hpp>
#include "boost/units/systems/si/pressure.hpp"
#include "boost/units/systems/si/prefixes.hpp"
#include <boost/units/base_units/metric/knot.hpp>
#include <boost/units/base_units/metric/ton.hpp>
#include <boost/units/base_units/metric/hour.hpp>
#include "boost/units/physical_dimensions.hpp"
#ifdef WIN32
// <windows.h> (minwindef.h) defines "pascal" as a calling convention macro,
// which breaks boost::units::si::pascal
#undef pascal
#endif
#include "boost/units/systems/si/codata/physico-chemical_constants.hpp"


#include <boost/units/systems/cgs/mass.hpp>
#include <boost/units/systems/cgs/length.hpp>
#include <boost/units/systems/cgs/volume.hpp>
#include <boost/units/systems/cgs/mass_density.hpp>

#include "boost/units/cmath.hpp"
#include "base/linearalgebra.h"

#include <type_traits>
#include <boost/preprocessor/seq/for_each.hpp>
#include <boost/preprocessor/tuple/elem.hpp>
#include <boost/preprocessor/cat.hpp>



/**
 * Central list of all scalar physical quantities.
 *
 * Each entry is (TypeName, unit type in namespace boost::units::si).
 * From this list are generated:
 *  - the typedefs boost::units::si::TypeName = quantity<unit, double> (below)
 *  - the parameter types insight::scalarTypeNameParameter
 *    (base/parameters/simpledimensionedparameter.h)
 *  - the GUI editors for these parameters
 *    (toolkit_gui/iqparameters/iqsimpledimensionedparameter.cpp)
 *
 * To add a quantity, add one line here. The unit type must not contain
 * commas; define a named unit typedef in namespace boost::units::si if required.
 * Alternative units for the GUI are taken from base/unitalternatives.h.
 */
#define INSIGHT_SCALAR_QUANTITIES \
  ((Length,                   length)) \
  ((Mass,                     mass)) \
  ((Density,                  mass_density)) \
  ((Time,                     time)) \
  ((Area,                     area)) \
  ((Volume,                   volume)) \
  ((Velocity,                 velocity)) \
  ((Acceleration,             acceleration)) \
  ((Angle,                    plane_angle)) \
  ((Pressure,                 pressure)) \
  ((TemperatureDifference,    temperature)) \
  ((Energy,                   energy)) \
  ((Power,                    power)) \
  ((MassFlux,                 mass_flux_unit)) \
  ((VolumeFlux,               volume_flux_unit)) \
  ((TemperatureGradient,      temperature_gradient_unit)) \
  ((HeatCapacity,             heat_capacity_unit)) \
  ((MolarWeight,              molar_weight_unit)) \
  ((SpecificHeatCapacity,     specific_heat_capacity_unit)) \
  ((HeatTransferCoefficient,  heat_transfer_coefficient_unit)) \
  ((ThermalConductivity,      thermal_conductivity)) \
  ((ThermalCapacitance,       thermal_capacitance_unit)) \
  ((SecondAreaMoment,         second_area_moment_unit))

#define INSIGHT_QUANTITY_NAME(q) BOOST_PP_TUPLE_ELEM(2, 0, q)
#define INSIGHT_QUANTITY_UNIT(q) BOOST_PP_TUPLE_ELEM(2, 1, q)

namespace insight {
namespace si = boost::units::si;
namespace cgs = boost::units::cgs;
namespace celsius = boost::units::celsius;
}


namespace boost { namespace units {


typedef derived_dimension<length_base_dimension,2,
                          mass_base_dimension,1,
                          time_base_dimension,-2,
                          temperature_base_dimension,-1>::type thermal_capacitance_dimension;

typedef derived_dimension<length_base_dimension,1,
                          mass_base_dimension,1,
                          time_base_dimension,-3,
                          temperature_base_dimension,-1>::type thermal_conductivity_dimension;

namespace si {


 typedef unit<specific_heat_capacity_dimension,system> specific_heat_capacity;
 typedef unit<thermal_conductivity_dimension,system> thermal_conductivity;

 BOOST_UNITS_STATIC_CONSTANT(joule_per_kilogram_kelvin,specific_heat_capacity);
 BOOST_UNITS_STATIC_CONSTANT(watt_per_square_meter,thermal_conductivity);

 // some commonly used units and aliases

 static const auto megapascal = mega*pascals;
 static const auto MPa = megapascal;
 static const auto millimeters = milli*meters;
 static const auto millimeter = milli*meter;
 static const auto mps = meter/second;
 static const auto bar = 1e5*si::pascals;

 static const auto dimless = dimensionless();

 typedef metric::knot_base_unit::unit_type knot_unit;
 typedef quantity<knot_unit> knot_quantity;
 static const knot_unit knot;

 typedef metric::ton_base_unit::unit_type metric_ton_unit;
 typedef quantity<metric_ton_unit> metric_ton_quantity;
 static const metric_ton_unit metric_ton;

 typedef degree::plane_angle::unit_type angle_deg_unit;
 typedef quantity<angle_deg_unit> angle_deg_quantity;
 static const angle_deg_unit angle_deg;

 typedef plane_angle::unit_type angle_rad_unit;
 typedef quantity<angle_rad_unit> angle_rad_quantity;
 static const angle_rad_unit angle_rad;

 static const auto kelvin_per_meter = kelvin/meter;
 static const auto cubic_meter_per_second = cubic_meter/second;
 static const auto hour = metric::hour_base_unit::unit_type();

 static const auto degC = 1.*absolute<celsius::temperature>();
 static const auto degK = 1.*absolute<si::temperature>();

 static const auto kilomole = kilo*mole;
 static const auto kilojoule = kilo*joule;
 static const auto megajoule = mega*joule;
 static const auto kilojoule_per_hour_squaremeter_kelvin
     = kilojoule/hour/square_meter/kelvin;

 static const quantity<si::power> hp = 745.69987158227022 * si::watts; // imperial mechanical horsepower
 // metric horsepower (PS): 75 kgf·m/s
 static const quantity<si::power> PS = 735.49875 * si::watts; // metric horsepower

 template<class Dimension, class Type, class Unit>
 Type toValue(const quantity<Dimension,Type>& q, const Unit& u)
 {
     return quantity<Unit, Type>(q).value();
 }

 template<class Dimension, class Type, class Unit>
 Type toValue(const quantity<Dimension,Type>& q, const quantity<Unit,double>& u)
 {
     return
         toValue<Dimension,Type,Unit>(q, typename quantity<Unit,double>::unit_type())
            / u.value();
 }


 template<class Unit, class Type>
 class matQuantity
     : public quantity<Unit, Type>
 {
 public:
   typedef quantity<Unit, typename Type::elem_type> dimensioned_elem_type;

   matQuantity() : quantity<Unit, Type>() {}

   matQuantity(const dimensioned_elem_type&x, const dimensioned_elem_type&y, const dimensioned_elem_type&z)
     : quantity<Unit,Type>(insight::vec3(toValue(x, Unit()), toValue(y, Unit()), toValue(z, Unit()))*Unit())
   {}

   template<class UnitMult>
   matQuantity(const arma::mat& v, UnitMult unit)
     : quantity<Unit,Type>(v*unit)
   {}

   template<class P1>
   matQuantity(P1 p1) : quantity<Unit,Type>(p1) {}

   template<class P1, class P2>
   matQuantity(P1 p1, P2 p2) : quantity<Unit,Type>(p1, p2) {}


   inline dimensioned_elem_type operator()(arma::uword i) const
   { return dimensioned_elem_type( this->value()(i)*Unit() ); }

   inline dimensioned_elem_type operator()(arma::uword i, arma::uword j) const
   { return dimensioned_elem_type( this->value()(i,j)*Unit() ); }

   inline dimensioned_elem_type operator[](arma::uword i) const
   { return dimensioned_elem_type( this->value()[i]*Unit() ); }

 };



 typedef matQuantity<dimensionless, arma::mat> DimlessVector;

 typedef matQuantity<length, arma::mat> LengthVector;

 typedef quantity<absolute<temperature>, double> Temperature;


 // named unit types for quantities, whose unit is a compound expression
 // (required, because entries in INSIGHT_SCALAR_QUANTITIES must not contain commas)
 typedef decltype(kilogram/second)::unit_type mass_flux_unit;
 typedef decltype(cubic_meter_per_second)::unit_type volume_flux_unit;
 typedef decltype(kelvin_per_meter)::unit_type temperature_gradient_unit;
 typedef unit<heat_capacity_dimension,system> heat_capacity_unit;
 typedef decltype(kilogram/(1000.*mole))::unit_type molar_weight_unit;
 typedef decltype(joule/kilogram/kelvin) specific_heat_capacity_unit;
 typedef std::decay_t<decltype(kilojoule_per_hour_squaremeter_kelvin)> heat_transfer_coefficient_unit;
 typedef unit<thermal_capacitance_dimension,system> thermal_capacitance_unit;
 typedef decltype(square_meter*square_meter)::unit_type second_area_moment_unit;


 // typedefs quantity<UNIT, double> NAME; for all INSIGHT_SCALAR_QUANTITIES
#define INSIGHT_DEFINE_QUANTITY_TYPEDEF(r, data, q) \
 typedef quantity<INSIGHT_QUANTITY_UNIT(q), double> INSIGHT_QUANTITY_NAME(q);

 BOOST_PP_SEQ_FOR_EACH(INSIGHT_DEFINE_QUANTITY_TYPEDEF, _, INSIGHT_SCALAR_QUANTITIES)

#undef INSIGHT_DEFINE_QUANTITY_TYPEDEF


 Temperature tempDiff2Abs(TemperatureDifference deltaT);
 TemperatureDifference tempDiffToZero(Temperature T);

}}}


namespace SI
{

// the units below represent the conversion factor from the unit under consideration into the corresponding SI standard unit
// e.g.:   <length in meters> = <length in millimeters> * SI:mm;  (i.e. SI:mm == 1e-3)

// mass

extern double ton;
extern double kg;
extern double gram;
extern double lb;

// length
extern double microns;
extern double mm;
extern double cm;
extern double m;
extern double km;
extern double in;

// time
extern double sec;
extern double min;
extern double hr;
extern double day;

// angle
extern double rad;
extern double deg;

// velocity
extern double mps;
extern double kmh;
extern double kt;

extern double Pa;
extern double bar;

}

#endif // UNITS_H
