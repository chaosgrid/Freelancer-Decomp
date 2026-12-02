// The Loot behavior: picks the nearest collectable loot and flies to it to collect it.
//
// The class is declared in common_lootbehavior.h. It skips nearly empty containers already
// claimed by another ship's Loot behavior.
//
// Retail: Common.dll, class LootBehavior.

#include "AI/Behaviors/common_lootbehavior.h"

#include "bit_cast.h"  // BitCast
#include "common_aisteer.h"        // AITarget
#include "common_archetype.h"      // Archetype::Ship::m_HoldSize, Archetype::Root::get_class_type
#include "common_cequip.h"         // ScanList
#include "common_cobject.h"        // CObject, CShip, CLoot, CEqObj::get_behavior_interface
#include "common_iface.h"          // IObjInspect, IObjAffect, IObjRW, IBehaviorManager, EquipmentVal
#include "common_misc.h"           // SUBOBJ_ID_NONE
#include "common_systemmanager.h"  // SystemManager -- what m_SysMgr points at
#include "optional_fixes.h"        // FL_FIX_NPC_LOOT_SCAN

#include <cstring>

namespace
{
    // `MOV EAX,[Sys+8]; ... LEA ECX,[EAX-8]` -- the owner ship, null arm included.
    IObjRW* OwnShip(SystemManager* sys)
    {
        return WatchedObject(sys->m_Watcher);
    }

    // The inlined `cobject(); (+0x4c & Mask) == Mask ? obj : 0` filter.
    CObject const* CObjectOfClass(IObjInspect const* obj, unsigned mask)
    {
        CObject const* const c = obj->Cobject();
        if (c != nullptr && ((unsigned)c->m_ObjectClass & mask) == mask)
            return c;
        return nullptr;
    }

    // The cargo-hold check retail inlines twice (062ce8a4, 062ceb9e). The own ship's CShip is
    // null when it is not one, and retail then faults on [ECX+0x88]. True when the free
    // fraction exceeds 0.2 (double .rdata:0639fa50).
    bool OwnHoldHasRoom(SystemManager* sys)
    {
        CShip const* const ship = static_cast<CShip const*>(CObjectOfClass(OwnShip(sys), CObject::CLASS_SHIP));
        Archetype::CShipArchetype const* const arch = static_cast<Archetype::CShipArchetype const*>(ship->m_Archetype);
        double fraction = 0.0;
        if ((double)arch->m_HoldSize > 0.0)
            fraction = (double)ship->GetCargoHoldRemaining() / arch->m_HoldSize;
        return fraction > 0.2;
    }

    // The inlined 0x5f3759df distance (062cea9b, 062cec90): (dz*dz + dx*dx) + dy*dy kept on the
    // x87 stack, only its float image seeding the magic.
    double FastDistance(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - b.x;
        double const dy = (double)a.y - b.y;
        double const dz = (double)a.z - b.z;
        double const distSq = (dz * dz + dx * dx) + dy * dy;
        float const distSqF = (float)distSq;
        int const bits = BitCast<int>(distSqF);
        int const seedBits = 0x5f3759df - (bits >> 1);
        float const seed = BitCast<float>(seedBits);
        return ((1.5f - (((double)seed * seed) * distSq) * 0.5f) * seed) * distSq;
    }

    // FUN_062ecd90: `this` is the SystemManager+0x1498 tractor record {m_TractorOwner, m_TractorTargetWatcher,
    // TractorEquipId = tractor equipment id}. Points the tractor at Target through the owner
    // ship's IObjAffect::TractorSingle (slot 0x40).
    bool TractorActivate(SystemManager* sys, IObjRW* target)
    {
        if (target == nullptr)
            return false;
        unsigned short const* const id = &sys->m_TractorEquipID;
        if (*id == SUBOBJ_ID_NONE)
            return false;
        IObjRW* const current = WatchedObject(sys->m_TractorTargetWatcher);
        if (current != nullptr && current->GetID() == target->GetID())
            return false;
        sys->m_TractorTargetWatcher.Set(reinterpret_cast<CWatchable const*>(reinterpret_cast<char*>(target) + 8));
        IObjRW* const owner = WatchedObject(sys->m_TractorOwner->m_Watcher);
        int const result = static_cast<IObjAffect*>(owner)->TractorSingle(id, WatchedObject(sys->m_TractorTargetWatcher), -1);
        return result == 0;
    }

    // FUN_062ece40: releases the tractor through IObjAffect::ToggleItem (slot 0x4c).
    bool TractorRelease(SystemManager* sys)
    {
        if (WatchedObject(sys->m_TractorTargetWatcher) == nullptr)
            return false;
        unsigned short const* const id = &sys->m_TractorEquipID;
        if (*id == SUBOBJ_ID_NONE)
            return false;
        sys->m_TractorTargetWatcher.Set(nullptr);
        IObjRW* const owner = WatchedObject(sys->m_TractorOwner->m_Watcher);
        return static_cast<IObjAffect*>(owner)->ToggleItem(id, false, -1) == 0;
    }
}

// ----------------------------------------------------------------------------
// FUN_062ce400.
// ----------------------------------------------------------------------------
CLootBehavior::CLootBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Move()                        // FUN_062d4e60
    , m_Face()                        // FUN_062d6750
    , m_HasTractor164(0)             // not written by retail's ctor; SetContext writes it
    , Pad165{}
    , m_TractorReach168(0.0f)         // not written by retail's ctor; SetContext writes it
    , m_Flag16c(1)
    , Pad16d{}
    , m_Field170(13.0f)
    , m_Target{}
{
}

// FUN_062ce4c0 (scalar deleting FUN_062ce4a0).
CLootBehavior::~CLootBehavior()
{
}

// ----------------------------------------------------------------------------
// Slot 1, LAB_062ce550.
// ----------------------------------------------------------------------------
bool CLootBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);              // FUN_062d2090
    if (ok)
    {
        m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
        m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    }

    // The rest runs whether or not the binder accepted the context.
    m_Target.watcher.Set(nullptr);
    m_Target.directed = 0;
    m_HasTractor164 = 0;
    m_TractorReach168 = 0.0f;

    // Retail reuses its own two argument slots as one EquipmentVal{Value, EquipId}, the id
    // seeded with SUBOBJ_ID_NONE.
    EquipmentVal tractor;
    tractor.value = 0.0f;
    tractor.equipID = SUBOBJ_ID_NONE;
    tractor.pad = 0;
    IObjRW* const ship = OwnShip(m_SysMgr);
    if (ship->FindEquipment(&tractor.equipID, 1, EQUIP_TYPE_TRACTOR) == 0)  // tractor class
    {
        m_HasTractor164 = 1;
        if (OwnShip(m_SysMgr)->GetEquipmentVal(tractor, tractor.equipID,
                                                  EQUIP_VAL_RANGE, 0.0f) == 0)
        {
            // Double 0.75 (.rdata:0639fe28), rounded once.
            m_TractorReach168 = (float)((double)tractor.value * 0.75);
        }
    }
    return ok;
}

// ----------------------------------------------------------------------------
// Slot 3, LAB_062cd5d0: jumps to Behavior's slot 3.
// ----------------------------------------------------------------------------
void CLootBehavior::OnEngage()
{
    CBehavior::OnEngage();
}

// ----------------------------------------------------------------------------
// Slot 4, FUN_062ce660.
// ----------------------------------------------------------------------------
void CLootBehavior::OnDisengage()
{
    m_Target.watcher.Set(nullptr);
    m_Target.directed = 0;
    m_Move.Commit();
    m_Face.Commit();
    (void)TractorRelease(m_SysMgr);
    CBehavior::OnDisengage();
}

// ----------------------------------------------------------------------------
// Slot 5, FUN_062ce6b0.
// ----------------------------------------------------------------------------
int CLootBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    // Only with a tractor and the TargetManager in attack state 2.
    if (m_HasTractor164 != 0 && m_SysMgr->m_Targeting.m_AttackState == CTargetManager::ATTACK_STATE_COMBAT_OVER)
    {
        if (WatchedObject(m_Target.watcher) == nullptr)
            (void)AcquireLootTarget(&m_Target);
        if (WatchedObject(m_Target.watcher) != nullptr)
        {
            m_Readiness = m_Disabled ? 3 : 0;
            return m_Readiness;
        }
    }
    m_Readiness = m_Disabled ? 3 : 2;
    return m_Readiness;
}

// ----------------------------------------------------------------------------
// FUN_062ce740: false when another ship is currently looting this same loot.
// ----------------------------------------------------------------------------
bool CLootBehavior::IsLootUnclaimed(IObjRW* loot)
{
    // The CLoot is null when the object is not loot, and retail then reads [0+0xf0]. More
    // than one unit is never contested.
    CLoot const* const lootObj = static_cast<CLoot const*>(CObjectOfClass(loot, CObject::CLASS_LOOT));
    if (lootObj->m_Units > 1)
        return true;

    // Every ship-class object in the owner's scan list (FUN_062e74e0).
    ScanList const* list = nullptr;
    (void)m_SysMgr->m_Timers.GetOwnScanList(list, OBJ_SHIP_MASK);
    if (list == nullptr)
        return false;

    for (int index = 0; (unsigned)index < (unsigned)list->m_Count; ++index)   // unsigned compare
    {
        IObjRW* const other = WatchedObject(list->m_Entries[index]);
        if (other == OwnShip(m_SysMgr))
            continue;
        unsigned otherType = 0;                                     // not pre-set in retail
        other->GetType(otherType);                                 // result unread
        if ((otherType & OBJ_SHIP_MASK) == 0)
            continue;
        CObject const* const otherShip = CObjectOfClass(other, CObject::CLASS_SHIP);
        if (otherShip == nullptr)
            continue;
        IBehaviorManager* const manager =
            const_cast<CEqObj*>(static_cast<CEqObj const*>(otherShip))->GetBehaviorInterface();
        if (manager == nullptr)
            continue;
        if (manager->m_CurrentBehaviorIndex != BEHAVIOR_LOOT)                  // currently looting
            continue;
        // Its LootBehavior (dispatch slot 16, +0x1b4) chases this loot.
        CLootBehavior const* const otherLoot = static_cast<CLootBehavior const*>(manager->m_BehaviorDispatchTable[16]);
        if (WatchedObject(otherLoot->m_Target.watcher) == loot)
            return false;
    }
    return true;
}

// ----------------------------------------------------------------------------
// FUN_062ce870: pick the nearest unclaimed loot the personality wants.
// ----------------------------------------------------------------------------
bool CLootBehavior::AcquireLootTarget(FLootTarget* slot)
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::JobStruct const& job = sys->m_PersonalityData.m_JobParams;
    if (job.lootPreference == 0)                                    // Sys+0x18fc
        return false;
    if (!OwnHoldHasRoom(sys))
        return false;

    Vector const& ownPos = sys->m_SelfTarget.m_Iface->GetTransform().translation;

    IObjRW* best = nullptr;
    float bestDistance = 3.40282347e+38f;                           // 0x7f7fffff
    ScanList const* list = nullptr;
    (void)sys->m_Timers.GetOwnScanList(list, OBJ_LOOT);   // loot class
    if (list == nullptr)
        return false;

    for (int index = 0; (unsigned)index < (unsigned)list->m_Count; ++index)
    {
        IObjRW* const candidate = WatchedObject(list->m_Entries[index]);
        unsigned candidateType = 0;                                 // not pre-set in retail
        candidate->GetType(candidateType);
        if ((candidateType & OBJ_LOOT) == 0)
            continue;

#if FL_FIX_NPC_LOOT_SCAN
        // Retail (FUN_062ce870) ends the whole scan at each failed test below (JE 062ceb0f,
        // past the loop), so every crate after an unwanted one is ignored. The port skips only
        // that crate, as retail already does for non-loot and claimed crates (062ceaf4).
#else
        // Retail: each failed test below ends the whole scan (`JE 062ceb0f`, past the loop),
        // not just this candidate.
#endif
        CLoot const* const loot = static_cast<CLoot const*>(CObjectOfClass(candidate, CObject::CLASS_LOOT));
        if (loot->m_CanAITractor == 0)                               // +0xfc
#if FL_FIX_NPC_LOOT_SCAN
            continue;
#else
            break;
#endif

        int const kind = (int)loot->m_ContentsArch->GetClassType();
        if (kind == Archetype::A_CLASS_COMMODITY)
        {
            // Commodities need loot flag bit 0 and, when the personality lists goods
            // (+0x1904 count, +0x1908 ids), the candidate's good among them.
            if ((job.lootPreference & pub::AI::Personality::JobStruct::LOOT_PREF_COMMODITIES) == 0)
#if FL_FIX_NPC_LOOT_SCAN
                continue;
#else
                break;
#endif
            int const listCount = job.scanForCargoCount;
            if (listCount > 0)
            {
                unsigned goodID = 0;
                if (candidate->GetGoodID(goodID) == 0)
                {
#if FL_FIX_NPC_LOOT_SCAN
                    int GoodIndex = 0;
                    while (GoodIndex < ListCount && Job.ScanForCargo[GoodIndex] != GoodId)
                        ++GoodIndex;
                    if (GoodIndex >= ListCount)
                        continue;
#else
                    int goodIndex = 0;
                    while (job.scanForCargo[goodIndex] != goodID)
                    {
                        ++goodIndex;
                        if (goodIndex >= listCount)
                            goto Done;
                    }
#endif
                }
            }
        }
        else if (kind == Archetype::A_CLASS_REPAIR_KIT || kind == Archetype::A_CLASS_SHIELD_BATTERY)
        {
            if ((job.lootPreference & pub::AI::Personality::JobStruct::LOOT_PREF_POTIONS) == 0)
#if FL_FIX_NPC_LOOT_SCAN
                continue;
#else
                break;
#endif
        }

        if (loot->m_Units == 0)                                       // +0xf0
#if FL_FIX_NPC_LOOT_SCAN
            continue;
#else
            break;
#endif
        if (!IsLootUnclaimed(candidate))
            continue;

        // The nearest wins; a tie keeps the earlier one.
        Vector const& lootPos = candidate->GetTransform().translation;
        double const distance = FastDistance(lootPos, ownPos);
        if (distance < bestDistance)
        {
            bestDistance = (float)distance;
            best = candidate;
        }
    }

#if !FL_FIX_NPC_LOOT_SCAN
Done:
#endif
    // The slot watches the winner (or nothing), undirected.
    slot->watcher.Set(best != nullptr ? reinterpret_cast<CWatchable const*>(reinterpret_cast<char*>(best) + 8)
                                      : nullptr);
    slot->directed = 0;
    return best != nullptr;
}

// ----------------------------------------------------------------------------
// Slot 7, LAB_062ceb50.
// ----------------------------------------------------------------------------
int CLootBehavior::OnUpdate()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    IObjRW* const loot = WatchedObject(m_Target.watcher);
    if (loot == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    SystemManager* const sys = m_SysMgr;
    if (!OwnHoldHasRoom(sys))
    {
        m_Target.watcher.Set(nullptr);
        m_Target.directed = 0;
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // The AITarget type refresh (guard set after the call).
    AITarget* const nav = &sys->m_SelfTarget;
    if (nav->m_FlagsValid == 0)
    {
        nav->m_Iface->GetType(nav->m_CachedFlags);
        nav->m_FlagsValid = 1;
    }
    // `(x & 0x10000) | 0x20000` is never zero, so the block below (a distance gate on
    // m_TractorReach168, then Move.Commit and FUN_062ecd90, or the release exit) is unreachable
    // in retail; it is kept behind the same constant test.
    if ((((nav->m_CachedFlags & OBJ_FIGHTER) | OBJ_FREIGHTER)) == 0)
    {
        IObjRW* const ship = OwnShip(sys);
        double const distance = FastDistance(ship->GetPosition(), loot->GetPosition());
        if (distance < m_TractorReach168)
        {
            m_Move.Commit();
            if (!TractorActivate(sys, loot))
            {
                m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                return BEHAVIOR_UPDATE_RUNNING;
            }
        }
        m_Target.watcher.Set(nullptr);
        m_Target.directed = 0;
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // Fly within tractor reach, then face the loot and tractor it in.
    m_Move.SetWatchObject(loot);                                      // FUN_062d5760
    m_Move.SetField58(true);                                          // FUN_062d5a10
    m_Move.SetRange3c(m_TractorReach168);                               // ICF fold 062a66b0
    if (m_Move.Update(m_DeltaTime) == 1)
    {
        m_Move.Commit();
        m_Face.SetWatchObject(loot);                                  // FUN_062d7510
        if (m_Face.Update(m_DeltaTime) == 1 && TractorActivate(sys, loot))
            return BEHAVIOR_UPDATE_FINISHED;                                               // m_UpdateResult not written
    }
    else
    {
        m_Face.SetWatchObject(loot);
        m_Face.Update(m_DeltaTime);
    }
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}

// ----------------------------------------------------------------------------
// Slot 10, FUN_062cedd0.
// ----------------------------------------------------------------------------
bool CLootBehavior::OnApplyDirective(void* directiveOp)
{
    pub::AI::CDirectiveTractorBeamOp const* const op = static_cast<pub::AI::CDirectiveTractorBeamOp const*>(directiveOp);
    void* const found = m_SysMgr->m_Timers.FindVerifiedObject(&op->m_TargetID);   // FUN_062e74a0
    m_Target.watcher.Set(found != nullptr ? reinterpret_cast<CWatchable const*>(static_cast<char*>(found) + 8)
                                        : nullptr);
    if (WatchedObject(m_Target.watcher) != nullptr)
    {
        m_Target.directed = 1;
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_Flag16c = op->m_Field10;
    return false;
}
