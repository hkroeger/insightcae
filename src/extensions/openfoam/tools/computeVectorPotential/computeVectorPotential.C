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
 * computeVectorPotential
 *
 * Reads a velocity field U and computes a vector potential A with
 *
 *     curl(A) = U
 *
 * in the Coulomb gauge (div(A) = 0) by solving the vector Poisson equation
 *
 *     laplacian(A) = -curl(U).
 *
 * With -UMeanName, the given mean velocity field is subtracted first and the
 * vector potential of the fluctuation U - UMean is computed.
 *
 * Boundary conditions of A:
 *  - if a field file <time>/A exists, its boundary conditions are used
 *    (this is required for exact results with in- and outflow boundaries)
 *  - otherwise: constraint patches (cyclic, cyclicAMI, processor, empty,
 *    wedge) get their constraint type, all other patches get directionMixed
 *    with zero tangential value (n x A = 0) and zero normal gradient
 *    (div(A) = 0). This is exact for impermeable boundaries.
 *    Symmetry planes get directionMixed as well, since A is an axial vector:
 *    its tangential components are antisymmetric across a mirror plane.
 *
 * Periodic boundaries (harmonic correction):
 *  The Poisson solution with homogeneous wall values cannot carry a net flux
 *  through a pair of periodic patches (e.g. the bulk flow in a periodic
 *  channel or the swirl through the sides of a rotational sector). This
 *  harmonic part is restored by a least-squares fit of U - curl(A) with the
 *  curls of
 *   - linear fields M (x - x0), constrained such that they are periodic
 *     themselves: M t = 0 for translational pairs with separation t,
 *     M R = R M for rotational pairs (rotation R about centre x0), M e = 0
 *     for empty directions; wedge pairs are rotational pairs
 *   - harmonic fields (laplacian(H) = 0) with tangential value e_j on one
 *     Dirichlet patch and zero on all others (different "stream function
 *     constants" of separate walls)
 *  All these fields satisfy the periodic constraints, so A stays periodic.
 *  A mean velocity along a direction which is periodic in all directions
 *  (e.g. a triply periodic box with mean flow) cannot be represented by any
 *  periodic A and is reported.
 */

#include "fvCFD.H"
#include "timeSelector.H"
#include "linear.H"
#include "laplacianScheme.H"
#include "directionMixedFvPatchFields.H"
#include "mixedFvPatchFields.H"
#include "fixedGradientFvPatchFields.H"
#include "fixedValueFvPatchFields.H"
#include "zeroGradientFvPatchFields.H"
#include "wedgePolyPatch.H"
#include "pTraits.H"

#if (OF_VERSION>=020000) && !defined(OF_FORK_extend)
#define CVP_HAVE_CYCLIC_PAIRS
#include "cyclicPolyPatch.H"
#include "processorCyclicPolyPatch.H"
#if (OF_VERSION>=020100)
#define CVP_HAVE_CYCLICAMI
#include "cyclicAMIPolyPatch.H"
#endif
#endif

#include "uniof.h"

#include <vector>
#include <cmath>
#include <deque>
#include <functional>

#if (OF_VERSION>=020300)
#define CVP_ADDBOOLOPT(name, desc) argList::addBoolOption(name, desc)
#else
#define CVP_ADDBOOLOPT(name, desc) argList::validOptions.insert(name, "")
#endif

using namespace Foam;



// * * * * * * * * * * * * * small dense linear algebra * * * * * * * * * * * //

namespace
{

typedef std::vector<double> DenseMatrix; // row-major



/**
 * eigen decomposition of a symmetric n x n matrix (cyclic Jacobi).
 * w: eigenvalues, v: eigenvectors as columns (row-major n x n)
 */
void symmetricEigen(int n, DenseMatrix a, std::vector<double>& w, DenseMatrix& v)
{
    v.assign(n*n, 0.0);
    for (int i=0; i<n; i++) v[i*n+i]=1.0;

    for (int sweep=0; sweep<100; sweep++)
    {
        double off=0.0, diag=0.0;
        for (int p=0; p<n; p++)
        {
            diag += a[p*n+p]*a[p*n+p];
            for (int q=p+1; q<n; q++) off += a[p*n+q]*a[p*n+q];
        }
        if (off <= 1e-30*std::max(diag, 1e-300)) break;

        for (int p=0; p<n; p++)
        {
            for (int q=p+1; q<n; q++)
            {
                double apq=a[p*n+q];
                if (std::fabs(apq) < 1e-300) continue;

                double theta = (a[q*n+q]-a[p*n+p])/(2.0*apq);
                double t = (theta>=0.0 ? 1.0 : -1.0)
                           / (std::fabs(theta)+std::sqrt(theta*theta+1.0));
                double c = 1.0/std::sqrt(t*t+1.0), s = t*c;

                for (int k=0; k<n; k++) // columns p,q
                {
                    double akp=a[k*n+p], akq=a[k*n+q];
                    a[k*n+p] = c*akp - s*akq;
                    a[k*n+q] = s*akp + c*akq;
                }
                for (int k=0; k<n; k++) // rows p,q
                {
                    double apk=a[p*n+k], aqk=a[q*n+k];
                    a[p*n+k] = c*apk - s*aqk;
                    a[q*n+k] = s*apk + c*aqk;
                }
                for (int k=0; k<n; k++)
                {
                    double vkp=v[k*n+p], vkq=v[k*n+q];
                    v[k*n+p] = c*vkp - s*vkq;
                    v[k*n+q] = s*vkp + c*vkq;
                }
            }
        }
    }

    w.resize(n);
    for (int i=0; i<n; i++) w[i]=a[i*n+i];
}



/**
 * minimum-norm least-squares solution of K x = b, K: m x n (row-major)
 */
std::vector<double> pinvSolve(int m, int n, const DenseMatrix& K, const std::vector<double>& b)
{
    DenseMatrix G(n*n, 0.0);
    std::vector<double> g(n, 0.0);
    for (int i=0; i<n; i++)
    {
        for (int j=0; j<n; j++)
            for (int k=0; k<m; k++)
                G[i*n+j] += K[k*n+i]*K[k*n+j];
        for (int k=0; k<m; k++)
            g[i] += K[k*n+i]*b[k];
    }

    std::vector<double> w;
    DenseMatrix v;
    symmetricEigen(n, G, w, v);

    double wmax=0.0;
    for (int i=0; i<n; i++) wmax=std::max(wmax, std::fabs(w[i]));

    std::vector<double> x(n, 0.0);
    for (int e=0; e<n; e++)
    {
        if (w[e] > 1e-12*wmax && w[e]>0.0)
        {
            double vg=0.0;
            for (int i=0; i<n; i++) vg += v[i*n+e]*g[i];
            for (int i=0; i<n; i++) x[i] += v[i*n+e]*vg/w[e];
        }
    }
    return x;
}



/**
 * orthonormal basis of the null space of C (r x 9), as columns of N (9 x k)
 */
int nullSpace9(const std::vector<std::vector<double> >& rows, DenseMatrix& N)
{
    const int n=9;
    DenseMatrix G(n*n, 0.0);
    for (size_t r=0; r<rows.size(); r++)
        for (int i=0; i<n; i++)
            for (int j=0; j<n; j++)
                G[i*n+j] += rows[r][i]*rows[r][j];

    std::vector<double> w;
    DenseMatrix v;
    symmetricEigen(n, G, w, v);

    std::vector<int> nullIdx;
    for (int e=0; e<n; e++)
        if (std::fabs(w[e]) < 1e-10) nullIdx.push_back(e);

    int k=nullIdx.size();
    N.assign(n*k, 0.0);
    for (int c=0; c<k; c++)
        for (int i=0; i<n; i++)
            N[i*k+c]=v[i*n+nullIdx[c]];
    return k;
}



// * * * * * * * * * * * * * * * periodic constraints  * * * * * * * * * * * //

struct PatchGeometry
{
    scalar area;
    vector centre; // area-weighted
    vector normal; // mean unit normal
};


/**
 * global area-weighted geometry of a patch. For cyclic patches of a
 * decomposed case, the faces coupled to another processor are part of the
 * processorCyclic patches which refer to the cyclic patch; they are included.
 */
PatchGeometry patchGeometry(const polyBoundaryMesh& pbm, label patchi)
{
    const polyPatch& pp = pbm[patchi];

    scalar area = 0.0;
    vector centreSum = vector::zero, areaVec = vector::zero;

    auto accumulate = [&](const polyPatch& p)
    {
        scalarField magSf(mag(p.faceAreas()));
        area += sum(magSf);
        centreSum += sum(p.faceCentres()*magSf);
        areaVec += sum(vectorField(p.faceAreas()));
    };

    accumulate(pp);

#ifdef CVP_HAVE_CYCLIC_PAIRS
    forAll(pbm, pi)
    {
        if (isA<processorCyclicPolyPatch>(pbm[pi]))
        {
            const processorCyclicPolyPatch& pcp =
                refCast<const processorCyclicPolyPatch>(pbm[pi]);
            if (pcp.referPatchName()==pp.name())
            {
                accumulate(pcp);
            }
        }
    }
#endif

    reduce(area, sumOp<scalar>());
    reduce(centreSum, sumOp<vector>());
    reduce(areaVec, sumOp<vector>());

    PatchGeometry g;
    g.area = area;
    g.centre = vector::zero;
    g.normal = vector::zero;
    if (g.area>VSMALL)
    {
        g.centre = centreSum/g.area;
        g.normal = areaVec/max(mag(areaVec), VSMALL);
    }
    return g;
}


/**
 * collects the linear constraints on M (9 unknowns, M_ij at index 3i+j)
 * which make A_lin = M (x - x0) consistent with the periodic and
 * symmetry constraints of the mesh
 */
class LinearPotentialConstraints
{
    const fvMesh& mesh_;
    scalar L_;

public:
    std::vector<std::vector<double> > rows;
    point x0;
    bool haveCentre;
    vector axis;

    LinearPotentialConstraints(const fvMesh& mesh)
    : mesh_(mesh),
      L_(mag(mesh.bounds().span())),
      x0(point::zero),
      haveCentre(false),
      axis(vector::zero)
    {
        // empty directions: A_lin must not vary along them
        const Vector<label>& sD = mesh.solutionD();
        for (direction d=0; d<vector::nComponents; d++)
        {
            if (sD[d]<0)
            {
                vector e(vector::zero);
                e[d]=1.0;
                Info<<"  empty direction "<<e<<": no variation of A_lin"<<endl;
                addTranslation(e);
            }
        }

        const polyBoundaryMesh& pbm = mesh.boundaryMesh();

#ifdef CVP_HAVE_CYCLIC_PAIRS
        forAll(pbm, patchi)
        {
            const polyPatch& pp = pbm[patchi];
            word nbrName;
            bool isOwner=false, coupled=false;

            if (isA<cyclicPolyPatch>(pp))
            {
                const cyclicPolyPatch& cp = refCast<const cyclicPolyPatch>(pp);
                nbrName=cp.neighbPatchName();
                isOwner=cp.owner();
                coupled=true;
            }
#ifdef CVP_HAVE_CYCLICAMI
            else if (isA<cyclicAMIPolyPatch>(pp))
            {
                const cyclicAMIPolyPatch& cp = refCast<const cyclicAMIPolyPatch>(pp);
                nbrName=cp.neighbPatchName();
                isOwner=cp.owner();
                coupled=true;
            }
#endif
            if (!coupled || !isOwner) continue;

            label nbri = pbm.findPatchID(nbrName);
            if (nbri<0) continue;

            addPair(pp.name(), patchGeometry(pbm, patchi), nbrName, patchGeometry(pbm, nbri));
        }
#else
        forAll(pbm, patchi)
        {
            if (pbm[patchi].type()=="cyclic")
            {
                WarningIn("computeVectorPotential")
                    << "cyclic pairs are not analysed for this OpenFOAM version:"
                    << " the harmonic correction may break the periodicity of A on patch "
                    << pbm[patchi].name() << endl;
            }
        }
#endif

        // wedge front/back pair: rotational symmetry
        DynamicList<label> wedges;
        forAll(pbm, patchi)
        {
            if (isA<wedgePolyPatch>(pbm[patchi]))
            {
                if (returnReduce(pbm[patchi].size(), sumOp<label>())>0)
                {
                    wedges.append(patchi);
                }
            }
        }
        if (wedges.size()==2)
        {
            addPair
            (
                pbm[wedges[0]].name(), patchGeometry(pbm, wedges[0]),
                pbm[wedges[1]].name(), patchGeometry(pbm, wedges[1])
            );
        }
        else if (wedges.size()>0)
        {
            WarningIn("computeVectorPotential")
                << "expected exactly two wedge patches, found "<<wedges.size()
                << ". The wedge symmetry is not considered in the harmonic correction."
                << endl;
        }
    }


    void addTranslation(const vector& t)
    {
        vector tn = t/mag(t);
        for (int i=0; i<3; i++)
        {
            std::vector<double> r(9, 0.0);
            for (int j=0; j<3; j++) r[3*i+j]=tn[j];
            rows.push_back(r);
        }
    }


    void addRotation(const tensor& R)
    {
        // (M R - R M)_ij = sum_k M_ik R_kj - sum_k R_ik M_kj = 0
        for (int i=0; i<3; i++)
        {
            for (int j=0; j<3; j++)
            {
                std::vector<double> r(9, 0.0);
                for (int k=0; k<3; k++)
                {
                    r[3*i+k] += R.component(3*k+j);
                    r[3*k+j] -= R.component(3*i+k);
                }
                rows.push_back(r);
            }
        }
    }


    void addPair
    (
        const word& ownName, const PatchGeometry& go,
        const word& nbrName, const PatchGeometry& gn
    )
    {
        if (go.area<VSMALL || gn.area<VSMALL) return;

        scalar cosAng = go.normal & gn.normal;

        if (cosAng < -1.0+1e-5)
        {
            vector t = gn.centre - go.centre;
            Info<<"  periodic pair "<<ownName<<" -> "<<nbrName
                <<": translational, separation "<<t<<endl;
            if (mag(t) < 1e-9*L_)
            {
                WarningIn("computeVectorPotential")
                    << "zero separation between "<<ownName<<" and "<<nbrName
                    << " (180 deg rotation?). Pair ignored in the harmonic correction."
                    << endl;
                return;
            }
            addTranslation(t);
        }
        else
        {
            // rotation which maps the owner side onto the neighbour side
            tensor R = rotationTensor(go.normal, -gn.normal);
            vector ax = go.normal ^ (-gn.normal);
            ax /= max(mag(ax), VSMALL);

            // centre on axis: c_nbr = R c_own + (I-R) c
            DenseMatrix K(9);
            tensor IR = pTraits<tensor>::I - R;
            for (int k=0; k<9; k++) K[k]=IR.component(k);
            vector rhs = gn.centre - (R & go.centre);
            std::vector<double> b(3);
            for (int k=0; k<3; k++) b[k]=rhs[k];
            std::vector<double> c = pinvSolve(3, 3, K, b);
            point ctr(c[0], c[1], c[2]);

            Info<<"  periodic pair "<<ownName<<" -> "<<nbrName
                <<": rotational, angle "
                <<std::acos(max(-1.0, min(1.0, -cosAng)))*180.0/M_PI<<" deg"
                <<", axis "<<ax<<", centre "<<ctr<<endl;

            if (haveCentre)
            {
                vector dc = ctr - x0;
                vector dcPerp = dc - (dc & axis)*axis;
                if (mag(dcPerp) > 1e-6*L_ || mag(ax^axis) > 1e-6)
                {
                    WarningIn("computeVectorPotential")
                        << "rotational periodic pairs with different axes."
                        << " Using the first axis/centre for the harmonic correction."
                        << endl;
                }
            }
            else
            {
                x0=ctr;
                axis=ax;
                haveCentre=true;
            }

            addRotation(R);
        }
    }
};



/**
 * basis of tensors M (at most 3), whose linear fields M (x - x0) satisfy the
 * constraints and have linearly independent, nonzero curls
 */
List<tensor> linearPotentialBasis(const LinearPotentialConstraints& cons)
{
    // curl(M x) = (M_21 - M_12, M_02 - M_20, M_10 - M_01)
    DenseMatrix K(3*9, 0.0);
    K[0*9+3*2+1]=1.0; K[0*9+3*1+2]=-1.0;
    K[1*9+3*0+2]=1.0; K[1*9+3*2+0]=-1.0;
    K[2*9+3*1+0]=1.0; K[2*9+3*0+1]=-1.0;

    DenseMatrix N;
    int k;
    if (cons.rows.empty())
    {
        k=9;
        N.assign(81, 0.0);
        for (int i=0; i<9; i++) N[i*9+i]=1.0;
    }
    else
    {
        k=nullSpace9(cons.rows, N);
    }

    DynamicList<tensor> basis;
    if (k==0) return List<tensor>(basis);

    DenseMatrix KN(3*k, 0.0);
    for (int i=0; i<3; i++)
        for (int c=0; c<k; c++)
            for (int j=0; j<9; j++)
                KN[i*k+c] += K[i*9+j]*N[j*k+c];

    // principal directions of the curl map on the null space
    DenseMatrix G(k*k, 0.0);
    for (int a=0; a<k; a++)
        for (int b=0; b<k; b++)
            for (int i=0; i<3; i++)
                G[a*k+b] += KN[i*k+a]*KN[i*k+b];

    std::vector<double> w;
    DenseMatrix v;
    symmetricEigen(k, G, w, v);

    for (int e=0; e<k; e++)
    {
        if (w[e] > 1e-10)
        {
            tensor M(tensor::zero);
            for (int j=0; j<9; j++)
            {
                double mj=0.0;
                for (int c=0; c<k; c++) mj += N[j*k+c]*v[c*k+e];
                M.component(j)=mj/std::sqrt(w[e]);
            }
            basis.append(M);
        }
    }

    return List<tensor>(basis);
}



// * * * * * * * * * * * * * * * field operations  * * * * * * * * * * * * * //

template<class Type>
tmp<fvMatrix<Type> > laplacianOp
(
    const string& scheme,
    const surfaceScalarField& gamma,
    GeometricField<Type, fvPatchField, volMesh>& vf
)
{
    IStringStream is(scheme);
    tmp<fv::laplacianScheme<Type, scalar> > ls
    (
        fv::laplacianScheme<Type, scalar>::New(vf.mesh(), is)
    );
    return UNIOF_TMP_NONCONST(ls).fvmLaplacian(gamma, vf);
}


/**
 * Gauss curl with linear interpolation, independent of fvSchemes
 */
tmp<volVectorField> gaussCurl(const volVectorField& vf)
{
    return fvc::surfaceIntegrate(vf.mesh().Sf() ^ linearInterpolate(vf));
}


tmp<volScalarField> gaussDiv(const volVectorField& vf)
{
    return fvc::surfaceIntegrate(vf.mesh().Sf() & linearInterpolate(vf));
}


dictionary solverControls(const fvMesh& mesh, const word& name)
{
    const dictionary& fvs = mesh.solutionDict();
    if (fvs.found("solvers") && fvs.subDict("solvers").found(name))
    {
        return dictionary(mesh
#if (OF_VERSION<=010604)
                                   .solutionDict()
#endif
                                   .solverDict(name)
                               );
    }

    dictionary d;
    d.add("solver", word("PCG"));
    d.add("preconditioner", word("DIC"));
    d.add("tolerance", scalar(1e-10));
    d.add("relTol", scalar(0));
    d.add("maxIter", label(10000));
    return d;
}


/**
 * symmetry planes: A is an axial (pseudo) vector, i.e. its tangential
 * components are antisymmetric and its normal component is symmetric.
 * The constraint types symmetry/symmetryPlane implement the opposite
 * (polar vector) behaviour and must not be used for A.
 */
bool isSymmetryPatchType(const word& pt)
{
    return pt=="symmetryPlane" || pt=="symmetry";
}


/**
 * true for constraint patch fields (cyclic, processor, empty, wedge, ...).
 * Note: polyPatch::constraintType() must only be applied to patch types,
 * not to patch field types (it would e.g. classify "fixedValue" as
 * constraint, since that is also a point patch field type).
 */
template<class Type>
bool isConstraintField(const fvPatchField<Type>& pf)
{
    const word& pt = pf.patch().type();
    return polyPatch::constraintType(pt) && pf.type()==pt;
}


/**
 * flags (1) for each component of A, which is fixed by at least one
 * non-constraint boundary condition. The other components are only
 * determined up to a constant (pure Neumann/periodic problem).
 */
Vector<label> fixedComponents(const volVectorField& A)
{
    Vector<label> fixed(0, 0, 0);
    const direction diagIdx[3]={symmTensor::XX, symmTensor::YY, symmTensor::ZZ};

    forAll(A.boundaryField(), patchi)
    {
        const fvPatchVectorField& pf = A.boundaryField()[patchi];
        if (pf.size()==0 || isConstraintField(pf)) continue;

        if (isA<directionMixedFvPatchVectorField>(pf))
        {
            const symmTensorField& vf =
                refCast<const directionMixedFvPatchVectorField>(pf).valueFraction();
            for (direction d=0; d<3; d++)
            {
                if (max(vf.component(diagIdx[d])) > 1e-8) fixed[d]=1;
            }
        }
        else if (isA<mixedFvPatchVectorField>(pf))
        {
            if (max(refCast<const mixedFvPatchVectorField>(pf).valueFraction()) > 1e-8)
            {
                fixed=Vector<label>(1, 1, 1);
            }
        }
        else if (pf.fixesValue())
        {
            fixed=Vector<label>(1, 1, 1);
        }
    }

    for (direction d=0; d<3; d++)
    {
        fixed[d]=returnReduce(fixed[d], maxOp<label>());
    }
    return fixed;
}


/**
 * For components without any Dirichlet condition, the discrete problem is
 * singular and only solvable for a source with zero sum. Remove the
 * (round-off) inconsistency, otherwise the CG iteration drifts.
 */
template<class Type>
void makeSourceConsistent
(
    fvMatrix<Type>& eqn,
    const GeometricField<Type, fvPatchField, volMesh>& psi,
    direction cmpt
)
{
    scalarField s(eqn.source().component(cmpt));
    scalar total = gSum(s);
    forAll(psi.boundaryField(), patchi)
    {
        if (!psi.boundaryField()[patchi].coupled())
        {
            total += gSum(eqn.boundaryCoeffs()[patchi].component(cmpt)());
        }
    }
    label nCells = returnReduce(psi.mesh().nCells(), sumOp<label>());
    s -= total/scalar(nCells);
    eqn.source().replace(cmpt, s);
}


/**
 * true for the patch field types which carry prescribed boundary data of A
 * (directionMixed, mixed, fixedGradient, fixed value types)
 */
bool hasBoundaryData(const fvPatchVectorField& pf)
{
    if (isConstraintField(pf)) return false;
    return
        isA<directionMixedFvPatchVectorField>(pf)
     || isA<mixedFvPatchVectorField>(pf)
     || isA<fixedGradientFvPatchVectorField>(pf)
     || pf.fixesValue();
}


/**
 * true, if the patch field prescribes (some components of) the value
 */
bool hasDirichletData(const fvPatchVectorField& pf)
{
    return hasBoundaryData(pf) && !isA<fixedGradientFvPatchVectorField>(pf);
}


/**
 * sets the prescribed value and gradient of a patch field
 * (only the parts which are relevant for the respective type are used)
 */
void setPatchData
(
    fvPatchVectorField& pf,
    const vectorField& val,
    const vectorField& grad
)
{
    if (isA<directionMixedFvPatchVectorField>(pf))
    {
        directionMixedFvPatchVectorField& p =
            refCast<directionMixedFvPatchVectorField>(pf);
        p.refValue() = val;
        p.refGrad() = grad;
    }
    else if (isA<mixedFvPatchVectorField>(pf))
    {
        mixedFvPatchVectorField& p = refCast<mixedFvPatchVectorField>(pf);
        p.refValue() = val;
        p.refGrad() = grad;
    }
    else if (isA<fixedGradientFvPatchVectorField>(pf))
    {
        refCast<fixedGradientFvPatchVectorField>(pf).gradient() = grad;
    }
    else if (pf.fixesValue())
    {
        pf == val;
    }
}


/**
 * A += a*B for two fields with identical boundary condition types,
 * including the prescribed boundary data
 */
void addScaled(volVectorField& A, const volVectorField& B, scalar a)
{
    UNIOF_INTERNALFIELD_NONCONST(A) += a*UNIOF_INTERNALFIELD(B);

    forAll(A.boundaryField(), patchi)
    {
        fvPatchVectorField& pf = UNIOF_BOUNDARY_NONCONST(A)[patchi];
        const fvPatchVectorField& bf = B.boundaryField()[patchi];

        if (isConstraintField(pf)) continue;

        if (isA<directionMixedFvPatchVectorField>(pf))
        {
            directionMixedFvPatchVectorField& p =
                refCast<directionMixedFvPatchVectorField>(pf);
            const directionMixedFvPatchVectorField& b =
                refCast<const directionMixedFvPatchVectorField>(bf);
            p.refValue() += a*b.refValue();
            p.refGrad() += a*b.refGrad();
        }
        else if (isA<mixedFvPatchVectorField>(pf))
        {
            mixedFvPatchVectorField& p = refCast<mixedFvPatchVectorField>(pf);
            const mixedFvPatchVectorField& b = refCast<const mixedFvPatchVectorField>(bf);
            p.refValue() += a*b.refValue();
            p.refGrad() += a*b.refGrad();
        }
        else if (isA<fixedGradientFvPatchVectorField>(pf))
        {
            refCast<fixedGradientFvPatchVectorField>(pf).gradient() +=
                a*refCast<const fixedGradientFvPatchVectorField>(bf).gradient();
        }
        else if (pf.fixesValue())
        {
            pf == pf + a*bf;
        }
    }
    A.correctBoundaryConditions();
}


std::vector<double> symPinvSolve
(
    int n,
    const DenseMatrix& G,
    const std::vector<double>& b,
    double relTol
);


struct OuterControls
{
    label maxIter;   // maximum number of outer iterations
    scalar tol;      // tolerance of the relative outer correction
    label depth;     // Anderson acceleration depth
};


/**
 * Outer (fixed point) iteration x <- G(x) for the internal field of X,
 * accelerated by Anderson mixing.
 *
 * One outer step assembles and solves the segregated matrix. Couplings which
 * are explicit in the segregated solution - between the vector components
 * across rotational cyclics, in directionMixed conditions on inclined walls,
 * and the non-orthogonal correction - converge during the outer iteration.
 * For the linear problem here, Anderson mixing behaves like GMRES on the
 * outer iteration and is much faster than plain repetition.
 */
template<class Type>
void andersonIterate
(
    GeometricField<Type, fvPatchField, volMesh>& X,
    const std::function<void()>& step,
    const OuterControls& oc,
    const string& what = "outer iterations",
    bool warnNotConverged = true,
    bool report = true
)
{
    Field<Type>& x = UNIOF_INTERNALFIELD_NONCONST(X);

    std::deque<Field<Type> > dX, dF;
    Field<Type> xPrev, fPrev;
    scalar res = GREAT;
    label k=0;

    for (k=0; k<oc.maxIter; k++)
    {
        Field<Type> xk(x);
        step(); // x = G(xk)
        Field<Type> g(x);
        Field<Type> fk(g - xk);

        scalar ng = std::sqrt(max(gSumProd(g, g), VSMALL));
        res = std::sqrt(gSumProd(fk, fk))/ng;
        if (res < oc.tol) break;

        if (k>0)
        {
            dX.push_back(Field<Type>(xk - xPrev));
            dF.push_back(Field<Type>(fk - fPrev));
            if (label(dF.size()) > oc.depth)
            {
                dX.pop_front();
                dF.pop_front();
            }
        }
        xPrev = xk;
        fPrev = fk;

        int n = dF.size();
        if (n>0)
        {
            DenseMatrix G(n*n);
            std::vector<double> b(n);
            for (int i=0; i<n; i++)
            {
                b[i] = gSumProd(dF[i], fk);
                for (int j=i; j<n; j++)
                {
                    G[i*n+j] = G[j*n+i] = gSumProd(dF[i], dF[j]);
                }
            }
            std::vector<double> gam = symPinvSolve(n, G, b, 1e-12);

            // x_{k+1} = G(x_k) - sum_i gamma_i (dX_i + dF_i)
            for (int i=0; i<n; i++)
            {
                x -= gam[i]*(dX[i] + dF[i]);
            }
        }
        X.correctBoundaryConditions();
    }

    if (report)
    {
        Info<<"      "<<X.name()<<": "<<min(k+1, oc.maxIter)<<" "<<what.c_str()
            <<", relative correction "<<res<<endl;
    }
    if (warnNotConverged && res >= oc.tol)
    {
        WarningIn("computeVectorPotential")
            << "outer iteration for "<<X.name()<<" not converged after "
            << oc.maxIter<<" iterations (relative correction "<<res<<")"
            << endl;
    }
}


/**
 * solves laplacian(X) = -src with the boundary conditions of X.
 *
 * On 2D meshes, fvMatrix<vector>::solve skips the empty direction, which
 * is exactly the stream function component. These components are solved
 * as scalar equations. This is consistent with 2D cyclics, since a rotation
 * about the plane normal leaves the out-of-plane component unchanged.
 */
void solveVectorPoisson
(
    volVectorField& X,
    const volVectorField& src,
    const string& lapScheme,
    const surfaceScalarField& gamma,
    const dictionary& solverDict,
    const OuterControls& oc,
    bool verbose = true
)
{
    const fvMesh& mesh = X.mesh();
    const Vector<label>& sD = mesh.solutionD();
    Vector<label> fixedCmpts = fixedComponents(X);
    label refCell = (Pstream::master() && mesh.nCells()>0) ? 0 : -1;

    andersonIterate<vector>(X, [&]()
    {
        fvVectorMatrix XEqn(laplacianOp<vector>(lapScheme, gamma, X));
        XEqn += src;
        for (direction d=0; d<vector::nComponents; d++)
        {
            if (sD[d]>=0 && !fixedCmpts[d])
            {
                makeSourceConsistent(XEqn, X, d);
            }
        }
        if (X.needReference())
        {
            XEqn.setReference(refCell, vector::zero);
        }
        XEqn.solve(solverDict);
    }, oc, "outer iterations", verbose, verbose);

    for (direction d=0; d<vector::nComponents; d++)
    {
        if (sD[d]>=0) continue;

        wordList patchTypes(mesh.boundary().size());
        wordList actualPatchTypes(mesh.boundary().size());
        forAll(patchTypes, patchi)
        {
            const fvPatchVectorField& pf = X.boundaryField()[patchi];
            actualPatchTypes[patchi] = mesh.boundaryMesh()[patchi].type();
            if (isConstraintField(pf))
                patchTypes[patchi]=pf.type();
            else if (isA<fixedGradientFvPatchVectorField>(pf))
                patchTypes[patchi]=fixedGradientFvPatchScalarField::typeName;
            else if (pf.fixesValue())
                patchTypes[patchi]=fixedValueFvPatchScalarField::typeName;
            else
                patchTypes[patchi]=zeroGradientFvPatchScalarField::typeName;
        }

        volScalarField Xd
        (
            IOobject
            (
                X.name()+"_"+Foam::name(label(d)),
                mesh.time().timeName(),
                mesh,
                IOobject::NO_READ,
                IOobject::NO_WRITE
            ),
            mesh,
            dimensionedScalar("zero", X.dimensions(), 0.0),
            patchTypes,
            actualPatchTypes
        );
        UNIOF_INTERNALFIELD_NONCONST(Xd) = UNIOF_INTERNALFIELD(X).component(d);
        forAll(Xd.boundaryField(), patchi)
        {
            fvPatchScalarField& pf = UNIOF_BOUNDARY_NONCONST(Xd)[patchi];
            const fvPatchVectorField& xpf = X.boundaryField()[patchi];
            if (isA<fixedGradientFvPatchScalarField>(pf))
            {
                refCast<fixedGradientFvPatchScalarField>(pf).gradient() =
                    refCast<const fixedGradientFvPatchVectorField>(xpf).gradient().component(d);
            }
            else if (pf.fixesValue())
            {
                pf == xpf.component(d);
            }
        }
        Xd.correctBoundaryConditions();

        volScalarField srcd(src.component(d));

        andersonIterate<scalar>(Xd, [&]()
        {
            fvScalarMatrix XdEqn(laplacianOp<scalar>(lapScheme, gamma, Xd));
            XdEqn += srcd;
            if (Xd.needReference())
            {
                makeSourceConsistent(XdEqn, Xd, 0);
                XdEqn.setReference(refCell, 0.0);
            }
            XdEqn.solve(solverDict);
        }, oc, "outer iterations", verbose, verbose);

        UNIOF_INTERNALFIELD_NONCONST(X).replace(d, UNIOF_INTERNALFIELD(Xd));
        forAll(X.boundaryField(), patchi)
        {
            UNIOF_BOUNDARY_NONCONST(X)[patchi].replace(d, Xd.boundaryField()[patchi]);
        }
    }

    X.correctBoundaryConditions();
}


/**
 * minimum-norm solution of the symmetric system G x = b
 * (eigenvalues below relTol*max are discarded)
 */
std::vector<double> symPinvSolve
(
    int n,
    const DenseMatrix& G,
    const std::vector<double>& b,
    double relTol
)
{
    std::vector<double> w;
    DenseMatrix v;
    symmetricEigen(n, G, w, v);

    double wmax=0.0;
    for (int i=0; i<n; i++) wmax=std::max(wmax, std::fabs(w[i]));

    std::vector<double> x(n, 0.0);
    for (int e=0; e<n; e++)
    {
        if (w[e] > relTol*wmax && w[e]>0.0)
        {
            double vb=0.0;
            for (int i=0; i<n; i++) vb += v[i*n+e]*b[i];
            for (int i=0; i<n; i++) x[i] += v[i*n+e]*vb/w[e];
        }
    }
    return x;
}


scalar volL2(const scalarField& V, const vectorField& f)
{
    return std::sqrt(gSum(V*magSqr(f)));
}


scalar volL2(const scalarField& V, const scalarField& f)
{
    return std::sqrt(gSum(V*sqr(f)));
}

} // anonymous namespace



// * * * * * * * * * * * * * * * * * * main  * * * * * * * * * * * * * * * * //

int main(int argc, char *argv[])
{
    timeSelector::addOptions();

    UNIOF_ADDOPT(argList, "UName", "word", "name of the velocity field (default: U)");
    UNIOF_ADDOPT(argList, "UMeanName", "word", "name of a mean velocity field, which is subtracted"
                 " from the velocity field before the computation (curl(A) = U - UMean)");
    UNIOF_ADDOPT(argList, "AName", "word", "name of the vector potential field (default: A)."
                 " If this field exists, its boundary conditions are used.");
    UNIOF_ADDOPT(argList, "maxOuterIter", "label", "maximum number of outer iterations (default: 500)");
    UNIOF_ADDOPT(argList, "outerTol", "scalar", "tolerance of the outer iteration (default: 1e-8)");
    UNIOF_ADDOPT(argList, "maxDefectIter", "label", "maximum number of defect correction iterations,"
                 " which make curl(A) consistent with U at small scales (default: 30, 0 disables)");
    UNIOF_ADDOPT(argList, "defectTol", "scalar", "tolerance of the defect correction (relative change of A, default: 1e-6)");
    CVP_ADDBOOLOPT("solverLog", "print the performance of the linear solvers");
    UNIOF_ADDOPT(argList, "laplacianScheme", "string", "laplacian scheme (default: \"Gauss linear corrected\")");
    CVP_ADDBOOLOPT("noHarmonicCorrection", "do not correct the harmonic part (periodic through-flow, wall constants)");
    UNIOF_ADDOPT(argList, "harmonicPatches", "(patch names or regular expressions)",
                 "restrict the harmonic fields of the correction to these patches (default: all patches with Dirichlet conditions)");
    CVP_ADDBOOLOPT("writeResidual", "write the field curl(A)-U as <AName>_curlResidual");

#   include "setRootCase.H"
#   include "createTime.H"

    instantList timeDirs = timeSelector::select0(runTime, args);

#   include "createMesh.H"

    word UName("U"), AName("A"), UMeanName;
    OuterControls oc;
    oc.maxIter=500;
    oc.tol=1e-8;
    oc.depth=20;
    OuterControls dc;
    dc.maxIter=30;
    dc.tol=1e-6;
    dc.depth=20;
    string lapScheme("Gauss linear corrected");
    UNIOF_OPTIONREADIFPRESENT(args, "UName", UName);
    UNIOF_OPTIONREADIFPRESENT(args, "UMeanName", UMeanName);
    UNIOF_OPTIONREADIFPRESENT(args, "AName", AName);
    UNIOF_OPTIONREADIFPRESENT(args, "maxOuterIter", oc.maxIter);
    UNIOF_OPTIONREADIFPRESENT(args, "outerTol", oc.tol);
    UNIOF_OPTIONREADIFPRESENT(args, "maxDefectIter", dc.maxIter);
    UNIOF_OPTIONREADIFPRESENT(args, "defectTol", dc.tol);
#if (OF_VERSION>=020200)
    if (!UNIOF_OPTIONFOUND(args, "solverLog"))
    {
        SolverPerformance<scalar>::debug=0;
        SolverPerformance<vector>::debug=0;
    }
#endif
    if (UNIOF_OPTIONFOUND(args, "laplacianScheme"))
    {
        lapScheme=UNIOF_OPTION(args, "laplacianScheme");
    }
    bool harmonicCorrection = !UNIOF_OPTIONFOUND(args, "noHarmonicCorrection");
    autoPtr<labelHashSet> harmonicPatches;
    if (UNIOF_OPTIONFOUND(args, "harmonicPatches"))
    {
        harmonicPatches.reset(new labelHashSet
        (
            mesh.boundaryMesh().patchSet
            (
                UNIOF_WORDRELIST(IStringStream(UNIOF_OPTION(args, "harmonicPatches"))())
            )
        ));
    }
    bool writeResidual = UNIOF_OPTIONFOUND(args, "writeResidual");

    forAll(timeDirs, timeI)
    {
        runTime.setTime(timeDirs[timeI], timeI);
        Info<< "Time = " << runTime.timeName() << endl;

        mesh.readUpdate();

        IOobject Uheader
        (
            UName,
            runTime.timeName(),
            mesh,
            IOobject::MUST_READ,
            IOobject::NO_WRITE
        );
        if (!UNIOF_HEADEROK(Uheader, volVectorField))
        {
            Info<<"    no field "<<UName<<", skipping"<<endl;
            continue;
        }

        volVectorField Uread(Uheader, mesh);
        // re-evaluate coupled patches: the values stored in the files of
        // processor(Cyclic) patches are not necessarily up to date
        // (e.g. decomposePar writes untransformed values on rotational
        // processorCyclic patches)
        Uread.correctBoundaryConditions();

        // velocity field to be represented: U or U - UMean
        tmp<volVectorField> tU(Uread);
        if (!UMeanName.empty())
        {
            IOobject UMeanHeader
            (
                UMeanName,
                runTime.timeName(),
                mesh,
                IOobject::MUST_READ,
                IOobject::NO_WRITE
            );
            if (!UNIOF_HEADEROK(UMeanHeader, volVectorField))
            {
                Info<<"    no field "<<UMeanName<<", skipping"<<endl;
                continue;
            }
            volVectorField UMean(UMeanHeader, mesh);
            UMean.correctBoundaryConditions();

            Info<<"    subtracting mean velocity field "<<UMeanName
                <<" from "<<UName<<endl;
            tU = Uread - UMean;
        }
        const volVectorField& U = tU();
        const scalarField V(mesh.V().field());

        volVectorField omega(IOobject("omega", runTime.timeName(), mesh), gaussCurl(U));

        // ---------------------------------------------------------------
        // vector potential field and its boundary conditions

        IOobject Aheader
        (
            AName,
            runTime.timeName(),
            mesh,
            IOobject::MUST_READ,
            IOobject::NO_WRITE
        );

        autoPtr<volVectorField> Aptr;
        if (UNIOF_HEADEROK(Aheader, volVectorField))
        {
            Info<<"    reading boundary conditions from existing field "<<AName<<endl;
            Aptr.reset(new volVectorField(Aheader, mesh));
            Aptr().correctBoundaryConditions();
        }
        else
        {
            Info<<"    no field "<<AName<<" present, using default boundary conditions:\n"
                  "      constraint patches (except symmetry): constraint type,\n"
                  "      other patches: n x A = 0, d(A.n)/dn = 0 (exact only for U.n=0!)"<<endl;

            wordList patchTypes(mesh.boundary().size());
            wordList actualPatchTypes(mesh.boundary().size());
            forAll(patchTypes, patchi)
            {
                const word& pt = mesh.boundaryMesh()[patchi].type();
                actualPatchTypes[patchi] = pt;
                patchTypes[patchi] =
                    (polyPatch::constraintType(pt) && !isSymmetryPatchType(pt)) ?
                        pt : word(directionMixedFvPatchVectorField::typeName);
            }

            Aptr.reset(new volVectorField
            (
                IOobject
                (
                    AName,
                    runTime.timeName(),
                    mesh,
                    IOobject::NO_READ,
                    IOobject::NO_WRITE
                ),
                mesh,
                dimensionedVector("zero", U.dimensions()*dimLength, vector::zero),
                patchTypes,
                actualPatchTypes
            ));

            forAll(Aptr().boundaryField(), patchi)
            {
                fvPatchVectorField& pf = UNIOF_BOUNDARY_NONCONST(Aptr())[patchi];
                if (isA<directionMixedFvPatchVectorField>(pf))
                {
                    directionMixedFvPatchVectorField& dm =
                        refCast<directionMixedFvPatchVectorField>(pf);
                    vectorField n(dm.patch().nf());
                    dm.refValue() = vector::zero;
                    dm.refGrad() = vector::zero;
                    dm.valueFraction() = symmTensor::I - sqr(n);
                }
            }
            Aptr().correctBoundaryConditions();
        }
        volVectorField& A = Aptr();

        // ---------------------------------------------------------------
        // solve laplacian(A) = -curl(U)

        surfaceScalarField gammaOne
        (
            IOobject("gammaOne", runTime.timeName(), mesh),
            mesh,
            dimensionedScalar("one", dimless, 1.0)
        );

        dictionary solverDict = solverControls(mesh, AName);

        solveVectorPoisson(A, omega, lapScheme, gammaOne, solverDict, oc);

        // linear fields M (x - x0) which are compatible with the periodic
        // constraints. Their curls (orthonormal) span the representable mean
        // velocities.
        Info<<"    periodic constraints:"<<endl;
        LinearPotentialConstraints cons(mesh);
        List<tensor> Ms = linearPotentialBasis(cons);
        List<vector> linCurls(Ms.size());
        forAll(Ms, i)
        {
            const tensor& M = Ms[i];
            linCurls[i] = vector(M.zy()-M.yz(), M.xz()-M.zx(), M.yx()-M.xy());
        }

        if (harmonicCorrection)
        {
            Info<<"    harmonic correction:"<<endl;

            PtrList<volVectorField> basis;
            DynamicList<word> basisNames;

            // (a) linear fields M (x - x0), periodic by construction
            forAll(Ms, i)
            {
                const tensor& M = Ms[i];

                autoPtr<volVectorField> B(new volVectorField
                (
                    IOobject
                    (
                        AName+"_lin"+Foam::name(i),
                        runTime.timeName(),
                        mesh,
                        IOobject::NO_READ,
                        IOobject::NO_WRITE
                    ),
                    A
                ));

                UNIOF_INTERNALFIELD_NONCONST(B()) =
                    M & (UNIOF_INTERNALFIELD(mesh.C()) - cons.x0);

                forAll(B().boundaryField(), patchi)
                {
                    fvPatchVectorField& pf = UNIOF_BOUNDARY_NONCONST(B())[patchi];
                    if (hasBoundaryData(pf))
                    {
                        setPatchData
                        (
                            pf,
                            M & (pf.patch().Cf() - cons.x0),
                            M & vectorField(pf.patch().nf())
                        );
                    }
                }
                B().correctBoundaryConditions();

                OStringStream os;
                os<<"linear, M="<<M<<", x0="<<cons.x0;
                basisNames.append(word(os.str(), false));
                label bi=basis.size();
                basis.setSize(bi+1);
                basis.set(bi, B.ptr());
            }

            // (b) harmonic fields with tangential value e_j on one patch
            volVectorField zeroSrc
            (
                IOobject("zeroSrc", runTime.timeName(), mesh),
                mesh,
                dimensionedVector("zero", omega.dimensions(), vector::zero)
            );

            forAll(A.boundaryField(), patchk)
            {
                const word& pName = mesh.boundaryMesh()[patchk].name();

                if (!hasDirichletData(A.boundaryField()[patchk])) continue;
                if (harmonicPatches.valid() && !harmonicPatches().found(patchk)) continue;
                if (returnReduce(mesh.boundaryMesh()[patchk].size(), sumOp<label>())==0) continue;

                for (direction j=0; j<vector::nComponents; j++)
                {
                    vector ej(vector::zero);
                    ej[j]=1.0;

                    autoPtr<volVectorField> B(new volVectorField
                    (
                        IOobject
                        (
                            AName+"_H_"+pName+"_"+Foam::name(label(j)),
                            runTime.timeName(),
                            mesh,
                            IOobject::NO_READ,
                            IOobject::NO_WRITE
                        ),
                        A
                    ));
                    UNIOF_INTERNALFIELD_NONCONST(B()) = vector::zero;
                    forAll(B().boundaryField(), patchi)
                    {
                        fvPatchVectorField& pf = UNIOF_BOUNDARY_NONCONST(B())[patchi];
                        if (hasBoundaryData(pf))
                        {
                            setPatchData
                            (
                                pf,
                                vectorField(pf.size(), patchi==patchk ? ej : vector::zero),
                                vectorField(pf.size(), vector::zero)
                            );
                        }
                    }
                    B().correctBoundaryConditions();

                    Info<<"      harmonic field: A_t = "<<ej<<" on patch "<<pName<<endl;
                    solveVectorPoisson(B(), zeroSrc, lapScheme, gammaOne, solverDict, oc);

                    basisNames.append(word("harmonic, A_t="+Foam::name(ej)+" on "+pName, false));
                    label bi=basis.size();
                    basis.setSize(bi+1);
                    basis.set(bi, B.ptr());
                }
            }

            // (c) least squares fit of the residual U - curl(A)
            vectorField R0
            (
                UNIOF_INTERNALFIELD(U) - UNIOF_INTERNALFIELD(gaussCurl(A)())
            );

            int nb = basis.size();
            PtrList<vectorField> curls(nb);
            std::vector<double> norms(nb, 0.0);
            double maxNorm=0.0;
            forAll(basis, i)
            {
                curls.set(i, new vectorField(UNIOF_INTERNALFIELD(gaussCurl(basis[i])())));
                norms[i]=volL2(V, curls[i]);
                maxNorm=std::max(maxNorm, norms[i]);
            }

            DenseMatrix G(nb*nb, 0.0);
            std::vector<double> rhs(nb, 0.0);
            std::vector<bool> active(nb, false);
            for (int i=0; i<nb; i++)
            {
                active[i] = norms[i] > 1e-8*maxNorm && norms[i] > VSMALL;
            }
            for (int i=0; i<nb; i++)
            {
                if (!active[i]) continue;
                rhs[i] = gSum(V*(curls[i] & R0))/norms[i];
                for (int l=i; l<nb; l++)
                {
                    if (!active[l]) continue;
                    G[i*nb+l] = G[l*nb+i] =
                        gSum(V*(curls[i] & curls[l]))/(norms[i]*norms[l]);
                }
            }

            std::vector<double> coeff = symPinvSolve(nb, G, rhs, 1e-10);

            forAll(basis, i)
            {
                if (!active[i])
                {
                    Info<<"      "<<basisNames[i]<<": no curl, ignored"<<endl;
                    continue;
                }
                scalar c = coeff[i]/norms[i];
                Info<<"      "<<basisNames[i]<<": coefficient "<<c<<endl;
                addScaled(A, basis[i], c);
            }
        }

        // ---------------------------------------------------------------
        // defect correction: make the (wide stencil) Gauss curl of A
        // consistent with U.
        //
        // The compact laplacian and the Gauss curl do not match for small
        // scales: curl(laplacian^-1(curl(U))) reproduces a Fourier mode with
        // grid wave number kh only by the factor cos^2(kh/2). For smooth
        // fields this is negligible, but not for fields with energy at grid
        // scale (e.g. turbulent fluctuations). Iterate
        //   r = U - curl(A),  laplacian(dA) = -curl(r),  A += dA
        // (dA with homogeneous boundary data), accelerated by Anderson mixing.

        if (dc.maxIter>0)
        {
            Info<<"    defect correction:"<<endl;

            volVectorField dA
            (
                IOobject
                (
                    AName+"_defect",
                    runTime.timeName(),
                    mesh,
                    IOobject::NO_READ,
                    IOobject::NO_WRITE
                ),
                A
            );
            forAll(dA.boundaryField(), patchi)
            {
                fvPatchVectorField& pf = UNIOF_BOUNDARY_NONCONST(dA)[patchi];
                if (hasBoundaryData(pf))
                {
                    setPatchData
                    (
                        pf,
                        vectorField(pf.size(), vector::zero),
                        vectorField(pf.size(), vector::zero)
                    );
                }
            }

            scalar nUd = max(volL2(V, UNIOF_INTERNALFIELD(U)), VSMALL);
            auto relResidual = [&]()
            {
                return volL2
                (
                    V,
                    UNIOF_INTERNALFIELD(U) - UNIOF_INTERNALFIELD(gaussCurl(A)())
                ) / nUd;
            };
            Info<<"      initial relative residual "<<relResidual()<<endl;

            OuterControls ocInner = oc;
            ocInner.maxIter = 20; // dA only needs to be approximate
            ocInner.tol = 1e-6;

            // residual field r: the boundary values of U and of the
            // extrapolated curl(A) are not comparable (e.g. U=0 on walls),
            // so r is extrapolated (zero gradient) to non-coupled patches
            wordList rPatchTypes(mesh.boundary().size());
            wordList rActualPatchTypes(mesh.boundary().size());
            forAll(rPatchTypes, patchi)
            {
                const word& pt = mesh.boundaryMesh()[patchi].type();
                rActualPatchTypes[patchi] = pt;
                rPatchTypes[patchi] =
                    polyPatch::constraintType(pt) ?
                        pt : word(zeroGradientFvPatchVectorField::typeName);
            }
            volVectorField r
            (
                IOobject("r", runTime.timeName(), mesh),
                mesh,
                dimensionedVector("zero", U.dimensions(), vector::zero),
                rPatchTypes,
                rActualPatchTypes
            );

            andersonIterate<vector>(A, [&]()
            {
                UNIOF_INTERNALFIELD_NONCONST(r) =
                    UNIOF_INTERNALFIELD(U) - UNIOF_INTERNALFIELD(gaussCurl(A)());
                r.correctBoundaryConditions();
                volVectorField curlr
                (
                    IOobject("curlr", runTime.timeName(), mesh),
                    gaussCurl(r)
                );
                UNIOF_INTERNALFIELD_NONCONST(dA) = vector::zero;
                dA.correctBoundaryConditions();
                solveVectorPoisson(dA, curlr, lapScheme, gammaOne, solverDict, ocInner, false);
                addScaled(A, dA, 1.0);
            }, dc, "defect correction iterations", false);

            Info<<"      final relative residual "<<relResidual()<<endl;
        }

        // ---------------------------------------------------------------
        // harmonic correction: periodic through-flow, wall constants

        // ---------------------------------------------------------------
        // diagnostics

        volVectorField curlA(gaussCurl(A));
        vectorField res(UNIOF_INTERNALFIELD(curlA) - UNIOF_INTERNALFIELD(U));

        scalar L = mag(mesh.bounds().span());
        // reference magnitudes: the represented field U (or U - UMean).
        // If the fluctuation vanishes, refer to the full velocity field.
        scalar nU = volL2(V, UNIOF_INTERNALFIELD(U));
        scalar maxU = gMax(mag(UNIOF_INTERNALFIELD(U))());
        {
            scalar nUread = volL2(V, UNIOF_INTERNALFIELD(Uread));
            if (nU < 1e-6*nUread)
            {
                Info<<"    (velocity field is (almost) zero, residuals relative to "
                    <<UName<<")"<<endl;
                nU = nUread;
                maxU = gMax(mag(UNIOF_INTERNALFIELD(Uread))());
            }
        }
        nU = max(nU, VSMALL);
        maxU = max(maxU, VSMALL);
        scalar relRes = volL2(V, res)/nU;

        Info<<"    relative residual ||curl(A)-U||/||U|| = "<<relRes<<nl
            <<"    max|curl(A)-U| / max|U| = "<<gMax(mag(res)())/maxU<<nl
            <<"    ||div(A)|| L/||U|| = "
            <<volL2(V, UNIOF_INTERNALFIELD(gaussDiv(A)()))*L/nU<<nl
            <<"    ||div(U)|| L/||U|| = "
            <<volL2(V, UNIOF_INTERNALFIELD(gaussDiv(U)()))*L/nU<<endl;

        vector resMean = gSum(V*res)/gSum(V);
        scalar Urms = nU/std::sqrt(gSum(V));
        Info<<"    mean of curl(A)-U = "<<resMean<<endl;
        vector unrepMean = resMean;
        forAll(linCurls, i)
        {
            unrepMean -= (linCurls[i] & resMean)*linCurls[i];
        }
        if (mag(unrepMean) > 1e-3*Urms)
        {
            WarningIn("computeVectorPotential")
                << "the mean velocity "<<-unrepMean<<" is missing in curl(A)."
                << " A mean flow along a direction which is periodic in all directions"
                << " cannot be represented by a periodic vector potential."
                << endl;
        }

        if (relRes > 1e-2)
        {
            WarningIn("computeVectorPotential")
                << "large residual of curl(A) = U. Possible causes: in-/outflow boundaries"
                << " with default boundary conditions of "<<AName
                << " (provide a field "<<AName<<" with suitable tangential values),"
                << " multiply connected walls or a non-solenoidal field "<<UName<<"."
                << endl;
        }

        Info<<"    writing "<<AName<<endl;
        A.write();

        if (writeResidual)
        {
            volVectorField r
            (
                IOobject
                (
                    AName+"_curlResidual",
                    runTime.timeName(),
                    mesh,
                    IOobject::NO_READ,
                    IOobject::NO_WRITE
                ),
                curlA - U
            );
            r.write();
        }

        Info<<endl;
    }

    Info<< "End\n" << endl;
    return 0;
}

// ************************************************************************* //
