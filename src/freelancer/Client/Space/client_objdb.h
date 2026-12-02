// The client-side IObjDB: the database of every live game object in space, one bucket per
// m_ManagerKind.
//
// Retail: freelancer.exe, DAT_00678a2c via PTR_DAT_00613ed0 (StarSys.cpp). The concrete type
// CFIObjDB is in client_objdb.cpp: ten m_ManagerKind buckets (FUN_00540fc0), GetNext LAB_00541d60,
// FindByID LAB_00542130, GetBucket -> DAT_00678ae0 (built by FUN_00540eb0), GetZoneDB ->
// DAT_00679954 (Universe::ISystem*).

#pragma once

#include "Common/IObjDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Object.h"

#include <cstddef>
#include <list>

class CClientGameobj;

namespace Universe
{
    struct ISystem;
}

// Draw contract: retail does NOT draw FSpaceSceneObject proxies. After FUN_00548a20 /
// Gameobj::create:
//   visual handle = IObjInspect::get_index()  (== CObject/EngineObject::EngineInstanceId @ +0x04)
//   world pose    = IObjInspect::get_position() / get_orientation()  (CObject m_WorldPosition @ +0x2c)
// The mesh is bound in create() via Root::create_instance, then the archetype companion's
// CliObjLoad(1). Enumerate live objects with GetClientObjDB() GetNext/Fill, the DB the
// scanner uses.

IObjDB* GetClientObjDB();

// FUN_00540c30: link Go into its m_ManagerKind bucket; a kind-2 Gameobj also goes into
// the large-solar vector (radius > 200, get_type bit 7 clear) and the spatial partition;
// bRemotePhysics appends a CRemotePhysicsSimulation block for its CShip.
void ClientObjDB_RegisterGameobj(CClientGameobj* go, bool remotePhysics = false);

// FUN_00541040: drop Go's remote-physics block, unlink it from its bucket, and for a
// solar erase it from the large-solar vector and the partition. Does not delete Go.
void ClientObjDB_Unregister(CClientGameobj* go);

// FUN_00541380: the per-frame Gameobj update -- buckets 1, 3, 4, 5, 6, then (while the
// partition exists) every solar within 10000 of the listener camera plus every large solar,
// then buckets 10, the eleventh list, 7, 8, 9.
void ClientObjDB_UpdateAll(float dt);

// FUN_00541510: unregister and delete every Gameobj whose slot 86 (+0x158) reports it done.
void ClientObjDB_Reap();

// FUN_005419a0: the Gameobj wrapping Obj, found in the bucket its m_ObjectClass selects.
CClientGameobj* ClientObjDB_FindByCObject(CObject const* obj);

// FUN_00540e90 -- FreeSpatial(DAT_00678ae0) and null it (StarSysLoadINI entry).
void ClientObjDB_FreeSpatial();
// FUN_00541210 -- the star-system unload's ObjDB clear: every remote-physics block and
// every Gameobj not named in Keep (null = keep nothing) is removed and deleted, the large-solar
// vector emptied and the spatial partition freed.
void ClientObjDB_ClearExcept(std::list<CClientGameobj*> const* keep);
// FUN_00540eb0 -- clear/create the "BSP" partition and bulk-add every solar whose get_type
// & 0xfdff (StarSysLoadINI exit).
void ClientObjDB_RebuildSpatial();

// FUN_00540fc0 -- first Gameobj of m_ManagerKind bucket *Kind (1..10), null for any other kind
// or an empty bucket. The rest of the chain follows CClientGameobj::ListNext.
CClientGameobj* ClientObjDB_GetKindHead(int const* kind);
// The large-solar vector (DAT_00678ac0, solars of radius > 200) as the draw pass and
// FUN_004d1027 walk it. *It is a slot index standing in for retail's element pointer.
// FUN_00540a00: start at the first slot; FUN_00540a20: advance one. Each returns the entry at
// the new slot, or null at the end.
CClientGameobj* ClientObjDB_LargeSolarFirst(size_t* it);
CClientGameobj* ClientObjDB_LargeSolarNext(size_t* it);
// FUN_00540a40: Go is in the large-solar vector (the walk stops at a null entry).
bool ClientObjDB_IsLargeSolar(CClientGameobj const* go);
// FUN_00540bd0: CBeam::move(Dt) on the CBeam of every bucket-3 Gameobj.
void ClientObjDB_MoveBeams(float dt);
// FUN_0052fc20: PhySys::GenerateCollisions for every live bucket-3
// beam, then every PhySys collision of the active system resolved on both sides (FUN_0052fe60)
// and delivered to both Gameobjs' slot 101 (+0x194).
void ClientObjDB_ProcessCollisions();
// FUN_00541580: multiplayer only -- every remote-physics block
// (DAT_00678a30) advances its time and CRemotePhysicsSimulation by Dt; a ship CheckForSync
// flags is sent to the server (IServer::SPObjUpdate) and fed back through RemoteUpdate.
void ClientObjDB_UpdateRemotePhysics(float dt);
// FUN_005416c0 -- the Gameobj whose get_id is ObjectId: Kind 0 searches buckets
// 1, 4, 5, 6, 7, 2 in that order, any other Kind searches only that bucket. Null for an id
// with no bits under 0x3fffffff.
CClientGameobj* ClientObjDB_FindObject(unsigned objectID, int kind);

// FUN_00541890 -- Kind 0: the ship (bucket 1) or else solar (bucket 2) whose
// CEqObj+0x104 equals VibeId; any other Kind: the get_id match in that bucket, as
// FUN_005416c0 does.
CClientGameobj* ClientObjDB_FindEqObjByVibeID(unsigned vibeID, int kind);
