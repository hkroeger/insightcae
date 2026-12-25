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

/*
 * Regression test: a model with a for loop (in-situ loop body) is loaded
 * with a parameter taken from another, already built model:
 *
 *   C:  sk = loadmodel(A);  b: loadmodel(B, n=sk$n);
 *   B:  for(i, 0, n, { ... });
 *
 * Replacing the loop variable in each loop instance used to propagate into
 * the shared model "sk" (via the inherited parameter n) and invalidated it.
 * Its rebuild then failed with "datum value ... already present!".
 */

#include "base/exception.h"
#include "base/tools.h"
#include "base/sharedpathlist.h"

#include "cadfeature.h"
#include "cadmodel.h"
#include "parser.h"

#include "TopExp_Explorer.hxx"

#include <cmath>
#include <fstream>
#include <iostream>

using namespace insight;
using namespace insight::cad;


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}


void writeFile(const boost::filesystem::path& p, const std::string& content)
{
    std::ofstream f(p.string());
    f<<content;
}


int main(int, char*[])
{
    try
    {
        namespace fs = boost::filesystem;
        auto dir = fs::temp_directory_path()
                   / fs::unique_path("cad_forloop_enclosingmodel-%%%%-%%%%");
        fs::create_directories(dir);

        writeFile(dir/"FLA.iscad",
                  "n = 3;\n"
                  "Bt = 2*n;\n"
                  "Lt = 10;\n" );

        writeFile(dir/"FLB.iscad",
                  "n ?= 1;\n"
                  "L ?= 1;\n"
                  "row = for(i, 0, n, { S: Sphere(3*i*EX, 1); } );\n"
                  "Row: row;\n"
                  "nb = n;\n" );

        writeFile(dir/"FLC.iscad",
                  "sk = loadmodel(FLA);\n"
                  "Lt = sk$Lt;\n"
                  "b: loadmodel(FLB, n=sk$n, L=Lt);\n"
                  "Bt = sk$Bt;\n" );

        auto m = std::make_shared<cad::Model>();
        insight::SharedPathList::global().insertFileDirectoyIfNotPresent(
            dir/"FLC.iscad" );

        check(
            parseISCADModelFile(dir/"FLC.iscad", m.get()),
            "model with for loop and parameter from enclosing model parses" );

        auto b = m->lookupModelstep("b");
        int nsolids=0;
        for (TopExp_Explorer ex(b->shape(), TopAbs_SOLID); ex.More(); ex.Next())
            nsolids++;
        check(nsolids==3, "three loop instances built (got "+toString(nsolids)+")");

        check(
            std::fabs(m->lookupScalar("Bt")->value()-6.)<1e-12,
            "datum of the shared model still accessible after the loop" );

        check(
            std::fabs(b->getDatumScalar("nb")-3.)<1e-12,
            "loop model received the parameter" );

        fs::remove_all(dir);
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
