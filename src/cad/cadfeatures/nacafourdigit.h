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

#ifndef INSIGHT_CAD_NACAFOURDIGIT_H
#define INSIGHT_CAD_NACAFOURDIGIT_H

#include "cadfeature.h"
#include "cadparameters.h"

namespace insight {
namespace cad {

    
    

class NacaFourDigit
    : public SingleFaceFeature
{
    std::string code_;
    // alt:
    ScalarPtr tc_, m_, p_;

    VectorPtr p0_;
    VectorPtr ez_;
    VectorPtr ex_;
    ScalarPtr tofs_, clipte_;

    NacaFourDigit(const NacaFourDigit&o, TreeCloneMap& tcm);
    NacaFourDigit 
    ( 
        const std::string& code, VectorPtr p0, VectorPtr ex, VectorPtr ez, 
        ScalarPtr tofs=scalarconst(0), 
        ScalarPtr clipte=scalarconst(0) 
    );
    NacaFourDigit
    (
        ScalarPtr tc, ScalarPtr m, ScalarPtr p,
        VectorPtr p0, VectorPtr ex, VectorPtr ez,
        ScalarPtr tofs=scalarconst(0),
        ScalarPtr clipte=scalarconst(0)
    );

    size_t calcHash() const override;
    void build() override;

public:
    declareType ( "Naca4" );
#ifndef SWIG
    DEPENDS((tc_, m_, p_, p0_, ez_,ex_,tofs_, clipte_));
#endif
    CREATE_FUNCTION(NacaFourDigit);
    CLONEABLE(NacaFourDigit);

    static void calcProfile(double xc, double tc, double m, double p, double& t, double& yc, double& dycdx);

    /**
     * @brief parseCode
     * decodes a four digit NACA code into thickness, max camber and its location (all relative to chord)
     */
    static void parseCode(const std::string& code, double& tc, double& m, double& p);

    /**
     * number of support points on each side of a section
     */
    static const int nProfilePoints = 25;

    /**
     * @brief The SectionPoints struct
     * holds the support points of a section
     */
    struct SectionPoints
    {
        std::vector<gp_Pnt> up, lo; // upper and lower side from LE to TE, nProfilePoints each
        bool clipped = false;
        gp_Pnt teCamber; // camber line point of the clipped TE (only set, if clipped)
        double L; // effective chord length (reduced by offset)
        arma::mat p_le, p_te;
    };

    /**
     * @brief sectionPoints
     * computes the support points of a section
     * @param p0 location of the leading edge
     * @param ex chord direction (unit vector)
     * @param ey thickness direction (unit vector)
     * @param L chord length
     * @param tofs thickness offset
     * @param clipte length to cut from the trailing edge
     */
    static SectionPoints sectionPoints(
        const arma::mat& p0, const arma::mat& ex, const arma::mat& ey,
        double L, double tc, double m, double p,
        double tofs, double clipte );

    /**
     * @brief sectionWire
     * creates a closed wire from section points
     */
    static TopoDS_Wire sectionWire(const SectionPoints& sp);

    operator const TopoDS_Face& () const;


    static void insertrule ( parser::ISCADParser& ruleset );
    static FeatureCmdInfoList ruleDocumentation();
};




}
}

#endif // INSIGHT_CAD_NACAFOURDIGIT_H
