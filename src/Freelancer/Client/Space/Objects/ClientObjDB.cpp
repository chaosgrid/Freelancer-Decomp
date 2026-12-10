// The client object database: the ten per-kind buckets of live game objects, registration,
// per-frame update, reaping, and lookups by object, archetype and kind.
//
// The interface is declared in ClientObjDB.h.
//
// Retail: freelancer.exe, the client IObjDB (set up by StarSys.cpp).

#include "ClientObjDB.h"
#include "Common/EShield.h"
#include "Common/Geometry.h"
#include "Common/Hierarchy.h"
#include "Common/Projectile.h"

#include "GameObj.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/RemotePhysics.h"
#include "Server/IServerTypes.h"
#include "Common/Universe.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "Space/Environment/StarSys.h"
#include "X86Math/X86Math.h"
#include "Common/FLIDMaker.h"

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
// The client IObjDB.
//
// Type buckets (ClientObjDB_GetKindHead):
//   kind 1 ships   mask walk OBJ_SHIP_MASK
//   kind 2 solars  mask walk OBJ_SOLAR_NO_WAYPOINT_MASK
//   kind 3..10     the other ClientGameobjKind values
// GetBucket: a Common ISpatialPartition, freed by ClientObjDB_FreeSpatial and (re)built with
// NewSpatial("BSP") by ClientObjDB_RebuildSpatial around every system INI load.
// GetZoneDB: the current Universe::ISystem* (EnterStarSystem).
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

        void LinkGameobj(CClientGameobj* go);
        void UnlinkGameobj(CClientGameobj* go);
        CClientGameobj* AdvanceCursor(CClientGameobj** cursorInOut);
        void Update(float dt);
        void ClearExcept(std::list<CClientGameobj*> const* keep, bool deleteFlag);
        void Reap();
    };

    struct CFIObjDB : public IObjDB
    {
        // Lists[1..10] are the m_ManagerKind buckets. Lists[0] is the eleventh list: nothing
        // links into it, but ClientObjDB_ClearExcept, ClientObjDB_UpdateAll and
        // ClientObjDB_Reap all walk it, so it is kept.
        GameobjList Lists[11];
        ISpatialPartition* Spatial;

        IObjRW* __thiscall GetNext(ObjDBCursor* iter) override;
        IObjRW* __thiscall FindByID(unsigned const* objectID) override;
        Universe::ISystem* __thiscall GetZoneDB() override;
        ISpatialPartition* __thiscall GetBucket(unsigned typeMask) override;
    };

    // Append at the tail. A null game object is a no-op.
    // Retail: 0x00542350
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

    // The three shapes are the original's own branches. A null game object skips the unlink
    // but still decrements the count; no caller passes one.
    // Retail: 0x00542390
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

    // A null cursor starts at First, otherwise the cursor's ListNext. No null
    // tests.
    // Retail: 0x00542330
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

    // One arm of GetNext (the original has an out-of-line copy for the last three arms). A walk
    // already parked in another list yields nothing for this arm. Otherwise the saved cursor
    // advances until a game object whose CSimple has a m_TypeBits bit in mask; the narrowed
    // pointer is dereferenced without a test. The list's end clears the iterator and yields
    // nothing. The cursor's node is a CClientGameobj, its list a GameobjList.
    // Retail: 0x005420a0
    CClientGameobj* WalkListArm(ObjDBCursor* iter, GameobjList* list, unsigned mask)
    {
        if (iter->List != nullptr && iter->List != list)
            return nullptr;

        CClientGameobj* cursorScratch = static_cast<CClientGameobj*>(iter->Node);
        for (;;)
        {
            CClientGameobj* const go = list->AdvanceCursor(&cursorScratch);
            if (go == nullptr)
            {
                iter->Node = nullptr;
                iter->List = nullptr;
                return nullptr;
            }
            CObject* const obj = const_cast<CObject*>(go->Cobject());
            CSimple* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SIMPLE);
            if ((simple->GetType() & mask) == 0)
                continue;
            iter->Node = cursorScratch;
            iter->List = list;
            return go;
        }
    }

    // Retail: 0x00541d60
    IObjRW* __thiscall CFIObjDB::GetNext(ObjDBCursor* iter)
    {
        // The mask is re-read before every arm, and an arm runs only while nothing has been
        // found. No null test on the iterator.
        CClientGameobj* hit = nullptr;

        if ((iter->Mask & OBJ_SHIP_MASK) != 0)
            hit = WalkListArm(iter, &Lists[1], iter->Mask);
        if ((iter->Mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[2], iter->Mask);
        if ((iter->Mask & OBJ_LOOT) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[7], iter->Mask);
        if ((iter->Mask & OBJ_ASTEROID) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[8], iter->Mask);
        if ((iter->Mask & OBJ_DYNAMIC_ASTEROID) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[9], iter->Mask);
        if ((iter->Mask & OBJ_GUIDED) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[4], iter->Mask);
        if ((iter->Mask & OBJ_MINE) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[5], iter->Mask);
        if ((iter->Mask & OBJ_COUNTERMEASURE) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[6], iter->Mask);
        if ((iter->Mask & OBJ_BULLET) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[3], iter->Mask);

        return hit;
    }

    // Retail: 0x00542130
    IObjRW* __thiscall CFIObjDB::FindByID(unsigned const* objectID)
    {
        // ClientObjDB_FindObject(*objectID, 0). The id is dereferenced unconditionally.
        return ClientObjDB_FindObject(*objectID, 0);
    }

    // Retail: 0x005422c0
    Universe::ISystem* __thiscall CFIObjDB::GetZoneDB()
    {
        // The current system (owned by StarSys.cpp).
        return const_cast<Universe::ISystem*>(StarSysGetSystem());
    }

    // Retail: 0x005422d0
    ISpatialPartition* __thiscall CFIObjDB::GetBucket(unsigned typeMask)
    {
        // The partition is only created by ClientObjDB_RebuildSpatial at the end of a system
        // load.
        if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return nullptr;
        return Spatial;
    }

    // Incremented by ClientObjDB_RebuildSpatial on every non-empty rebuild; nothing reads it.
    unsigned g_ClientSpatialRebuildCount = 0;

    // A solar whose radius is above it is a "large" solar.
    constexpr float LARGE_SOLAR_RADIUS_THRESHOLD = 200.0f;
    // The radius of ClientObjDB_UpdateAll's update sphere around the listener camera.
    constexpr float SPATIAL_UPDATE_RADIUS = 10000.0f;

    // Large solars. A solar game object goes in when its radius is above 200 and its type is
    // not OBJ_TRADELANE_RING. ClientObjDB_UpdateAll updates them every frame no matter where the
    // camera is, and skips them in its sphere query; ClientObjDB_Unregister erases them.
    std::vector<CClientGameobj*> g_LargeSolars;

    // The block ClientObjDB_RegisterGameobj allocates for a remote-physics game object;
    // ClientObjDB_Unregister frees it.
    struct RemotePhysBlock
    {
        // ClientObjDB_UpdateRemotePhysics adds dt to it as a double every multiplayer frame and
        // sends it as SPObjUpdateInfo::Timestamp.
        double ElapsedTime;
        CShip* Ship;                           // ClientObjDB_Unregister matches blocks on it
        // The original has an alignment dword here, before the 8-aligned simulation, that
        // nothing writes or reads.
        CRemotePhysicsSimulation Simulation;
    };

    // ClientObjDB_Unregister erases the first node whose block's Ship matches.
    std::list<RemotePhysBlock*> g_RemotePhysBlocks;

    // The CObject a game object wraps, narrowed the way ClientObjDB_RegisterGameobj /
    // ClientObjDB_Unregister do it. Both dereference the game object unconditionally.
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

    // Every list starts empty and the partition null; the value-initialized static object
    // starts in exactly that state.
    static CFIObjDB g_ClientObjDB = {};

    // The list ClientObjDB_RegisterGameobj / ClientObjDB_Unregister switch m_ManagerKind into.
    GameobjList* KindList(int kind)
    {
        if ((unsigned)(kind - 1) > 9)
            return nullptr;
        return &g_ClientObjDB.Lists[kind];
    }

    // The next link is read after the update.
    // Retail: 0x005424b0
    void GameobjList::Update(float dt)
    {
        CClientGameobj* go = m_First;
        while (go != nullptr)
        {
            go->Update(dt);
            go = go->GetListNext();
        }
    }

    // Unlink (and, with deleteFlag, delete) every game object that is not in keep (a null keep
    // keeps nothing). Unlike Reap it does not go through ClientObjDB_Unregister: the
    // remote-physics blocks and the large-solar vector are cleared by the caller.
    // Retail: 0x00542410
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

    // The next link is read first.
    // Retail: 0x005424e0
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

// Retail: 0x00540c30
void ClientObjDB_RegisterGameobj(CClientGameobj* go, bool remotePhysics)
{
    CSimple* const simple = NarrowSimple(go);

    ClientGameobjKind const kind = go->GetManagerKind();
    if (kind == ClientGameobjKind::SOLAR)
    {
        // GetType's result is not tested.
        if (go->Cobject()->GetRadius() > LARGE_SOLAR_RADIUS_THRESHOLD)
        {
            Uint type = 0;
            go->GetType(type);
            if ((type & OBJ_TRADELANE_RING) == 0)
                g_LargeSolars.push_back(go);
        }

        g_ClientObjDB.Lists[2].LinkGameobj(go);

        // Nothing is created here: during a system load the partition was freed by
        // ClientObjDB_FreeSpatial and ClientObjDB_RebuildSpatial bulk-adds every solar
        // afterwards. simple is not null-tested.
        if (g_ClientObjDB.Spatial != nullptr && (simple->GetType() & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        {
            SpatialEntry entry;
            entry.Object = static_cast<IObjRW*>(go);
            entry.Position = simple->GetPosition();
            entry.Radius = simple->GetRadius();
            SpatialAddObject(g_ClientObjDB.Spatial, &entry);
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
    block->ElapsedTime = 0.0;
    block->Ship = NarrowShip(go);
    g_RemotePhysBlocks.push_back(block);
}

// Retail: 0x00541040
void ClientObjDB_Unregister(CClientGameobj* go)
{
    // It only unlinks: both callers delete the game object themselves afterwards.

    // A non-ship (null CShip) matches a block whose Ship is null.
    CShip* const ship = NarrowShip(go);
    std::list<RemotePhysBlock*>::iterator it = g_RemotePhysBlocks.begin();
    for (; it != g_RemotePhysBlocks.end(); ++it)
    {
        if ((*it)->Ship == ship)
        {
            delete *it;
            g_RemotePhysBlocks.erase(it);
            break;
        }
    }

    ClientGameobjKind const kind = go->GetManagerKind();
    if (kind == ClientGameobjKind::SOLAR)
    {
        g_ClientObjDB.Lists[2].UnlinkGameobj(go);
        std::vector<CClientGameobj*>::iterator large = g_LargeSolars.begin();
        for (; large != g_LargeSolars.end(); ++large)
        {
            if (*large == go)
            {
                g_LargeSolars.erase(large);
                break;
            }
        }

        // The partition is not tested for null here.
        Uint type = 0;
        if (go->GetType(type) == 0 && (type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        {
            g_ClientObjDB.Spatial->Remove(static_cast<IObjRW*>(go));
        }
        return;
    }

    GameobjList* const list = KindList((int)kind);
    if (list != nullptr)
        list->UnlinkGameobj(go);
}

// Retail: 0x00541380
void ClientObjDB_UpdateAll(float dt)
{
    // Called from the space frame.
    g_ClientObjDB.Lists[1].Update(dt);
    g_ClientObjDB.Lists[3].Update(dt);
    g_ClientObjDB.Lists[4].Update(dt);
    g_ClientObjDB.Lists[5].Update(dt);
    g_ClientObjDB.Lists[6].Update(dt);

    // Solars are only updated while the partition exists.
    ISpatialPartition* const spatial = g_ClientObjDB.Spatial;
    if (spatial != nullptr)
    {
        // A sphere around the listener camera.
        ICamera* const camera = GetClientSoundListenerObject();
        const Vector* const cameraPos = camera->GetPosition();
        Geometry::Sphere query;
        query.center = *cameraPos;
        query.radius = SPATIAL_UPDATE_RADIUS;
        // The result lives on the stack, as in the original.
        SpatialQueryResult result;
        result.Capacity = 0x800;
        result.Count = 0;
        SpatialFill(spatial, &query, &result);

        for (unsigned index = 0; index < result.Count; ++index)
        {
            IObjRW* const item = static_cast<IObjRW*>(result.Items[index]);
            // A large solar is left to the vector loop below.
            if (item->Cobject()->GetRadius() > LARGE_SOLAR_RADIUS_THRESHOLD)
            {
                Uint type = 0;
                item->GetType(type);
                if ((type & OBJ_TRADELANE_RING) == 0)
                    continue;
            }
            // A dynamic cast IObjRW -> CClientGameobj.
            CClientGameobj* const go = dynamic_cast<CClientGameobj*>(item);
            if (go != nullptr)
                go->Update(dt);
        }

        // The end is re-read after each call.
        for (size_t index = 0; index < g_LargeSolars.size(); ++index)
            g_LargeSolars[index]->Update(dt);
    }

    g_ClientObjDB.Lists[10].Update(dt);
    g_ClientObjDB.Lists[0].Update(dt);
    g_ClientObjDB.Lists[7].Update(dt);
    g_ClientObjDB.Lists[8].Update(dt);
    g_ClientObjDB.Lists[9].Update(dt);
}

// Retail: 0x00541510
void ClientObjDB_Reap()
{
    // Every list, in this order.
    g_ClientObjDB.Lists[1].Reap();
    g_ClientObjDB.Lists[3].Reap();
    g_ClientObjDB.Lists[4].Reap();
    g_ClientObjDB.Lists[5].Reap();
    g_ClientObjDB.Lists[6].Reap();
    g_ClientObjDB.Lists[2].Reap();
    g_ClientObjDB.Lists[10].Reap();
    g_ClientObjDB.Lists[0].Reap();
    g_ClientObjDB.Lists[7].Reap();
    g_ClientObjDB.Lists[8].Reap();
    g_ClientObjDB.Lists[9].Reap();
}

// Retail: 0x005419a0
CClientGameobj* ClientObjDB_FindByCObject(CObject const* obj)
{
    // ObjectClass picks the bucket. Any other class is no game object.
    int kind = 0;
    switch ((int)obj->ObjectClass)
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

// Retail: 0x00540fc0
CClientGameobj* ClientObjDB_GetKindHead(int const* kind)
{
    // Each kind returns one bucket's head.
    int const index = *kind;
    if (index < 1 || index > 10)
        return nullptr;
    return g_ClientObjDB.Lists[index].GetFirst();
}

// Retail: 0x00540a00
CClientGameobj* ClientObjDB_LargeSolarFirst(size_t* it)
{
    *it = 0;
    if (*it == g_LargeSolars.size())
        return nullptr;
    return g_LargeSolars[*it];
}

// Retail: 0x00540a20
CClientGameobj* ClientObjDB_LargeSolarNext(size_t* it)
{
    *it = *it + 1;
    if (*it == g_LargeSolars.size())
        return nullptr;
    return g_LargeSolars[*it];
}

// Retail: 0x00540a40
bool ClientObjDB_IsLargeSolar(CClientGameobj const* go)
{
    // A null entry ends the walk with false.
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

// Retail: 0x00540bd0
void ClientObjDB_MoveBeams(float dt)
{
    // Called from the space frame; no null test on the narrowed CBeam.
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
    // The number of PhySys collision events ClientObjDB_ProcessCollisions has walked. Its only
    // reader is that increment.
    int g_ClientCollisionEventCount = 0;

    // One side of a PhySys collision -> the game object of the part's root
    // (ClientObjDB_FindByCObject) and the sub-object it was hit on.
    // Retail: 0x0052fe60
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
        // CObject::PartToInst inlined on the part. No entry, or an entry of -1, falls back to
        // the part's own engine instance.
        long inst = part->GetIndex();
        if (part->SurfaceManager != nullptr)
        {
            for (std::vector<PartMapEntry>::const_iterator entry = part->PartMap.begin();
                 entry != part->PartMap.end(); ++entry)
            {
                if (entry->PartID == partID)
                {
                    inst = entry->EngineInstanceID;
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
        CEShield* const shield = CEShield::Cast(eq->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
        if (shield == nullptr)
            return;
        if (!shield->IsFunctioning())
            return;
        *outSubObjID = shield->GetID();
    }

    void const* SubObjArg(unsigned short subObjID)
    {
        // OnCollision takes the sub-object ids as dwords.
        return reinterpret_cast<void const*>((uintptr_t)subObjID);
    }
} // namespace

// Retail: 0x0052fc20
void ClientObjDB_ProcessCollisions()
{
    // Called from the space frame. Each beam's life is read with no null test on the narrowed
    // CBeam; a life below 0 or NaN skips.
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

    // The next element is taken before the dispatch, the end compared after it.
    for (PhySys::CollisionEvent const* event = begin; event != end; ++event)
    {
        ++g_ClientCollisionEventCount;

        CClientGameobj* goA = nullptr;
        unsigned short subA = 0;
        ResolveCollisionSide(event->ObjectA, event->PartIDA, &goA, &subA);
        if (goA == nullptr)
            continue;
        CClientGameobj* goB = nullptr;
        unsigned short subB = 0;
        ResolveCollisionSide(event->ObjectB, event->PartIDB, &goB, &subB);
        if (goB == nullptr)
            continue;

        // Side A's record has both vectors negated.
        ClientCollisionRecord rec;
        rec.Point = event->Point;
        rec.SurfaceNormal.x = -event->SurfaceNormal.x;
        rec.SurfaceNormal.y = -event->SurfaceNormal.y;
        rec.SurfaceNormal.z = -event->SurfaceNormal.z;
        rec.RelativeVelocity.x = -event->RelativeVelocity.x;
        rec.RelativeVelocity.y = -event->RelativeVelocity.y;
        rec.RelativeVelocity.z = -event->RelativeVelocity.z;
        goA->OnCollision(&rec, SubObjArg(subA), goB, SubObjArg(subB));

        rec.SurfaceNormal = event->SurfaceNormal;
        rec.RelativeVelocity = event->RelativeVelocity;
        goB->OnCollision(&rec, SubObjArg(subB), goA, SubObjArg(subA));
    }
}

// Variables local to this file.
namespace
{
    // This file's lazily acquired 3D math engine; ClientObjDB_UpdateRemotePhysics is its only
    // user.
    CI3DMathEngine* g_RemotePhysMathEngine = nullptr;
} // namespace

// Retail: 0x00541580
void ClientObjDB_UpdateRemotePhysics(float dt)
{
    // Called from the space frame.
    if (SinglePlayer())
        return;

    std::list<RemotePhysBlock*>::iterator it = g_RemotePhysBlocks.begin();
    for (; it != g_RemotePhysBlocks.end(); ++it)
    {
        RemotePhysBlock* const block = *it;
        // The sum is formed in double.
        block->ElapsedTime = (double)dt + block->ElapsedTime;
        CShip* const ship = block->Ship;
        block->Simulation.Doit((double)dt);

        // No null test on the ship anywhere below.
        if (g_RemotePhysMathEngine == nullptr)
            g_RemotePhysMathEngine = Acquire3DMathEngine();
        Quaternion orientation;
        g_RemotePhysMathEngine->MatrixToQuaternion(orientation,
                                                   ship->GetOrientation());

        // The position is passed twice.
        if (!block->Simulation.CheckForSync(ship->GetPosition(), ship->GetPosition(),
                                            orientation))
            continue;

        // The original never writes ThrottleBits and the three pad bytes after State (stack
        // contents); here they are 0.
        SPObjUpdateInfo info;
        info.ObjectID = ship->GetID();
        info.Orientation = orientation;
        info.Position = ship->GetPosition();
        info.Timestamp = block->ElapsedTime;
        info.ThrottleBits = 0;
        info.State = (unsigned char)ship->BehaviorIndex;
        info.Pad_0x2d[0] = 0;
        info.Pad_0x2d[1] = 0;
        info.Pad_0x2d[2] = 0;
        GetLocalServerInterface()->SPObjUpdate(info,
                                               GetPlayerConnectionID());

        // The Timestamp is re-read from the info.
        block->Simulation.RemoteUpdate(ship->GetPosition(), orientation, info.Timestamp);
    }
}

// Helpers local to this file.
namespace
{
    // The loop ClientObjDB_FindObject repeats once per bucket.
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

    // The loop ClientObjDB_FindEqObjByVibeID runs over buckets 1 and 2. The narrowed pointer
    // is not null-tested; buckets 1 and 2 only ever hold ships and solars, both CEqObj.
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

// Retail: 0x005416c0
CClientGameobj* ClientObjDB_FindObject(unsigned objectID, int kind)
{
    if ((objectID & FLIDMaker::ID_VALUE_MASK) == 0)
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

// Retail: 0x00541890
CClientGameobj* ClientObjDB_FindEqObjByVibeID(unsigned vibeID, int kind)
{
    // kind != 0 walks that bucket by GetID -- not by the vibe field.
    if ((vibeID & FLIDMaker::ID_VALUE_MASK) == 0)
        return nullptr;
    if (kind != 0)
        return FindObjectInKind(kind, vibeID);

    CClientGameobj* const ship = FindEqObjInKind((int)ClientGameobjKind::SHIP, vibeID);
    if (ship != nullptr)
        return ship;
    return FindEqObjInKind((int)ClientGameobjKind::SOLAR, vibeID);
}

// Retail: 0x00541210
void ClientObjDB_ClearExcept(std::list<CClientGameobj*> const* keep)
{
    // The star-system unload. A remote-physics block survives only when its Ship is some
    // keep-list value's CShip (a null value, or a non-ship, keeps a block whose Ship is null).
    // A null keep erases every block.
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
                if (keepShip == (*it)->Ship)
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

    // GameobjList::ClearExcept on every list in this order; the large-solar vector is emptied
    // between.
    g_ClientObjDB.Lists[1].ClearExcept(keep, true);
    g_ClientObjDB.Lists[3].ClearExcept(keep, true);
    g_ClientObjDB.Lists[4].ClearExcept(keep, true);
    g_ClientObjDB.Lists[5].ClearExcept(keep, true);
    g_ClientObjDB.Lists[6].ClearExcept(keep, true);
    g_LargeSolars.clear();
    g_ClientObjDB.Lists[2].ClearExcept(keep, true);
    g_ClientObjDB.Lists[10].ClearExcept(keep, true);
    g_ClientObjDB.Lists[0].ClearExcept(keep, true);
    g_ClientObjDB.Lists[7].ClearExcept(keep, true);
    g_ClientObjDB.Lists[8].ClearExcept(keep, true);
    g_ClientObjDB.Lists[9].ClearExcept(keep, true);

    ClientObjDB_FreeSpatial();
}

// Retail: 0x00540e90
void ClientObjDB_FreeSpatial()
{
    if (g_ClientObjDB.Spatial != nullptr)
    {
        FreeSpatial(g_ClientObjDB.Spatial);
        g_ClientObjDB.Spatial = nullptr;
    }
}

// Retail: 0x00540eb0
void ClientObjDB_RebuildSpatial()
{
    if (g_ClientObjDB.Spatial != nullptr)
        g_ClientObjDB.Spatial->Clear();

    // The count compares unsigned.
    unsigned const solarCount = (unsigned)g_ClientObjDB.Lists[2].GetCount();
    if (solarCount == 0)
        return;

    ++g_ClientSpatialRebuildCount;
    if (g_ClientObjDB.Spatial == nullptr)
    {
        g_ClientObjDB.Spatial = NewSpatial("BSP");
        if (g_ClientObjDB.Spatial == nullptr)
            return;
    }

    SpatialEntry* const entries =
        static_cast<SpatialEntry*>(operator new(solarCount * sizeof(SpatialEntry)));
    unsigned added = 0;
    CClientGameobj* cursor = nullptr;
    while (g_ClientObjDB.Lists[2].AdvanceCursor(&cursor) != nullptr)
    {
        Uint type = 0;
        if (cursor->GetType(type) != 0)
            continue;
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            continue;
        entries[added].Object = static_cast<IObjRW*>(cursor);
        entries[added].Position = cursor->Cobject()->GetPosition();
        entries[added].Radius = cursor->Cobject()->GetRadius();
        ++added;
    }
    g_ClientObjDB.Spatial->AddArray(entries, added);
    operator delete(entries);
}

// ===========================================================================
// COwnerList<pub::SpaceObj::CargoDesc> -- template defined in src/include/Server/Pub.h.
// FreeLancer.exe exports its own copy of all six members (the same code as Common.dll's and
// Server.dll's): the constructor, the copy constructor, the destructor, operator=, the vftable
// and free. This explicit instantiation definition, with SHARED_INLINE_API = dllexport under
// FREELANCER_EXPORTS, emits and exports them here.
// ===========================================================================
// Member-level export cannot emit ??_7, so the vftable is exported by name. The explicit
// instantiation of the constructors above references the vftable, so this TU always defines
// the symbol.
OWNERLIST_CARGODESC_EXPORTS
#pragma comment(linker, "/EXPORT:??_7?$COwnerList@UCargoDesc@SpaceObj@pub@@@@6B@,DATA")
