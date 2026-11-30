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

#ifndef INSIGHT_CAD_NACA4WING_H
#define INSIGHT_CAD_NACA4WING_H

#include "cadfeature.h"
#include "cadparameters.h"

namespace insight {
namespace cad {


/**
 * @brief The Naca4Wing class
 * creates the solid of a wing with a NACA four digit section (see NacaFourDigit).
 *
 * The span reaches from the root at p0 to the tip at p0+ez.
 * The planform is controlled by two functions of the normalized
 * span coordinate t in [0,1] (t=0 root, t=1 tip):
 *  - chord(t): local chord length as a factor of the base chord length |L|
 *  - displacement(t): chord-wise displacement of the section (fraction of the
 *    local chord) relative to the straight line p0+t*ez. Positive values move
 *    the section towards the trailing edge (streamwise direction).
 *    I.e. the local leading edge is at p0 + t*ez + displacement(t)*chord(t)*L.
 *    displacement=0 gives a straight LE, -0.25 a straight quarter chord line
 *    and -1 a straight TE.
 */
class Naca4Wing
    : public SingleVolumeFeature
{
public:
    static const std::string
        UPPER, LOWER, ROOT, TIP, TRAILING_EDGE;

private:
    std::string code_;
    ScalarPtr tc_, m_, p_;

    VectorPtr p0_, ex_, ez_;
    FunctionPtr chord_, displacement_;
    ScalarPtr tofs_, clipte_;

    Naca4Wing(const Naca4Wing& o, TreeCloneMap& tcm);

    Naca4Wing(
        const std::string& code,
        VectorPtr p0, VectorPtr ex, VectorPtr ez,
        FunctionPtr chord, FunctionPtr displacement,
        ScalarPtr tofs=scalarconst(0),
        ScalarPtr clipte=scalarconst(0) );

    Naca4Wing(
        ScalarPtr tc, ScalarPtr m, ScalarPtr p,
        VectorPtr p0, VectorPtr ex, VectorPtr ez,
        FunctionPtr chord, FunctionPtr displacement,
        ScalarPtr tofs=scalarconst(0),
        ScalarPtr clipte=scalarconst(0) );

    // for the parser: profile parameters tc, m, p in one vector
    static std::shared_ptr<Naca4Wing> createFromProfileParameters(
        const std::vector<ScalarPtr>& tcmp,
        VectorPtr p0, VectorPtr ex, VectorPtr ez,
        FunctionPtr chord, FunctionPtr displacement,
        ScalarPtr tofs, ScalarPtr clipte );

protected:
    size_t calcHash() const override;
    void build() override;

public:
    declareType("Naca4Wing");
#ifndef SWIG
    DEPENDS((tc_, m_, p_, p0_, ex_, ez_, chord_, displacement_, tofs_, clipte_));
#endif
    CREATE_FUNCTION(Naca4Wing);
    CLONEABLE(Naca4Wing);

    static void insertrule(parser::ISCADParser& ruleset);
    static FeatureCmdInfoList ruleDocumentation();
};


}
}

#endif // INSIGHT_CAD_NACA4WING_H
