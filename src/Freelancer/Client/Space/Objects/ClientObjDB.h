// The client-side IObjDB: the database of every live game object in space, one bucket per
// m_ManagerKind.
//
// Retail: freelancer.exe, the client IObjDB (StarSys.cpp). The concrete type CFIObjDB is in
// ClientObjDB.cpp: ten m_ManagerKind buckets, GetNext, FindByID, GetBucket -> the spatial
// partition (built by ClientObjDB_RebuildSpatial), GetZoneDB -> the current Universe::ISystem*.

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

// Draw contract: the original does not draw FSpaceSceneObject proxies. After the spawn /
// CClientGameobj::Create:
//   visual handle = IObjInspect::GetIndex()  (the CObject's engine instance id)
//   world pose    = IObjInspect::GetPosition() / GetOrientation()  (the CObject's world position)
// The mesh is bound in Create() via CRootArchetype::CreateInstance, then the archetype
// companion's CliObjLoad(1). Enumerate live objects with GetClientObjDB() GetNext/Fill, the DB
// the scanner uses.

IObjDB* GetClientObjDB();

// Link go into its m_ManagerKind bucket; a solar game object also goes into
// the large-solar vector (radius > 200, not OBJ_TRADELANE_RING) and the spatial partition;
// remotePhysics appends a CRemotePhysicsSimulation block for its CShip.
void ClientObjDB_RegisterGameobj(CClientGameobj* go, bool remotePhysics = false);

// Drop go's remote-physics block, unlink it from its bucket, and for a
// solar erase it from the large-solar vector and the partition. Does not delete go.
void ClientObjDB_Unregister(CClientGameobj* go);

// The per-frame game object update -- buckets 1, 3, 4, 5, 6, then (while the
// partition exists) every solar within 10000 of the listener camera plus every large solar,
// then buckets 10, the eleventh list, 7, 8, 9.
void ClientObjDB_UpdateAll(float dt);

// Unregister and delete every game object whose IsDead reports it done.
void ClientObjDB_Reap();

// The game object wrapping obj, found in the bucket its ObjectClass selects.
CClientGameobj* ClientObjDB_FindByCObject(CObject const* obj);

// FreeSpatial on the partition and null it (StarSysLoadINI entry).
void ClientObjDB_FreeSpatial();
// The star-system unload's ObjDB clear: every remote-physics block and
// every game object not named in keep (null = keep nothing) is removed and deleted, the
// large-solar vector emptied and the spatial partition freed.
void ClientObjDB_ClearExcept(std::list<CClientGameobj*> const* keep);
// Clear/create the "BSP" partition and bulk-add every solar whose type has a bit of
// OBJ_SOLAR_NO_WAYPOINT_MASK (StarSysLoadINI exit).
void ClientObjDB_RebuildSpatial();

// The first game object of m_ManagerKind bucket *kind (1..10), null for any other kind
// or an empty bucket. The rest of the chain follows CClientGameobj::ListNext.
CClientGameobj* ClientObjDB_GetKindHead(int const* kind);
// The large-solar vector (solars of radius > 200) as the draw pass and the HUD walk it. *it is
// a slot index standing in for the original's element pointer. ClientObjDB_LargeSolarFirst
// starts at the first slot; ClientObjDB_LargeSolarNext advances one. Each returns the entry at
// the new slot, or null at the end.
CClientGameobj* ClientObjDB_LargeSolarFirst(size_t* it);
CClientGameobj* ClientObjDB_LargeSolarNext(size_t* it);
// go is in the large-solar vector (the walk stops at a null entry).
bool ClientObjDB_IsLargeSolar(CClientGameobj const* go);
// CBeam::Move(dt) on the CBeam of every bucket-3 game object.
void ClientObjDB_MoveBeams(float dt);
// PhySys::GenerateCollisions for every live bucket-3 beam, then every PhySys collision of the
// active system resolved on both sides and delivered to both game objects' OnCollision.
void ClientObjDB_ProcessCollisions();
// Multiplayer only -- every remote-physics block advances its time and
// CRemotePhysicsSimulation by dt; a ship CheckForSync flags is sent to the server
// (IServer::SPObjUpdate) and fed back through RemoteUpdate.
void ClientObjDB_UpdateRemotePhysics(float dt);
// The game object whose GetID is objectID: kind 0 searches buckets
// 1, 4, 5, 6, 7, 2 in that order, any other kind searches only that bucket. Null for an id
// with no value bit set (FLIDMaker::ID_VALUE_MASK).
CClientGameobj* ClientObjDB_FindObject(unsigned objectID, int kind);

// Kind 0: the ship (bucket 1) or else solar (bucket 2) whose CEqObj vibe equals vibeID; any
// other kind: the GetID match in that bucket, as ClientObjDB_FindObject does.
CClientGameobj* ClientObjDB_FindEqObjByVibeID(unsigned vibeID, int kind);
