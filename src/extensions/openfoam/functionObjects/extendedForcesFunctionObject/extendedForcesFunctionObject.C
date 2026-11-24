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
 *
 */

#include "fvCFD.H"
#include "extendedForcesFunctionObject.H"

#if OF_VERSION>=040000 //defined(OFdev)||defined(OFplus)||defined(OFesi1806)
#include "functionObject.H"
#else
#include "OutputFilterFunctionObject.H"
#endif

#include "wallFvPatch.H"
#include "addToRunTimeSelectionTable.H"

#if OF_VERSION>=060500
#include "porosityModel.H"
#include "turbulentTransportModel.H"
#include "turbulentFluidThermoModel.H"
#if OF_VERSION<060600
#include "phaseSystemModels/twoPhaseEuler/twoPhaseSystem/lnInclude/twoPhaseSystem.H"
#include "phaseCompressibleTurbulenceModel.H"
#endif
#endif


#include "uniof.h"

#include <vector>

namespace Foam
{







void extendedForces::createFields()
{
  const fvMesh& mesh = static_cast<const fvMesh&>(obr_);
  
  for (auto& f: std::vector<std::pair<volVectorField*&, word> >(
        { {pressureForce_, "pressureForce"}, {viscousForce_, "viscousForce"} } ) )
  {
      if (mesh.foundObject<volVectorField>(f.second))
      {
          Info<<"    retrieving field "<<f.second<<endl;
          f.first = const_cast<volVectorField*>(&mesh.lookupObject<volVectorField>(f.second));
      }
      else
      {
          Info<<"    creating field "<<f.second<<endl;
          f.first = &mesh.objectRegistry::store
          (
              new volVectorField
              (
               IOobject
               (
                 f.second,
                 mesh.time().timeName(),
                 mesh,
                 IOobject::NO_READ,
                 IOobject::AUTO_WRITE
               ),
               mesh,
               dimensionedVector(f.second, dimPressure, vector::zero),
               calculatedFvPatchField<vector>::typeName
              )
          );
      }
  }
}




#if OF_VERSION>=040000 //(defined(OFplus)||defined(OFdev)||defined(OFesi1806))
//- Construct for given objectRegistry and dictionary.
//  Allow the possibility to load fields from files
extendedForces::extendedForces
(
    const word& name,
    const Time& time,
    const dictionary& dict
#if OF_VERSION<060000
    ,
    const bool readFields
    #endif
)
: functionObjects::forces
  (
    name, time, dict
#if OF_VERSION<060000
    , readFields
#endif
  ),
  forceSource(name)
#if OF_VERSION>=060500
  , phaseName_(dict.lookupOrDefault<word>("phase", word::null))
#endif
{
    if (dict.found("maskField"))
    {
        masking_=Mask(name, dict);
    }
  createFields();
}
#endif


tmp<volScalarField> extendedForces::Mask::operator()(const fvMesh& mesh) const
{
    tmp<volScalarField> mask(
        new volScalarField(
            mesh.lookupObject<volScalarField>(maskFieldName_)
            ) );

    if (maskThreshold_!=boost::none)
    {
        UNIOF_TMP_NONCONST(mask) = pos(mask() - maskThreshold_.value());
    }

    return mask;
}

extendedForces::Mask::Mask(const word& name, const dictionary& dict)
{
    maskFieldName_=dict.lookupOrDefault<word>("maskField", "");
    Info<<name<<": Masking force integration with field "<<maskFieldName_<<endl;
    if (dict.found("maskThreshold"))
    {
        auto thr=readScalar(dict.lookup("maskThreshold"));
        Info<<name<<": sharpening mask at threshold thr= "<<thr<<endl;
        maskThreshold_=thr;
    }
}

//- Construct for given objectRegistry and dictionary.
//  Allow the possibility to load fields from files
extendedForces::extendedForces
(
    const word& name,
    const objectRegistry& obr,
    const dictionary& dict
    #if OF_VERSION<040000 //not (defined(OFplus)||defined(OFdev)||defined(OFesi1806))
    ,
    const bool loadFromFiles
    #endif
    #if OF_VERSION>=010700 && OF_VERSION<=060000
    ,
    const bool readFields
    #endif
)
:
#if OF_VERSION>=040000 //(defined(OFplus)||defined(OFdev)||defined(OFesi1806))
 functionObjects::
#endif
 forces(name, obr, dict
#if OF_VERSION<040000 //not (defined(OFplus)||defined(OFdev)||defined(OFesi1806))
      , loadFromFiles
#endif
#if OF_VERSION>=010700 && OF_VERSION<=060000
	  , readFields
#endif
	),
  forceSource(name)
#if OF_VERSION>=060500
    , phaseName_(dict.lookupOrDefault<word>("phase", word::null))
#endif

{
    if (dict.found("maskField"))
    {
        masking_=Mask(name, dict);
    }

    createFields();
}





#if OF_VERSION>=010700 && OF_VERSION<040000
//- Construct from components
extendedForces::extendedForces
(
    const word& name,
    const objectRegistry& obr,
    const labelHashSet& patchSet,
    const word& pName,
    const word& UName,
    const word& rhoName,
    const scalar rhoInf,
    const scalar pRef,
    const coordinateSystem& coordSys
)
: forces(name, obr, patchSet, pName, UName, rhoName, rhoInf, pRef, coordSys),
  forceSource(name)
{
  createFields();
}
#endif



tmp<volSymmTensorField> extendedForces::extendedDevRhoReff() const
{
#if OF_VERSION>=060500
    typedef compressible::turbulenceModel cmpTurbModel;
    typedef incompressible::turbulenceModel icoTurbModel;

    const auto& U = lookupObject<volVectorField>(UName_);

#if OF_VERSION>=060600
    // Euler multiphase solvers: per-phase turbulence model
    // (base class lookup, works without linking a phase system library)
    if (!phaseName_.empty())
    {
        const word phaseTurbName
            = IOobject::groupName(cmpTurbModel::propertiesName, phaseName_);

        if (!foundObject<cmpTurbModel>(phaseTurbName))
        {
            FatalErrorIn("extendedForces::extendedDevRhoReff")
                << "could not find turbulence model " << phaseTurbName
                << " of phase " << phaseName_ << endl
                << abort(FatalError);
        }

        return lookupObject<cmpTurbModel>(phaseTurbName).devRhoReff();
    }
#endif

    if (foundObject<cmpTurbModel>(cmpTurbModel::propertiesName))
    {
        const cmpTurbModel& turb =
            lookupObject<cmpTurbModel>(cmpTurbModel::propertiesName);

        return turb.devRhoReff(U);
    }
    else if (foundObject<icoTurbModel>(icoTurbModel::propertiesName))
    {
        const incompressible::turbulenceModel& turb =
            lookupObject<icoTurbModel>(icoTurbModel::propertiesName);

        return rho()*turb.devReff(U);
    }
    else if (foundObject<fluidThermo>(fluidThermo::dictName))
    {
        const fluidThermo& thermo =
            lookupObject<fluidThermo>(fluidThermo::dictName);

        return -thermo.mu()*dev(twoSymm(fvc::grad(U)));
    }
    else if (foundObject<transportModel>("transportProperties"))
    {
        const transportModel& laminarT =
            lookupObject<transportModel>("transportProperties");

        return -rho()*laminarT.nu()*dev(twoSymm(fvc::grad(U)));
    }
    else if (foundObject<dictionary>("transportProperties"))
    {
        const dictionary& transportProperties =
            lookupObject<dictionary>("transportProperties");

        dimensionedScalar nu("nu", dimViscosity, transportProperties);

        return -rho()*nu*dev(twoSymm(fvc::grad(U)));
    }
#if OF_VERSION<060600
    else if (foundObject<twoPhaseSystem>("phaseProperties"))
    {
        const auto& tps =
            lookupObject<twoPhaseSystem>("phaseProperties");

        const phaseModel *ps=nullptr;

        if (tps.phase1().name()==phaseName_)
        {
            ps=&tps.phase1();
        }
        else if (tps.phase2().name()==phaseName_)
        {
            ps=&tps.phase2();
        }
        else
            FatalErrorIn("extendedForces::extendedDevRhoReff")
                << "could not find phase " << phaseName_ << endl
                << abort(FatalError);

        return ps->turbulence().devRhoReff();
    }
#endif
    else
    {
        FatalErrorInFunction
            << "No valid model for viscous stress calculation"
            << exit(FatalError);

        return volSymmTensorField::null();
    }
}


bool extendedForces::read(const dictionary& dict)
{
    phaseName_ = dict.lookupOrDefault<word>("phase", word::null);
    return forces::read(dict);
}


#if OF_VERSION>=060600

// same as forces::calcForcesMoments, but uses the viscous stress from
// extendedDevRhoReff (supports multiphase systems)
void extendedForces::calcForcesMoments()
{
    initialise();

    reset();

    const point& origin = coordSysPtr_->origin();

    if (directForceDensity_)
    {
        const auto& fD = lookupObject<volVectorField>(fDName_);
        const auto& fDb = fD.boundaryField();

        const auto& Sfb = mesh_.Sf().boundaryField();
        const auto& magSfb = mesh_.magSf().boundaryField();
        const auto& Cb = mesh_.C().boundaryField();

        for (const label patchi : patchIDs_)
        {
            const vectorField Md(Cb[patchi] - origin);

            // Pressure force = surfaceUnitNormal*(surfaceNormal & forceDensity)
            const vectorField fP
            (
                Sfb[patchi]/magSfb[patchi]
               *(
                    Sfb[patchi] & fDb[patchi]
                )
            );

            // Viscous force (total force minus pressure fP)
            const vectorField fV(magSfb[patchi]*fDb[patchi] - fP);

            addToPatchFields(patchi, Md, fP, fV);
        }
    }
    else
    {
        const auto& p = lookupObject<volScalarField>(pName_);
        const auto& pb = p.boundaryField();

        const auto& Sfb = mesh_.Sf().boundaryField();
        const auto& Cb = mesh_.C().boundaryField();

        tmp<volSymmTensorField> tdevRhoReff = extendedDevRhoReff();
        const auto& devRhoReffb = tdevRhoReff().boundaryField();

        // Scale pRef by density for incompressible simulations
        const scalar rhoRef = rho(p);
        const scalar pRef = pRef_/rhoRef;

        for (const label patchi : patchIDs_)
        {
            const vectorField Md(Cb[patchi] - origin);

            const vectorField fP(rhoRef*Sfb[patchi]*(pb[patchi] - pRef));

            const vectorField fV(Sfb[patchi] & devRhoReffb[patchi]);

            addToPatchFields(patchi, Md, fP, fV);
        }
    }

    if (porosity_)
    {
        const auto& U = lookupObject<volVectorField>(UName_);
        const volScalarField rho(this->rho());
        const volScalarField mu(this->mu());

        const UPtrList<const porosityModel> models
        (
            obr_.csorted<porosityModel>()
        );

        if (models.empty())
        {
            WarningInFunction
                << "Porosity effects requested, "
                << "but no porosity models found in the database"
                << endl;
        }

        for (const porosityModel& mdl : models)
        {
            // Non-const access required if mesh is changing
            auto& pm = const_cast<porosityModel&>(mdl);

            const vectorField fPTot(pm.force(U, rho, mu));

            for (const label zonei : pm.cellZoneIDs())
            {
                const cellZone& cZone = mesh_.cellZones()[zonei];

                const vectorField d(mesh_.C(), cZone);
                const vectorField fP(fPTot, cZone);
                const vectorField Md(d - origin);

                addToInternalField(cZone, Md, fP);
            }
        }
    }

    reduce(sumPatchForcesP_, sumOp<vector>());
    reduce(sumPatchForcesV_, sumOp<vector>());
    reduce(sumPatchMomentsP_, sumOp<vector>());
    reduce(sumPatchMomentsV_, sumOp<vector>());
    reduce(sumInternalForces_, sumOp<vector>());
    reduce(sumInternalMoments_, sumOp<vector>());
}

#elif OF_VERSION>=060500

void extendedForces::calcForcesMoment()
{
    initialise();

    resetFields();

    const point& origin = coordSysPtr_->origin();

    if (directForceDensity_)
    {
        const volVectorField& fD = lookupObject<volVectorField>(fDName_);

        const surfaceVectorField::Boundary& Sfb = mesh_.Sf().boundaryField();

        for (const label patchi : patchSet_)
        {
            vectorField Md(mesh_.C().boundaryField()[patchi] - origin);

            scalarField sA(mag(Sfb[patchi]));

            // Normal force = surfaceUnitNormal*(surfaceNormal & forceDensity)
            vectorField fN
                (
                    Sfb[patchi]/sA
                    *(
                        Sfb[patchi] & fD.boundaryField()[patchi]
                        )
                    );

            // Tangential force (total force minus normal fN)
            vectorField fT(sA*fD.boundaryField()[patchi] - fN);

            // Porous force
            vectorField fP(Md.size(), Zero);

            addToFields(patchi, Md, fN, fT, fP);

            applyBins(Md, fN, fT, fP, mesh_.C().boundaryField()[patchi]);
        }
    }
    else
    {
        const volScalarField& p = lookupObject<volScalarField>(pName_);

        const surfaceVectorField::Boundary& Sfb = mesh_.Sf().boundaryField();

        tmp<volSymmTensorField> tdevRhoReff = extendedDevRhoReff();
        const volSymmTensorField::Boundary& devRhoReffb
            = tdevRhoReff().boundaryField();

        // Scale pRef by density for incompressible simulations
        scalar pRef = pRef_/rho(p);

        for (const label patchi : patchSet_)
        {
            vectorField Md(mesh_.C().boundaryField()[patchi] - origin);

            vectorField fN
                (
                    rho(p)*Sfb[patchi]*(p.boundaryField()[patchi] - pRef)
                    );

            vectorField fT(Sfb[patchi] & devRhoReffb[patchi]);

            vectorField fP(Md.size(), Zero);

            addToFields(patchi, Md, fN, fT, fP);

            applyBins(Md, fN, fT, fP, mesh_.C().boundaryField()[patchi]);
        }
    }

    if (porosity_)
    {
        const volVectorField& U = lookupObject<volVectorField>(UName_);
        const volScalarField rho(this->rho());
        const volScalarField mu(this->mu());

        const HashTable<const porosityModel*> models =
            obr_.lookupClass<porosityModel>();

        if (models.empty())
        {
            WarningInFunction
                << "Porosity effects requested, but no porosity models found "
                << "in the database"
                << endl;
        }

        forAllConstIters(models, iter)
        {
            // Non-const access required if mesh is changing
            porosityModel& pm = const_cast<porosityModel&>(*iter());

            vectorField fPTot(pm.force(U, rho, mu));

            const labelList& cellZoneIDs = pm.cellZoneIDs();

            for (const label zonei : cellZoneIDs)
            {
                const cellZone& cZone = mesh_.cellZones()[zonei];

                const vectorField d(mesh_.C(), cZone);
                const vectorField fP(fPTot, cZone);
                const vectorField Md(d - origin);

                const vectorField fDummy(Md.size(), Zero);

                addToFields(cZone, Md, fDummy, fDummy, fP);

                applyBins(Md, fDummy, fDummy, fP, d);
            }
        }
    }

    Pstream::listCombineGather(force_, plusEqOp<vectorField>());
    Pstream::listCombineGather(moment_, plusEqOp<vectorField>());
    Pstream::listCombineScatter(force_);
    Pstream::listCombineScatter(moment_);
}
#endif // OF_VERSION>=060600 / >=060500
#else
    return forces::devRhoReff();
}
#endif


#if OF_VERSION>=040000
bool
#else
void 
#endif
extendedForces::execute()
{
//   const fvMesh& mesh = static_cast<const fvMesh&>(obr_);

  forces::execute();

#ifndef OF16ext
  initialise();
#endif
  
#if OF_VERSION<040000
  if (!active_)
  {
      return;
  }
#endif
  
  if (directForceDensity_)
  {
    WarningIn("extendedForces::execute") << "direct force density unsupported!" << endl;
  }
  else
  {
    const volVectorField& U = obr_.lookupObject<volVectorField>(UName_);
    const volScalarField& p = obr_.lookupObject<volScalarField>(pName_);
    
    const fvMesh& mesh = U.mesh();


    tmp<volSymmTensorField> tdevRhoReff = extendedDevRhoReff();

    // Scale pRef by density for incompressible simulations
    scalar pRef = pRef_/rho(p);

    pr_force_ = vector::zero;
    vi_force_ = vector::zero;
    po_force_ = vector::zero;
    pr_moment_ = vector::zero;
    vi_moment_ = vector::zero;
    po_moment_ = vector::zero;

    volScalarField mask(
        IOobject(
            "mask", mesh
            ),
        mesh,
        dimensionedScalar("1", dimless, 1.));
    if (masking_!=boost::none)
    {
        mask=masking_.value()(mesh);
    }

    //forAllConstIter(labelHashSet, patchSet_, iter)
    forAll(mesh.boundaryMesh(), patchI)
    {
      if (isA<wallFvPatch>(mesh.boundary()[patchI]))
      {
        scalarField bmask = mask.boundaryField()[patchI];

        const vectorField& Sfb = mesh.Sf().boundaryField()[patchI];
        const vectorField nfb ( Sfb / mesh.magSf().boundaryField()[patchI] );

        const symmTensorField& devRhoReffb
            = tdevRhoReff().boundaryField()[patchI];

        UNIOF_BOUNDARY_NONCONST(*pressureForce_)[patchI]
#if OF_VERSION>=040000
        =
#else
        ==
#endif
        (
            rho(p)*nfb*(p.boundaryField()[patchI] - pRef)
        );

        UNIOF_BOUNDARY_NONCONST(*viscousForce_)[patchI]
#if OF_VERSION>=040000
        =
#else
        ==
#endif
        (
            nfb & devRhoReffb
        );
        
        if ( masking_!=boost::none &&
#if OF_VERSION>=060600
             patchIDs_.contains(patchI)
#else
             patchSet_.found(patchI)
#endif
             )
        {
            vectorField Md
            (
                mesh.C().boundaryField()[patchI] -
#if defined(OF_FORK_extend)
                  CofR_
#elif (OF_VERSION>=060505)
                  coordSysPtr_().origin()
#else
                  coordSys_.origin()
#endif
            );

            vectorField fN
            (
                bmask*rho(p)*Sfb*(p.boundaryField()[patchI] - pRef)
            );

            vectorField fT(bmask*(Sfb & devRhoReffb));

            vectorField fP(Md.size(), vector::zero);
            
            pr_force_ += sum(fN);
            vi_force_ += sum(fT);
            po_force_ += sum(fP);
            pr_moment_ += sum(Md^fN);
            vi_moment_ += sum(Md^fT);
            po_moment_ += sum(Md^fP);

        }
      }

    }
    
    Pstream::combineGather(pr_force_, plusEqOp<vector>());
    Pstream::combineGather(vi_force_, plusEqOp<vector>());
    Pstream::combineGather(po_force_, plusEqOp<vector>());
    Pstream::combineGather(pr_moment_, plusEqOp<vector>());
    Pstream::combineGather(vi_moment_, plusEqOp<vector>());
    Pstream::combineGather(po_moment_, plusEqOp<vector>());
    Pstream::combineScatter(pr_force_);
    Pstream::combineScatter(vi_force_);
    Pstream::combineScatter(po_force_);
    Pstream::combineScatter(pr_moment_);
    Pstream::combineScatter(vi_moment_);
    Pstream::combineScatter(po_moment_);
  }
  
#if OF_VERSION>=040000
  return true;
#endif
}



#if OF_VERSION>=040000
bool
#else
void 
#endif 
extendedForces::end()
{
#if OF_VERSION>=040000
  return
#endif    
  Foam::
#if OF_VERSION>=040000
  functionObjects::
#endif    
  forces::end();
}




#if OF_VERSION>=040000
bool
#else
void 
#endif
extendedForces::write()
{
//   const fvMesh& mesh = static_cast<const fvMesh&>(obr_);

  forces::write();
  
#if OF_VERSION<040000
  if (!active_)
  {
      return;
  }
#endif

  if (masking_!=boost::none)
  {
    const volVectorField& U = obr_.lookupObject<volVectorField>(UName_);
    const fvMesh& mesh = U.mesh();
    
    if (!masking_.value().maskedForceFile_.valid())
    {
        if (Pstream::master())
        {
            fileName outdir;
            
            word startTimeName =
                mesh.time().timeName(mesh.time().startTime().value());

            if (Pstream::parRun())
            {
                // Put in undecomposed case (Note: gives problems for
                // distributed data running)
                outdir = mesh.time().path()/".."/"postProcessing"/(name()+"_masked")/startTimeName;
            }
            else
            {
                outdir = mesh.time().path()/"postProcessing"/(name()+"_masked")/startTimeName;
            }

            // Create directory if does not exist.
            mkDir(outdir);

            // Open new file at start up
#if OF_VERSION>=040000
            masking_.value().maskedForceFile_.reset(new OFstream(outdir/"force.dat"));
            masking_.value().maskedForceFile2_.reset(new OFstream(outdir/"moment.dat"));
#else
            masking_.value().maskedForceFile_.reset(new OFstream(outdir/"forces.dat"));
#endif
        }
    }
    
    if (Pstream::master()) {
#if OF_VERSION>=040000
    masking_.value().maskedForceFile_() << obr_.time().value()
            << tab << (pr_force_+vi_force_)
            << tab << pr_force_
            << tab << vi_force_;
    if (porosity_)
    {
        masking_.value().maskedForceFile_()  << tab << po_force_;
    }
    masking_.value().maskedForceFile_()  << endl;

    masking_.value().maskedForceFile2_() << obr_.time().value()
            << tab << (pr_moment_+vi_moment_)
            << tab << pr_moment_
            << tab << vi_moment_;
    if (porosity_)
    {
        masking_.value().maskedForceFile2_()  << tab << po_moment_;
    }
    masking_.value().maskedForceFile2_()  << endl;
#else
    masking_.value().maskedForceFile_() << obr_.time().value() << tab << '('
        << (pr_force_) << ' '
        << (vi_force_) << ' '
        << (po_force_) << ") ("
        << (pr_moment_) << ' '
        << (vi_moment_) << ' '
        << (po_moment_) << ')'
        << endl;
#endif
   }
  }
  
#if OF_VERSION>=040000
  return true;
#endif
}



vector extendedForces::force() const
{
#if OF_VERSION>=017000
    return forceEff();
#else
    auto fm=calcForcesMoment();
    return fm.first().first()+fm.first().second();
#endif
}




#if OF_VERSION>=040000

defineTypeNameAndDebug(extendedForces, 0);
addToRunTimeSelectionTable
(
    functionObject,
    extendedForces,
        dictionary
        );

#else

defineTypeNameAndDebug(extendedForces, 0);
typedef OutputFilterFunctionObject<extendedForces> extendedForcesFunctionObject;
defineNamedTemplateTypeNameAndDebug(extendedForcesFunctionObject, 0);
addToRunTimeSelectionTable
(
    functionObject,
    extendedForcesFunctionObject,
    dictionary
);

#endif



}
