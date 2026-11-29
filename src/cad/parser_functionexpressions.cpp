/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2026  Hannes Kroeger <hannes@kroegeronline.net>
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

#include "cadtypes.h"
#ifdef INSIGHT_CAD_DEBUG
#define BOOST_SPIRIT_DEBUG
#endif

#include "cadfeature.h"
#include "cadparameters.h"
#include "cadfunctions.h"

#include "parser.h"
#include "base/translations.h"
#include "base/boost_include.h"
#include <boost/fusion/adapted.hpp>
#include <boost/phoenix/fusion.hpp>
#include <boost/phoenix/stl.hpp>

#include "parser_tools.h"

namespace qi = boost::spirit::qi;
namespace phx   = boost::phoenix;


namespace insight {
namespace cad {
namespace parser {

using namespace qi;
using namespace phx;
using namespace insight::cad;


void ISCADParser::createFunctionExpressions()
{
    // constructor of a function, e.g. "SplineFunction(...)"
    // (same structure as r_scalarFunction)
    r_functionFunction =
        ( current_pos.current_pos
         >> omit[ lexeme[ functionFunctionRules [ qi::_a = qi::_1 ] >> !(alnum | '_') ] ]
         >> r_endPos )
            [ phx::at_c<0>(qi::_val) = qi::_1,
              phx::at_c<1>(qi::_val) = qi::_2,
              phx::bind(&ISCADParser::pushCommand, this, qi::_1, qi::_2, CommandKind::FunctionCommand) ]
         > qi::lazy(*qi::_a)
            [ phx::at_c<2>(qi::_val) = qi::_1 ]
         > qi::omit[ r_endPos
            [ phx::bind(&ISCADParser::endCommand, this, qi::_1) ] ]
        ;
    r_functionFunction.name(_("function constructor"));


    // SplineFunction( [linear|cubic,] (x0, y0) (x1, y1) ... )
    // The script ranges of the argument list and the support point list
    // are recorded, so that the support points can be replaced from a GUI editor.
    {
        typedef qi::rule<
            std::string::iterator, FunctionPtr(), skip_grammar,
            qi::locals<
                bool,                       // _a: linear
                std::size_t,                // _b: begin of point list
                SplineFunction1D::Points,   // _c: points
                std::size_t,                // _d: end of point list
                std::size_t,                // _e: begin of argument list
                SplineFunction1DPtr         // _f: result
                > >
            SplineFunctionRule;

        auto* sfr = new SplineFunctionRule(
            current_pos.current_pos [ qi::_e = qi::_1, qi::_a = false ]
            >> '('
            > -( ( kw("linear") [ qi::_a = true ]
                 | kw("cubic") [ qi::_a = false ] )
                 > ',' )
            > current_pos.current_pos [ qi::_b = qi::_1 ]
            > +( ( '(' > iscad_double > ',' > iscad_double > ')' )
                 [ phx::push_back( qi::_c,
                      phx::construct<std::pair<double,double> >(qi::_1, qi::_2) ) ] )
            > r_endPos [ qi::_d = qi::_1 ]
            > ')'
            > r_endPos
            [ qi::_f = phx::construct<SplineFunction1DPtr>(
                  phx::new_<SplineFunction1D>(qi::_a, qi::_c, qi::_b, qi::_d, qi::_e, qi::_1) ),
              phx::bind( &SyntaxElementDirectory::addSplineFunction,
                         syntax_element_locations.get(),
                         qi::_e, qi::_1, qi::_f ),
              qi::_val = qi::_f ]
            );
        addAdditionalRule(sfr);
        sfr->name(_("spline function arguments"));

        functionFunctionRules.add(
            "SplineFunction", std::make_shared<FunctionFunctionRule>(*sfr) );
    }


    // no expectation after operators: a function expression is tried
    // after the scalar expression in assignments and must fail silently
    r_functionExpression =
        r_function_term [ _val = qi::_1 ]
        >> *(
              ( '+' >> r_function_term )
                [ _val = phx::construct<FunctionPtr>(phx::new_<AddedFunction>(qi::_val, qi::_1)) ]
            | ( '-' >> r_function_term )
                [ _val = phx::construct<FunctionPtr>(phx::new_<SubtractedFunction>(qi::_val, qi::_1)) ]
            )
        ;
    r_functionExpression.name(_("function expression"));

    r_function_term =
        r_function_primary [ _val = qi::_1 ]
        >> *(
              ( '*' >> r_function_primary )
                [ _val = phx::construct<FunctionPtr>(phx::new_<MultipliedFunction>(qi::_val, qi::_1)) ]
            | ( '/' >> r_function_primary )
                [ _val = phx::construct<FunctionPtr>(phx::new_<DividedFunction>(qi::_val, qi::_1)) ]
            )
        ;
    r_function_term.name(_("function term"));

    r_function_primary =
        // scalars first: "f(0.3)" is a scalar, which is promoted to a constant function
        r_scalar_primary
         [ _val = phx::construct<FunctionPtr>(phx::new_<ConstantFunction>(qi::_1)) ]

        | ( '(' >> r_functionExpression >> ')' )
         [ _val = qi::_1 ]

        | ( '-' >> r_function_primary )
         [ _val = phx::construct<FunctionPtr>(phx::new_<MultipliedFunction>(
             phx::construct<FunctionPtr>(phx::new_<ConstantFunction>(
                 phx::construct<ScalarPtr>(phx::new_<ConstantScalar>(-1.0)) )),
             qi::_1 )) ]

        | ( '+' >> r_function_primary )
         [ _val = qi::_1 ]

        | addAdditionalRule( recordedLookup(model_->functions(), TokenKind::FunctionRef) )
         [ _val = qi::_1 ]

        | r_functionFunction
         [ _val = phx::at_c<2>(qi::_1) ]
        ;
    r_function_primary.name(_("function primary"));
}


}
}
}
