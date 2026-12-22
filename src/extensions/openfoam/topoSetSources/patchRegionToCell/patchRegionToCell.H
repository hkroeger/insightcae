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
 *
 */

/*
Class
    Foam::patchRegionToCell

Description
    A topoSetSource to select all cells of the topologically connected mesh
    region(s) which are attached to a set of patches.

    The cells adjacent to the faces of the selected patches are used as
    seeds. From there, the selection is flooded through internal faces and
    across coupled (processor, cyclic) faces.

    Optionally, the region can be confined to a cellSet: faces between
    cells inside and outside the set are not crossed and seed cells outside
    the set are ignored.

    Dictionary input (topoSet):
    \verbatim
        source      patchRegionToCell;
        patches     (inlet "wall.*");   // or: patch inlet;
        set         fluidCells;         // optional
    \endverbatim

    Istream input (setSet):
    \verbatim
        cellSet c0 new patchRegionToCell (inlet "wall.*") none
    \endverbatim
    The second argument is the confining cellSet or "none".

    Requires libs ("libpatchRegionToCell.so") in system/controlDict.

SourceFiles
    patchRegionToCell.C
*/

#ifndef patchRegionToCell_H
#define patchRegionToCell_H

#include "uniof.h"

#if !defined(OF_FORK_extend) && (OF_VERSION>=060505)
#define PATCHREGIONTOCELL_CELLSOURCEBASE
#include "topoSetCellSource.H"
#else
#include "topoSetSource.H"
#endif

#include "wordReList.H"
#include "boolList.H"

namespace Foam
{

class patchRegionToCell
:
#ifdef PATCHREGIONTOCELL_CELLSOURCEBASE
    public topoSetCellSource
#else
    public topoSetSource
#endif
{
    //- Add usage string
    static addToUsageTable usage_;

    //- Selected patch names or regular expressions
    UNIOF_WORDRELIST patches_;

    //- Name of the confining cellSet, "none" or empty for no confinement
    word setName_;

    //- Return true, if a confining cellSet is configured
    bool hasSubset() const;

    //- Compute the selected cells (flag per cell)
    void selectCells(boolList& selected) const;

    void combine(topoSet& set, const bool add) const;

public:

    TypeName("patchRegionToCell");

    patchRegionToCell
    (
        const polyMesh& mesh,
        const UNIOF_WORDRELIST& patches,
        const word& setName
    );

    patchRegionToCell(const polyMesh& mesh, const dictionary& dict);

    patchRegionToCell(const polyMesh& mesh, Istream&);

    virtual ~patchRegionToCell();

#if !defined(OF_FORK_extend) && !defined(PATCHREGIONTOCELL_CELLSOURCEBASE)
    virtual sourceType setType() const
    {
        return CELLSETSOURCE;
    }
#endif

    virtual void applyToSet
    (
        const topoSetSource::setAction action,
        topoSet& set
    ) const;
};

}

#endif
