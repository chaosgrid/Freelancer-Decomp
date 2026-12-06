// The random mission data: the mission record a random mission offer fills in, and the loader
// that builds a mission controller from it.
//
// Two classes: the data base of TU47 and the random mission of TU27 (retail DestroyMission.cpp),
// plus the TU47 loader. Also used by the bar mission offers (FUN_06ea8370), TU35 (FUN_06f041c0)
// and the player state load (FUN_06f483d0). Bodies are in RandomMission.cpp.
//
// Retail: Content.dll, TU47 and TU27.

#pragma once

#include "Bases/BaseDB.h"
#include "Core/ContentRef.h"       // CContentRefObject
#include "Server/Controller.h"
#include "Common/FmtStr.h"
#include "X86Math/X86Math.h"         // Vector

#include <cstdio>
#include <list>
#include <vector>

class INIReader;
class CRmOffer;
struct CSystemInfo;
struct MissionVendorOfferDescription;

// Why a random mission failed or dropped a player: CDestroyMission::GetReasonIDs turns it into
// the text, CRmVignetteMachine::m_FailReason and CRandomMissionObject::m_FailReason carry it.
enum RmFailReason
{
    RM_FAIL_UNKNOWN_0 = 0,
    RM_FAIL_LEFT_GROUP = 1,                 // the player left the mission's group
    RM_FAIL_PLAYER_LOST_SP = 2,             // the last player died, or left the 10 km area
    RM_FAIL_PLAYER_LOST_MP = 3,             // the same in multiplayer
    RM_FAIL_TRACTOR_LOOT_DESTROYED = 4,     // a player destroyed the critical loot to tractor in
    RM_FAIL_RETURN_LOOT_DESTROYED = 5,      // a player destroyed the critical loot to bring back
    RM_FAIL_DESTROY_LOOT_LOST = 6,          // the critical loot was lost otherwise, by mode
    RM_FAIL_TRACTOR_LOOT_LOST = 7,
    RM_FAIL_RETURN_LOOT_LOST = 8,
    RM_FAIL_LOOT_HOLDER_DIED = 9,           // the player holding the tractored loot died
    RM_FAIL_LOOT_DOCKED_ELSEWHERE = 10,     // the loot holder docked away from the offer base
    RM_FAIL_LEFT_COMBAT_SP = 11,            // the player stayed out of the combat area too long
    RM_FAIL_LEFT_COMBAT_MP = 12,            // the same in multiplayer
    RM_FAIL_DOCKED = 13,                    // the player docked
    RM_FAIL_LOGGED_OUT = 14,                // the player logged out
};

// ---------------------------------------------------------------------------------------
// TU63 -- one decision path from the root of the vignette tree (retail 0x14 bytes, vtable
// 06fb7750: [0] Save LAB_06f99ea0, [1] Load FUN_06f99f10; built inline at 06ef0658,
// 06f9cd95, 06fa4ff5). One byte per decision: 1 = first child, 0 = second child. The random
// mission keeps one at +0x68 and saves it as "tree_path = TFFT...".
// ---------------------------------------------------------------------------------------
struct CRmTreePath
{
    std::vector<char> m_Bits;                     // +0x04 (alloc byte) / +0x08..+0x10

    virtual void Save(FILE* file);              // LAB_06f99ea0
    virtual void Load(INIReader* reader);      // FUN_06f99f10
};

// ---------------------------------------------------------------------------------------
// TU47 -- random mission data base (retail 0x54 bytes, ctor FUN_06f4d2e0, dtor FUN_06ef0570,
// deleting dtor FUN_06f4d370). pub::Controller::CreateParms at +0 (vtable 06fbb388:
// [0] deleting dtor, [1] Save FUN_06f4d390, [2] LoadValue FUN_06f4d420) and the ref-counted
// interface at +4 (vtable 06fbb37c: AddRef FUN_06eacd40, Release FUN_06eacd50, this-4 thunk
// FUN_06f4ed50 to the deleting dtor), count 1 at +8. Bodies in RandomMission.cpp.
// ---------------------------------------------------------------------------------------
class CRmMissionDataBase : public pub::Controller::CCreateParms, public CContentRefObject
{
public:
    unsigned int m_PlayerID = 0;              // +0x0c
    unsigned int m_DestSys = 0;               // +0x10 "dest_sys = %u"
    int m_OfferGroup = -1;                    // +0x14 "offer_group = %d"
    unsigned int m_EnemyGroup = 0xffffffff;  // +0x18 "enemy_group = %u" (saved by TU27)
    unsigned int m_OfferBase = 0;             // +0x1c "offer_base = %u"
    int m_OfferIDs = 0;                       // +0x20 "offer_ids = %d"
    FmtStr m_Description;                     // +0x24
    int m_Reward = 0;                         // +0x3c "reward = %d"
    float m_RepReward = 0.0f;                 // +0x40 "rep_reward = %g"
    float m_RepHit = 0.0f;                    // +0x44 "rep_hit = %g"
    // +0x48 DAT_06fbb238 (360.0f): seconds during which the mission object keeps the players'
    // +0xd0 system flags up to date (FUN_06f4bf30 messages 0x20 / 0x36 / 0x3b). Not saved.
    float m_FlagTime = 360.0f;
    float m_Difficulty = 0.0f;                // +0x4c "difficulty = %g" (DAT_06fbb224)
    int m_JumpPref = 0;                       // +0x50 "jump_pref = %d"

    CRmMissionDataBase() = default;         // FUN_06f4d2e0
    ~CRmMissionDataBase() override;         // FUN_06ef0570
    // Slot 1 (FUN_06f4d390).
    virtual void Save(FILE* file);
    // Slot 2 (FUN_06f4d420): one key of a [RandomMission] section, first match wins.
    virtual void LoadValue(INIReader* reader);
};

// ---------------------------------------------------------------------------------------
// TU27 -- the random mission (retail 0x88 bytes, vtable 06fb7744: [0] deleting dtor
// FUN_06ef0550 over FUN_06ef06d0, [1] Save FUN_06ef0810, [2] LoadValue LAB_06ef0890;
// secondary vtable 06fb7738 with the this-4 thunk LAB_06ef2060). Built only by Create
// (FUN_06ef0600, the ctor is inlined there). It is the create parms of the
// "DestroyMission" controller (FUN_06eef3d0 AddRefs it).
// ---------------------------------------------------------------------------------------
struct CRandomMissionData final : public CRmMissionDataBase
{
public:
    Vector m_ObjectivePos = {};               // +0x54 "objective_pos = %g,%g,%g"
    unsigned int m_ObjectiveZone = 0;         // +0x60 "objective_zone = %u"
    // +0x64 "random_seed = %u". Retail's ctor leaves it as heap garbage (CreateMission
    // writes it, a save without the key keeps the garbage); the port starts it at 0.
    unsigned int m_RandomSeed = 0;
    CRmTreePath m_TreePath;                   // +0x68 vtable 06fb7750, written by BuildOffer
    // +0x7c: the offers built for this mission (FUN_06f1e390 push_back); each holds one
    // reference taken by FinalizeMission and dropped by the dtor. The DestroyMission ctor
    // and loader slot 6 read the first one.
    std::list<CRmOffer*> m_Offers;

    // FUN_06ef0600 (cdecl): new 0x88; *OutMission = it (0 when new fails). Always 1.
    static bool Create(CRandomMissionData** outMission);

    ~CRandomMissionData() override;         // FUN_06ef06d0
    void Save(FILE* file) override;         // FUN_06ef0810
    void LoadValue(INIReader* reader) override; // LAB_06ef0890

private:
    CRandomMissionData() = default;
};

// RmRef (RandomMissionDB.h) interface: the random mission keeps its ref-counted interface at +4
// (FUN_06fa0330 releases (p + 4)).
inline void RmRefAddRef(CRmMissionDataBase* object)
{
    static_cast<CContentRefObject*>(object)->AddRef();
}

inline void RmRefRelease(CRmMissionDataBase* object)
{
    static_cast<CContentRefObject*>(object)->Release();
}

// TU27 -- objective zones of the live random missions (DAT_06fcf1f8, a vector<uint>;
// DAT_06fcf258 holds its address: static init LAB_06ef04d0 / FUN_06ef0500, atexit
// FUN_06ef04f0 / FUN_06ef0520). A zone is excluded from new missions while listed.
extern std::vector<unsigned int> g_RmObjectiveZones;

// CRandomMissionLoader::CreateMission's result (callers FUN_06f4dxxx / LootProps 06f04286).
enum RmCreateResult
{
    RM_CREATE_OK = 0,
    RM_CREATE_NO_ENEMY_GROUP = 1,   // no hostile group for the objective
    RM_CREATE_NO_OFFER = 2,        // FinalizeMission found no offer
    RM_CREATE_NO_OBJECTIVE = 3     // no objective zone
};

// ---------------------------------------------------------------------------------------
// Request of CRandomMissionLoader::CreateMission (4 dwords).
// ---------------------------------------------------------------------------------------
struct RmMissionRequest
{
    unsigned int playerID;                      // [0] -> mission +0x0c
    unsigned int offerBase;                     // [1] -> mission +0x1c
    int offerGroup;                             // [2] -> mission +0x14
    float difficulty;                           // [3] -> mission +0x4c
};

// ---------------------------------------------------------------------------------------
// Random-mission loader (retail 0x0c bytes, vtable 06fbb35c, built by FUN_06f4d220; the
// dtor FUN_06f4d280 resets the vptr to the ref-counted base 06fb43f8 = CContentRefObject).
// Slots: [0] AddRef FUN_06eacd40, [1] Release FUN_06eacd50, [2] deleting dtor FUN_06f4d260,
// [3] CreateMission FUN_06ef1c70, [4] Load LAB_06ef0b00, [5] FUN_06ebf6f0 (empty),
// [6] FUN_06ef0be0, [7] LAB_06ef0dc0. Slots 3/4/6/7 and their helpers are TU27
// code, the ctor / dtor TU47; all are in RandomMission.cpp.
// ---------------------------------------------------------------------------------------
class CRandomMissionLoader : public CContentRefObject
{
private:
    CRandomMissionData* m_Mission = nullptr;      // +0x08 holds one reference

public:
    ~CRandomMissionLoader() override;           // FUN_06f4d280

    // Slot 3. Builds a new random mission from Request into Mission and hands it out
    // through OutMission (no AddRef). Result codes seen by the callers (06f04286):
    // 0 success, 1 no enemy group, 2 no offer (FinalizeMission), 3 no objective zone.
    virtual int CreateMission(RmMissionRequest const* request,
                              CRandomMissionData** outMission);
    // Slot 4: [RandomMission] of a saved player (caller FUN_06f483d0).
    virtual bool Load(INIReader* reader, CRandomMissionData** outMission,
                      unsigned int playerID);
    // Slot 5 (FUN_06ebf6f0, empty body). Both callers pass the mission CreateMission handed
    // out: the failed bar offer (FUN_06ea8370) and the mission offer dtor (FUN_06ea7b90).
    // TODO: name unknown.
    virtual void ReleaseMission(CRandomMissionData* mission);
    // Slot 6 (FUN_06ef0be0): the mission vendor offer of Mission (caller TU35, then
    // pub::GF::MissionVendorOfferCreate).
    virtual void GetOfferDescription(CRandomMissionData const* inMission,
                                     MissionVendorOfferDescription* outDescription);
    // Slot 7 (LAB_06ef0dc0): false (with a reason text and code 2) when the route from the
    // offer base to the mission's system is blocked. The first argument is not read. Caller
    // BaseSupport 06eb5163.
    virtual bool CanAccept(CRandomMissionData const* unused, FmtStr* outReason, int* outCode);

private:
    // FUN_06ef09c0 (the argument is not read): the offer of Mission; 0 or 2.
    int FinalizeMission(int unused);
    // FUN_06ef0c90: true when no route leads from FromSystem to ToSystem for PlayerId, or it
    // passes a gate locked for him.
    bool IsRouteBlocked(unsigned int fromSystem, unsigned int toSystem, unsigned int playerID);
    // FUN_06ef15b0: a random objective zone within Range of Position, 0 if none.
    unsigned int PickObjectiveZone(unsigned int playerID, CSystemInfo* system,
                                   Vector const* position, float range);
    // FUN_06ef0e30 / FUN_06ef0f20 / FUN_06ef1240: candidate zones of System, along its trade
    // lanes and through its jumps.
    void CollectZonesInRange(unsigned int playerID, CSystemInfo* system,
                             Vector const* position, float range,
                             std::vector<unsigned int>* outZones);
    void CollectZonesAlongTradeLanes(unsigned int playerID, CSystemInfo* system,
                                     Vector const* position, float range,
                                     std::vector<unsigned int>* outZones);
    void CollectZonesThroughJumps(unsigned int playerID, CSystemInfo* system,
                                  Vector const* position, float range,
                                  std::vector<unsigned int>* outZones);
    // FUN_06ef1810: a random group hostile to OfferGroup populating System, or -1.
    unsigned int PickEnemyGroup(CSystemInfo* system, Vector const* position, int offerGroup);
};

// FUN_06f4d220: new loader (count 1, no mission) into *OutLoader; the type string is not
// read; always returns 1 (a failed new stores 0 and still returns 1).
bool __cdecl CreateRandomMissionLoader(char const* missionType, CRandomMissionLoader** outLoader);
