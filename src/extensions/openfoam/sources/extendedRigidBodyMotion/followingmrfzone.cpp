#include "followingmrfzone.h"

#include "globalcoordinatesystems.h"

#if OF_VERSION>=060505
#include "IOMRFZoneList.H"
#endif

namespace Foam {


followingMRFZone::followingMRFZone(
    const word& zoneName,
    const word& coordinateSystemName )
: zoneName_(zoneName),
  coordinateSystemName_(coordinateSystemName)
{
#if OF_VERSION<060505
    FatalErrorInFunction
        << "MRF zones following the body motion (MRF zone "<<zoneName_<<")"
           " are not supported for this OpenFOAM version:"
           " MRFZone origin cannot be modified at runtime."
        << exit(FatalError);
#endif
}


#if OF_VERSION>=060505

namespace {
const word MRFListName = "MRFProperties";
}


const IOMRFZoneList* findMRFZoneList(const polyMesh& mesh)
{
    if (mesh.foundObject<IOMRFZoneList>(MRFListName))
    {
        return &mesh.lookupObject<IOMRFZoneList>(MRFListName);
    }
    return nullptr;
}


const MRFZone& findMRFZone(const IOMRFZoneList& mrfl, const word& zoneName)
{
    const MRFZoneList& zl = mrfl;
    forAll(zl, i)
    {
        if (zl[i].name()==zoneName)
        {
            return zl[i];
        }
    }

    wordList names(zl.size());
    forAll(zl, i) names[i]=zl[i].name();
    FatalErrorInFunction
        << "MRF zone "<<zoneName<<" not found!"
        << " Available zones are: "<<names
        << exit(FatalError);

    return zl[0];
}


MRFZone& findMRFZone(IOMRFZoneList& mrfl, const word& zoneName)
{
    return const_cast<MRFZone&>(
        findMRFZone(static_cast<const IOMRFZoneList&>(mrfl), zoneName) );
}

#endif


bool followingMRFZone::update(const polyMesh& mesh) const
{
#if OF_VERSION>=060505
    auto* mrflp = findMRFZoneList(mesh);
    if (!mrflp) return false;

    auto& mrfl = const_cast<IOMRFZoneList&>(*mrflp);
    MRFZone& zone = findMRFZone(mrfl, zoneName_);

    // reference configuration is always taken from the dictionary
    dictionary d( static_cast<const dictionary&>(mrfl).subDict(zoneName_) );

    auto cs = coordinateSystemSources::registry()
            .get(coordinateSystemName_)
            ->getCoordinateSystem();

    point origin = cs->globalPosition(d.get<vector>("origin"));
    vector axis = cs->globalVector(d.get<vector>("axis"));

    d.set("origin", origin);
    d.set("axis", axis);

    zone.read(d);

    Info<< "MRF zone "<<zoneName_
        << " following "<<coordinateSystemName_
        << ": origin = "<<origin
        << ", axis = "<<axis/mag(axis)
        << endl;

    return true;
#else
    return false;
#endif
}


labelList followingMRFZone::cellIDs(const polyMesh& mesh) const
{
#if OF_VERSION>=060505
    if (auto* mrfl = findMRFZoneList(mesh))
    {
        word czn = static_cast<const dictionary&>(*mrfl)
                .subDict(zoneName_).get<word>("cellZone");
        label zi = mesh.cellZones().findZoneID(czn);
        if (zi>=0)
        {
            return mesh.cellZones()[zi];
        }
    }
#endif
    return labelList();
}


autoPtr<followingMRFZone> followingMRFZone::clone() const
{
    return autoPtr<followingMRFZone>(new followingMRFZone(*this));
}


followingMRFZone::INew::INew(const word& defaultCoordinateSystemName)
    : defaultCoordinateSystemName_(defaultCoordinateSystemName)
{}


autoPtr<followingMRFZone> followingMRFZone::INew::operator()(Istream& is) const
{
    dictionary d(is);

    word csn = d.lookupOrDefault<word>(
                "coordinateSystemName", defaultCoordinateSystemName_);
    if (csn.empty())
    {
        FatalIOErrorInFunction(d)
            << "coordinateSystemName needs to be specified,"
               " if there is not exactly one body!"
            << exit(FatalIOError);
    }

    return autoPtr<followingMRFZone>(
        new followingMRFZone(
            word(d.lookup("zone")),
            csn ) );
}


} // namespace Foam
