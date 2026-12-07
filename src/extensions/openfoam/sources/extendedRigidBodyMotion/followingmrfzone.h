#ifndef FOAM_FOLLOWINGMRFZONE_H
#define FOAM_FOLLOWINGMRFZONE_H

#include "dictionary.H"
#include "polyMesh.H"
#include "autoPtr.H"

namespace Foam {

#if OF_VERSION>=060505
class IOMRFZoneList;
class MRFZone;

//- the MRF zone list of the mesh, nullptr if the solver did not create one
const IOMRFZoneList* findMRFZoneList(const polyMesh& mesh);

//- the MRF zone of the given name, FatalError if not present
const MRFZone& findMRFZone(const IOMRFZoneList& mrfl, const word& zoneName);
MRFZone& findMRFZone(IOMRFZoneList& mrfl, const word& zoneName);
#endif

/**
 * An MRF zone (from constant/MRFProperties) whose origin and axis
 * follow the motion of a coordinate system, e.g. a rigid body of
 * extendedRigidBodyMeshMotion.
 *
 * The origin and axis in MRFProperties are interpreted as given
 * in the reference (undisplaced) configuration.
 *
 * Syntax:
 * \verbatim
 * { zone propeller; coordinateSystemName hull; }
 * \endverbatim
 */
class followingMRFZone
{
    word zoneName_;
    word coordinateSystemName_;

public:
    followingMRFZone(const word& zoneName, const word& coordinateSystemName);

    const word& zoneName() const { return zoneName_; }
    const word& coordinateSystemName() const { return coordinateSystemName_; }

    /**
     * transform the origin and axis of the MRF zone into the
     * current position of the coordinate system.
     * Returns false, if no MRF zone list is present in the mesh registry.
     */
    bool update(const polyMesh& mesh) const;

    /**
     * @brief cellIDs
     * @return the cells of the cell zone of the MRF zone
     */
    labelList cellIDs(const polyMesh& mesh) const;

    autoPtr<followingMRFZone> clone() const;

    class INew
    {
        word defaultCoordinateSystemName_;
    public:
        INew(const word& defaultCoordinateSystemName);
        autoPtr<followingMRFZone> operator()(Istream& is) const;
    };
};


} // namespace Foam

#endif // FOAM_FOLLOWINGMRFZONE_H
