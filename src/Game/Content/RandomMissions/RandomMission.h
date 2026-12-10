// The random mission data: the mission record a random mission offer fills in, and the loader
// that builds a mission controller from it.
//
// Two classes, the mission data base and the random mission, plus the loader. Also used by the
// bar mission offers, the mission vendor offers and the player state load. Bodies are in
// RandomMission.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Bases/BaseDB.h"
#include "Core/ContentRef.h"
#include "Server/Controller.h"
#include "Common/FmtStr.h"
#include "X86Math/X86Math.h"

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
// One decision path from the root of the vignette tree. One byte per decision: 1 = first
// child, 0 = second child. The random mission keeps one and saves it as
// "tree_path = TFFT...".
// ---------------------------------------------------------------------------------------
struct CRmTreePath
{
    std::vector<char> Bits;

    virtual void Save(FILE* file);
    virtual void Load(INIReader* reader);
};

// ---------------------------------------------------------------------------------------
// The random mission data base: the controller create parms with a reference count, and the
// keys every random mission saves. Bodies in RandomMission.cpp.
// ---------------------------------------------------------------------------------------
class CRmMissionDataBase : public pub::Controller::CCreateParms, public CContentRefObject
{
public:
    unsigned int PlayerID = 0;
    unsigned int DestSys = 0;               // "dest_sys = %u"
    int OfferGroup = -1;                    // "offer_group = %d"
    unsigned int EnemyGroup = 0xffffffff;   // "enemy_group = %u" (saved by CRandomMissionData)
    unsigned int OfferBase = 0;             // "offer_base = %u"
    int OfferIDs = 0;                       // "offer_ids = %d"
    FmtStr Description;
    int Reward = 0;                         // "reward = %d"
    float RepReward = 0.0f;                 // "rep_reward = %g"
    float RepHit = 0.0f;                    // "rep_hit = %g"
    // Seconds during which the mission object keeps the players' system flags up to date.
    // Not saved.
    float FlagTime = 360.0f;
    float Difficulty = 0.0f;                // "difficulty = %g"
    int JumpPref = 0;                       // "jump_pref = %d"

    CRmMissionDataBase() = default;
    ~CRmMissionDataBase() override;
    virtual void Save(FILE* file);
    // One key of a [RandomMission] section, first match wins.
    virtual void LoadValue(INIReader* reader);
};

// ---------------------------------------------------------------------------------------
// The random mission. Built only by Create. It is the create parms of the "DestroyMission"
// controller (the CDestroyMission ctor AddRefs it).
// ---------------------------------------------------------------------------------------
struct CRandomMissionData final : public CRmMissionDataBase
{
public:
    Vector ObjectivePos = {};               // "objective_pos = %g,%g,%g"
    unsigned int ObjectiveZone = 0;         // "objective_zone = %u"
    // "random_seed = %u". The original leaves it unset in the ctor (CreateMission writes it,
    // a save without the key keeps the unset value); here it starts at 0.
    unsigned int RandomSeed = 0;
    CRmTreePath TreePath;                   // written by BuildOffer
    // The offers built for this mission; each holds one reference taken by FinalizeMission
    // and dropped by the dtor. The CDestroyMission ctor and GetOfferDescription read the
    // first one.
    std::list<CRmOffer*> Offers;

    // *outMission is the new mission (null when new fails). Always returns true.
    static bool Create(CRandomMissionData** outMission);

    ~CRandomMissionData() override;
    void Save(FILE* file) override;
    void LoadValue(INIReader* reader) override;

private:
    CRandomMissionData() = default;
};

// RmRef (RandomMissionDB.h) interface: the random mission's reference count is in its
// CContentRefObject base.
inline void RmRefAddRef(CRmMissionDataBase* object)
{
    static_cast<CContentRefObject*>(object)->AddRef();
}

inline void RmRefRelease(CRmMissionDataBase* object)
{
    static_cast<CContentRefObject*>(object)->Release();
}

// Objective zones of the live random missions. A zone is excluded from new missions while
// listed.
extern std::vector<unsigned int> g_RmObjectiveZones;

// CRandomMissionLoader::CreateMission's result (read by the mission vendor offers).
enum RmCreateResult
{
    RM_CREATE_OK = 0,
    RM_CREATE_NO_ENEMY_GROUP = 1,   // no hostile group for the objective
    RM_CREATE_NO_OFFER = 2,        // FinalizeMission found no offer
    RM_CREATE_NO_OBJECTIVE = 3     // no objective zone
};

// ---------------------------------------------------------------------------------------
// Request of CRandomMissionLoader::CreateMission; each field goes to the mission field of the
// same name.
// ---------------------------------------------------------------------------------------
struct RmMissionRequest
{
    unsigned int PlayerID;
    unsigned int OfferBase;
    int OfferGroup;
    float Difficulty;
};

// ---------------------------------------------------------------------------------------
// Random-mission loader: builds a CRandomMissionData for a mission vendor offer or from a
// saved player, describes its offer and tests whether it can be accepted. All bodies are in
// RandomMission.cpp.
// ---------------------------------------------------------------------------------------
class CRandomMissionLoader : public CContentRefObject
{
private:
    CRandomMissionData* m_Mission = nullptr;      // holds one reference

public:
    ~CRandomMissionLoader() override;

    // Builds a new random mission from request into m_Mission and hands it out through
    // outMission (no AddRef). Returns an RmCreateResult.
    virtual int CreateMission(RmMissionRequest const* request,
                              CRandomMissionData** outMission);
    // [RandomMission] of a saved player.
    virtual bool Load(INIReader* reader, CRandomMissionData** outMission,
                      unsigned int playerID);
    // The release hook for a mission CreateMission handed out: the bar offers and the mission
    // vendor offers call it when they drop their mission, before Release on the loader. The
    // body is empty; nothing is freed here.
    virtual void ReleaseMission(CRandomMissionData* mission);
    // The mission vendor offer of inMission (the caller then runs
    // pub::GF::MissionVendorOfferCreate).
    virtual void GetOfferDescription(CRandomMissionData const* inMission,
                                     MissionVendorOfferDescription* outDescription);
    // False (with a reason text and code 2) when the route from the offer base to the
    // mission's system is blocked. The first argument is not read.
    virtual bool CanAccept(CRandomMissionData const* unused, FmtStr* outReason, int* outCode);

private:
    // The offer of m_Mission (the argument is not read); 0 or 2.
    int FinalizeMission(int unused);
    // True when no route leads from fromSystem to toSystem for playerID, or it passes a gate
    // locked for him.
    bool IsRouteBlocked(unsigned int fromSystem, unsigned int toSystem, unsigned int playerID);
    // A random objective zone within range of position, 0 if none.
    unsigned int PickObjectiveZone(unsigned int playerID, CSystemInfo* system,
                                   Vector const* position, float range);
    // Candidate zones of system, along its trade lanes and through its jumps.
    void CollectZonesInRange(unsigned int playerID, CSystemInfo* system,
                             Vector const* position, float range,
                             std::vector<unsigned int>* outZones);
    void CollectZonesAlongTradeLanes(unsigned int playerID, CSystemInfo* system,
                                     Vector const* position, float range,
                                     std::vector<unsigned int>* outZones);
    void CollectZonesThroughJumps(unsigned int playerID, CSystemInfo* system,
                                  Vector const* position, float range,
                                  std::vector<unsigned int>* outZones);
    // A random group hostile to offerGroup populating system, or -1.
    unsigned int PickEnemyGroup(CSystemInfo* system, Vector const* position, int offerGroup);
};

// New loader (count 1, no mission) into *outLoader; the type string is not read. Always
// returns true (a failed new stores null).
bool __cdecl CreateRandomMissionLoader(char const* missionType, CRandomMissionLoader** outLoader);
