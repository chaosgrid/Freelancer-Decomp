// RepairManager and its PotionHelper, HullHelper and ShieldHelper: the automatic use of repair
// kits and shield batteries by AI ships.
//
// The manager is embedded in SystemManager at +0x14A8 (SystemManager.h). Implemented in
// AI/RepairManager.cpp.
//
// Retail: Common.dll, class RepairManager.

#pragma once

#include "Exports.h"
#include "IObjInspect.h" // IObjInspect::CargoEnumerator
#include "Archetype.h"

#include <cstddef>

class SystemManager;
struct IObjRW;

// ---------------------------------------------------------------------------
// RepairManager / PotionHelper / HullHelper / ShieldHelper -- SystemManager+0x14A8,
// 0x54 bytes. Retail classes (RTTI):
//   RepairManager, base IObjInspect::CargoEnumerator: vtable 063a07b8 = { FUN_062ecf60 }
//   ShieldHelper (base PotionHelper): vtable 063a07c0 = { LAB_062e6430, LAB_062e6440 }
//   HullHelper   (base PotionHelper): vtable 063a07cc = { LAB_062e6400, FUN_062e6410 }
//   PotionHelper: vtable 063a07d8 = { _purecall, _purecall }
// GetRatio calls the argument's IObjInspect get_status (hull) or get_shield_status (shield).
//
// What the family does: RepairManager is the AI's nanobot / shield-battery user. Every three
// seconds SystemManager's tick (FUN_062e66c0) zeroes both helpers' Count and hands the manager
// to IObjInspect::enumerate_cargo; enumerate() tallies cargo whose archetype class is
// RepairKit (0x1a) into Hull and ShieldBattery (0x1b) into Shield, remembering the equipment
// id. Each tick the two helpers then run PotionHelper::Update (FUN_062eceb0): when the health
// ratio GetRatio() returns falls to m_UseAtRatio or below, wait m_PreUseDelay, use the item
// through IObjAffect slot 0x58 (EquipId, 1, -1), then wait m_PostUseDelay before re-arming.
// The three thresholds of each helper are refreshed from Personality::m_RepairParams by
// RepairManager::RefreshFromPersonality (FUN_062ecfb0).
//
// Layout from SystemManager's ctor and SystemManager::Init (FUN_062e6490): Owner and
// m_CheckTimer (SystemManager+0x14F8; advanced by FUN_062e66c0) are written only by
// SystemManager::Init.
// ---------------------------------------------------------------------------

// The values of PotionHelper::State (PotionHelper::Update, FUN_062eceb0).
enum PotionState
{
    POTION_STATE_ARMED = 0,         // waits until the health ratio falls to m_UseAtRatio
    POTION_STATE_PRE_USE_DELAY = 1,   // waits m_PreUseDelay, then uses the item
    POTION_STATE_POST_USE_DELAY = 2,  // waits m_PostUseDelay, then re-arms
};

// PotionHelper -- abstract base; no virtual destructor (retail's table has two slots).
// Retail size 0x24.
struct CPotionHelper  // retail: PotionHelper
{
    // Retail's ctor: State = 0, EquipId = SUBOBJ_ID_NONE, Count = 0, Timer = 0,
    // m_PreUseDelay = 2.0f, m_PostUseDelay = 5.0f, m_UseAtRatio = 0.35f. Type is written only by
    // slot 0; the port zeroes it.
    CPotionHelper();

    // Slot 0: Type = 0x1a (hull) / 0x1b (shield). Nothing in Common.dll dispatches it.
    virtual void SetType() = 0;
    // Slot 1: the object's current health ratio for the resource this helper restores
    // (returned in ST0).
    virtual float GetRatio(IObjRW const* object) = 0;

    // FUN_062eceb0, non-virtual.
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
    int m_State;                  // +0x04  PotionState

protected:
    int m_Type;                   // +0x08  Archetype class type (0x1a / 0x1b), written by SetType

private:
    unsigned short m_EquipID;     // +0x0C  id of the last matching cargo item enumerate() saw
    int m_Count;                  // +0x10  matching cargo count, re-tallied every m_CheckTimer period
    float m_PreUseDelay;          // +0x14  state 1 -> use once Timer >= this
    float m_PostUseDelay;         // +0x18  state 2 -> 0 once Timer >= this
    float m_UseAtRatio;           // +0x1C  state 0 -> 1 once GetRatio() <= this
    float m_Timer;                // +0x20
};

// HullHelper, vtable 063a07cc.
struct CHullHelper : CPotionHelper  // retail: HullHelper
{
    void SetType() override;                             // LAB_062e6400
    float GetRatio(IObjRW const* object) override;       // FUN_062e6410
};

// ShieldHelper, vtable 063a07c0.
struct CShieldHelper : CPotionHelper  // retail: ShieldHelper
{
    void SetType() override;                             // LAB_062e6430
    float GetRatio(IObjRW const* object) override;       // LAB_062e6440
};

// RepairManager, vtable 063a07b8, base IObjInspect::CargoEnumerator.
// Retail size 0x54.
struct CRepairManager : IObjInspect::CCargoEnumerator  // retail: RepairManager
{
    // Retail's ctor leaves Owner and m_CheckTimer alone (SystemManager::Init writes them); the
    // port zeroes both.
    CRepairManager();

    // FUN_062ecf60, the single slot. Returns 1 on every path.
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
    SystemManager* m_Owner;       // +0x04
    CHullHelper m_Hull;            // +0x08
    CShieldHelper m_Shield;        // +0x2C
    float m_CheckTimer;           // +0x50

public:
    // FUN_062ecfb0, thiscall on the RepairManager. Re-seeds both helpers'
    // m_PreUseDelay / m_PostUseDelay / m_UseAtRatio from a pub::AI::Personality's m_RepairParams --
    // normally the owning SystemManager's own, but, when the owner is not player-controlled, its
    // m_FormationParams.leaderMakesMeTougher byte is set, m_FormationLeaders.m_LeaderSuppressed is clear and the
    // m_FormationLeaderWatcher's object resolves to a CEqObj with a behavior
    // manager, that object's SystemManager instead (and the owner's m_LeaderParamsBorrowed latch is set).
    // Always returns true.
    bool RefreshFromPersonality();
};
