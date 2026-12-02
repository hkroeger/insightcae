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

#ifndef INSIGHT_CAD_DISCRETEHYDROSTATICS_H
#define INSIGHT_CAD_DISCRETEHYDROSTATICS_H

#include <armadillo>
#include <string>
#include <utility>
#include <vector>

#include "TopoDS_Shape.hxx"

namespace insight
{
namespace cad
{


/**
 * one topologically connected piece of a triangulated surface
 * (connectivity determined after merging coincident nodes)
 */
struct TriangulatedSurfacePiece
{
  size_t nTriangles = 0;
  double area = 0.;

  /** enclosed volume, positive for outward oriented normals (meaningful only if closed) */
  double signedVolume = 0.;

  /** edges used by only one triangle */
  size_t nBoundaryEdges = 0;

  /** edges used by more than two triangles */
  size_t nNonManifoldEdges = 0;

  /** edges used twice in the same direction (inconsistent orientation) */
  size_t nMisorientedEdges = 0;

  arma::mat bbMin, bbMax;

  bool closed() const;
};


struct TriangulatedSurfaceReport
{
  std::vector<TriangulatedSurfacePiece> pieces;

  /** pairs of pieces whose surfaces intersect or touch */
  std::vector<std::pair<int,int> > intersectingPieces;

  /**
   * pairs (A,B) of non-intersecting pieces, where A lies inside B
   * such that some volume is counted twice or a cavity lies outside of any material.
   * B=-1: A is an inverted piece (cavity) not contained in any other piece.
   */
  std::vector<std::pair<int,int> > overlappingPieces;

  /** number of degenerate triangles (collapsed after node merging), ignored */
  size_t nDegenerateTriangles = 0;

  /**
   * true, if the pieces do not intersect or overlap,
   * i.e. the surface integrals give the properties of the enclosed volume
   */
  bool validVolumeBoundary() const;

  std::vector<int> openPieces() const;

  /** human readable table of pieces and problems */
  std::string summary() const;
};


/**
 * Splits the triangulations of all faces of s into connected pieces
 * (after merging nodes closer than relMergeTol times the bounding box diagonal)
 * and checks, whether the pieces form a valid boundary of a volume:
 * - pieces must not intersect each other (surfaces of different pieces
 *   which cross or touch are reported),
 * - nested closed pieces must not lead to doubly counted volume
 *   (a nested piece with inverted orientation, i.e. a cavity, is valid).
 * Self intersections within a single piece are not detected.
 */
TriangulatedSurfaceReport analyseTriangulatedSurface
(
  const TopoDS_Shape& s,
  double relMergeTol = 1e-9
);


struct DiscreteHydrostaticsResult
{
  /** submerged volume */
  double V;

  /** centre of buoyancy (global coordinates) */
  arma::mat B;

  /** waterplane area */
  double Awp;

  /** centroid of the waterplane area (global coordinates) */
  arma::mat Cwp;

  /**
   * principal moments of inertia of the waterplane area about its centroid
   * (eigenvalues of the 3D area inertia tensor, ascending, like
   * GProp_PrincipalProps::Moments of a planar face)
   */
  arma::mat Iwp;

  /** total enclosed volume of the complete (unclipped) surface */
  double Vtotal;

  /** |sum of area vectors| / total area; zero for a closed surface */
  double closureError;

  /** number of triangles evaluated */
  size_t nTriangles;
};


/**
 * Computes hydrostatic properties of the volume enclosed by the
 * triangulations of all faces of s, below the plane through psurf
 * with normal nsurf (pointing out of the water).
 *
 * Volume integrals are converted into surface integrals (divergence theorem)
 * over the triangles clipped at the water plane, using vector fields
 * which vanish on the water plane. Hence the cut surface itself is never
 * constructed. Only geometrical closedness of the triangulation is required,
 * duplicated nodes or non-manifold connectivity do not matter.
 * The orientation of the triangles needs to be consistent; if it points
 * inwards, it is flipped automatically.
 */
DiscreteHydrostaticsResult computeDiscreteHydrostatics
(
  const TopoDS_Shape& s,
  const arma::mat& psurf,
  const arma::mat& nsurf
);


}
}

#endif // INSIGHT_CAD_DISCRETEHYDROSTATICS_H
