// The random-mission static databases: the rank to difficulty table, ship classes, per-ship
// mission properties and solar formations (the bonus loot is in RandomMissionLoot.h).
//
// The files: the rank -> difficulty table (missions\RankDiff.ini), the ship classes
// (missions\shipclasses.ini), the per-ship mission properties (ships\shiparch.ini) and the
// solar formations (RandomMissions\SolarFormations.ini). Every loader takes an already opened
// INIReader: the caller runs OpenContentDataINI and closes the reader afterwards. Also here:
// the RmRef holder of the ref-counted random mission objects.
//
// Retail: Content.dll.

#pragma once

#include "RandomMissionLoot.h"
#include "X86Math/X86Math.h"

#include <list>
#include <map>
#include <vector>

class INIReader;

// ---------------------------------------------------------------------------------------
// A releasing handle for objects whose reference count is in a second base class: the random
// mission (CRmMissionDataBase) and the offer (CRmOffer). Users: the random mission object,
// CDestroyMission and the offer local of CRandomMissionLoader::FinalizeMission. Objects whose
// count is in the first base (e.g. an [ObjList] directive) use the shared RefHandle
// (ContentRef.h) instead. RmRefAddRef / RmRefRelease overloads next to each held type
// (RandomMission.h) pick its ref-counted base (found by argument-dependent lookup at
// instantiation).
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
    // For a holder passed by value, released by the callee.
    RmRef(RmRef const& other)
        : m_Object(other.m_Object)
    {
        if (m_Object != nullptr)
            RmRefAddRef(m_Object);
    }
    RmRef& operator=(RmRef const&) = delete;
    ~RmRef()
    {
        Reset();
    }

    void Reset()
    {
        if (m_Object != nullptr)
        {
            RmRefRelease(m_Object);
            m_Object = nullptr;
        }
    }

    // The holder's address as an out-parameter: the callee stores a pointer whose reference
    // the holder then owns (no AddRef), e.g. BuildOffer(&query, offer.GetAddress(), ...) in
    // CRandomMissionLoader::FinalizeMission.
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

// {name, value} row of the 4-entry name tables (g_RmSolarTypes and the solar formation
// types).
struct RmNamedValue
{
    char const* Name;
    int Value;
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

// The RmSolarType names, shared by the solar formation and killable solar loaders.
extern RmNamedValue const g_RmSolarTypes[4];

// ---------------------------------------------------------------------------------------
// Rank -> difficulty, sorted by stage.
// ---------------------------------------------------------------------------------------
struct RmRankDifficulty
{
    int Stage;          // story stage number (g_ContentStageNames value)
    float Difficulty;   // clamped to [0, 100]
};

extern std::vector<RmRankDifficulty> g_RmRankDifficulties;

void __cdecl LoadRankDifficulties(INIReader* reader);
void __cdecl ClearRankDifficulties();

struct CContentPlayerState;

// A random difficulty in [minDifficulty, maxDifficulty] for player's mission vendor offer.
// Multiplayer: the top may grow by 1.3689^(2|4|6) and is clamped to [0, 100]. Single player:
// narrowed to the window around the difficulty of the player's stage (m_MissionNumber in
// g_RmRankDifficulties); 0.0 when the window lies at or below minDifficulty.
float __cdecl PickRmMissionDifficulty(CContentPlayerState const* player, float minDifficulty,
                                      float maxDifficulty);

// ---------------------------------------------------------------------------------------
// Systems loaded for random missions. Each listed system holds one CSystemInfo::Load(false)
// reference until ReleaseRmDestSystems.
// ---------------------------------------------------------------------------------------
extern std::list<unsigned int> g_RmDestSystems;

void __cdecl RegisterRmDestSystem(unsigned int systemID);
void __cdecl ReleaseRmDestSystems();

// ---------------------------------------------------------------------------------------
// Ship classes: class id -> member ids.
// ---------------------------------------------------------------------------------------
extern std::map<unsigned int, std::vector<unsigned int>> g_RmShipClasses;

void __cdecl LoadShipClasses(INIReader* reader);
void __cdecl ClearShipClasses();
std::vector<unsigned int>* __cdecl FindShipClass(unsigned int const* shipClassID);
bool __cdecl FindShipClassByMembers(unsigned int* outShipClassID,
                                    std::vector<unsigned int> const& members);

// ---------------------------------------------------------------------------------------
// Ship mission properties: ship arch id -> property ids, loaded once.
// ---------------------------------------------------------------------------------------
extern std::map<unsigned int, std::vector<unsigned int>> g_RmShipMissionProperties;

void __cdecl LoadShipMissionProperties(INIReader* reader);
bool __cdecl GetShipMissionProperties(unsigned int shipArchID,
                                      std::vector<unsigned int>* inOutProperties);

// ---------------------------------------------------------------------------------------
// Solar formations: nickname id -> formation.
// ---------------------------------------------------------------------------------------
struct RmSolarFormationSlot
{
    unsigned char Mandatory;   // "mandatory" = 1, "optional" = 0
    Matrix Orientation;        // identity unless a quaternion follows the position
    Vector Position;
    // RmSolarType
    int SolarType;
};

struct RmSolarFormation
{
    unsigned int Nickname;
    // Index in {big_solar_formation, battle_background_formation,
    // defensive_outpost_formation, loot_group_formation}, -1 when "type" is absent or unknown.
    int Type;
    std::vector<RmSolarFormationSlot> Slots;

    void CollectOptionalSlotTypes(std::vector<int>* inOutTypes) const;
    void CollectMandatorySlotTypes(std::vector<int>* inOutTypes) const;
    int GetSlotCount() const;
    RmSolarFormationSlot* GetSlot(unsigned int index);
};

std::map<unsigned int, RmSolarFormation>* __cdecl GetSolarFormations();
void __cdecl LoadSolarFormations(INIReader* reader);
