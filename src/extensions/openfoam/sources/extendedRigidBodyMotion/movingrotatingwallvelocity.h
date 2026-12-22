#ifndef FOAM_MOVINGROTATINGWALLVELOCITY_H
#define FOAM_MOVINGROTATINGWALLVELOCITY_H

#include "movingWallVelocityFvPatchVectorField.H"

#if OF_VERSION>=060505

namespace Foam {


/**
 * Velocity of a wall that moves with the mesh and also rotates
 * with an MRF zone, e.g. propeller blades on a moving hull.
 *
 *   U = Uwall + Omega ^ (Cf - origin)
 *
 * Uwall is the velocity of the mesh motion (as in movingWallVelocity).
 * Omega and origin are taken from the MRF zone in every time step, so a
 * time-dependent omega and an origin/axis that follows a body
 * (followingMRFZone in extendedRigidBodyMotion) are used with their
 * current values.
 *
 * The patch has to be listed in the nonRotatingPatches of the MRF zone.
 * Otherwise MRFZone sets the flux through the patch to zero, which is
 * wrong for a moving mesh, and MRFZone::correctBoundaryVelocity
 * writes to the patch values.
 *
 * Syntax:
 * \verbatim
 * blades
 * {
 *     type    movingRotatingWallVelocity;
 *     MRFZone propeller;
 *     value   uniform (0 0 0);
 * }
 * \endverbatim
 */
class movingRotatingWallVelocityFvPatchVectorField
:
    public movingWallVelocityFvPatchVectorField
{
    word MRFZoneName_;

    //- check once, that the patch is excluded from the MRF zone
    mutable bool checked_;

public:

    TypeName("movingRotatingWallVelocity");

    movingRotatingWallVelocityFvPatchVectorField
    (
        const fvPatch&,
        const DimensionedField<vector, volMesh>&
    );

    movingRotatingWallVelocityFvPatchVectorField
    (
        const fvPatch&,
        const DimensionedField<vector, volMesh>&,
        const dictionary&
    );

    movingRotatingWallVelocityFvPatchVectorField
    (
        const movingRotatingWallVelocityFvPatchVectorField&,
        const fvPatch&,
        const DimensionedField<vector, volMesh>&,
        const fvPatchFieldMapper&
    );

    movingRotatingWallVelocityFvPatchVectorField
    (
        const movingRotatingWallVelocityFvPatchVectorField&,
        const DimensionedField<vector, volMesh>&
    );

#if OF_VERSION>=060700
    movingRotatingWallVelocityFvPatchVectorField
    (
        const movingRotatingWallVelocityFvPatchVectorField&
    ) = delete;
#else
    movingRotatingWallVelocityFvPatchVectorField
    (
        const movingRotatingWallVelocityFvPatchVectorField&
    );

    virtual tmp<fvPatchVectorField> clone() const
    {
        return tmp<fvPatchVectorField>
        (
            new movingRotatingWallVelocityFvPatchVectorField(*this)
        );
    }
#endif

    virtual tmp<fvPatchVectorField> clone
    (
        const DimensionedField<vector, volMesh>& iF
    ) const
    {
        return tmp<fvPatchVectorField>
        (
            new movingRotatingWallVelocityFvPatchVectorField(*this, iF)
        );
    }

    const word& MRFZoneName() const { return MRFZoneName_; }

    //- rotational part Omega ^ (Cf - origin) with the current MRF zone state
    tmp<vectorField> Urot() const;

    virtual void updateCoeffs();

    virtual void write(Ostream&) const;
};


} // namespace Foam

#endif

#endif // FOAM_MOVINGROTATINGWALLVELOCITY_H
