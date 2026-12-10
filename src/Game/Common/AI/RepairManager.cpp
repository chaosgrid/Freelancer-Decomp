// CRepairManager and its CPotionHelper, CHullHelper and CShieldHelper: the automatic use of repair
// kits and shield batteries by AI ships.
//
// A helper counts the kits in the cargo, waits until hull or shield falls below the personality's
// threshold, then uses one with a pre-use and a post-use delay. Lives in the SystemManager.
//
// Retail: Common.dll, class RepairManager.

#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "Behavior.h"
#include "Common/CmnMisc.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "AITargetList.h"
#include "Common/Object.h"
#include "Common/Equip.h"
#include "Common/IObjDB.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <new>

// ============================================================================
// CRepairManager and its potion helpers.
// ============================================================================
CPotionHelper::CPotionHelper()
    : m_State(POTION_STATE_ARMED)
    , m_Type(0)                   // not written by retail's ctor (see header)
    , m_EquipID(SUBOBJ_ID_NONE)
    , m_Count(0)
    , m_PreUseDelay(2.0f)
    , m_PostUseDelay(5.0f)
    , m_UseAtRatio(0.35f)
    , m_Timer(0.0f)
{
}

// Retail: 0x062e6400
void CHullHelper::SetType()
{
    m_Type = Archetype::A_CLASS_REPAIR_KIT;
}

// GetStatus's return code is ignored; 1.0f comes back when it writes nothing.
// Retail: 0x062e6410
float CHullHelper::GetRatio(IObjRW const* object)
{
    float health = 1.0f;
    (void)static_cast<IObjInspect const*>(object)->GetStatus(health);
    return health;
}

// Retail: 0x062e6430
void CShieldHelper::SetType()
{
    m_Type = Archetype::A_CLASS_SHIELD_BATTERY;
}

// GetShieldStatus's return code is ignored.
// Retail: 0x062e6440
float CShieldHelper::GetRatio(IObjRW const* object)
{
    bool active = false;
    float health = 1.0f;
    (void)static_cast<IObjInspect const*>(object)->GetShieldStatus(health, active);
    return health;
}

// States: POTION_STATE_ARMED waits until GetRatio <= m_UseAtRatio (unordered does not fire),
// POTION_STATE_PRE_USE_DELAY waits m_PreUseDelay then uses the item,
// POTION_STATE_POST_USE_DELAY waits m_PostUseDelay. Players are skipped with m_Timer untouched.
// Retail: 0x062eceb0
void CPotionHelper::Update(float dt, IObjRW* object)
{
    if (static_cast<IObjInspect*>(object)->IsPlayer())
        return;

    // The delay compares use the unrounded sum (x87 at 53-bit precision, so a double holds
    // it); only the stored timer is rounded to float.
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
        static_cast<IObjAffect*>(object)->UseItem(m_EquipID, 1, -1);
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
    : m_Owner(nullptr)        // not written by retail's ctor (SystemManager::Init writes it)
    , m_Hull()
    , m_Shield()
    , m_CheckTimer(0.0f)      // not written by retail's ctor (SystemManager::Init zeroes it)
{
}

// Cargo enumerator callback: tallies repair kits and shield batteries; never stops
// the walk. arch is the cargo item's archetype.
// Retail: 0x062ecf60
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

// Copies the repair timings from the personality of the formation leader (when
// FormationParams.LeaderMakesMeTougher applies) or else of the owner. Works like
// SystemManagerGunGroupManager::RefreshFromPersonality, including setting the owner's
// LeaderParamsBorrowed latch. As in the original, neither SelfTarget.Iface nor the GetSys()
// result is tested. Returns true on every path.
// Retail: 0x062ecfb0
bool CRepairManager::RefreshFromPersonality()
{
    SystemManager* const owner = this->m_Owner;
    if (owner == nullptr)
        return true;

    SystemManager* source = owner;

    if (!owner->SelfTarget.Iface->IsPlayer()
        && owner->PersonalityData.FormationParams.LeaderMakesMeTougher != 0
        && !owner->FormationLeaders.IsLeaderSuppressed())
    {
        // The formation leader's watcher; the node is tested against null and the literal 8
        // (node - 8).
        CWatchable const* const node = owner->FormationLeaders.GetFormationLeaderWatcher().Target();
        if (IsLiveWatchable(node))
        {
            IObjRW* const handle = ObjRwFromWatchable(node);
            CObject const* const obj = handle->Cobject();

            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            {
                IBehaviorManager* const iface =
                    const_cast<CEqObj*>(static_cast<CEqObj const*>(obj))->GetBehaviorInterface();
                if (iface != nullptr)
                {
                    source = iface->GetSys();
                    owner->LeaderParamsBorrowed = 1;   // on the owner, not on source
                }
            }
        }
    }

    // Retail's copy order.
    pub::AI::Personality::RepairUseStruct const& r = source->PersonalityData.RepairParams;
    m_Hull.SetUseParams(r.UseHullRepairPreDelay, r.UseHullRepairPostDelay,
                        r.UseHullRepairAtDamagePercent);
    m_Shield.SetUseParams(r.UseShieldRepairPreDelay, r.UseShieldRepairPostDelay,
                          r.UseShieldRepairAtDamagePercent);

    return true;
}
