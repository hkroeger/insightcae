#ifndef INHERITEDPARAMETERGENERATOR_H
#define INHERITEDPARAMETERGENERATOR_H

#include "parametergenerator.h"

#include <boost/optional.hpp>


/**
 * \addtogroup PDL
 * \subsection grammar_inherited Modifying inherited parameters
 *
 * In a parameter set, which inherits from other parameter sets,
 * inherited parameters can be modified by statements of the form "path = <statement>".
 * The path is relative to the parameter set. Values use the same syntax as a
 * regular parameter definition (the description may be omitted). Only the value
 * is assigned; the type has to match the type of the inherited parameter.
 * The statements are applied in the order of their appearance,
 * after the parameters of the set have been inserted and before
 * the code of addTo_makeDefault is executed (which may override them).
 *
 * Changing the default value:
 *
 *     inherits Base::Parameters
 *     run/np = default 8
 *     run/potentialinit = default true
 *     mesh/s = default double 0.5   // optionally with type
 *
 * Without type, the value is a single word, a quoted string or a parenthesized
 * vector, e.g. "(1 0 0)". It is converted at runtime (Parameter::setValueFromString):
 * booleans (true/false, yes/no, on/off), selection keys, numbers, strings, paths and vectors.
 * For other parameter types, the value has to be given with its type.
 *
 * Removing a parameter from the user input:
 *
 *     inherits Base::Parameters
 *     mesh/nlayer = delete             // keeps the default value of the base class
 *     mesh/tlayer = delete double 0.4  // set to a constant value
 *
 * A deleted parameter remains in the parameter set (the base class needs a value),
 * but it gets the hidden attribute: it is not presented in the GUI and it is
 * skipped when the parameter set is written to or read from XML.
 * Its value can still be modified programmatically, e.g. by a derived
 * supplementedInputData on its way down the constructor chain, see
 * insight::ParameterSetInput::forward.
 */
class InheritedParameterGenerator
    : public ParameterGenerator
{
public:
    enum class Mode { Delete, Default };

private:
    Mode mode_;
    boost::optional<ParameterGeneratorPtr> value_;
    boost::optional<std::string> textValue_; ///< untyped value (default only)

public:
    declareType("inheritedParameterModification");

    InheritedParameterGenerator(
        Mode mode,
        const std::string& path,
        const boost::optional<ParameterGeneratorPtr>& value );

    static ParameterSetEntry createDelete(
        const std::string& path,
        const boost::optional<ParameterGeneratorPtr>& value );

    static ParameterSetEntry createDefault(
        const std::string& path,
        const ParameterGeneratorPtr& value );

    static ParameterSetEntry createDefaultFromText(
        const std::string& path,
        const std::string& textValue );

    std::string statement() const;

    void setPath(const std::string& containerPath) override;

    void cppAddRequiredInclude(std::set<std::string>& headers) const override;

    std::string cppInsightType() const override;
    std::string cppStaticType() const override;
    std::string cppDefaultValueExpression() const override;

    /**
     * write the code, which modifies the parameter in the parameter set psvarname
     * (sets the value and the hidden attribute, if applicable).
     * To be inserted into makeDefault().
     */
    void cppWriteModificationStatement(
        std::ostream& os,
        const std::string& psvarname ) const;
};


#endif // INHERITEDPARAMETERGENERATOR_H
