// IObjDB: the database of inspectable objects of a star system, as seen by Common.dll.
//
// Client: the static Object::IObjDBImpl in freelancer.exe (the port's GetClientObjDb in
// Client/Space/Objects/ClientObjDB.cpp). Server: retail's StarSystem is the per-system IObjDB (the port's
// StarSystem in StarSystem.h). There is no CObjDB class in Common.dll; CleanUpDatabases is a
// 5-byte jump to Reputation::Vibe::FreeDynamic.
//
// Retail: Common.dll, interface IObjDB.

#pragma once

#include "Exports.h"
#include "FLIDMaker.h"

// IObjDB — client inspect object database.
//
// Client (freelancer.exe): static DAT_00678a2c via PTR_DAT_00613ed0
//   (RTTI Object::IObjDBImpl, vtable .rdata:005df8ac). Port: GetClientObjDb()
//   in freelancer Client/Space/Objects/ClientObjDB.cpp.
// Server: retail StarSystem (RTTI .?AVStarSystem@@, hierarchy StarSystem ->
//   IObjDB, single inheritance) is the per-system IObjDB. Its constructor
//   stores this base's vtable (.rdata:06d67cec) first and its own
//   (.rdata:06d67cd0) last. Port: class StarSystem in StarSystem.h.
//
// There is no CObjDB class in Common.dll. CleanUpDatabases @ RVA 0xa4870 is a
// 5-byte JMP to Reputation::Vibe::FreeDynamic (see Vibe.cpp).
// CSimple::connect only stores the pointer; objects enter the client DB through
// FUN_00540c30 / Gameobj registration (ClientObjDb_Register).

struct IObjRW;
struct ISpatialPartition;
namespace Universe { struct ISystem; }

// The walk state of IObjDB::GetNext (slot 0), 12 bytes on the caller's stack. A walk starts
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

    void* Node;    // +0x00
    void* List;    // +0x04
    unsigned Mask; // +0x08 the object types to visit
};

// Retail Object::IObjDBImpl vtable (.rdata:005df8ac) — four __thiscall slots.
struct IObjDB
{
    // +0x00 LAB_00541d60 — walk type-bucket lists; the cursor's mask bits select which
    // lists to visit.
    virtual IObjRW* __thiscall GetNext(ObjDBCursor* cursor) = 0;

    // +0x04 LAB_00542130 — find Gameobj by object id (arg = unsigned* Id).
    virtual IObjRW* __thiscall FindByID(unsigned const* objectID) = 0;

    // +0x08 LAB_005422c0 → JMP FUN_005556a0: return DAT_00679954
    // (Universe::ISystem* set by EnterStarSystem FUN_005545a0).
    virtual Universe::ISystem* __thiscall GetZoneDB() = 0;

    // +0x0c LAB_005422d0 — if (TypeMask & 0xfdff) return DAT_00678ae0 else 0.
    // DAT_00678ae0 = NewSpatial("BSP") ISpatialPartition*; Fill = vtable +0x1c.
    //
    // Not pure: IObjDB's own vtable (Server.dll .rdata:06d67cec) has _purecall in slots
    // 0..2 and LAB_06d06e80 (`XOR EAX,EAX; RET 4`) here -- no spatial bucket for any mask.
    // Both known implementations override it.
    virtual ISpatialPartition* __thiscall GetBucket(unsigned typeMask)
    {
        (void)typeMask;
        return nullptr;
    }
};

class INIReader;

// Retail ?FindSolarRep@SolarReps@@YAHABUID_String@@@Z (.text:062b8a80): a global-namespace
// SolarReps, taking the nickname as an ID_String. Returns Id.Id when Reputation::Vibe::Verify
// accepts it, else -1.
namespace SolarReps
{
    COMMON_API int __cdecl FindSolarRep(IDString const& id);
}

namespace Reputation
{
    namespace SolarReps
    {
        // FUN_062b8de0 — walk system INI [Object] sections and Vibe::Alloc each nickname
        // (FUN_062b8c20 / FUN_062b8ab0). Retail runs this once per System file= open inside
        // LoadUniverseIni, before Zone/Object universe parse (then INI_Reader::reset).
        // Internal to Common.dll: retail exports no symbol for it.
        void __cdecl LoadObjectVibesFromSystemINI(INIReader& reader);
    }
}
