// CRepairManager and its CPotionHelper, CHullHelper and CShieldHelper: the automatic use of repair
// kits and shield batteries by AI ships.
//
// The manager is embedded in SystemManager as Repair (SystemManager.h). Implemented in
// AI/RepairManager.cpp.
//
// Retail: Common.dll, class RepairManager.

#pragma once

#include "Exports.h"
#include "IObjInspect.h"
#include "Archetype.h"

#include <cstddef>

class SystemManager;
struct IObjRW;

// ---------------------------------------------------------------------------
// CRepairManager is the AI's nanobot / shield-battery user. Every three seconds
// CRepairManager::Update (run from SystemManager::Update) zeroes both helpers' m_Count and
// hands the manager to IObjInspect::EnumerateCargo; Enumerate tallies cargo whose archetype
// class is A_CLASS_REPAIR_KIT into m_Hull and A_CLASS_SHIELD_BATTERY into m_Shield,
// remembering the equipment id. Each tick the two helpers then run CPotionHelper::Update: when
// the health ratio GetRatio() returns falls to m_UseAtRatio or below, wait m_PreUseDelay, use
// the item through IObjAffect::UseItem(m_EquipID, 1, -1), then wait m_PostUseDelay before
// re-arming. GetRatio calls the object's GetStatus (hull) or GetShieldStatus (shield). The
// three thresholds of each helper are refreshed from Personality::RepairParams by
// CRepairManager::RefreshFromPersonality.
//
// m_Owner and m_CheckTimer are written only by SystemManager::Init (through Attach).
// ---------------------------------------------------------------------------

// The values of CPotionHelper::m_State.
enum PotionState
{
    POTION_STATE_ARMED = 0,         // waits until the health ratio falls to m_UseAtRatio
    POTION_STATE_PRE_USE_DELAY = 1,   // waits m_PreUseDelay, then uses the item
    POTION_STATE_POST_USE_DELAY = 2,  // waits m_PostUseDelay, then re-arms
};

// Abstract base of the hull and shield helpers; no virtual destructor, as in the original.
struct CPotionHelper  // retail: PotionHelper
{
    // m_State = POTION_STATE_ARMED, m_EquipID = SUBOBJ_ID_NONE, m_Count = 0, m_Timer = 0,
    // m_PreUseDelay = 2.0f, m_PostUseDelay = 5.0f, m_UseAtRatio = 0.35f. The original leaves
    // m_Type to SetType; here it starts at zero.
    CPotionHelper();

    // m_Type = A_CLASS_REPAIR_KIT (hull) / A_CLASS_SHIELD_BATTERY (shield). Nothing in
    // Common.dll calls it.
    virtual void SetType() = 0;
    // The object's current health ratio for the resource this helper restores.
    virtual float GetRatio(IObjRW const* object) = 0;

    // Non-virtual.
    void Update(float dt, IObjRW* object);

    // A matching cargo item: remembers its id and adds its count.
    void AddCargo(unsigned short id, int count)
    {
        m_EquipID = id;
        m_Count = m_Count + count;
    }
    void ClearCount() { m_Count = 0; }
    // The three thresholds of the use cycle, stored in this order.
    void SetUseParams(float preUseDelay, float postUseDelay, float useAtRatio)
    {
        m_PreUseDelay = preUseDelay;
        m_PostUseDelay = postUseDelay;
        m_UseAtRatio = useAtRatio;
    }

private:
    int m_State;                  // PotionState

protected:
    int m_Type;                   // archetype class type, written by SetType

private:
    unsigned short m_EquipID;     // id of the last matching cargo item Enumerate saw
    int m_Count;                  // matching cargo count, re-tallied every m_CheckTimer period
    float m_PreUseDelay;          // PRE_USE_DELAY: use once m_Timer >= this
    float m_PostUseDelay;         // POST_USE_DELAY: re-arm once m_Timer >= this
    float m_UseAtRatio;           // ARMED: start the cycle once GetRatio() <= this
    float m_Timer;
};

// Uses repair kits on hull damage.
struct CHullHelper : CPotionHelper  // retail: HullHelper
{
    void SetType() override;
    float GetRatio(IObjRW const* object) override;
};

// Uses shield batteries on shield damage.
struct CShieldHelper : CPotionHelper  // retail: ShieldHelper
{
    void SetType() override;
    float GetRatio(IObjRW const* object) override;
};

// Tallies the repair items in the cargo and runs the hull and shield helpers.
struct CRepairManager : IObjInspect::CCargoEnumerator  // retail: RepairManager
{
    // The original leaves m_Owner and m_CheckTimer to SystemManager::Init; here both start at
    // zero.
    CRepairManager();

    // Returns true on every path.
    bool Enumerate(unsigned short const& id, Archetype::CEquipmentArchetype const* arch, int count) override;

    // SystemManager::Init: binds the owner, restarts the check timer and clears both counts.
    void Attach(SystemManager* owner)
    {
        m_Owner = owner;
        m_CheckTimer = 0.0f;
        m_Hull.ClearCount();
        m_Shield.ClearCount();
    }
    // SystemManager::Update: every three seconds the cargo is re-tallied, then both helpers
    // run their use cycle.
    void Update(float dt);

private:
    SystemManager* m_Owner;
    CHullHelper m_Hull;
    CShieldHelper m_Shield;
    float m_CheckTimer;

public:
    // Re-seeds both helpers' m_PreUseDelay / m_PostUseDelay / m_UseAtRatio from a
    // pub::AI::Personality's RepairParams -- normally the owning SystemManager's own, but, when
    // the owner is not player-controlled, its FormationParams.LeaderMakesMeTougher byte is set,
    // FormationLeaders.m_LeaderSuppressed is clear and the m_FormationLeaderWatcher's object
    // resolves to a CEqObj with a behavior manager, that object's SystemManager instead (and
    // the owner's LeaderParamsBorrowed latch is set). Always returns true.
    bool RefreshFromPersonality();
};
