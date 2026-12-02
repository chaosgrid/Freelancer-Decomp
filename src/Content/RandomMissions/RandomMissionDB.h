// The random-mission static databases: the rank to difficulty table, ship classes, per-ship
// mission properties and solar formations (the bonus loot is in RandomMissionLoot.h).
//
// TU47 holds the rank -> difficulty table (missions\RankDiff.ini); TU51 the ship classes
// (missions\shipclasses.ini), the per-ship mission properties (ships\shiparch.ini) and the
// solar formations (RandomMissions\SolarFormations.ini). Every loader takes an already opened
// INI_Reader, as retail: the caller runs OpenContentDataINI (FUN_06f24280) and closes the
// reader afterwards. Also here: the RmRef holder of the ref-counted random mission objects.
//
// Retail: Content.dll, TU47 and TU51.

#pragma once

#include "RandomMissions/RandomMissionLoot.h"   // TU49 bonus loot
#include "X86Math/X86Math.h"

#include <list>
#include <map>
#include <vector>

class INIReader;

// ---------------------------------------------------------------------------------------
// The FUN_06fa0330 holder: retail's releasing-handle dtor for objects whose ref-counted
// interface sits at +4 -- the random mission (CRmMissionDataBase) and the TU61 offer. Users:
// the TU47 mission object's +0x1f8, the DestroyMission +0x240, the offer local of
// FUN_06ef09c0. Holders released through FUN_06f28e10 (interface at +0, e.g. an [ObjList]
// directive) use the shared RefHandle (ContentRef.h) instead. RmRefAddRef / RmRefRelease
// overloads next to each held type (RandomMission.h) pick its +4 interface (found by
// argument-dependent lookup at instantiation).
// ---------------------------------------------------------------------------------------
template <typename T>
class RmRef
{
public:
    RmRef() = default;
    explicit RmRef(T* inObject)
        : m_Object(inObject)
    {
        if (m_Object != nullptr)
            RmRefAddRef(m_Object);
    }
    // The by-value holder argument of FUN_06f9e770, released by the callee.
    RmRef(RmRef const& other)
        : m_Object(other.m_Object)
    {
        if (m_Object != nullptr)
            RmRefAddRef(m_Object);
    }
    RmRef& operator=(RmRef const&) = delete;
    // FUN_06fa0330.
    ~RmRef()
    {
        Reset();
    }

    // FUN_06fa0330 called directly (e.g. by FUN_06ef1c70 on the loader's mission).
    void Reset()
    {
        if (m_Object != nullptr)
        {
            RmRefRelease(m_Object);
            m_Object = nullptr;
        }
    }

    // The holder's address as an out-parameter: the callee stores a pointer whose reference
    // the holder then owns (no AddRef), e.g. BuildOffer(&Query, &Offer, ...) in FUN_06ef09c0.
    T** GetAddress()
    {
        return &m_Object;
    }

    T* Get() const
    {
        return m_Object;
    }

    T* operator->() const
    {
        return m_Object;
    }

private:
    T* m_Object = nullptr;
};

// {name, value} row of the retail .data name tables (PTR_s_big_solar_06fce748 and the
// other 4-entry tables of TU51/TU62).
struct RmNamedValue
{
    char const* name;
    int value;
};

// The solar types of g_RmSolarTypes (the retail names of the "solar" keys): RmSolarSpawn /
// CRmSolarRecord / RmKillableSolar SolarType.
enum RmSolarType
{
    RM_SOLAR_BIG = 0,              // "big_solar"
    RM_SOLAR_DEFENSIVE = 1,        // "defensive_solar"
    RM_SOLAR_KILLABLE_NEUTRAL = 2,  // "killable_neutral"
    RM_SOLAR_BACKGROUND = 3        // "background_solar"
};

// .data PTR_s_big_solar_06fce748: big_solar 0, defensive_solar 1, killable_neutral 2,
// background_solar 3. One retail object, shared by TU51 and TU62.
extern RmNamedValue const g_RmSolarTypes[4];

// ---------------------------------------------------------------------------------------
// TU47 -- rank -> difficulty (DAT_06fd0c38: VC6 vector of 8-byte {int, float} records,
// static init LAB_06f4a9a0, atexit FUN_06f4a9d0).
// ---------------------------------------------------------------------------------------
struct RmRankDifficulty
{
    int stage;          // +0x0 story stage number (g_ContentStageNames value)
    float difficulty;   // +0x4 clamped to [0, 100]
};

extern std::vector<RmRankDifficulty> g_RmRankDifficulties;

void __cdecl LoadRankDifficulties(INIReader* reader);   // FUN_06f4a9f0
void __cdecl ClearRankDifficulties();                     // FUN_06f4ad30

struct CContentPlayerState;

// FUN_06f4ad60: a random difficulty in [MinDifficulty, MaxDifficulty] for Player's offer
// (TU35 FUN_06f041c0). Multiplayer: the top may grow by 1.3689^(2|4|6) and is clamped to
// [0, 100]. Single player: narrowed to the window around the difficulty of the player's
// stage (m_MissionNumber in g_RmRankDifficulties); 0.0 when the window lies at or below
// MinDifficulty.
float __cdecl PickRmMissionDifficulty(CContentPlayerState const* player, float minDifficulty,
                                      float maxDifficulty);

// ---------------------------------------------------------------------------------------
// TU47 -- systems loaded for random missions. DAT_06fd0c2c/DAT_06fd0c30: std::list of
// system ids (head, size), static init 06f4d540, atexit 06f4d570. Each listed system
// holds one CSystemInfo::Load(false) reference until ReleaseRmDestSystems.
// ---------------------------------------------------------------------------------------
extern std::list<unsigned int> g_RmDestSystems;

void __cdecl RegisterRmDestSystem(unsigned int systemID);  // FUN_06f4d5e0
void __cdecl ReleaseRmDestSystems();                       // FUN_06f4d650

// ---------------------------------------------------------------------------------------
// TU51 -- ship classes (DAT_06fd0ddc: map<class id, member ids>, static init
// LAB_06f57eb0, atexit FUN_06f57ee0).
// ---------------------------------------------------------------------------------------
extern std::map<unsigned int, std::vector<unsigned int>> g_RmShipClasses;

void __cdecl LoadShipClasses(INIReader* reader);                                  // FUN_06f58190
void __cdecl ClearShipClasses();                                                   // FUN_06f57fc0
std::vector<unsigned int>* __cdecl FindShipClass(unsigned int const* shipClassID);  // FUN_06f58080
bool __cdecl FindShipClassByMembers(unsigned int* outShipClassID,
                                    std::vector<unsigned int> const& members);     // FUN_06f580d0

// ---------------------------------------------------------------------------------------
// TU51 -- ship mission properties (DAT_06fd0dc8: map<ship arch id, property ids>,
// load-once flag DAT_06fd0e30, static init LAB_06f583c0, atexit FUN_06f583f0).
// ---------------------------------------------------------------------------------------
extern std::map<unsigned int, std::vector<unsigned int>> g_RmShipMissionProperties;

void __cdecl LoadShipMissionProperties(INIReader* reader);                       // FUN_06f584d0
bool __cdecl GetShipMissionProperties(unsigned int shipArchID,
                                      std::vector<unsigned int>* inOutProperties); // FUN_06f587d0

// ---------------------------------------------------------------------------------------
// TU51 -- solar formations (DAT_06fd0e34: map<nickname id, formation>, static init
// LAB_06f58e10, atexit FUN_06f58e40).
// ---------------------------------------------------------------------------------------
struct RmSolarFormationSlot    // retail 0x38 bytes
{
    unsigned char mandatory;   // +0x00 "mandatory" = 1, "optional" = 0
    Matrix orientation;        // +0x04 identity unless a quaternion follows the position
    Vector position;           // +0x28
    int solarType;              // +0x34 index in {big_solar, defensive_solar,
                                //       killable_neutral, background_solar}
};

struct RmSolarFormation        // map value, retail 0x14 bytes
{
    unsigned int m_Nickname;      // +0x00
    int m_Type;                   // +0x04 index in {big_solar_formation,
                                //       battle_background_formation,
                                //       defensive_outpost_formation, loot_group_formation},
                                //       -1 when "type" is absent or unknown
    std::vector<RmSolarFormationSlot> m_Slots;   // +0x08 (alloc byte) / +0x0c..+0x14

    void CollectOptionalSlotTypes(std::vector<int>* inOutTypes) const;   // FUN_06f592f0
    void CollectMandatorySlotTypes(std::vector<int>* inOutTypes) const;  // FUN_06f593a0
    int GetSlotCount() const;                                            // FUN_06f59450
    RmSolarFormationSlot* GetSlot(unsigned int index);                  // FUN_06f59480
};

std::map<unsigned int, RmSolarFormation>* __cdecl GetSolarFormations();          // FUN_06f58f20
void __cdecl LoadSolarFormations(INIReader* reader);                              // FUN_06f58f30
