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

#ifndef INSIGHT_CAD_SAILBOATHULL_H
#define INSIGHT_CAD_SAILBOATHULL_H

#include "cadfeature.h"

namespace insight {
namespace cad {


/**
 * @brief The SailboatHull class
 * creates the solid of a simple sailboat hull, symmetric about the plane y=0.
 *
 * Coordinates: x forward, y to starboard, z up. The base plane is z=0.
 * The deck reaches from x=0 (transom top) to x=L (bow top).
 * All functions are evaluated at the section parameter t in [0,1]
 * (t=0 stern, t=1 bow):
 *  - keelHeight(t): elevation of the keel line above the base plane
 *  - deckWidth(t): full beam of the deck (zero at the bow)
 *  - deckHeight(t): elevation of the deck above the base plane
 *
 * Cross section: horizontal deck line out from the center plane, vertical
 * side line downwards, and a quarter arc, tangent to the side line, which meets
 * the center plane orthogonally at the keel. The arc radius is the half beam.
 * If the depth is less than the half beam, the side line vanishes and the arc
 * becomes a quarter ellipse.
 *
 * The section planes are tilted about the y-axis, blending linearly from the
 * transom angle (t=0) to the bow angle (t=1), so that the transom is planar
 * and the bow is a straight line in the center plane.
 */
class SailboatHull
    : public SingleVolumeFeature
{
public:
    static const std::string
        DECK, TRANSOM,
        SIDE_STARBOARD, SIDE_PORT,
        BOTTOM_STARBOARD, BOTTOM_PORT;

private:
    ScalarPtr L_;
    FunctionPtr keelHeight_, deckWidth_, deckHeight_;
    ScalarPtr bowAngle_, transomAngle_;

    SailboatHull(const SailboatHull& o, TreeCloneMap& tcm);
    SailboatHull(
        ScalarPtr L,
        FunctionPtr keelHeight,
        FunctionPtr deckWidth,
        FunctionPtr deckHeight,
        ScalarPtr bowAngle,
        ScalarPtr transomAngle );

protected:
    size_t calcHash() const override;
    void build() override;

public:
    declareType("SailboatHull");
#ifndef SWIG
    DEPENDS((L_, keelHeight_, deckWidth_, deckHeight_, bowAngle_, transomAngle_));
#endif
    CREATE_FUNCTION(SailboatHull);
    CLONEABLE(SailboatHull);

    static void insertrule(parser::ISCADParser& ruleset);
    static FeatureCmdInfoList ruleDocumentation();
};


}
}

#endif // INSIGHT_CAD_SAILBOATHULL_H
