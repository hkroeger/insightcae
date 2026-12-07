#include "movingrotatingwallvelocity.h"

#if OF_VERSION>=060505

#include "addToRunTimeSelectionTable.H"
#include "volFields.H"
#include "IOMRFZoneList.H"
#include "followingmrfzone.h"

namespace Foam {


movingRotatingWallVelocityFvPatchVectorField::
movingRotatingWallVelocityFvPatchVectorField
(
    const fvPatch& p,
    const DimensionedField<vector, volMesh>& iF
)
:   movingWallVelocityFvPatchVectorField(p, iF),
    checked_(false)
{}


movingRotatingWallVelocityFvPatchVectorField::
movingRotatingWallVelocityFvPatchVectorField
(
    const fvPatch& p,
    const DimensionedField<vector, volMesh>& iF,
    const dictionary& dict
)
:   movingWallVelocityFvPatchVectorField(p, iF, dict),
    MRFZoneName_(dict.get<word>("MRFZone")),
    checked_(false)
{}


movingRotatingWallVelocityFvPatchVectorField::
movingRotatingWallVelocityFvPatchVectorField
(
    const movingRotatingWallVelocityFvPatchVectorField& ptf,
    const fvPatch& p,
    const DimensionedField<vector, volMesh>& iF,
    const fvPatchFieldMapper& mapper
)
:   movingWallVelocityFvPatchVectorField(ptf, p, iF, mapper),
    MRFZoneName_(ptf.MRFZoneName_),
    checked_(false)
{}


movingRotatingWallVelocityFvPatchVectorField::
movingRotatingWallVelocityFvPatchVectorField
(
    const movingRotatingWallVelocityFvPatchVectorField& ptf,
    const DimensionedField<vector, volMesh>& iF
)
:   movingWallVelocityFvPatchVectorField(ptf, iF),
    MRFZoneName_(ptf.MRFZoneName_),
    checked_(ptf.checked_)
{}


#if OF_VERSION<060700
movingRotatingWallVelocityFvPatchVectorField::
movingRotatingWallVelocityFvPatchVectorField
(
    const movingRotatingWallVelocityFvPatchVectorField& ptf
)
:   movingWallVelocityFvPatchVectorField(ptf),
    MRFZoneName_(ptf.MRFZoneName_),
    checked_(ptf.checked_)
{}
#endif


tmp<vectorField> movingRotatingWallVelocityFvPatchVectorField::Urot() const
{
    const fvMesh& mesh = internalField().mesh();

    const IOMRFZoneList* mrfl = findMRFZoneList(mesh);
    if (!mrfl)
    {
        FatalErrorInFunction
            << "Patch " << patch().name()
            << " of field " << internalField().name()
            << " refers to MRF zone " << MRFZoneName_
            << ", but there are no MRF zones (MRFProperties) defined"
               " or the solver does not support MRF."
            << exit(FatalError);
    }

    const MRFZone& zone = findMRFZone(*mrfl, MRFZoneName_);

    if (!checked_)
    {
        // The patch has to be excluded from the MRF zone. Otherwise MRFZone
        // overwrites the patch values and zeroes the flux through the patch.
        const dictionary& zd =
            static_cast<const dictionary&>(*mrfl).subDict(MRFZoneName_);

        const wordRes excluded
        (
            zd.getOrDefault<wordRes>("nonRotatingPatches", wordRes())
        );

        bool inZone = false;
        const label zi = mesh.cellZones().findZoneID(zd.get<word>("cellZone"));
        if (zi >= 0)
        {
            boolList isZoneCell(mesh.nCells(), false);
            for (const label celli : mesh.cellZones()[zi])
            {
                isZoneCell[celli] = true;
            }
            for (const label celli : patch().faceCells())
            {
                if (isZoneCell[celli])
                {
                    inZone = true;
                    break;
                }
            }
        }
        reduce(inZone, orOp<bool>());

        if (inZone && !excluded.match(patch().name()))
        {
            FatalErrorInFunction
                << "Patch " << patch().name()
                << " of field " << internalField().name()
                << " has type " << type()
                << " and lies inside MRF zone " << MRFZoneName_
                << ", but it is not listed in its nonRotatingPatches."
                << " MRFZone would overwrite the patch velocity and set"
                   " the flux through the patch to zero."
                << exit(FatalError);
        }

        checked_ = true;
    }

    if (!zone.active())
    {
        return tmp<vectorField>(new vectorField(size(), Zero));
    }

    // current values: origin and axis may follow a body (followingMRFZone),
    // omega may depend on time
    const vector Omega = zone.Omega();
    const point& origin = zone.origin();

    return Omega ^ (patch().Cf() - origin);
}


void movingRotatingWallVelocityFvPatchVectorField::updateCoeffs()
{
    if (updated())
    {
        return;
    }

    const fvMesh& mesh = internalField().mesh();

    vectorField U(Urot());

    if (mesh.moving())
    {
        U += Uwall();
    }

    vectorField::operator=(U);

    // skip movingWallVelocityFvPatchVectorField::updateCoeffs,
    // it would replace the value by Uwall
    fixedValueFvPatchVectorField::updateCoeffs();
}


void movingRotatingWallVelocityFvPatchVectorField::write(Ostream& os) const
{
    fvPatchVectorField::write(os);
    os.writeEntry("MRFZone", MRFZoneName_);
#if OF_VERSION>=060600
    fvPatchVectorField::writeValueEntry(os);
#else
    writeEntry("value", os);
#endif
}


makePatchTypeField
(
    fvPatchVectorField,
    movingRotatingWallVelocityFvPatchVectorField
);


} // namespace Foam

#endif
