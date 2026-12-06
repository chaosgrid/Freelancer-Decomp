// RepairManager and its PotionHelper, HullHelper and ShieldHelper: the automatic use of repair
// kits and shield batteries by AI ships.
//
// A helper counts the kits in the cargo, waits until hull or shield falls below the personality's
// threshold, then uses one with a pre-use and a post-use delay. Lives in the SystemManager.
//
// Retail: Common.dll, class RepairManager.

#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "Behavior.h"
#include "Common/CmnMisc.h"      // SUBOBJ_ID_NONE
#include "Common/IObjInspectImpl.h"     // IObjInspect, ObjRwFromWatchable
#include "Common/PathfindManager.h"
#include "AITargetList.h"
#include "Common/Object.h"
#include "Common/Equip.h"
#include "Common/IObjDB.h"
#include "DACOM/DACOM.h"             // DACOM_API

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>

// ============================================================================
// RepairManager / PotionHelper / HullHelper / ShieldHelper -- SystemManager+0x14A8.
// RTTI-attested (see SystemManager.h).
// ============================================================================
CPotionHelper::CPotionHelper()
    : m_State(POTION_STATE_ARMED)  // +0x04
    , m_Type(0)                   // not written by retail's ctor (see header)
    , m_EquipID(SUBOBJ_ID_NONE)   // +0x0C
    , m_Count(0)                  // +0x10
    , m_PreUseDelay(2.0f)
    , m_PostUseDelay(5.0f)
    , m_UseAtRatio(0.35f)
    , m_Timer(0.0f)               // +0x20
{
}

// LAB_062e6400
void CHullHelper::SetType()
{
    m_Type = Archetype::A_CLASS_REPAIR_KIT;
}

// FUN_062e6410. get_status's return code is ignored; 1.0f comes back when it writes nothing.
float CHullHelper::GetRatio(IObjRW const* object)
{
    float health = 1.0f;
    (void)static_cast<IObjInspect const*>(object)->GetStatus(health);
    return health;
}

// LAB_062e6430
void CShieldHelper::SetType()
{
    m_Type = Archetype::A_CLASS_SHIELD_BATTERY;
}

// LAB_062e6440. get_shield_status is IObjInspect slot 18; its return code is ignored.
float CShieldHelper::GetRatio(IObjRW const* object)
{
    bool active = false;
    float health = 1.0f;
    (void)static_cast<IObjInspect const*>(object)->GetShieldStatus(health, active);
    return health;
}

// FUN_062eceb0. States: 0 waits until GetRatio <= m_UseAtRatio (unordered does not fire),
// 1 waits m_PreUseDelay then uses the item, 2 waits m_PostUseDelay. Players are skipped with
// Timer untouched.
void CPotionHelper::Update(float dt, IObjRW* object)
{
    if (static_cast<IObjInspect*>(object)->IsPlayer())
        return;

    // FST keeps the unrounded sum in ST0 for the state-1/2 compares; MSVCRT runs the FPU at
    // 53-bit precision, so double reproduces it and the float store rounds as FST does.
    double const elapsed = (double)dt + (double)m_Timer;
    m_Timer = (float)elapsed;

    switch (m_State)
    {
    case POTION_STATE_ARMED:
        if (m_Count <= 0)
            return;
        if (!(GetRatio(object) <= m_UseAtRatio))
            return;
        m_Timer = 0.0f;
        m_State = POTION_STATE_PRE_USE_DELAY;
        return;
    case POTION_STATE_PRE_USE_DELAY:
        // Only greater-or-equal falls through (unordered returns).
        if (!(elapsed >= m_PreUseDelay))
            return;
        static_cast<IObjAffect*>(object)->UseItem(m_EquipID, 1, -1);   // IObjAffect slot 22
        m_Timer = 0.0f;
        m_State = POTION_STATE_POST_USE_DELAY;
        return;
    case POTION_STATE_POST_USE_DELAY:
        if (!(elapsed >= m_PostUseDelay))
            return;
        m_Timer = 0.0f;
        m_State = POTION_STATE_ARMED;
        return;
    default:
        return;
    }
}

CRepairManager::CRepairManager()
    : m_Owner(nullptr)        // not written by retail's ctor (FUN_062e6490 writes it)
    , m_Hull()
    , m_Shield()
    , m_CheckTimer(0.0f)      // not written by retail's ctor (FUN_062e6490 zeroes it)
{
}

// FUN_062ecf60. Cargo enumerator callback: tallies repair kits and shield batteries; never stops
// the walk. Arch is the cargo's archetype (enumerate_cargo pushes CEquip+0xc).
bool CRepairManager::Enumerate(unsigned short const& id, Archetype::CEquipmentArchetype const* arch, int inCount)
{
    int const classType = (int)arch->GetClassType();
    if (classType == Archetype::A_CLASS_REPAIR_KIT)
    {
        m_Hull.AddCargo(id, inCount);
        return true;
    }
    if (classType == Archetype::A_CLASS_SHIELD_BATTERY)

    {
        m_Shield.AddCargo(id, inCount);
    }
    return true;
}

// Called by SystemManager::Update. Every three seconds (strictly past 3.0f) the cargo is
// re-tallied; then both helpers run their use cycle.
void CRepairManager::Update(float dt)
{
    double const checkTimer = (double)dt + (double)m_CheckTimer;
    m_CheckTimer = (float)checkTimer;
    if (checkTimer > 3.0)
    {
        m_CheckTimer = 0.0f;
        m_Hull.ClearCount();
        m_Shield.ClearCount();
        (void)m_Owner->OwnerObject()->EnumerateCargo(this);
    }
    m_Hull.Update(dt, m_Owner->OwnerObject());
    m_Shield.Update(dt, m_Owner->OwnerObject());
}

// ============================================================================
// FUN_062ecfb0. Copies the repair timings from the personality of the formation leader (when
// leaderMakesMeTougher applies) or else of the owner. Structural twin of
// RefreshWeaponFireControlConfig (FUN_062eb6c0, AIFireControl.cpp), including the
// Owner->m_LeaderParamsBorrowed = 1 latch. Retail does not test ExternalIface or the get_sys() result.
// The get_sys() call target is an ICF fold shared with CPlayerTradeOffer::GetTargetPlayerID.
// Returns true on every path.
// ============================================================================
bool CRepairManager::RefreshFromPersonality()
{
    SystemManager* const owner = this->m_Owner;
    if (owner == nullptr)
        return true;

    SystemManager* source = owner;

    if (!owner->m_SelfTarget.m_Iface->IsPlayer()
        && owner->m_PersonalityData.m_FormationParams.leaderMakesMeTougher != 0
        && !owner->m_FormationLeaders.IsLeaderSuppressed())
    {
        // +0x1370 watcher; the node is tested against null and the literal 8 (node - 8).
        CWatchable const* const node = owner->m_FormationLeaders.GetFormationLeaderWatcher().Target();
        if (IsLiveWatchable(node))
        {
            IObjRW* const handle = ObjRwFromWatchable(node);
            CObject const* const obj = handle->Cobject();   // IObjInspect slot 84

            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            {
                IBehaviorManager* const iface =
                    const_cast<CEqObj*>(static_cast<CEqObj const*>(obj))->GetBehaviorInterface();
                if (iface != nullptr)
                {
                    source = iface->GetSys();
                    owner->m_LeaderParamsBorrowed = 1;   // on the owner, not on Source
                }
            }
        }
    }

    // Retail's copy order.
    pub::AI::Personality::RepairUseStruct const& r = source->m_PersonalityData.m_RepairParams;
    m_Hull.SetUseParams(r.useHullRepairPreDelay, r.useHullRepairPostDelay,
                        r.useHullRepairAtDamagePercent);
    m_Shield.SetUseParams(r.useShieldRepairPreDelay, r.useShieldRepairPostDelay,
                          r.useShieldRepairAtDamagePercent);

    return true;
}
