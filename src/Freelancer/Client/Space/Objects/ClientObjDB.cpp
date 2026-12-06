// The client object database: the ten per-kind buckets of live game objects, registration,
// per-frame update, reaping, and lookups by object, archetype and kind.
//
// The interface is declared in ClientObjDB.h.
//
// Retail: freelancer.exe, the client IObjDB (set up by StarSys.cpp).

#include "ClientObjDB.h"
#include "Common/EShield.h"  // CEShield (FUN_0052fe60)
#include "Common/Geometry.h"     // Geometry::Sphere
#include "Common/Hierarchy.h"
#include "Common/Projectile.h"

#include "GameObj.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Csys.h"      // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/CmnMisc.h"      // ICamera
#include "Common/PhySys.h"    // GenerateCollisions / GetCollisions (FUN_0052fc20)
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/RemotePhysics.h"
#include "Server/IServerTypes.h"
#include "Common/Universe.h"
#include "Common/Audio/ClientSoundArch.h"  // GetClientSoundListenerObject (FUN_0040f130)
#include "Space/PlayerSpawn.h"     // GetPlayerConnectionID (DAT_00673344)
#include "Network/ServerConnect.h"   // GetLocalServerInterface (DAT_0067ecd0)
#include "Space/Environment/StarSys.h"
#include "X86Math/X86Math.h"          // CI3DMathEngine::MatrixToQuaternion

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <list>
#include <new>
#include <vector>
#include <windows.h>

// ============================================================================
// Client IObjDB — retail DAT_00678a2c (PTR_DAT_00613ed0), vtable .rdata:005df8ac.
//
// Type-bucket heads (FUN_00540fc0 First pointers → Count at First-4):
//   kind 1 ships  DAT_00678aa8   mask walk 0x7f0000
//   kind 2 solars DAT_00678ab4   mask walk 0xfdff
//   kind 3..10    DAT_00678a90 … (see FUN_00540fc0)
// Link/unlink: FUN_00542350 / FUN_00542390. List advance: FUN_00542330.
// GetBucket (+0x0c): DAT_00678ae0 — Common ISpatialPartition, freed by FUN_00540e90 and
// (re)built with NewSpatial("BSP") by FUN_00540eb0 around every system INI load.
// GetZoneDB (+0x08): DAT_00679954 = Universe::ISystem* (EnterStarSystem).
// ============================================================================

// Types and helpers local to this file.
namespace
{
    struct GameobjList
    {
    private:
        int m_Count;
        CClientGameobj* m_First;
        CClientGameobj* m_Last;

    public:
        int GetCount() const { return m_Count; }
        CClientGameobj* GetFirst() const { return m_First; }

        // FUN_00542350
        void LinkGameobj(CClientGameobj* go);
        // FUN_00542390
        void UnlinkGameobj(CClientGameobj* go);
        // FUN_00542330
        CClientGameobj* AdvanceCursor(CClientGameobj** cursorInOut);
        // FUN_005424b0
        void Update(float dt);
        // FUN_00542410
        void ClearExcept(std::list<CClientGameobj*> const* keep, bool deleteFlag);
        // FUN_005424e0
        void Reap();
    };

    struct CFIObjDB : public IObjDB
    {
        // Lists[1..10] are the m_ManagerKind buckets (FUN_00540fc0). Lists[0] is DAT_00678a54,
        // the eleventh list: nothing links into it, but its static initialiser (LAB_00540b00),
        // FUN_00541210, FUN_00541380 and FUN_00541510 all walk it, so it is kept.
        GameobjList m_Lists[11];
        ISpatialPartition* m_Spatial; // DAT_00678ae0

        IObjRW* __thiscall GetNext(ObjDBCursor* iter) override;
        IObjRW* __thiscall FindByID(unsigned const* objectID) override;
        Universe::ISystem* __thiscall GetZoneDB() override;
        ISpatialPartition* __thiscall GetBucket(unsigned typeMask) override;
    };

    // FUN_00542350: append at the tail. A null Gameobj is a no-op.
    void GameobjList::LinkGameobj(CClientGameobj* go)
    {
        if (go == nullptr)
            return;

        go->SetListPrev(m_Last);
        if (m_Last != nullptr)
        {
            m_Last->SetListNext(go);
            m_Last = go;
        }
        else
        {
            m_First = go;
            m_Last = go;
        }
        go->SetListNext(nullptr);
        ++m_Count;
    }

    // FUN_00542390. The three shapes are retail's own branches. A null Gameobj skips the unlink
    // but still decrements the count; no caller passes one.
    void GameobjList::UnlinkGameobj(CClientGameobj* go)
    {
        if (go != nullptr)
        {
            CClientGameobj* const prev = go->GetListPrev();
            CClientGameobj* const next = go->GetListNext();
            if (prev == nullptr)
            {
                m_First = next;
                if (next != nullptr)
                    next->SetListPrev(nullptr);
                else
                    m_Last = nullptr;
            }
            else if (next == nullptr)
            {
                m_Last = prev;
                prev->SetListNext(nullptr);
            }
            else
            {
                prev->SetListNext(next);
                next->SetListPrev(prev);
            }
            go->SetListPrev(nullptr);
            go->SetListNext(nullptr);
        }
        --m_Count;
    }

    // FUN_00542330: a null cursor starts at First, otherwise the cursor's ListNext. No null
    // tests.
    CClientGameobj* GameobjList::AdvanceCursor(CClientGameobj** cursorInOut)
    {
        if (*cursorInOut == nullptr)
        {
            *cursorInOut = m_First;
            return m_First;
        }
        *cursorInOut = (*cursorInOut)->GetListNext();
        return *cursorInOut;
    }

    // One arm of LAB_00541d60, and the whole of FUN_005420a0 (its out-of-line copy, used for the
    // last three arms; the ECX it is handed is never read). A walk already parked in another
    // list yields nothing for this arm. Otherwise the saved cursor advances until a gameobj
    // whose CSimple has a m_TypeBits bit in Mask; the narrowed pointer is dereferenced without a
    // test. The list's end clears the iterator and yields nothing. The cursor's node is a
    // CClientGameobj, its list a GameobjList.
    CClientGameobj* WalkListArm(ObjDBCursor* iter, GameobjList* list, unsigned mask)
    {
        if (iter->list != nullptr && iter->list != list)
            return nullptr;

        CClientGameobj* cursorScratch = static_cast<CClientGameobj*>(iter->node);
        for (;;)
        {
            CClientGameobj* const go = list->AdvanceCursor(&cursorScratch);
            if (go == nullptr)
            {
                iter->node = nullptr;
                iter->list = nullptr;
                return nullptr;
            }
            CObject* const obj = const_cast<CObject*>(go->Cobject());
            CSimple* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SIMPLE);
            if ((simple->GetType() & mask) == 0)
                continue;
            iter->node = cursorScratch;
            iter->list = list;
            return go;
        }
    }

    IObjRW* __thiscall CFIObjDB::GetNext(ObjDBCursor* iter)
    {
        // LAB_00541d60 (IObjDB slot 0). The mask is re-read before every arm, and an arm runs
        // only while nothing has been found. The first six arms are inline, the last three go
        // through FUN_005420a0. No null test on the iterator.
        CClientGameobj* hit = nullptr;

        if ((iter->mask & OBJ_SHIP_MASK) != 0)
            hit = WalkListArm(iter, &m_Lists[1], iter->mask);
        if ((iter->mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &m_Lists[2], iter->mask);
        if ((iter->mask & OBJ_LOOT) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &m_Lists[7], iter->mask);
        if ((iter->mask & OBJ_ASTEROID) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &m_Lists[8], iter->mask);
        if ((iter->mask & OBJ_DYNAMIC_ASTEROID) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &m_Lists[9], iter->mask);
        if ((iter->mask & OBJ_GUIDED) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &m_Lists[4], iter->mask);
        if ((iter->mask & OBJ_MINE) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &m_Lists[5], iter->mask);
        if ((iter->mask & OBJ_COUNTERMEASURE) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &m_Lists[6], iter->mask);
        if ((iter->mask & OBJ_BULLET) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &m_Lists[3], iter->mask);

        return hit;
    }

    IObjRW* __thiscall CFIObjDB::FindByID(unsigned const* objectID)
    {
        // LAB_00542130: FUN_005416c0(*ObjectId, 0) inlined. The id is dereferenced
        // unconditionally.
        return ClientObjDB_FindObject(*objectID, 0);
    }

    Universe::ISystem* __thiscall CFIObjDB::GetZoneDB()
    {
        // LAB_005422c0 → FUN_005556a0: return DAT_00679954 (owned by StarSys.cpp).
        return const_cast<Universe::ISystem*>(StarSysGetSystem());
    }

    ISpatialPartition* __thiscall CFIObjDB::GetBucket(unsigned typeMask)
    {
        // LAB_005422d0: (TypeMask & 0xfdff) ? DAT_00678ae0 : nullptr. The partition is only
        // created by FUN_00540eb0 (ClientObjDB_RebuildSpatial) at the end of a system load.
        if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return nullptr;
        return m_Spatial;
    }

    // DAT_00678ae4 -- incremented by FUN_00540eb0 on every non-empty rebuild; retail never
    // reads it.
    unsigned g_ClientSpatialRebuildCount = 0;

    // DAT_00613ec4: a solar whose radius is above it is a "large" solar.
    constexpr float LARGE_SOLAR_RADIUS_THRESHOLD = 200.0f;
    // DAT_00613ecc: the radius of FUN_00541380's update sphere around the listener camera.
    constexpr float SPATIAL_UPDATE_RADIUS = 10000.0f;

    // Large solars -- DAT_00678ac0. A kind-2 Gameobj goes in when its radius is above 200 and
    // bit 7 of its get_type is clear. FUN_00541380 updates them every frame no matter where the
    // camera is, and skips them in its sphere query; FUN_00541040 erases them.
    std::vector<CClientGameobj*> g_LargeSolars;

    // The 0x2f8-byte block FUN_00540c30 allocates for a remote-physics Gameobj. FUN_00541200
    // is its destructor (the simulation's); FUN_00541040 frees it.
    struct RemotePhysBlock
    {
        // FUN_00541580 adds Dt to it as a double every multiplayer frame and sends it as
        // SSPObjUpdateInfo::Timestamp.
        double elapsedTime;                    // +0x00
        CShip* ship;                           // +0x08  FUN_00541040 matches blocks on it
        unsigned Field_0x0c;                   // +0x0c  never read or written (alignment before the 8-aligned
                                               // Simulation)
        CRemotePhysicsSimulation simulation;   // +0x10
    };

    // DAT_00678a30: a VC6 std::list<block*> (static initialiser LAB_00540b30). FUN_00541040
    // erases the first node whose block's Ship matches.
    std::list<RemotePhysBlock*> g_RemotePhysBlocks;

    // The CObject a Gameobj wraps, narrowed the way FUN_00540c30 / FUN_00541040 do it. The null
    // tests on the Gameobj pointer itself in retail are only the compiler's this-adjustment;
    // both functions dereference the Gameobj unconditionally afterwards.
    CSimple* NarrowSimple(CClientGameobj* go)
    {
        CObject* const obj = go->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SIMPLE))
            return nullptr;
        return static_cast<CSimple*>(obj);
    }

    CShip* NarrowShip(CClientGameobj* go)
    {
        CObject* const obj = go->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SHIP))
            return nullptr;
        return static_cast<CShip*>(obj);
    }

    // Retail builds each of the eleven lists with FUN_00542320 from its own XC entry and leaves
    // DAT_00678ae0 zero in .bss; the value-initialized static object starts in exactly that
    // state.
    static CFIObjDB g_ClientObjDB = {};

    // The list FUN_00540c30 / FUN_00541040 switch m_ManagerKind into: 1 DAT_00678aa8, 2 ab4,
    // 3 a90, 4 a9c, 5 a84, 6 a78, 7 a60, 8 a48, 9 a3c, 10 a6c.
    GameobjList* KindList(int kind)
    {
        if ((unsigned)(kind - 1) > 9)
            return nullptr;
        return &g_ClientObjDB.m_Lists[kind];
    }

    // FUN_005424b0: the next link is read after the update.
    void GameobjList::Update(float dt)
    {
        CClientGameobj* go = m_First;
        while (go != nullptr)
        {
            go->Update(dt);
            go = go->GetListNext();
        }
    }

    // FUN_00542410: unlink (and, with bDelete, delete) every Gameobj that is not in Keep (a null
    // Keep keeps nothing). Unlike FUN_005424e0 it does not go through FUN_00541040: the
    // remote-physics blocks and the large-solar vector are cleared by the caller.
    void GameobjList::ClearExcept(std::list<CClientGameobj*> const* keep, bool deleteFlag)
    {
        CClientGameobj* go = m_First;
        while (go != nullptr)
        {
            CClientGameobj* const next = go->GetListNext();
            bool keepFlag = false;
            if (keep != nullptr)
            {
                std::list<CClientGameobj*>::const_iterator it = keep->begin();
                for (; it != keep->end(); ++it)
                {
                    if (*it == go)
                    {
                        keepFlag = true;
                        break;
                    }
                }
            }
            if (!keepFlag)
            {
                UnlinkGameobj(go);
                if (deleteFlag)
                    delete go;
            }
            go = next;
        }
    }

    // FUN_005424e0: the next link is read first.
    void GameobjList::Reap()
    {
        CClientGameobj* go = m_First;
        while (go != nullptr)
        {
            CClientGameobj* const next = go->GetListNext();
            if (go->IsDead())
            {
                ClientObjDB_Unregister(go);
                delete go;
            }
            go = next;
        }
    }
} // namespace

IObjDB* GetClientObjDB()
{
    return &g_ClientObjDB;
}

void ClientObjDB_RegisterGameobj(CClientGameobj* go, bool remotePhysics)
{
    // FUN_00540c30
    CSimple* const simple = NarrowSimple(go);

    ClientGameobjKind const kind = go->GetManagerKind();
    if (kind == ClientGameobjKind::SOLAR)
    {
        // get_type's result is not tested.
        if (go->Cobject()->GetRadius() > LARGE_SOLAR_RADIUS_THRESHOLD)
        {
            Uint type = 0;
            go->GetType(type);
            if ((type & OBJ_TRADELANE_RING) == 0)
                g_LargeSolars.push_back(go);
        }

        g_ClientObjDB.m_Lists[2].LinkGameobj(go);

        // Nothing is created here: during a system load the partition was freed by
        // FUN_00540e90 and FUN_00540eb0 bulk-adds every solar afterwards. Simple is not
        // null-tested.
        if (g_ClientObjDB.m_Spatial != nullptr && (simple->GetType() & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        {
            SpatialEntry entry;
            entry.object = static_cast<IObjRW*>(go);
            entry.position = simple->GetPosition();
            entry.radius = simple->GetRadius();
            SpatialAddObject(g_ClientObjDB.m_Spatial, &entry);
        }
    }
    else
    {
        GameobjList* const list = KindList((int)kind);
        if (list != nullptr)
            list->LinkGameobj(go);
    }

    if (!remotePhysics)
        return;

    RemotePhysBlock* const block = new RemotePhysBlock;
    block->elapsedTime = 0.0;
    block->ship = NarrowShip(go);
    g_RemotePhysBlocks.push_back(block);
}

void ClientObjDB_Unregister(CClientGameobj* go)
{
    // FUN_00541040. It only unlinks: both callers delete the Gameobj themselves afterwards.

    // A non-ship (null CShip) matches a block whose Ship is null.
    CShip* const ship = NarrowShip(go);
    std::list<RemotePhysBlock*>::iterator it = g_RemotePhysBlocks.begin();
    for (; it != g_RemotePhysBlocks.end(); ++it)
    {
        if ((*it)->ship == ship)
        {
            delete *it;
            g_RemotePhysBlocks.erase(it);
            break;
        }
    }

    ClientGameobjKind const kind = go->GetManagerKind();
    if (kind == ClientGameobjKind::SOLAR)
    {
        g_ClientObjDB.m_Lists[2].UnlinkGameobj(go);
        std::vector<CClientGameobj*>::iterator large = g_LargeSolars.begin();
        for (; large != g_LargeSolars.end(); ++large)
        {
            if (*large == go)
            {
                g_LargeSolars.erase(large);
                break;
            }
        }

        // Retail does not test the partition (DAT_00678ae0) for null here.
        Uint type = 0;
        if (go->GetType(type) == 0 && (type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        {
            g_ClientObjDB.m_Spatial->Remove(static_cast<IObjRW*>(go));
        }
        return;
    }

    GameobjList* const list = KindList((int)kind);
    if (list != nullptr)
        list->UnlinkGameobj(go);
}

void ClientObjDB_UpdateAll(float dt)
{
    // FUN_00541380 (called from the space frame).
    g_ClientObjDB.m_Lists[1].Update(dt);
    g_ClientObjDB.m_Lists[3].Update(dt);
    g_ClientObjDB.m_Lists[4].Update(dt);
    g_ClientObjDB.m_Lists[5].Update(dt);
    g_ClientObjDB.m_Lists[6].Update(dt);

    // Solars are only updated while the partition exists.
    ISpatialPartition* const spatial = g_ClientObjDB.m_Spatial;
    if (spatial != nullptr)
    {
        // A sphere around the listener camera (FUN_0040f130).
        ICamera* const camera = GetClientSoundListenerObject();
        const Vector* const cameraPos = camera->GetPosition();
        Geometry::Sphere query;
        query.center = *cameraPos;
        query.radius = SPATIAL_UPDATE_RADIUS;
        // The result lives on the stack, as in retail's 0x201c-byte frame.
        SpatialQueryResult result;
        result.capacity = 0x800;
        result.count = 0;
        SpatialFill(spatial, &query, &result);

        for (unsigned index = 0; index < result.count; ++index)
        {
            IObjRW* const item = static_cast<IObjRW*>(result.items[index]);
            // A large solar is left to the vector loop below.
            if (item->Cobject()->GetRadius() > LARGE_SOLAR_RADIUS_THRESHOLD)
            {
                Uint type = 0;
                item->GetType(type);
                if ((type & OBJ_TRADELANE_RING) == 0)
                    continue;
            }
            // Retail's __RTDynamicCast IObjRW -> GameObject.
            CClientGameobj* const go = dynamic_cast<CClientGameobj*>(item);
            if (go != nullptr)
                go->Update(dt);
        }

        // The end is re-read after each call.
        for (size_t index = 0; index < g_LargeSolars.size(); ++index)
            g_LargeSolars[index]->Update(dt);
    }

    g_ClientObjDB.m_Lists[10].Update(dt);
    g_ClientObjDB.m_Lists[0].Update(dt);
    g_ClientObjDB.m_Lists[7].Update(dt);
    g_ClientObjDB.m_Lists[8].Update(dt);
    g_ClientObjDB.m_Lists[9].Update(dt);
}

void ClientObjDB_Reap()
{
    // FUN_00541510: every list, in this order.
    g_ClientObjDB.m_Lists[1].Reap();
    g_ClientObjDB.m_Lists[3].Reap();
    g_ClientObjDB.m_Lists[4].Reap();
    g_ClientObjDB.m_Lists[5].Reap();
    g_ClientObjDB.m_Lists[6].Reap();
    g_ClientObjDB.m_Lists[2].Reap();
    g_ClientObjDB.m_Lists[10].Reap();
    g_ClientObjDB.m_Lists[0].Reap();
    g_ClientObjDB.m_Lists[7].Reap();
    g_ClientObjDB.m_Lists[8].Reap();
    g_ClientObjDB.m_Lists[9].Reap();
}

CClientGameobj* ClientObjDB_FindByCObject(CObject const* obj)
{
    // FUN_005419a0. m_ObjectClass picks the bucket (retail: a byte table for classes 1..0xa7,
    // compares above it). Any other class is no Gameobj.
    int kind = 0;
    switch ((int)obj->GetObjectClass())
    {
    case CObject::CLASS_SHIP: kind = (int)ClientGameobjKind::SHIP; break;
    case CObject::CLASS_SOLAR: kind = (int)ClientGameobjKind::SOLAR; break;
    case CObject::CLASS_BEAM: kind = (int)ClientGameobjKind::BEAM; break;
    case CObject::CLASS_GUIDED: kind = (int)ClientGameobjKind::GUIDED; break;
    case CObject::CLASS_MINE: kind = (int)ClientGameobjKind::MINE; break;
    case CObject::CLASS_COUNTER_MEASURE: kind = (int)ClientGameobjKind::COUNTER_MEASURE; break;
    case CObject::CLASS_LOOT: kind = (int)ClientGameobjKind::LOOT; break;
    case CObject::CLASS_ASTEROID: kind = (int)ClientGameobjKind::MED_ASTEROID; break;
    case CObject::CLASS_DYNAMIC_ASTEROID: kind = (int)ClientGameobjKind::DYNAMIC_ASTEROID; break;
    case CObject::CLASS_OBJECT: kind = (int)ClientGameobjKind::DEBRIS; break;
    default: return nullptr;
    }

    CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
    for (; go != nullptr; go = go->GetListNext())
    {
        if (go->Cobject() == obj)
            return go;
    }
    return nullptr;
}

CClientGameobj* ClientObjDB_GetKindHead(int const* kind)
{
    // FUN_00540fc0: each case returns one bucket's head dword (kind 1 DAT_00678aac, 2 ab8,
    // 3 a94, 4 aa0, 5 a88, 6 a7c, 7 a64, 8 a4c, 9 a40, 10 a70).
    int const index = *kind;
    if (index < 1 || index > 10)
        return nullptr;
    return g_ClientObjDB.m_Lists[index].GetFirst();
}

CClientGameobj* ClientObjDB_LargeSolarFirst(size_t* it)
{
    // FUN_00540a00
    *it = 0;
    if (*it == g_LargeSolars.size())
        return nullptr;
    return g_LargeSolars[*it];
}

CClientGameobj* ClientObjDB_LargeSolarNext(size_t* it)
{
    // FUN_00540a20
    *it = *it + 1;
    if (*it == g_LargeSolars.size())
        return nullptr;
    return g_LargeSolars[*it];
}

bool ClientObjDB_IsLargeSolar(CClientGameobj const* go)
{
    // FUN_00540a40: a null entry ends the walk with false.
    for (size_t index = 0; index < g_LargeSolars.size(); ++index)
    {
        CClientGameobj const* const entry = g_LargeSolars[index];
        if (entry == nullptr)
            return false;
        if (entry == go)
            return true;
    }
    return false;
}

void ClientObjDB_MoveBeams(float dt)
{
    // FUN_00540bd0 (called from the space frame): no null test on the narrowed CBeam.
    int kind = (int)ClientGameobjKind::BEAM;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&kind); go != nullptr; go = go->GetListNext())
    {
        CObject* const obj = go->GetObject();
        CBeam* beam = nullptr;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_BEAM))
            beam = static_cast<CBeam*>(obj);
        beam->Move(dt);
    }
}

// Helpers local to this file.
namespace
{
    // DAT_006754bc -- the number of PhySys collision events FUN_0052fc20 has walked. Its only
    // reader is that increment.
    int g_ClientCollisionEventCount = 0;

    // FUN_0052fe60: one side of a PhySys collision -> the Gameobj of the part's root
    // (FUN_005419a0) and the sub-object it was hit on.
    void ResolveCollisionSide(CObject* part, unsigned partID, CClientGameobj** outGo,
                              unsigned short* outSubObjID)
    {
        *outGo = nullptr;
        *outSubObjID = SUBOBJ_ID_NONE;
        CClientGameobj* const go = ClientObjDB_FindByCObject(GetRoot(part));
        *outGo = go;
        if (go == nullptr)
            return;
        // A non-CEqObj was hit on its root.
        CObject* const obj = go->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        {
            *outSubObjID = SUBOBJ_ID_ROOT;
            return;
        }
        // CObject::part_to_inst inlined on the PART. No entry, or an entry of -1, falls back to
        // the part's own engine instance.
        long inst = part->GetIndex();
        if (part->GetSurfaceManager() != nullptr)
        {
            for (std::vector<PartMapEntry>::const_iterator entry = part->GetPartMap().begin();
                 entry != part->GetPartMap().end(); ++entry)
            {
                if (entry->partID == partID)
                {
                    inst = entry->engineInstanceID;
                    break;
                }
            }
            if (inst == -1)
                inst = part->GetIndex();
        }
        CEqObj* const eq = static_cast<CEqObj*>(obj);
        unsigned short const subObjID = eq->InstToSubobjID(inst);
        *outSubObjID = subObjID;
        if (SubObjectID::IsShieldEquipID(subObjID))
            return;
        // A functioning shield takes the hit.
        CEShield* const shield = CEShield::Cast(eq->GetMutableEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
        if (shield == nullptr)
            return;
        if (!shield->IsFunctioning())
            return;
        *outSubObjID = shield->GetID();
    }

    void const* SubObjArg(unsigned short subObjID)
    {
        // Slot 101 takes the sub-object ids as dwords.
        return reinterpret_cast<void const*>((uintptr_t)subObjID);
    }
} // namespace

void ClientObjDB_ProcessCollisions()
{
    // FUN_0052fc20 (called from the space frame). Each beam's life is read with no null test
    // on the narrowed CBeam; a life below 0 or NaN skips (0.0 is DAT_005c7474).
    int count = 0;
    int kind = (int)ClientGameobjKind::BEAM;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&kind); go != nullptr; go = go->GetListNext())
    {
        CObject* const obj = go->GetObject();
        CBeam* beam = nullptr;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_BEAM))
            beam = static_cast<CBeam*>(obj);
        if (!(beam->GetLifetime() >= 0.0f))
            continue;
        if (go->IsDead())
            continue;
        ++count;
        PhySys::GenerateCollisions(beam);
    }

    LogStream::LogEvent("Timing_cu.collide.num_bullets", (float)count, 4);

    PhySys::CollisionEvent const* begin = nullptr;
    PhySys::CollisionEvent const* end = nullptr;
    PhySys::GetCollisions(StarSysGetActiveSystemID(), begin, end);

    // The next element (stride 0x34) is taken before the dispatch, the end compared after it.
    for (PhySys::CollisionEvent const* event = begin; event != end; ++event)
    {
        ++g_ClientCollisionEventCount;

        CClientGameobj* goA = nullptr;
        unsigned short subA = 0;
        ResolveCollisionSide(event->objectA, event->partIDA, &goA, &subA);
        if (goA == nullptr)
            continue;
        CClientGameobj* goB = nullptr;
        unsigned short subB = 0;
        ResolveCollisionSide(event->objectB, event->partIDB, &goB, &subB);
        if (goB == nullptr)
            continue;

        // Side A's record has both vectors negated.
        ClientCollisionRecord rec;
        rec.point = event->point;
        rec.surfaceNormal.x = -event->surfaceNormal.x;
        rec.surfaceNormal.y = -event->surfaceNormal.y;
        rec.surfaceNormal.z = -event->surfaceNormal.z;
        rec.relativeVelocity.x = -event->relativeVelocity.x;
        rec.relativeVelocity.y = -event->relativeVelocity.y;
        rec.relativeVelocity.z = -event->relativeVelocity.z;
        goA->OnCollision(&rec, SubObjArg(subA), goB, SubObjArg(subB));

        rec.surfaceNormal = event->surfaceNormal;
        rec.relativeVelocity = event->relativeVelocity;
        goB->OnCollision(&rec, SubObjArg(subB), goA, SubObjArg(subA));
    }
}

// Variables local to this file.
namespace
{
    // DAT_00678adc -- this file's lazily acquired 3DMathEngine; FUN_00541580 is its only user.
    CI3DMathEngine* g_RemotePhysMathEngine = nullptr;
} // namespace

void ClientObjDB_UpdateRemotePhysics(float dt)
{
    // FUN_00541580 (called from the space frame).
    if (SinglePlayer())
        return;

    std::list<RemotePhysBlock*>::iterator it = g_RemotePhysBlocks.begin();
    for (; it != g_RemotePhysBlocks.end(); ++it)
    {
        RemotePhysBlock* const block = *it;
        // The sum is formed in double.
        block->elapsedTime = (double)dt + block->elapsedTime;
        CShip* const ship = block->ship;
        block->simulation.Doit((double)dt);

        // No null test on the ship anywhere below.
        if (g_RemotePhysMathEngine == nullptr)
            g_RemotePhysMathEngine = Acquire3DMathEngine();
        Quaternion orientation;
        g_RemotePhysMathEngine->MatrixToQuaternion(orientation,
                                                   ship->GetOrientation());

        // The position is passed twice.
        if (!block->simulation.CheckForSync(ship->GetPosition(), ship->GetPosition(),
                                            orientation))
            continue;

        // IServer slot 52. Port deviation: retail never writes +0x28 and the three bytes after
        // +0x2c (stack contents); the port stores 0.
        SPObjUpdateInfo info;
        info.objectID = ship->GetID();
        info.orientation = orientation;
        info.position = ship->GetPosition();
        info.timestamp = block->elapsedTime;
        info.throttleBits = 0;
        info.state = (unsigned char)ship->GetBehaviorIndex();
        info.Pad_0x2d[0] = 0;
        info.Pad_0x2d[1] = 0;
        info.Pad_0x2d[2] = 0;
        GetLocalServerInterface()->SPObjUpdate(info,
                                               GetPlayerConnectionID());

        // The Timestamp is re-read from the info.
        block->simulation.RemoteUpdate(ship->GetPosition(), orientation, info.timestamp);
    }
}

// Helpers local to this file.
namespace
{
    // The loop FUN_005416c0 repeats once per bucket.
    CClientGameobj* FindObjectInKind(int kind, unsigned objectID)
    {
        CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
        for (; go != nullptr; go = go->GetListNext())
        {
            if (go->GetID() == objectID)
                return go;
        }
        return nullptr;
    }

    // The loop FUN_00541890 runs over buckets 1 and 2. Retail compares through a null narrow
    // too; buckets 1 and 2 only ever hold ships and solars, both CEqObj.
    CClientGameobj* FindEqObjInKind(int kind, unsigned vibeID)
    {
        CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
        for (; go != nullptr; go = go->GetListNext())
        {
            CObject const* const obj = go->Cobject();
            CEqObj const* eqObj = nullptr;
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
                eqObj = static_cast<CEqObj const*>(obj);
            if (eqObj->GetVibe() == vibeID)
                return go;
        }
        return nullptr;
    }
} // namespace

CClientGameobj* ClientObjDB_FindObject(unsigned objectID, int kind)
{
    // FUN_005416c0
    if ((objectID & 0x3fffffff) == 0)
        return nullptr;
    if (kind != 0)
        return FindObjectInKind(kind, objectID);

    int const ORDER[6] = {(int)ClientGameobjKind::SHIP, (int)ClientGameobjKind::GUIDED,
                           (int)ClientGameobjKind::MINE, (int)ClientGameobjKind::COUNTER_MEASURE,
                           (int)ClientGameobjKind::LOOT, (int)ClientGameobjKind::SOLAR};
    for (int orderIndex = 0; orderIndex < 6; ++orderIndex)
    {
        CClientGameobj* const found = FindObjectInKind(ORDER[orderIndex], objectID);
        if (found != nullptr)
            return found;
    }
    return nullptr;
}

CClientGameobj* ClientObjDB_FindEqObjByVibeID(unsigned vibeID, int kind)
{
    // FUN_00541890. Kind != 0 walks that bucket by get_id -- not by the vibe field.
    if ((vibeID & 0x3fffffff) == 0)
        return nullptr;
    if (kind != 0)
        return FindObjectInKind(kind, vibeID);

    CClientGameobj* const ship = FindEqObjInKind((int)ClientGameobjKind::SHIP, vibeID);
    if (ship != nullptr)
        return ship;
    return FindEqObjInKind((int)ClientGameobjKind::SOLAR, vibeID);
}

void ClientObjDB_ClearExcept(std::list<CClientGameobj*> const* keep)
{
    // FUN_00541210 (the star-system unload). A remote-physics block survives only when its Ship
    // is some keep-list value's CShip (a null value, or a non-ship, keeps a block whose Ship is
    // null). A null Keep erases every block.
    std::list<RemotePhysBlock*>::iterator it = g_RemotePhysBlocks.begin();
    while (it != g_RemotePhysBlocks.end())
    {
        bool keepFlag = false;
        if (keep != nullptr)
        {
            std::list<CClientGameobj*>::const_iterator keepIt = keep->begin();
            for (; keepIt != keep->end(); ++keepIt)
            {
                CClientGameobj* const keepGo = *keepIt;
                CShip* const keepShip = keepGo != nullptr ? NarrowShip(keepGo) : nullptr;
                if (keepShip == (*it)->ship)
                {
                    keepFlag = true;
                    break;
                }
            }
        }
        if (keepFlag)
        {
            ++it;
        }
        else
        {
            delete *it;
            it = g_RemotePhysBlocks.erase(it);
        }
    }

    // FUN_00542410 on every list in this order; the large-solar vector is emptied between.
    g_ClientObjDB.m_Lists[1].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[3].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[4].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[5].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[6].ClearExcept(keep, true);
    g_LargeSolars.clear();
    g_ClientObjDB.m_Lists[2].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[10].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[0].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[7].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[8].ClearExcept(keep, true);
    g_ClientObjDB.m_Lists[9].ClearExcept(keep, true);

    // FUN_00540e90's body.
    ClientObjDB_FreeSpatial();
}

void ClientObjDB_FreeSpatial()
{
    // FUN_00540e90
    if (g_ClientObjDB.m_Spatial != nullptr)
    {
        FreeSpatial(g_ClientObjDB.m_Spatial);
        g_ClientObjDB.m_Spatial = nullptr;
    }
}

void ClientObjDB_RebuildSpatial()
{
    // FUN_00540eb0
    if (g_ClientObjDB.m_Spatial != nullptr)
        g_ClientObjDB.m_Spatial->Clear();

    // The count compares unsigned.
    unsigned const solarCount = (unsigned)g_ClientObjDB.m_Lists[2].GetCount();
    if (solarCount == 0)
        return;

    ++g_ClientSpatialRebuildCount;
    if (g_ClientObjDB.m_Spatial == nullptr)
    {
        g_ClientObjDB.m_Spatial = NewSpatial("BSP"); // PTR_LAB_005df8a4
        if (g_ClientObjDB.m_Spatial == nullptr)
            return;
    }

    SpatialEntry* const entries =
        static_cast<SpatialEntry*>(operator new(solarCount * sizeof(SpatialEntry)));
    unsigned added = 0;
    CClientGameobj* cursor = nullptr;
    while (g_ClientObjDB.m_Lists[2].AdvanceCursor(&cursor) != nullptr)
    {
        Uint type = 0;
        if (cursor->GetType(type) != 0)
            continue;
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            continue;
        entries[added].object = static_cast<IObjRW*>(cursor);
        entries[added].position = cursor->Cobject()->GetPosition();
        entries[added].radius = cursor->Cobject()->GetRadius();
        ++added;
    }
    g_ClientObjDB.m_Spatial->AddArray(entries, added);
    operator delete(entries);
}

// ===========================================================================
// OwnerList<pub::SpaceObj::CargoDesc> -- template defined in src/include/Server/Pub.h.
// Retail FreeLancer.exe exports its own copy of all six members (the same code as Common.dll's
// and Server.dll's): ??0 (ord 2, .text:004c9770), copy ??0 (ord 1, .text:004c9790), ??1
// (ord 14, .text:004ced60), ??4 (ord 15, .text:0041c1a0), ??_7 (ord 25, .rdata:005d711c) and
// free (ord 58, .text:004cecf0). This explicit instantiation definition, with
// SHARED_INLINE_API = dllexport under FREELANCER_EXPORTS, emits and exports them here.
// ===========================================================================
// Member-level export cannot emit ??_7, so the vftable is exported by name. The explicit
// instantiation of the constructors above references the vftable, so this TU always defines
// the symbol.
OWNERLIST_CARGODESC_EXPORTS
#pragma comment(linker, "/EXPORT:??_7?$COwnerList@UCargoDesc@SpaceObj@pub@@@@6B@,DATA")
