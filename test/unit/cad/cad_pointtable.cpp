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

#include "base/exception.h"
#include "cadfunctions/pointtable.h"

#include <cmath>
#include <iostream>

using namespace insight;
using namespace insight::cad;


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
}

bool isClose(double a, double b)
{
    return std::fabs(a-b)<1e-12;
}

void checkRows(
    const NumericTable& t,
    const std::vector<std::vector<double> >& expected,
    const std::string& what )
{
    check(t.rows.size()==expected.size(),
          what+": number of rows "+std::to_string(t.rows.size()));
    for (std::size_t i=0; i<expected.size(); ++i)
    {
        check(t.rows[i].size()==expected[i].size(),
              what+": number of columns in row "+std::to_string(i));
        for (std::size_t j=0; j<expected[i].size(); ++j)
            check(isClose(t.rows[i][j], expected[i][j]),
                  what+": value in row "+std::to_string(i)+", column "+std::to_string(j));
    }
}


int main(int, char*[])
{
    try
    {
        // spreadsheet selection (tab separated, CRLF, trailing tab)
        checkRows(
            parseNumericTable("x\ty\r\n0\t1.5\r\n1\t2e-3\t\r\n"),
            {{0, 1.5}, {1, 2e-3}}, "tsv" );
        check(parseNumericTable("x\ty\n0\t1\n").skippedLines==1, "header counted");

        // German spreadsheet: decimal comma
        checkRows(
            parseNumericTable("0,5\t1,25\n1\t-2,5\n"),
            {{0.5, 1.25}, {1, -2.5}}, "tsv decimal comma" );
        checkRows(
            parseNumericTable("x;y\n0,5;1,25\n\"1\";\"2\"\n"),
            {{0.5, 1.25}, {1, 2}}, "semicolon csv" );

        // CSV with header and quoted fields
        checkRows(
            parseNumericTable("\"x\",\"y\"\n0.5,1\n\"2\", 3.5\n"),
            {{0.5, 1}, {2, 3.5}}, "csv" );

        // whitespace separated data file with comments
        checkRows(
            parseNumericTable("# x y\n% matlab comment\n// c comment\n\n  0   1\n1 2 3\n"),
            {{0, 1}, {1, 2, 3}}, "dat" );

        // whitespace separated, decimal comma
        checkRows(
            parseNumericTable("0,5 1,5\n"),
            {{0.5, 1.5}}, "whitespace decimal comma" );

        // ambiguous single column
        checkRows(parseNumericTable("1,5\n2\n"), {{1, 5}, {2}}, "comma as delimiter");
        checkRows(parseNumericTable("1,5\n2\n", true), {{1.5}, {2}}, "comma as decimal separator");

        // invalid lines
        {
            auto t=parseNumericTable("1 2\n1 abc\n1;;2\n3 4x\n5 6\n");
            checkRows(t, {{1, 2}, {5, 6}}, "invalid lines");
            check(t.skippedLines==3, "invalid lines counted");
            check(t.minColumns()==2 && t.maxColumns()==2, "column count");
        }

        // round trip
        {
            std::vector<std::pair<double,double> > pts{{0.1, 1./3.}, {2, -1e-17}};
            auto csv=formatPointTable(pts, ',', "x,y");
            auto t=parseNumericTable(csv);
            check(t.skippedLines==1, "round trip header");
            check(t.rows.size()==2 && t.rows[0][1]==1./3. && t.rows[1][1]==-1e-17,
                  "round trip with full precision: "+csv);
        }
    }
    catch (insight::Exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
