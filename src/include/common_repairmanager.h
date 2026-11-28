// RepairManager and its PotionHelper, HullHelper and ShieldHelper: the automatic use of repair
// kits and shield batteries by AI ships.
//
// The manager is embedded in SystemManager at +0x14A8 (common_systemmanager.h). Implemented in
// AI/common_repairmanager.cpp.
//
// Retail: Common.dll, class RepairManager.

#pragma once

#include "common_exports.h"
#include "common_objinspect.h" // IObjInspect::CargoEnumerator
#include "common_archetype.h"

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
// ratio GetRatio() returns falls to UseAtRatio or below, wait PreUseDelay, use the item
// through IObjAffect slot 0x58 (EquipId, 1, -1), then wait PostUseDelay before re-arming.
// The three thresholds of each helper are refreshed from Personality::RepairParams by
// RepairManager::RefreshFromPersonality (FUN_062ecfb0).
//
// Layout from SystemManager's ctor and SystemManager::Init (FUN_062e6490): Owner and
// CheckTimer (SystemManager+0x14F8; advanced by FUN_062e66c0) are written only by
// SystemManager::Init.
// ---------------------------------------------------------------------------

// The values of PotionHelper::State (PotionHelper::Update, FUN_062eceb0).
enum EPotionState
{
    kPotionStateArmed = 0,         // waits until the health ratio falls to UseAtRatio
    kPotionStatePreUseDelay = 1,   // waits PreUseDelay, then uses the item
    kPotionStatePostUseDelay = 2,  // waits PostUseDelay, then re-arms
};

// PotionHelper -- abstract base; no virtual destructor (retail's table has two slots).
struct PotionHelper
{
    // Retail's ctor: State = 0, EquipId = SUBOBJ_ID_NONE, Count = 0, Timer = 0,
    // PreUseDelay = 2.0f, PostUseDelay = 5.0f, UseAtRatio = 0.35f. Type is written only by
    // slot 0; the port zeroes it.
    PotionHelper();

    // Slot 0: Type = 0x1a (hull) / 0x1b (shield). Nothing in Common.dll dispatches it.
    virtual void SetType() = 0;
    // Slot 1: the object's current health ratio for the resource this helper restores
    // (returned in ST0).
    virtual float GetRatio(IObjRW const* Object) = 0;

    // FUN_062eceb0, non-virtual.
    void Update(float Dt, IObjRW* Object);

    int State;                  // +0x04  EPotionState
    int Type;                   // +0x08  Archetype class type (0x1a / 0x1b), written by SetType
    unsigned short EquipId;     // +0x0C  id of the last matching cargo item enumerate() saw
    unsigned char Pad0E[2];
    int Count;                  // +0x10  matching cargo count, re-tallied every CheckTimer period
    float PreUseDelay;          // +0x14  state 1 -> use once Timer >= this
    float PostUseDelay;         // +0x18  state 2 -> 0 once Timer >= this
    float UseAtRatio;           // +0x1C  state 0 -> 1 once GetRatio() <= this
    float Timer;                // +0x20
};
static_assert(sizeof(PotionHelper) == 0x24, "PotionHelper sizeof 0x24 (Shield at RepairManager+0x2C)");
static_assert(offsetof(PotionHelper, State) == 0x04, "PotionHelper+0x04 State");
static_assert(offsetof(PotionHelper, Type) == 0x08, "PotionHelper+0x08 Type");
static_assert(offsetof(PotionHelper, EquipId) == 0x0C, "PotionHelper+0x0C EquipId");
static_assert(offsetof(PotionHelper, Count) == 0x10, "PotionHelper+0x10 Count");
static_assert(offsetof(PotionHelper, PreUseDelay) == 0x14, "PotionHelper+0x14 PreUseDelay");
static_assert(offsetof(PotionHelper, PostUseDelay) == 0x18, "PotionHelper+0x18 PostUseDelay");
static_assert(offsetof(PotionHelper, UseAtRatio) == 0x1C, "PotionHelper+0x1C UseAtRatio");
static_assert(offsetof(PotionHelper, Timer) == 0x20, "PotionHelper+0x20 Timer");

// HullHelper, vtable 063a07cc.
struct HullHelper : PotionHelper
{
    void SetType() override;                             // LAB_062e6400
    float GetRatio(IObjRW const* Object) override;       // FUN_062e6410
};

// ShieldHelper, vtable 063a07c0.
struct ShieldHelper : PotionHelper
{
    void SetType() override;                             // LAB_062e6430
    float GetRatio(IObjRW const* Object) override;       // LAB_062e6440
};

// RepairManager, vtable 063a07b8, base IObjInspect::CargoEnumerator.
struct RepairManager : IObjInspect::CargoEnumerator
{
    // Retail's ctor leaves Owner and CheckTimer alone (SystemManager::Init writes them); the
    // port zeroes both.
    RepairManager();

    // FUN_062ecf60, the single slot. Returns 1 on every path.
    bool enumerate(unsigned short const& Id, Archetype::Equipment const* Arch, int Count) override;

    SystemManager* Owner;       // +0x04
    HullHelper Hull;            // +0x08
    ShieldHelper Shield;        // +0x2C
    float CheckTimer;           // +0x50

    // FUN_062ecfb0, thiscall on the RepairManager. Re-seeds both helpers'
    // PreUseDelay / PostUseDelay / UseAtRatio from a pub::AI::Personality's RepairParams --
    // normally the owning SystemManager's own, but, when the owner is not player-controlled, its
    // FormationParams.bLeaderMakesMeTougher byte is set, FormationLeaders.bLeaderSuppressed is clear and the
    // FormationLeaderWatcher's object resolves to a CEqObj with a behavior
    // manager, that object's SystemManager instead (and the owner's bLeaderParamsBorrowed latch is set).
    // Always returns true.
    bool RefreshFromPersonality();
};
static_assert(sizeof(RepairManager) == 0x54, "RepairManager sizeof 0x54 (SystemManager+0x14A8..+0x14FB)");
static_assert(offsetof(RepairManager, Owner) == 0x04, "RepairManager+0x04 Owner");
static_assert(offsetof(RepairManager, Hull) == 0x08, "RepairManager+0x08 Hull");
static_assert(offsetof(RepairManager, Shield) == 0x2C, "RepairManager+0x2C Shield");
static_assert(offsetof(RepairManager, CheckTimer) == 0x50, "RepairManager+0x50 CheckTimer");
