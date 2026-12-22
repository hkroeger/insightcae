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

#include "patchRegionToCell.H"
#include "polyMesh.H"
#include "cellSet.H"
#include "syncTools.H"
#include "DynamicList.H"
#include "addToRunTimeSelectionTable.H"

namespace Foam
{
    defineTypeNameAndDebug(patchRegionToCell, 0);
    addToRunTimeSelectionTable(topoSetSource, patchRegionToCell, word);
    addToRunTimeSelectionTable(topoSetSource, patchRegionToCell, istream);
#ifdef PATCHREGIONTOCELL_CELLSOURCEBASE
    addToRunTimeSelectionTable(topoSetCellSource, patchRegionToCell, word);
    addToRunTimeSelectionTable(topoSetCellSource, patchRegionToCell, istream);
#endif
}


Foam::topoSetSource::addToUsageTable Foam::patchRegionToCell::usage_
(
    patchRegionToCell::typeName,
    "\n    Usage: patchRegionToCell (patch0 .. patchN) subCellSet|none\n\n"
    "    Select all cells in the connected mesh region(s) attached to the"
    " given patches (names or regular expressions).\n"
    "    If subCellSet is not \"none\", the region is confined to it.\n"
);


namespace
{

// labels instead of bools: syncTools transforms are defined for label in
// all supported OpenFOAM versions
void swapCoupledValues(const Foam::polyMesh& mesh, Foam::labelList& bndValues)
{
#if defined(OF_FORK_extend)
    Foam::syncTools::swapBoundaryFaceList(mesh, bndValues, false);
#else
    Foam::syncTools::swapBoundaryFaceList(mesh, bndValues);
#endif
}

}


bool Foam::patchRegionToCell::hasSubset() const
{
    return !setName_.empty() && setName_!="none";
}


void Foam::patchRegionToCell::selectCells(boolList& selected) const
{
    const label nCells = mesh_.nCells();
    const label nInt = mesh_.nInternalFaces();
    const labelList& own = mesh_.faceOwner();
    const labelList& nei = mesh_.faceNeighbour();
    const cellList& cells = mesh_.cells();
    const polyBoundaryMesh& bm = mesh_.boundaryMesh();

    selected.setSize(nCells);
    selected = false;

    // cells which may be selected
    boolList allowed(nCells, true);
    if (hasSubset())
    {
        Info<< "    Confining region to cellSet " << setName_ << endl;

        cellSet subset(mesh_, setName_);
        allowed = false;
        const labelList subsetCells(subset.toc());
        forAll(subsetCells, i)
        {
            allowed[subsetCells[i]] = true;
        }
    }

    DynamicList<label> front;

    // seeds
    const labelList patchIDs(bm.patchSet(patches_).toc());
    if (returnReduce(patchIDs.size(), sumOp<label>()) == 0)
    {
        WarningIn("patchRegionToCell::selectCells")
            << "No patch matches " << patches_ << nl
            << "Valid names: " << bm.names()
            << endl;
    }

    forAll(patchIDs, i)
    {
        const polyPatch& pp = bm[patchIDs[i]];

        Info<< "    Seeding from patch " << pp.name() << " ("
            << returnReduce(pp.size(), sumOp<label>()) << " faces)" << endl;

        for (label facei=pp.start(); facei<pp.start()+pp.size(); facei++)
        {
            const label celli = own[facei];
            if (allowed[celli] && !selected[celli])
            {
                selected[celli] = true;
                front.append(celli);
            }
        }
    }

    labelList bndValues(mesh_.nFaces()-nInt, 0);

    label nIter = 0;
    bool changed = true;
    while (returnReduce(changed, orOp<bool>()))
    {
        nIter++;

        // flood locally through internal faces
        while (front.size())
        {
            const label celli = front.remove();
            const cell& c = cells[celli];

            forAll(c, j)
            {
                const label facei = c[j];
                if (facei < nInt)
                {
                    const label other =
                        (own[facei]==celli) ? nei[facei] : own[facei];

                    if (allowed[other] && !selected[other])
                    {
                        selected[other] = true;
                        front.append(other);
                    }
                }
            }
        }

        // exchange across coupled boundaries
        bndValues = 0;
        forAll(bm, patchi)
        {
            const polyPatch& pp = bm[patchi];
            if (pp.coupled())
            {
                for (label facei=pp.start(); facei<pp.start()+pp.size(); facei++)
                {
                    bndValues[facei-nInt] = selected[own[facei]] ? 1 : 0;
                }
            }
        }

        swapCoupledValues(mesh_, bndValues);

        forAll(bm, patchi)
        {
            const polyPatch& pp = bm[patchi];
            if (pp.coupled())
            {
                for (label facei=pp.start(); facei<pp.start()+pp.size(); facei++)
                {
                    const label celli = own[facei];
                    if
                    (
                        bndValues[facei-nInt]
                     && allowed[celli]
                     && !selected[celli]
                    )
                    {
                        selected[celli] = true;
                        front.append(celli);
                    }
                }
            }
        }

        changed = (front.size() > 0);
    }

    label nSelected = 0;
    forAll(selected, celli)
    {
        if (selected[celli]) nSelected++;
    }

    Info<< "    Selected " << returnReduce(nSelected, sumOp<label>())
        << " cells in " << nIter << " iteration(s)" << endl;
}


void Foam::patchRegionToCell::combine(topoSet& set, const bool add) const
{
    boolList selected;
    selectCells(selected);

    forAll(selected, celli)
    {
        if (selected[celli])
        {
            addOrDelete(set, celli, add);
        }
    }
}


Foam::patchRegionToCell::patchRegionToCell
(
    const polyMesh& mesh,
    const UNIOF_WORDRELIST& patches,
    const word& setName
)
:
#ifdef PATCHREGIONTOCELL_CELLSOURCEBASE
    topoSetCellSource(mesh),
#else
    topoSetSource(mesh),
#endif
    patches_(patches),
    setName_(setName)
{}


Foam::patchRegionToCell::patchRegionToCell
(
    const polyMesh& mesh,
    const dictionary& dict
)
:
#ifdef PATCHREGIONTOCELL_CELLSOURCEBASE
    topoSetCellSource(mesh, dict),
#else
    topoSetSource(mesh),
#endif
    patches_(),
    setName_("none")
{
    if (dict.found("patches"))
    {
        patches_ = UNIOF_WORDRELIST(dict.lookup("patches"));
    }
    else
    {
        patches_.setSize(1);
        patches_[0] = UNIOF_WORDRELIST::value_type(dict.lookup("patch"));
    }

    if (dict.found("set"))
    {
        setName_ = word(dict.lookup("set"));
    }
}


Foam::patchRegionToCell::patchRegionToCell
(
    const polyMesh& mesh,
    Istream& is
)
:
#ifdef PATCHREGIONTOCELL_CELLSOURCEBASE
    topoSetCellSource(mesh),
#else
    topoSetSource(mesh),
#endif
    patches_(checkIs(is)),
    setName_(checkIs(is))
{}


Foam::patchRegionToCell::~patchRegionToCell()
{}


void Foam::patchRegionToCell::applyToSet
(
    const topoSetSource::setAction action,
    topoSet& set
) const
{
    if ((action == topoSetSource::NEW) || (action == topoSetSource::ADD))
    {
        Info<< "    Adding all cells of the region(s) attached to patches "
            << patches_ << " ..." << endl;

        combine(set, true);
    }
#ifdef PATCHREGIONTOCELL_CELLSOURCEBASE
    else if (action == topoSetSource::SUBTRACT)
#else
    else if (action == topoSetSource::DELETE)
#endif
    {
        Info<< "    Removing all cells of the region(s) attached to patches "
            << patches_ << " ..." << endl;

        combine(set, false);
    }
}
