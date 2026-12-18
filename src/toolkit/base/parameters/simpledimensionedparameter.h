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
 *
 */

#ifndef INSIGHT_SIMPLEDIMENSIONEDPARAMETER_H
#define INSIGHT_SIMPLEDIMENSIONEDPARAMETER_H


#include "base/tools.h"
#include "base/parameter.h"
#include "base/units.h"
#include <algorithm>
#include <boost/algorithm/string/trim.hpp>
#include "base/unitalternatives.h"
#include "base/rapidxml.h"
#include "base/warningdispatcher.h"

#include <boost/preprocessor/seq/for_each_product.hpp>
#include <boost/preprocessor/seq/elem.hpp>

namespace insight {



/**
 * @brief The DimensionedParameterInterface class
 * type-independent access to the value and the unit of dimensioned parameters
 * (for editors, which do not know the concrete parameter type).
 */
class DimensionedParameterInterface
{
public:
    virtual ~DimensionedParameterInterface() = default;

    /**
     * the labels of the units, in which the value can be given.
     * The first one is the reference unit.
     */
    virtual std::vector<std::string> unitLabels() const =0;

    /**
     * label of the unit, in which the value is preferably presented
     */
    virtual std::string preferredUnitLabel() const =0;

    virtual double valueInUnit(const std::string& unitLabel) const =0;

    /**
     * set the value given in the unit. The unit becomes the preferred unit.
     */
    virtual void setValueInUnit(double value, const std::string& unitLabel) =0;
};


template<class T, class Unit, char const* N>
class SimpleDimensionedParameter
    : public Parameter,
      public DimensionedParameterInterface
{

public:
    typedef T base_value_type;
    typedef Unit unit_type;
    typedef boost::units::quantity<unit_type, base_value_type> value_type;

protected:
    value_type value_;

    /**
     * label of the unit (see insight::alternativeUnits), in which the value
     * shall preferably be presented. Empty means the reference unit.
     * Only affects presentation, the value is always stored in the reference unit.
     */
    std::string preferredUnit_;

    static std::string validatedUnitLabel(const std::string& label)
    {
        if (label.empty()) return std::string();
        auto units = alternativeUnits<unit_type>();
        for (size_t i=0; i<units.size(); ++i)
        {
            if (units[i].label==label)
            {
                // reference unit is stored as empty label
                return (i==0) ? std::string() : label;
            }
        }
        insight::Warning(
            "Unknown unit \"%s\" for parameter of type %s. Using reference unit instead.",
            label.c_str(), N );
        return std::string();
    }

public:
    declareType ( N );

    SimpleDimensionedParameter
    (
        const std::string& description,
        bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0
    )
        : Parameter ( description, isHidden, isExpert, isNecessary, order )
    {}

    SimpleDimensionedParameter
    (
        const value_type& value,
        const std::string& description,
        bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0
    )
        : Parameter ( description, isHidden, isExpert, isNecessary, order ),
          value_ ( value )
    {}

    SimpleDimensionedParameter
    (
        const base_value_type& value,
        const std::string& description,
        bool isHidden=false, bool isExpert=false, bool isNecessary=false, int order=0
    )
        : Parameter ( description, isHidden, isExpert, isNecessary, order ),
          value_ ( value*unit_type() )
    {}

    bool isDifferent(const Parameter& p) const override
    {
        if (const auto *sp = dynamic_cast<const SimpleDimensionedParameter<T,Unit,N>*>(&p))
        {
            return
                (value_!=(*sp)())
                ;
        }
        else
            return true;
    }

    virtual void set(const value_type& nv)
    {
        value_=nv;
        triggerValueChanged();
    }

    virtual const value_type& operator() () const
    {
        return value_;
    }

    void setInDefaultUnit(const base_value_type& newValue)
    {
        set(newValue * unit_type());
    }

    base_value_type getInDefaultUnit() const
    {
      return value_.value();
    }

    const std::string& preferredUnit() const
    {
        return preferredUnit_;
    }

    void setPreferredUnit(const std::string& label)
    {
        auto vl = validatedUnitLabel(label);
        if (vl!=preferredUnit_)
        {
            preferredUnit_=vl;
            triggerValueChanged();
        }
    }

    UnitAlternative preferredUnitAlternative() const
    {
        auto units = alternativeUnits<unit_type>();
        for (const auto& u: units)
        {
            if (u.label==preferredUnit_) return u;
        }
        return units.front();
    }

    std::vector<std::string> unitLabels() const override
    {
        std::vector<std::string> l;
        for (const auto& u: alternativeUnits<unit_type>())
            l.push_back(u.label);
        return l;
    }

    std::string preferredUnitLabel() const override
    {
        return preferredUnitAlternative().label;
    }

    double valueInUnit(const std::string& unitLabel) const override
    {
        for (const auto& u: alternativeUnits<unit_type>())
            if (u.label==unitLabel)
                return getInDefaultUnit() / u.factor;
        throw insight::Exception(
            "Unknown unit \"%s\" for parameter of type %s",
            unitLabel.c_str(), type().c_str() );
    }

    void setValueInUnit(double value, const std::string& unitLabel) override
    {
        for (const auto& u: alternativeUnits<unit_type>())
        {
            if (u.label==unitLabel)
            {
                preferredUnit_ = validatedUnitLabel(unitLabel);
                set( (value*u.factor) * unit_type() );
                return;
            }
        }
        throw insight::Exception(
            "Unknown unit \"%s\" for parameter of type %s",
            unitLabel.c_str(), type().c_str() );
    }

    bool canSetDataFromString() const override
    {
        return true;
    }

    /**
     * "<value> [<unit>]": without unit, the value is given in the preferred unit.
     * The unit is one of unitLabels() or the symbol of the reference unit,
     * as it appears in the plain text representation.
     */
    void setDataFromString(const std::string& newValue, bool* ok = nullptr) override
    {
        if (ok) *ok=false;

        auto s = boost::algorithm::trim_copy(newValue);
        std::size_t pos = 0;
        double v;
        try
        {
            v = std::stod(s, &pos);
        }
        catch (...)
        {
            return;
        }
        auto unit = boost::algorithm::trim_copy(s.substr(pos));

        std::string label;
        if (unit.empty())
        {
            label = preferredUnitLabel();
        }
        else
        {
            auto labels = unitLabels();
            if (std::find(labels.begin(), labels.end(), unit)!=labels.end())
                label = unit;
            else if (unit==boost::units::symbol_string(unit_type()))
                label = labels.front();
            else
                return; // unknown unit
        }

        setValueInUnit(v, label);
        if (ok) *ok=true;
    }

    base_value_type getInPreferredUnit() const
    {
        return getInDefaultUnit() / preferredUnitAlternative().factor;
    }

    std::string latexRepresentation(
        const std::string&,
        int,
        const FileStorageInfo& ) const override
    {
        return SimpleLatex( toString ( value_.value() )
                           + boost::units::symbol_string(unit_type()) ).toLaTeX();
    }

    std::string plainTextRepresentation(int /*indent*/) const override
    {
        if (preferredUnit_.empty())
        {
            return SimpleLatex( toString ( value_.value() )
                               + boost::units::symbol_string(unit_type()) ).toPlainText();
        }
        else
        {
            return toString( getInPreferredUnit() ) + " " + preferredUnit_;
        }
    }


protected:
    std::unique_ptr<insight::hierarchicalData::Element> doCloneUninitialized() const override
    {
        using namespace boost::units;
        auto p = std::make_unique<SimpleDimensionedParameter<T, Unit, N> >
            (
              value_.value(),
              description().simpleLatex(),
              isHidden(), isExpert(), isNecessary(), order()
            );
        p->preferredUnit_=preferredUnit_;
        return p;
    }

public:
    rapidxml::xml_node<>* appendToNode (
        const std::string& name,
        rapidxml::xml_document<>& doc,
        rapidxml::xml_node<>& node,
        const insight::hierarchicalData::Element::OutputProperties& outProps ) const override
    {
        using namespace rapidxml;

        xml_node<>* child = Parameter::appendToNode (
            name, doc, node, outProps );

        appendAttribute(doc, *child, "value", getInDefaultUnit() );
        if (!preferredUnit_.empty())
        {
            appendAttribute(doc, *child, "unit", preferredUnit_ );
        }

        return child;
    }

    const rapidxml::xml_node<>* readFromNode
    (
        const std::string& name,
        const rapidxml::xml_node<>& node
    ) override
    {
        using namespace rapidxml;
      using namespace boost::units;
        auto* child = Parameter::readFromNode ( name, node );
        if ( child )
        {
            preferredUnit_=validatedUnitLabel(
                getOptionalAttributeOrDefault<std::string>(*child, "unit", "") );
            setInDefaultUnit(
                getMandatoryAttribute<base_value_type>(*child, "value")
                );
        }
        else if (insight::Parameter::warnAboutMissingNodes())
        {
          insight::Warning(
                boost::str(
                  boost::format(
                   "No xml node found with type '%s' and name '%s', default value '%s' is used."
                   ) % type() % name % plainTextRepresentation(0)
                 )
              );
        }
        return child;
    }


    SimpleDimensionedParameter(const rapidxml::xml_node<> & node)
        : Parameter(node),
          preferredUnit_(validatedUnitLabel(
              getOptionalAttributeOrDefault<std::string>(node, "unit", "") ))
    {
        setInDefaultUnit(
            getMandatoryAttribute<base_value_type>(node, "value")
            );
    }


    void assignFrom(const Element& e)
    {
        auto&op=dynamic_cast<const SimpleDimensionedParameter&>(e);

        value_=op.value_;
        preferredUnit_=op.preferredUnit_;

        Parameter::assignFrom(op);
    }

    bool isEqual(const insight::hierarchicalData::Element& op) const  override
    {
        if (auto *oa = dynamic_cast<const SimpleDimensionedParameter*>(&op))
        {
            return (value_==oa->value_)
                   && (preferredUnit_==oa->preferredUnit_);
        }
        else
            return false;
    }

    int nChildren() const override
    {
      return 0;
    }
};




#define declareDimensionedParameter(baseType, baseTypeName, _unit, dimensionTypeName) \
  extern char baseTypeName##dimensionTypeName[]; \
  typedef SimpleDimensionedParameter<baseType, _unit, baseTypeName##dimensionTypeName> \
      baseTypeName##dimensionTypeName##Parameter


#define defineDimensionedParameter(baseType, baseTypeName, dimensionTypeName) \
  char baseTypeName##dimensionTypeName[] = #baseTypeName#dimensionTypeName; \
  template<> defineType(baseTypeName##dimensionTypeName##Parameter);\
  addParameterFactories(baseTypeName##dimensionTypeName##Parameter)



/**
 * List of all base value types, for which dimensioned parameters
 * are created: (baseType, baseTypeName).
 * For each entry and each quantity in INSIGHT_SCALAR_QUANTITIES (see base/units.h),
 * a parameter type insight::<baseTypeName><Quantity>Parameter is created.
 */
#define INSIGHT_DIMENSIONED_PARAMETER_BASE_TYPES \
  ((double, scalar)) \
  /*((arma::mat, vector))*/


// Loops over INSIGHT_DIMENSIONED_PARAMETER_BASE_TYPES x INSIGHT_SCALAR_QUANTITIES.
// product = ((baseType, baseTypeName))((Quantity, unit))
// The *_I helpers make sure that the quantity name is expanded
// before it is passed to the macros above, which paste it with ##.

#define INSIGHT_DIMENSIONED_PARAMETER_BASETYPE(product) \
  BOOST_PP_TUPLE_ELEM(2, 0, BOOST_PP_SEQ_ELEM(0, product))
#define INSIGHT_DIMENSIONED_PARAMETER_BASETYPENAME(product) \
  BOOST_PP_TUPLE_ELEM(2, 1, BOOST_PP_SEQ_ELEM(0, product))
#define INSIGHT_DIMENSIONED_PARAMETER_QUANTITY(product) \
  INSIGHT_QUANTITY_NAME(BOOST_PP_SEQ_ELEM(1, product))

#define INSIGHT_DECLARE_DIMENSIONED_PARAMETER_I(baseType, baseTypeName, name) \
  declareDimensionedParameter(baseType, baseTypeName, boost::units::si::name::unit_type, name);

#define INSIGHT_DECLARE_DIMENSIONED_PARAMETER(r, product) \
  INSIGHT_DECLARE_DIMENSIONED_PARAMETER_I( \
    INSIGHT_DIMENSIONED_PARAMETER_BASETYPE(product), \
    INSIGHT_DIMENSIONED_PARAMETER_BASETYPENAME(product), \
    INSIGHT_DIMENSIONED_PARAMETER_QUANTITY(product) )

#define INSIGHT_DEFINE_DIMENSIONED_PARAMETER_I(baseType, baseTypeName, name) \
  defineDimensionedParameter(baseType, baseTypeName, name);

#define INSIGHT_DEFINE_DIMENSIONED_PARAMETER(r, product) \
  INSIGHT_DEFINE_DIMENSIONED_PARAMETER_I( \
    INSIGHT_DIMENSIONED_PARAMETER_BASETYPE(product), \
    INSIGHT_DIMENSIONED_PARAMETER_BASETYPENAME(product), \
    INSIGHT_DIMENSIONED_PARAMETER_QUANTITY(product) )


/**
 * declares all <baseTypeName><Quantity>Parameter types
 */
#define declareDimensionedParameters() \
  BOOST_PP_SEQ_FOR_EACH_PRODUCT( \
    INSIGHT_DECLARE_DIMENSIONED_PARAMETER, \
    (INSIGHT_DIMENSIONED_PARAMETER_BASE_TYPES)(INSIGHT_SCALAR_QUANTITIES) )

/**
 * defines (type name, factory registration) all <baseTypeName><Quantity>Parameter types.
 * To be used once in a .cpp file.
 */
#define defineDimensionedParameters() \
  BOOST_PP_SEQ_FOR_EACH_PRODUCT( \
    INSIGHT_DEFINE_DIMENSIONED_PARAMETER, \
    (INSIGHT_DIMENSIONED_PARAMETER_BASE_TYPES)(INSIGHT_SCALAR_QUANTITIES) )


/**
 * calls MACRO(scalar<Quantity>) for all INSIGHT_SCALAR_QUANTITIES,
 * e.g. MACRO(scalarLength). MACRO may paste its argument with ##.
 */
#define INSIGHT_FOR_EACH_SCALAR_DIMENSIONED_PARAMETER_I(MACRO, PT) MACRO(PT);
#define INSIGHT_FOR_EACH_SCALAR_DIMENSIONED_PARAMETER_OP(r, MACRO, q) \
  INSIGHT_FOR_EACH_SCALAR_DIMENSIONED_PARAMETER_I(MACRO, BOOST_PP_CAT(scalar, INSIGHT_QUANTITY_NAME(q)))
#define INSIGHT_FOR_EACH_SCALAR_DIMENSIONED_PARAMETER(MACRO) \
  BOOST_PP_SEQ_FOR_EACH(INSIGHT_FOR_EACH_SCALAR_DIMENSIONED_PARAMETER_OP, MACRO, INSIGHT_SCALAR_QUANTITIES)



#ifndef SWIG
declareDimensionedParameters()
#endif



} // namespace insight

#endif // INSIGHT_SIMPLEDIMENSIONEDPARAMETER_H
