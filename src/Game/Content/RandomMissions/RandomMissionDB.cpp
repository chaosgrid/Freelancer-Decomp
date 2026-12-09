// The random-mission static databases: the rank to difficulty table, the systems loaded for
// random missions, and the ship classes, ship mission properties and solar formations.
//
// Declared in RandomMissionDB.h. The bonus loot, killable solar and critical loot tables are in
// RandomMissionLoot.cpp, CRandomMissionObject in RandomMissionObject.cpp, the random mission
// data and loader in RandomMission.cpp.
//
// Retail: Content.dll, TU47 (06f4a780-06f4ed80) and TU51 (06f57cb0-06f5a2e0).

#include "RandomMissionDB.h"

#include "RandomMission.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "Port/Vc6Sort.h"     // Vc6Sort::Sort (VC6 std::sort, FUN_06f4a9f0's tail)
#include "Core/ContentStageNames.h"
#include "Core/StaticIDs.h"
#include "NPCs/FactionProps.h"
#include "Missions/ObjListDirective.h"
#include "Encounters/RandomEncounters.h"   // TU31 classes
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string.h>

// =======================================================================================
// TU47 -- rank -> difficulty
// =======================================================================================

// DAT_06fd0c38 (static init LAB_06f4a9a0, atexit FUN_06f4a9d0).
std::vector<RmRankDifficulty> g_RmRankDifficulties;

// [RankDiffDB] rank_diff = <stage name>, <difficulty>.
// Retail: 0x06f4a9f0
void __cdecl LoadRankDifficulties(INIReader* reader)
{
    // Retail keeps the matched stage in the stack slot of the Reader argument: a name
    // missing from the table reuses the previous line's stage, and the very first line
    // reuses the INI_Reader pointer bits.
    int lastStage = (int)reinterpret_cast<intptr_t>(reader);

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("RankDiffDB") || !reader->ReadValue())
            continue;

        do
        {
            if (!reader->IsValue("rank_diff"))
                continue;

            RmRankDifficulty record;
            record.Stage = 0;
            record.Difficulty = 0.0f;

            lastStage = FindContentStageValue(reader->GetValueString(0), lastStage);
            record.Stage = lastStage;

            // x87 compare order: 100.0 when the floored value is not below 100 (NaN
            // included); else 0.0 when v < 0, else v.
            float const value = reader->GetValueFloat(1);
            float const floor = (value < 0.0f) ? 0.0f : value;
            if (!(floor < 100.0f))
                record.Difficulty = 100.0f;
            else if (value < 0.0f)
                record.Difficulty = 0.0f;
            else
                record.Difficulty = value;

            g_RmRankDifficulties.push_back(record);
        } while (reader->ReadValue());
    }

    // VC6 std::sort (_Median FUN_06f4ece0, _Sort FUN_06f4eb70, _Unguarded_insert
    // FUN_06f4eca0), ordered by Stage only. Vc6Sort runs the same steps, so records with
    // an equal Stage keep retail's order.
    RmRankDifficulty* const first = g_RmRankDifficulties.data();
    Vc6Sort::Sort(first, first + g_RmRankDifficulties.size(),
                  [](RmRankDifficulty const& left, RmRankDifficulty const& right)
                  {
                      return left.Stage < right.Stage;
                  });
}

// Retail: 0x06f4ad30
void __cdecl ClearRankDifficulties()
{
    g_RmRankDifficulties.clear();
}

// Helpers local to this file.
namespace
{
    // The clamp inlined three times in FUN_06f4ad60; !(Low < 100) includes unordered.
    float ClampRmDifficulty(double value)
    {
        double const low = (0.0 > value) ? 0.0 : value;         // DAT_06fbb228 = 0.0f
        if (!(low < 100.0))                                     // DAT_06fbb22c = 100.0f
            return 100.0f;
        if (0.0 > value)
            return 0.0f;
        return (float)value;
    }

    // cos(rand() * 2^-15 (DAT_06fb4448) * DAT_06fb74e8), the double constant being
    // (double)(float)(pi / 2): 1 for rand() == 0, towards 0 for large rand().
    double RandomRmDifficultySpread()
    {
        return cos((double)rand() * (double)(1.0f / 32768.0f) *
                   1.5707963705062866);
    }
} // namespace

// FUN_06f4ad60. The result stays on the x87 stack; callers store it as a float. 0.0 (DAT_06fbb224) means "no mission in this range" (single
// player only; TU35 FUN_06f041c0 tests it).
float __cdecl PickRmMissionDifficulty(CContentPlayerState const* player, float minDifficulty,
                                      float maxDifficulty)
{
    double const rankStep = (double)1.3689f;
    if (!pub::SinglePlayer())
    {
        // Two times out of three the top grows by RankStep^(2, 4 or 6).
        if (rand() % 3 != 0)
        {
            int const exponent = (rand() % 3) * 2 + 2;
            maxDifficulty = (float)(pow(rankStep, (double)exponent) *
                                               (double)maxDifficulty);
        }
        maxDifficulty = ClampRmDifficulty(maxDifficulty);
        // Min is not clamped.
        double const spread = RandomRmDifficultySpread();
        return (float)((double)maxDifficulty -
                                  spread * ((double)maxDifficulty -
                                            (double)minDifficulty));
    }

    // The difficulty of the player's stage -- the exact record, else the last one below it
    // (signed compare), else the first; an empty table reads begin() (retail does not test
    // it).
    int const stage = (int)player->GetMissionNumber();
    std::vector<RmRankDifficulty>::const_iterator previous = g_RmRankDifficulties.begin();
    float stageDifficulty = 0.0f;
    bool found = false;
    for (std::vector<RmRankDifficulty>::const_iterator it = g_RmRankDifficulties.begin();
         it != g_RmRankDifficulties.end(); ++it)
    {
        if (it->Stage == stage)
        {
            stageDifficulty = it->Difficulty;
            found = true;
            break;
        }
        if (it->Stage > stage)
            break;
        previous = it;
    }
    if (!found)
        stageDifficulty = previous->Difficulty;

    // A window [stage / step^3, stage * step^3], each end clamped.
    double const window = pow(rankStep, 3.0);                   // DAT_06fbb234 = 3.0f
    float const windowLow = ClampRmDifficulty((double)stageDifficulty / window);
    float const windowHigh = ClampRmDifficulty((double)stageDifficulty * window);

    // Unordered goes on.
    if (windowHigh < minDifficulty || windowHigh == minDifficulty)
        return 0.0f;

    if (windowHigh >= maxDifficulty)
    {
        // Ordered and not below Max: [max(Min, Max / step^3), Max].
        float low = (float)((double)maxDifficulty / window);
        if (minDifficulty > low)
            low = minDifficulty;
        double const spread = RandomRmDifficultySpread();
        return (float)((double)maxDifficulty -
                                  spread * ((double)maxDifficulty -
                                            (double)low));
    }

    // [max(Min, window low), window high]; only an ordered Low < Min takes Min.
    float low = windowLow;
    if (low < minDifficulty)
        low = minDifficulty;
    double const spread = RandomRmDifficultySpread();
    return (float)((double)windowHigh -
                              spread * ((double)windowHigh -
                                        (double)low));
}

// =======================================================================================
// TU47 -- systems loaded for random missions
// =======================================================================================

std::list<unsigned int> g_RmDestSystems;   // DAT_06fd0c2c (head) / DAT_06fd0c30 (size)

// Callers in TU27, TU34 and TU63. No null check on FindSystemInfo.
// Retail: 0x06f4d5e0
void __cdecl RegisterRmDestSystem(unsigned int systemID)
{
    for (std::list<unsigned int>::iterator it = g_RmDestSystems.begin();
         it != g_RmDestSystems.end(); ++it)
    {
        if (*it == systemID)
            return;
    }
    g_RmDestSystems.push_back(systemID);
    FindSystemInfo(&systemID)->Load(false);
}

// Callers BasePop and TU34.
// Retail: 0x06f4d650
void __cdecl ReleaseRmDestSystems()
{
    std::list<unsigned int>::iterator it = g_RmDestSystems.begin();
    while (it != g_RmDestSystems.end())
    {
        FindSystemInfo(&*it)->Unload();
        it = g_RmDestSystems.erase(it);
    }
}

// =======================================================================================
// TU51 -- ship classes, ship mission properties, solar formations
// =======================================================================================

// .data PTR_s_big_solar_06fce748 (4 entries): read by TU51 FUN_06f58f30 (through
// FUN_06f59550) and inline by TU62 FUN_06f95040.
RmNamedValue const g_RmSolarTypes[4] = {
    { "big_solar", RM_SOLAR_BIG },
    { "defensive_solar", RM_SOLAR_DEFENSIVE },
    { "killable_neutral", RM_SOLAR_KILLABLE_NEUTRAL },
    { "background_solar", RM_SOLAR_BACKGROUND },
};

// Helpers local to this file.
namespace
{
    // FUN_06f59550 (thiscall on a {char const*, int} table): stricmp over Count entries,
    // null names skipped; on a hit writes the value and returns true, else leaves *OutValue.
    bool LookupNamedValue(RmNamedValue const* table, char const* name, int* outValue,
                          unsigned int count)
    {
        for (unsigned int index = 0; index < count; ++index)
        {
            if (table[index].Name != nullptr && _stricmp(name, table[index].Name) == 0)
            {
                *outValue = table[index].Value;
                return true;
            }
        }
        return false;
    }

    // .data PTR_s_big_solar_formation_06fce728 (4 entries).
    RmNamedValue const g_RmSolarFormationTypes[4] = {
        { "big_solar_formation", 0 },
        { "battle_background_formation", 1 },
        { "defensive_outpost_formation", 2 },
        { "loot_group_formation", 3 },
    };

    // DAT_06fd0e30 -- ships\shiparch.ini is read once.
    bool g_RmShipMissionPropertiesLoaded = false;

    // DAT_06fd0e34 (static init LAB_06f58e10, atexit FUN_06f58e40).
    std::map<unsigned int, RmSolarFormation> g_RmSolarFormations;

} // namespace

// DAT_06fd0ddc (static init LAB_06f57eb0, atexit FUN_06f57ee0).
std::map<unsigned int, std::vector<unsigned int>> g_RmShipClasses;

// DAT_06fd0dc8 (static init LAB_06f583c0, atexit FUN_06f583f0).
std::map<unsigned int, std::vector<unsigned int>> g_RmShipMissionProperties;

// [ShipClass] nickname / member.
// Retail: 0x06f58190
void __cdecl LoadShipClasses(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("ShipClass"))
            continue;

        std::vector<unsigned int> members;
        IDString classID;
        classID.Clear();

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                classID.ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("member"))
            {
                unsigned int memberID = CreateID(reader->GetValueString());
                std::map<unsigned int, std::vector<unsigned int>>::iterator found =
                    g_RmShipClasses.find(memberID);
                if (found != g_RmShipClasses.end())
                {
                    // A member naming an earlier class expands to its members.
                    std::vector<unsigned int> const& nested = found->second;
                    for (std::vector<unsigned int>::const_iterator it = nested.begin();
                         it != nested.end(); ++it)
                    {
                        AppendUnique(&members, *it);
                    }
                }
                else
                {
                    AppendUnique(&members, CreateID(reader->GetValueString()));
                }
            }
        }

        // FUN_06f58870 is insert-unique: an existing class keeps its first definition.
        g_RmShipClasses.insert(
            std::map<unsigned int, std::vector<unsigned int>>::value_type(classID.ID, members));
    }
}

// FUN_06f57fc0 (called from FUN_06efe870).
void __cdecl ClearShipClasses()
{
    g_RmShipClasses.clear();
}

// Retail: 0x06f58080
std::vector<unsigned int>* __cdecl FindShipClass(unsigned int const* shipClassID)
{
    std::map<unsigned int, std::vector<unsigned int>>::iterator it =
        g_RmShipClasses.find(*shipClassID);
    if (it == g_RmShipClasses.end())
        return nullptr;
    return &it->second;
}

// The first class, in key order, whose member list equals Members (same
// order).
// Retail: 0x06f580d0
bool __cdecl FindShipClassByMembers(unsigned int* outShipClassID,
                                    std::vector<unsigned int> const& members)
{
    for (std::map<unsigned int, std::vector<unsigned int>>::const_iterator it =
             g_RmShipClasses.begin();
         it != g_RmShipClasses.end(); ++it)
    {
        if (it->second == members)
        {
            *outShipClassID = it->first;
            return true;
        }
    }
    return false;
}

// [Ship] nickname / mission_property; runs once.
// Retail: 0x06f584d0
void __cdecl LoadShipMissionProperties(INIReader* reader)
{
    if (g_RmShipMissionPropertiesLoaded)
        return;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("Ship"))
            continue;

        std::vector<unsigned int> properties;
        unsigned int shipArchID = 0;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                pub::GetShipID(shipArchID, reader->GetValueString());
            }
            else if (reader->IsValue("mission_property"))
            {
                // Retail keys: "can_use_berths", "can_use_med_moors" (stored as the
                // can_use_medium_moors id), "can_use_large_moors"; anything else ignored.
                if (_stricmp(reader->GetValueString(), "can_use_berths") == 0)
                    AppendUnique(&properties, ID_CAN_USE_BERTHS);
                else if (_stricmp(reader->GetValueString(), "can_use_med_moors") == 0)
                    AppendUnique(&properties, ID_CAN_USE_MEDIUM_MOORS);
                else if (_stricmp(reader->GetValueString(), "can_use_large_moors") == 0)
                    AppendUnique(&properties, ID_CAN_USE_LARGE_MOORS);
            }
        }

        g_RmShipMissionProperties.insert(
            std::map<unsigned int, std::vector<unsigned int>>::value_type(shipArchID, properties));
    }

    // Set also when the file had no header at all.
    g_RmShipMissionPropertiesLoaded = true;
}

// Retail: 0x06f587d0
bool __cdecl GetShipMissionProperties(unsigned int shipArchID,
                                      std::vector<unsigned int>* inOutProperties)
{
    std::map<unsigned int, std::vector<unsigned int>>::iterator found =
        g_RmShipMissionProperties.find(shipArchID);
    if (found == g_RmShipMissionProperties.end())
        return false;

    std::vector<unsigned int> const& properties = found->second;
    for (std::vector<unsigned int>::const_iterator it = properties.begin();
         it != properties.end(); ++it)
    {
        AppendUnique(inOutProperties, *it);
    }
    return true;
}

// Retail: 0x06f58f20
std::map<unsigned int, RmSolarFormation>* __cdecl GetSolarFormations()
{
    return &g_RmSolarFormations;
}

// [SolarFormation] nickname / type / pos.
// Retail: 0x06f58f30
void __cdecl LoadSolarFormations(INIReader* reader)
{
    // These live for the whole call: a "pos" line whose first value is neither "mandatory"
    // nor "optional", or whose solar type is unknown, reuses the value of the previous "pos"
    // line. Retail starts both uninitialized; the port starts at 0.
    unsigned char mandatory = 0;
    int solarType = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("SolarFormation"))
            continue;

        // The section record is the one local with a dtor (FUN_06eb7d10); the slots are
        // appended to it directly, the nickname is copied in before the insert.
        IDString nickname;
        nickname.Clear();
        RmSolarFormation formation;
        formation.Nickname = 0;
        formation.Type = -1;
        std::vector<RmSolarFormationSlot>& slots = formation.Slots;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                nickname.ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("type"))
            {
                int type = 0;
                if (LookupNamedValue(g_RmSolarFormationTypes, reader->GetValueString(), &type, 4))
                    formation.Type = type;
            }
            else if (reader->IsValue("pos"))
            {
                RmSolarFormationSlot slot;
                // FUN_06efc7a0: identity.
                MatrixSetIdentity(slot.Orientation);
                slot.Position = {0.0f, 0.0f, 0.0f};

                if (_stricmp(reader->GetValueString(0), "mandatory") == 0)
                    mandatory = 1;
                else if (_stricmp(reader->GetValueString(0), "optional") == 0)
                    mandatory = 0;

                LookupNamedValue(g_RmSolarTypes, reader->GetValueString(1), &solarType, 4);

                float const x = reader->GetValueFloat(2);
                float const y = reader->GetValueFloat(3);
                float const z = reader->GetValueFloat(4);
                slot.Position = {x, y, z};

                if (!reader->IsValueEmpty(5))
                {
                    // Quaternion (W, X, Y, Z) = values 5..8, normalized on x87 (sum of
                    // squares in order v8,v7,v6,v5 and 1/sqrt kept unrounded; each product
                    // rounded to float).
                    Quaternion quat;
                    quat.w = reader->GetValueFloat(5);
                    quat.x = reader->GetValueFloat(6);
                    quat.y = reader->GetValueFloat(7);
                    float const lastZ = reader->GetValueFloat(8);
                    double const sum = (double)lastZ * lastZ +
                                       (double)quat.y * quat.y +
                                       (double)quat.x * quat.x +
                                       (double)quat.w * quat.w;
                    double const invLength = 1.0 / std::sqrt(sum);
                    quat.w = (float)(quat.w * invLength);
                    quat.x = (float)(quat.x * invLength);
                    quat.y = (float)(quat.y * invLength);
                    quat.z = (float)(invLength * lastZ);

                    Matrix rotation;
                    ContentMathEngine()->QuaternionToMatrix(rotation, quat);
                    slot.Orientation = rotation;
                }

                slot.Mandatory = mandatory;
                slot.SolarType = solarType;
                slots.push_back(slot);
            }
        }

        formation.Nickname = nickname.ID;
        // FUN_06f59620 is insert-unique; the pair dies before the record.
        g_RmSolarFormations.insert(
            std::map<unsigned int, RmSolarFormation>::value_type(nickname.ID, formation));
    }
}

// Retail: 0x06f592f0
void RmSolarFormation::CollectOptionalSlotTypes(std::vector<int>* inOutTypes) const
{
    int count = (int)Slots.size();
    for (int index = 0; index < count; ++index)
    {
        if (Slots[index].Mandatory == 0)
            AppendUnique(inOutTypes, Slots[index].SolarType);
    }
}

// Retail: 0x06f593a0
void RmSolarFormation::CollectMandatorySlotTypes(std::vector<int>* inOutTypes) const
{
    int count = (int)Slots.size();
    for (int index = 0; index < count; ++index)
    {
        if (Slots[index].Mandatory != 0)
            AppendUnique(inOutTypes, Slots[index].SolarType);
    }
}

// Retail: 0x06f59450
int RmSolarFormation::GetSlotCount() const
{
    return (int)Slots.size();
}

// Retail: 0x06f59480
RmSolarFormationSlot* RmSolarFormation::GetSlot(unsigned int index)
{
    if (index < (unsigned int)Slots.size())
        return &Slots[index];
    return nullptr;
}
