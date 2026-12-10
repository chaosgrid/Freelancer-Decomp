// IObjDB: the database of inspectable objects of a star system, as seen by Common.dll.
//
// Client: the static object database in freelancer.exe (GetClientObjDB in
// Client/Space/Objects/ClientObjDB.cpp). Server: StarSystem is the per-system IObjDB
// (StarSystem.h). There is no CObjDB class in Common.dll; CleanUpDatabases only calls
// Reputation::Vibe::FreeDynamic.
//
// Retail: Common.dll, interface IObjDB.

#pragma once

#include "Exports.h"
#include "FLIDMaker.h"

// Objects enter the client database through game object registration
// (ClientObjDB_RegisterGameobj).

struct IObjRW;
struct ISpatialPartition;
namespace Universe { struct ISystem; }

// The walk state of IObjDB::GetNext, kept on the caller's stack. A walk starts
// from {0, 0, mask}; GetNext keeps in it the node it returned last and that node's list, each
// as its own implementation's type (the client's CClientGameobj and GameobjList, the server's
// SystemListNode and CObjectList), and re-reads the mask before every list.
struct ObjDBCursor
{
    explicit ObjDBCursor(unsigned typeMask)
        : Node(nullptr)
        , List(nullptr)
        , Mask(typeMask)
    {
    }

    void* Node;
    void* List;
    unsigned Mask; // the object types to visit
};

// The database of the inspectable objects of a star system; the client and the server each
// implement it.
struct IObjDB
{
    // Walks the type-bucket lists; the cursor's mask bits select which lists to visit.
    virtual IObjRW* __thiscall GetNext(ObjDBCursor* cursor) = 0;

    // Finds an object by its id.
    virtual IObjRW* __thiscall FindByID(unsigned const* objectID) = 0;

    // The client returns the Universe::ISystem of the current star system.
    virtual Universe::ISystem* __thiscall GetZoneDB() = 0;

    // The client returns its "BSP" spatial partition when typeMask has a bit of
    // OBJ_SOLAR_NO_WAYPOINT_MASK (0xfdff) set, else null.
    //
    // Not pure: the base returns null, no spatial bucket for any mask. Both known
    // implementations override it.
    virtual ISpatialPartition* __thiscall GetBucket(unsigned typeMask)
    {
        (void)typeMask;
        return nullptr;
    }
};

class INIReader;

// In a global-namespace SolarReps, as in the original. Takes the nickname as an IDString;
// returns its ID when Reputation::Vibe::Verify accepts it, else -1.
namespace SolarReps
{
    COMMON_API int __cdecl FindSolarRep(IDString const& id);
}

namespace Reputation
{
    namespace SolarReps
    {
        // Walks the system INI's [Object] sections and allocates a Vibe for each nickname.
        // Runs once per system file opened by LoadUniverseINI, before the zone and object
        // parse, which then resets the reader. Internal to Common.dll; not exported.
        void __cdecl LoadObjectVibesFromSystemINI(INIReader& reader);
    }
}
