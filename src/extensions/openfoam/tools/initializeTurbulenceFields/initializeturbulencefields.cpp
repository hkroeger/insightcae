/*
 * Initialize the internal field of all turbulence quantity fields, which are
 * present in the latest time directory, from the velocity field U.
 *
 *   k       = 1.5 (I |U|)^2
 *   nut     = (nut/nu) nu
 *   epsilon = Cmu k^2 / nut
 *   omega   = k / nut
 *   nuTilda = chi nu, with chi^4/(chi^3+cv1^3) = nut/nu (Spalart-Allmaras)
 *   R       = 2/3 k I
 *
 * The boundary conditions are left as they are. The switches -k, -epsilon,
 * -omega, -nut, -nuTilda and -R exclude the respective field.
 *
 * With -wallCells, the cells next to wall patches and the wall face values
 * ("value" entry of wall function boundary conditions) are set consistent
 * with the log law. The friction velocity is estimated from the tangential
 * near-wall velocity (relative to the wall), assuming a constant y+
 * (-yPlus, default 300):
 *
 *   u_tau   = kappa |U_t| / ln(E y+)
 *   k       = u_tau^2 / sqrt(Cmu)
 *   epsilon = u_tau^3 / (kappa y)
 *   omega   = u_tau / (sqrt(Cmu) kappa y)
 *   nut     = kappa u_tau y                       (cell)
 *   nut_w   = nu (y+_w kappa/ln(E y+_w) - 1)      (wall face, y+_w = u_tau y/nu,
 *                                                  0 in the viscous sublayer)
 *
 * with y the wall distance of the cell centre. Cells with several wall faces
 * get the average. Only the patch fields of wall function type ("*WallFunction*")
 * get new face values, all other wall conditions (e.g. fixedValue 0) are kept.
 *
 * With -smooth <n>, the internal field of every initialized quantity is smoothed
 * by n sweeps of a face-interpolation/cell-average (Laplacian) filter. The
 * boundaries act as zero-gradient during the smoothing (coupled patches
 * exchange values); with -wallCells, the wall nearest cells are kept fixed,
 * so that the near-wall values blend smoothly into the interior.
 *
 * With -smoothU <n>, the internal field of the velocity is smoothed by n sweeps
 * of the same filter (boundaries zero-gradient, no cells fixed) before anything
 * is derived from it (Umin, wall values, turbulence quantities). The velocity
 * field U itself is not modified; -writeSmoothedU writes the smoothed velocity
 * as field USmoothed into the latest time directory (for inspection).
 */

#include "fvCFD.H"
#include "uniof.h"
#include "wallFvPatch.H"
#include <functional>
#include <type_traits>

using namespace Foam;


scalar readLastNumber(const dictionary& dict, const word& key)
{
    ITstream& is = dict.lookup(key);
    scalar v=-1;
    for (label i=0; i<is.size(); ++i)
    {
        if (is[i].isNumber()) v=is[i].number();
    }
    return v;
}


scalar readViscosity(const Time& runTime, const fvMesh& mesh)
{
    for (const word dn: { word("transportProperties"), word("physicalProperties") })
    {
        IOobject io(
            dn,
            runTime.constant(),
            mesh,
            IOobject::READ_IF_PRESENT,
            IOobject::NO_WRITE
            );
        if (UNIOF_HEADEROK(io, IOdictionary))
        {
            IOdictionary d(io);
            if (d.found("nu"))
            {
                scalar nu=readLastNumber(d, "nu");
                if (nu>0.)
                {
                    Info << "Read nu=" << nu << " from " << dn << endl;
                    return nu;
                }
            }
        }
    }

    FatalErrorIn("readViscosity")
        << "could not read the kinematic viscosity nu from constant/transportProperties"
           " or constant/physicalProperties. Please specify it with -nu."
        << abort(FatalError);
    return -1;
}


// n sweeps of Laplacian smoothing of the internal field; cells with
// fixedCell[i]==true keep their value
template<class Type>
void smoothField(
    GeometricField<Type, fvPatchField, volMesh>& fld,
    label nSweeps,
    const boolList& fixedCell )
{
    if (nSweeps<=0) return;

    typedef GeometricField<Type, fvPatchField, volMesh> FieldType;
    const fvMesh& mesh = fld.mesh();

    // work copy: zero gradient on all non-coupled patches
    wordList types(fld.boundaryField().size());
    forAll(types, pi)
    {
        types[pi] = fld.boundaryField()[pi].coupled() ?
                        word(fld.boundaryField()[pi].type())
                      : word(zeroGradientFvPatchField<Type>::typeName);
    }
    FieldType sf(
        IOobject(fld.name()+"_smooth", mesh.time().timeName(), mesh,
                 IOobject::NO_READ, IOobject::NO_WRITE),
        fld, types );

    Field<Type>& sfi = UNIOF_INTERNALFIELD_NONCONST(sf);
    const Field<Type> orig(sfi);

    for (label s=0; s<nSweeps; ++s)
    {
        sf.correctBoundaryConditions();
        tmp<FieldType> avg = fvc::average(fvc::interpolate(sf));
        sfi = UNIOF_INTERNALFIELD(avg());
        forAll(sfi, i)
        {
            if (fixedCell[i]) sfi[i]=orig[i];
        }
    }

    UNIOF_INTERNALFIELD_NONCONST(fld) = sfi;
}


// solve chi^4/(chi^3+cv1^3) = r for chi (Spalart-Allmaras: nut = nuTilda fv1)
scalar SAchi(scalar r)
{
    const scalar cv1=7.1, cv13=pow3(cv1);
    scalar chi = r + cv1;
    for (int i=0; i<100; ++i)
    {
        scalar f = pow4(chi) - r*(pow3(chi)+cv13);
        scalar df = 4.*pow3(chi) - 3.*r*sqr(chi);
        scalar dchi = f/df;
        chi -= dchi;
        if (mag(dchi) < 1e-12*chi) break;
    }
    return chi;
}


int main(int argc, char* argv[])
{
    UNIOF_ADDOPT(argList, "I", "scalar", "turbulence intensity (default 0.05)");
    UNIOF_ADDOPT(argList, "nutByNu", "scalar", "turbulent viscosity ratio nut/nu (default 10)");
    UNIOF_ADDOPT(argList, "nu", "scalar",
                 "kinematic viscosity (default: read from constant/transportProperties"
                 " or constant/physicalProperties)");
    UNIOF_ADDOPT(argList, "Umin", "scalar",
                 "lower velocity magnitude limit for the turbulence quantities"
                 " (default: 1% of the maximum velocity magnitude)");
    UNIOF_ADDOPT(argList, "yPlus", "scalar",
                 "assumed y+ of the wall nearest cells, used with -wallCells (default 300)");
    argList::validOptions.insert("wallCells", "");
    UNIOF_ADDOPT(argList, "smooth", "label",
                 "number of Laplacian smoothing sweeps of the turbulence quantities (default 0: none)");
    UNIOF_ADDOPT(argList, "smoothU", "label",
                 "number of Laplacian smoothing sweeps of the velocity field before it is used"
                 " (default 0: none)");
    argList::validOptions.insert("writeSmoothedU", "");

    // switches: exclude fields
    argList::validOptions.insert("k", "");
    argList::validOptions.insert("epsilon", "");
    argList::validOptions.insert("omega", "");
    argList::validOptions.insert("nut", "");
    argList::validOptions.insert("nuTilda", "");
    argList::validOptions.insert("R", "");

# include "setRootCase.H"
# include "createTime.H"

    // work on the latest time
    {
        instantList times = runTime.times();
        if (times.size())
        {
            runTime.setTime(times.last(), times.size()-1);
        }
    }

# include "createMesh.H"

    scalar I=0.05;
    UNIOF_OPTIONREADIFPRESENT(args, "I", I);
    scalar nutByNu=10.;
    UNIOF_OPTIONREADIFPRESENT(args, "nutByNu", nutByNu);

    scalar nu=-1;
    if (!UNIOF_OPTIONREADIFPRESENT(args, "nu", nu))
    {
        nu=readViscosity(runTime, mesh);
    }

    volVectorField U(
        IOobject(
            "U",
            runTime.timeName(),
            mesh,
            IOobject::MUST_READ,
            IOobject::NO_WRITE
            ),
        mesh
    );

    // smooth the velocity before deriving anything from it
    // (only the in-memory copy, the file U stays untouched)
    {
        label nSmoothU=0;
        UNIOF_OPTIONREADIFPRESENT(args, "smoothU", nSmoothU);
        if (nSmoothU>0)
        {
            Info << "Smoothing the velocity field by " << nSmoothU << " sweeps" << endl;
            // boundary values are kept: correcting them could require
            // other fields (e.g. phi), which are not available here
            smoothField(U, nSmoothU, boolList(mesh.nCells(), false));
        }

        if (UNIOF_OPTIONFOUND(args, "writeSmoothedU"))
        {
            if (nSmoothU<=0)
            {
                WarningIn("main")
                    << "-writeSmoothedU given without -smoothU: writing the unsmoothed velocity"
                    << endl;
            }
            volVectorField Us(
                IOobject(
                    "USmoothed",
                    runTime.timeName(),
                    mesh,
                    IOobject::NO_READ,
                    IOobject::NO_WRITE
                    ),
                U
                );
            Info << "Writing field USmoothed" << endl;
            Us.write();
        }
    }

    scalar Umin=-1;
    if (!UNIOF_OPTIONREADIFPRESENT(args, "Umin", Umin))
    {
        // include the boundary values (e.g. the inlet velocity), in case
        // the internal field is still at rest
        scalar Umax=max(mag(UNIOF_INTERNALFIELD(U)));
        forAll(U.boundaryField(), pi)
        {
            if (U.boundaryField()[pi].size())
                Umax=max(Umax, max(mag(U.boundaryField()[pi])));
        }
        reduce(Umax, maxOp<scalar>());
        Umin=1e-2*Umax;
    }
    Umin=max(Umin, SMALL);

    const scalar Cmu=0.09;
    const scalar nut=nutByNu*nu;

    Info << "Turbulence intensity I=" << I
         << ", nut/nu=" << nutByNu
         << ", nu=" << nu
         << ", nut=" << nut
         << ", Umin=" << Umin
         << " (time " << runTime.timeName() << ")" << endl;

    auto kOf = [&](const vector& u)
    {
        return 1.5*sqr(I)*max(magSqr(u), sqr(Umin));
    };


    // values in the wall nearest cells (averaged) and on the wall faces
    struct WallValues
    {
        scalarField cellSum;
        List<scalarField> face; // per patch, empty if not to be set
        WallValues(const fvMesh& mesh)
            : cellSum(mesh.nCells(), 0.), face(mesh.boundary().size())
        {}
    };

    const bool wallCells = UNIOF_OPTIONFOUND(args, "wallCells");
    scalar yPlus=300.;
    UNIOF_OPTIONREADIFPRESENT(args, "yPlus", yPlus);
    label nSmooth=0;
    UNIOF_OPTIONREADIFPRESENT(args, "smooth", nSmooth);

    labelList nWallFaces(mesh.nCells(), 0);
    WallValues kW(mesh), epsilonW(mesh), omegaW(mesh), nutW(mesh), nuTildaW(mesh);

    if (wallCells)
    {
        const scalar kappa=0.41, E=9.8;
        const scalar yPlusLam = [&]()
        {
            scalar ypl=11.0;
            for (int i=0; i<10; ++i) ypl=Foam::log(max(E*ypl, 1.0))/kappa;
            return ypl;
        }();

        Info << "Initializing the wall nearest cells, assumed y+=" << yPlus << endl;

        const volVectorField& C = mesh.C();
        scalar ymin=GREAT, ymax=0, utmin=GREAT, utmax=0;

        forAll(mesh.boundary(), pi)
        {
            const fvPatch& patch = mesh.boundary()[pi];
            if (!isA<wallFvPatch>(patch)) continue;

            auto& fc = patch.faceCells();
            const vectorField nf(patch.nf());
            const vectorField& Cf = patch.Cf();
            const fvPatchVectorField& Uw = U.boundaryField()[pi];

            for (WallValues* w: {&kW, &epsilonW, &omegaW, &nutW})
                w->face[pi].setSize(patch.size(), 0.);

            forAll(fc, fi)
            {
                label ci=fc[fi];
                scalar y=max(mag(nf[fi] & (C[ci]-Cf[fi])), SMALL);
                vector Ur=U[ci]-Uw[fi];
                Ur -= nf[fi]*(nf[fi] & Ur);
                scalar Ut=max(mag(Ur), Umin);

                scalar utau=kappa*Ut/Foam::log(E*yPlus);
                scalar kv=sqr(utau)/Foam::sqrt(Cmu);
                scalar epsv=pow3(utau)/(kappa*y);
                scalar omegav=utau/(Foam::sqrt(Cmu)*kappa*y);
                scalar nutc=kappa*utau*y;
                scalar ypw=utau*y/nu;
                scalar nutw= ypw>yPlusLam ? nu*(ypw*kappa/Foam::log(E*ypw)-1.) : 0.;

                nWallFaces[ci]++;
                kW.cellSum[ci]+=kv;
                epsilonW.cellSum[ci]+=epsv;
                omegaW.cellSum[ci]+=omegav;
                nutW.cellSum[ci]+=nutc;
                nuTildaW.cellSum[ci]+=SAchi(nutc/nu)*nu;

                kW.face[pi][fi]=kv;
                epsilonW.face[pi][fi]=epsv;
                omegaW.face[pi][fi]=omegav;
                nutW.face[pi][fi]=nutw;

                ymin=min(ymin, y); ymax=max(ymax, y);
                utmin=min(utmin, utau); utmax=max(utmax, utau);
            }
        }

        label nwc=0;
        forAll(nWallFaces, ci) if (nWallFaces[ci]) nwc++;
        reduce(nwc, sumOp<label>());
        reduce(ymin, minOp<scalar>()); reduce(ymax, maxOp<scalar>());
        reduce(utmin, minOp<scalar>()); reduce(utmax, maxOp<scalar>());
        Info << "  " << nwc << " wall nearest cells";
        if (nwc)
            Info << ", wall distance " << ymin << " ... " << ymax
                 << ", u_tau " << utmin << " ... " << utmax;
        Info << endl;
    }


    // cells kept fixed during smoothing
    boolList fixedCell(mesh.nCells(), false);
    if (wallCells)
    {
        forAll(nWallFaces, ci) fixedCell[ci] = nWallFaces[ci]>0;
    }
    if (nSmooth>0)
    {
        Info << "Smoothing the turbulence quantities by " << nSmooth << " sweeps"
             << (wallCells ? " (wall nearest cells fixed)" : "") << endl;
    }


    auto setWallValues = [&](auto& fld, const WallValues& w, auto toValue)
    {
        if (!wallCells) return;

        auto& fi = UNIOF_INTERNALFIELD_NONCONST(fld);
        forAll(nWallFaces, ci)
        {
            if (nWallFaces[ci])
                fi[ci]=toValue(w.cellSum[ci]/scalar(nWallFaces[ci]));
        }

        auto& bf = UNIOF_BOUNDARY_NONCONST(fld);
        forAll(bf, pi)
        {
            if (w.face[pi].size()
                && word(bf[pi].type()).find("WallFunction")!=std::string::npos)
            {
                Info << "  setting wall values of " << fld.name()
                     << " on patch " << mesh.boundary()[pi].name()
                     << " (" << bf[pi].type() << ")" << endl;
                forAll(w.face[pi], fi2)
                    bf[pi][fi2]=toValue(w.face[pi][fi2]);
            }
        }
    };


    // the type tag (null pointer) selects the field type of the header check
    auto present = [&](const word& fldName, auto* typeTag)
    {
        typedef std::remove_pointer_t<decltype(typeTag)> FieldType;
        if (UNIOF_OPTIONFOUND(args, fldName))
        {
            Info << "Skipping field " << fldName << " (excluded)" << endl;
            return false;
        }
        IOobject io(
            fldName,
            runTime.timeName(),
            mesh,
            IOobject::READ_IF_PRESENT,
            IOobject::NO_WRITE
            );
        return bool( UNIOF_HEADEROK(io, FieldType) );
    };

    auto doFor = [&](const word& fldName,
                     std::function<scalar(const vector&)> func,
                     const WallValues& w)
    {
        if (present(fldName, static_cast<volScalarField*>(nullptr)))
        {
            volScalarField fld(
                IOobject(
                    fldName,
                    runTime.timeName(),
                    mesh,
                    IOobject::MUST_READ,
                    IOobject::AUTO_WRITE
                    ),
                mesh
                );

            scalarField& fi = UNIOF_INTERNALFIELD_NONCONST(fld);
            forAll(fi, i)
            {
                fi[i]=func(U[i]);
            }

            setWallValues(fld, w, [](scalar v) { return v; });
            smoothField(fld, nSmooth, fixedCell);

            Info << "Writing field " << fldName
                 << " (min " << gMin(fi) << ", max " << gMax(fi) << ")" << endl;
            fld.write();
        }
    };

    doFor("k", kOf, kW);

    doFor("epsilon", [&](const vector& u)
          {
              return Cmu*sqr(kOf(u))/nut;
          }, epsilonW);

    doFor("omega", [&](const vector& u)
          {
              return kOf(u)/nut;
          }, omegaW);

    doFor("nut", [&](const vector&)
          {
              return nut;
          }, nutW);

    {
        scalar nuTilda=SAchi(nutByNu)*nu;
        doFor("nuTilda", [&](const vector&)
              {
                  return nuTilda;
              }, nuTildaW); // no face values: SA wall condition kept
    }

    if (present("R", static_cast<volSymmTensorField*>(nullptr)))
    {
        volSymmTensorField R(
            IOobject(
                "R",
                runTime.timeName(),
                mesh,
                IOobject::MUST_READ,
                IOobject::AUTO_WRITE
                ),
            mesh
            );

        symmTensorField& Ri = UNIOF_INTERNALFIELD_NONCONST(R);
        forAll(Ri, i)
        {
            scalar d=2./3.*kOf(U[i]);
            Ri[i]=symmTensor(d, 0, 0, d, 0, d);
        }

        setWallValues(R, kW, [](scalar kv)
                      {
                          scalar d=2./3.*kv;
                          return symmTensor(d, 0, 0, d, 0, d);
                      });

        smoothField(R, nSmooth, fixedCell);

        Info << "Writing field R" << endl;
        R.write();
    }

    Info << "End." << endl;
}
