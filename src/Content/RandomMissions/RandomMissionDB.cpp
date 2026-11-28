// The random-mission static databases: the story stage names, the rank to difficulty table,
// the random mission data and loader, the systems loaded for random missions, and the ship
// classes, ship mission properties and solar formations.
//
// Declared in RandomMissionDB.h and RandomMission.h. The bonus loot, killable solar and
// critical loot tables are in RandomMissionLoot.cpp, FRandomMissionObject in
// RandomMissionObject.cpp.
//
// Retail: Content.dll, TU47 (06f4a780-06f4ed80) and TU51 (06f57cb0-06f5a2e0).

#include "RandomMissions/RandomMissionDB.h"

#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionObject.h"
#include "RandomMissions/RandomMissionInternal.h"   // AppendUnique, AppendUniqueInt
#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentSort.h"        // ContentSort (VC6 std::sort, FUN_06f4a9f0's tail)
#include "Core/ContentStageNames.h"
#include "Core/ContentStaticIds.h"
#include "NPCs/Cargo.h"              // PickFactionShipLineArch (TU44)
#include "SpaceSupport/DockQueues.h"         // PlaceFormationBlocks (TU53)
#include "Encounters/EncounterParams.h"    // FEncounterShip
#include "Encounters/Formations.h"         // SetMatrixIdentity
#include "NPCs/FactionProps.h"
#include "Missions/MissionObjList.h"     // CreateObjListDirective, FObjListGotoShip (TU40)
#include "NPCs/NpcNames.h"           // FNpcNameRequest / BuildNpcName (TU42)
#include "NPCs/NpcShip.h"            // FContentNpcShipParams (TU43)
#include "NPCs/NpcArchetypes.h"           // FNpcShipArch
#include "Missions/ObjListDirective.h"
#include "Encounters/RandomEncounters.h"   // TU31 classes
#include "Core/ContentRef.h"          // TRefHandle (FUN_06f28e10 holders)
#include "SpaceSupport/SpacePaths.h"         // BuildNnPath (FUN_06f5ea40)
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "common_id.h"
#include "common_ini.h"
#include "server_pub.h"
#include "server_controller.h"
#include "common_csys.h"        // Transform, Matrix (pub::SpaceObj::GetEmptyPos / GetLocation)
#include "server_cobject.h"     // pub::SpaceObj::IsPosEmpty / GetEmptyPos
#include "string_ids.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string.h>

// ---------------------------------------------------------------------------------------
// Story stage names -- retail .data PTR_s_base_0_rank_06fce5d0 (see ContentStageNames.h).
// ---------------------------------------------------------------------------------------
FContentStageName const GContentStageNames[43] = {
    { "base_0_rank", 0x00 },
    { "mission_01a_loaded", 0x01 },
    { "mission_01a_accepted", 0x02 },
    { "mission_01b_loaded", 0x03 },
    { "mission_01b_accepted", 0x04 },
    { "freetime_01_02", 0x05 },
    { "mission_02_loaded", 0x07 },
    { "mission_02_accepted", 0x08 },
    { "freetime_02_03", 0x09 },
    { "mission_03_loaded", 0x0a },
    { "mission_03_accepted", 0x0b },
    { "freetime_03_04", 0x0c },
    { "mission_04_loaded", 0x0d },
    { "mission_04_accepted", 0x0e },
    { "freetime_04_05", 0x0f },
    { "mission_05_loaded", 0x10 },
    { "mission_05_accepted", 0x11 },
    { "freetime_05_06", 0x12 },
    { "mission_06_loaded", 0x13 },
    { "mission_06_accepted", 0x14 },
    { "freetime_06_07", 0x15 },
    { "mission_07_loaded", 0x16 },
    { "mission_07_accepted", 0x17 },
    { "freetime_07_08", 0x18 },
    { "mission_08_loaded", 0x19 },
    { "mission_08_accepted", 0x1a },
    { "freetime_08_09", 0x1b },
    { "mission_09_loaded", 0x1c },
    { "mission_09_accepted", 0x1d },
    { "freetime_09_10", 0x1e },
    { "mission_10_loaded", 0x1f },
    { "mission_10_accepted", 0x20 },
    { "freetime_10_11", 0x21 },
    { "mission_11_loaded", 0x22 },
    { "mission_11_accepted", 0x23 },
    { "freetime_11_12", 0x24 },
    { "mission_12_loaded", 0x25 },
    { "mission_12_accepted", 0x26 },
    { "freetime_12_13", 0x27 },
    { "mission_13_loaded", 0x28 },
    { "mission_13_accepted", 0x29 },
    { "mission_end", 0x2a },
    { nullptr, 0x00 },
};

// =======================================================================================
// TU47 -- rank -> difficulty
// =======================================================================================

// DAT_06fd0c38 (static init LAB_06f4a9a0, atexit FUN_06f4a9d0).
std::vector<FRmRankDifficulty> GRmRankDifficulties;

// FUN_06f4a9f0. [RankDiffDB] rank_diff = <stage name>, <difficulty>.
void __cdecl LoadRankDifficulties(INI_Reader* Reader)
{
    // Retail keeps the matched stage in the stack slot of the Reader argument: a name
    // missing from the table reuses the previous line's stage, and the very first line
    // reuses the INI_Reader pointer bits.
    int LastStage = static_cast<int>(reinterpret_cast<intptr_t>(Reader));

    while (Reader->read_header())
    {
        if (!Reader->is_header("RankDiffDB") || !Reader->read_value())
            continue;

        do
        {
            if (Reader->is_value("rank_diff"))
            {
                FRmRankDifficulty Record;
                Record.Stage = 0;
                Record.Difficulty = 0.0f;

                char const* StageName = Reader->get_value_string(0);
                // All 43 entries, null names skipped.
                for (int Index = 0; Index < 43; ++Index)
                {
                    if (GContentStageNames[Index].Name != nullptr &&
                        _stricmp(StageName, GContentStageNames[Index].Name) == 0)
                    {
                        LastStage = GContentStageNames[Index].Value;
                        break;
                    }
                }
                Record.Stage = LastStage;

                // x87 compare order: 100.0 when the floored value is not below 100 (NaN
                // included); else 0.0 when v < 0, else v.
                float const Value = Reader->get_value_float(1);
                float const Floor = (Value < 0.0f) ? 0.0f : Value;
                if (!(Floor < 100.0f))
                    Record.Difficulty = 100.0f;
                else if (Value < 0.0f)
                    Record.Difficulty = 0.0f;
                else
                    Record.Difficulty = Value;

                GRmRankDifficulties.push_back(Record);
            }
        } while (Reader->read_value());
    }

    // VC6 std::sort (_Median FUN_06f4ece0, _Sort FUN_06f4eb70, _Unguarded_insert
    // FUN_06f4eca0), ordered by Stage only. ContentSort runs the same steps, so records with
    // an equal Stage keep retail's order.
    FRmRankDifficulty* const First = GRmRankDifficulties.data();
    ContentSort(First, First + GRmRankDifficulties.size(),
                [](FRmRankDifficulty const& Left, FRmRankDifficulty const& Right)
                {
                    return Left.Stage < Right.Stage;
                });
}

// FUN_06f4ad30.
void __cdecl ClearRankDifficulties()
{
    GRmRankDifficulties.clear();
}

namespace
{
    // The clamp inlined three times in FUN_06f4ad60; !(Low < 100) includes unordered.
    float ClampRmDifficulty(double Value)
    {
        double const Low = (0.0 > Value) ? 0.0 : Value;         // DAT_06fbb228 = 0.0f
        if (!(Low < 100.0))                                     // DAT_06fbb22c = 100.0f
            return 100.0f;
        if (0.0 > Value)
            return 0.0f;
        return static_cast<float>(Value);
    }

    // cos(rand() * 2^-15 (DAT_06fb4448) * DAT_06fb74e8), the double constant being
    // (double)(float)(pi / 2): 1 for rand() == 0, towards 0 for large rand().
    double RandomRmDifficultySpread()
    {
        return cos(static_cast<double>(rand()) * static_cast<double>(1.0f / 32768.0f) *
                   1.5707963705062866);
    }
}

// FUN_06f4ad60. The result stays on the x87 stack; callers store it as a float. 0.0 (DAT_06fbb224) means "no mission in this range" (single
// player only; TU35 FUN_06f041c0 tests it).
float __cdecl PickRmMissionDifficulty(FContentPlayerState const* Player, float MinDifficulty,
                                      float MaxDifficulty)
{
    double const RankStep = static_cast<double>(1.3689f);        // DAT_06fbb230
    if (!pub::SinglePlayer())
    {
        // Two times out of three the top grows by RankStep^(2, 4 or 6).
        if (rand() % 3 != 0)
        {
            int const Exponent = (rand() % 3) * 2 + 2;
            MaxDifficulty = static_cast<float>(pow(RankStep, static_cast<double>(Exponent)) *
                                               static_cast<double>(MaxDifficulty));
        }
        MaxDifficulty = ClampRmDifficulty(MaxDifficulty);
        // Min is not clamped.
        double const Spread = RandomRmDifficultySpread();
        return static_cast<float>(static_cast<double>(MaxDifficulty) -
                                  Spread * (static_cast<double>(MaxDifficulty) -
                                            static_cast<double>(MinDifficulty)));
    }

    // The difficulty of the player's stage -- the exact record, else the last one below it
    // (signed compare), else the first; an empty table reads begin() (retail does not test
    // it).
    int const Stage = static_cast<int>(Player->MissionNumber);
    std::vector<FRmRankDifficulty>::const_iterator Previous = GRmRankDifficulties.begin();
    float StageDifficulty = 0.0f;
    bool bFound = false;
    for (std::vector<FRmRankDifficulty>::const_iterator It = GRmRankDifficulties.begin();
         It != GRmRankDifficulties.end(); ++It)
    {
        if (It->Stage == Stage)
        {
            StageDifficulty = It->Difficulty;
            bFound = true;
            break;
        }
        if (It->Stage > Stage)
            break;
        Previous = It;
    }
    if (!bFound)
        StageDifficulty = Previous->Difficulty;

    // A window [stage / step^3, stage * step^3], each end clamped.
    double const Window = pow(RankStep, 3.0);                   // DAT_06fbb234 = 3.0f
    float const WindowLow = ClampRmDifficulty(static_cast<double>(StageDifficulty) / Window);
    float const WindowHigh = ClampRmDifficulty(static_cast<double>(StageDifficulty) * Window);

    // Unordered goes on.
    if (WindowHigh < MinDifficulty || WindowHigh == MinDifficulty)
        return 0.0f;

    if (WindowHigh >= MaxDifficulty)
    {
        // Ordered and not below Max: [max(Min, Max / step^3), Max].
        float Low = static_cast<float>(static_cast<double>(MaxDifficulty) / Window);
        if (MinDifficulty > Low)
            Low = MinDifficulty;
        double const Spread = RandomRmDifficultySpread();
        return static_cast<float>(static_cast<double>(MaxDifficulty) -
                                  Spread * (static_cast<double>(MaxDifficulty) -
                                            static_cast<double>(Low)));
    }

    // [max(Min, window low), window high]; only an ordered Low < Min takes Min.
    float Low = WindowLow;
    if (Low < MinDifficulty)
        Low = MinDifficulty;
    double const Spread = RandomRmDifficultySpread();
    return static_cast<float>(static_cast<double>(WindowHigh) -
                              Spread * (static_cast<double>(WindowHigh) -
                                        static_cast<double>(Low)));
}

// =======================================================================================
// TU47 -- random mission data base (RandomMission.h)
// =======================================================================================

// FUN_06ef0570 (TU27 COMDAT): ~FmtStr at +0x24, then the base dtors (vptrs 06fb43f8 /
// 06fb4338). The deleting dtor FUN_06f4d370 and the this-4 thunk FUN_06f4ed50 are the
// compiler's.
FRmMissionDataBase::~FRmMissionDataBase()
{
}

// FUN_06f4d390.
void FRmMissionDataBase::Save(FILE* File)
{
    fprintf(File, "offer_group = %d\n", OfferGroup);
    fprintf(File, "offer_base = %u\n", OfferBase);
    fprintf(File, "offer_ids = %d\n", OfferIds);
    fprintf(File, "reward = %d\n", Reward);
    fprintf(File, "rep_reward = %g\n", static_cast<double>(RepReward));
    fprintf(File, "rep_hit = %g\n", static_cast<double>(RepHit));
    fprintf(File, "difficulty = %g\n", static_cast<double>(Difficulty));
    fprintf(File, "jump_pref = %d\n", JumpPref);
}

// FUN_06f4d420.
void FRmMissionDataBase::LoadValue(INI_Reader* Reader)
{
    if (Reader->is_value("offer_group"))
    {
        OfferGroup = Reader->get_value_int(0);
        return;
    }
    if (Reader->is_value("offer_base"))
    {
        OfferBase = static_cast<unsigned int>(Reader->get_value_int(0));
        return;
    }
    if (Reader->is_value("offer_ids"))
    {
        OfferIds = Reader->get_value_int(0);
        return;
    }
    if (Reader->is_value("reward"))
    {
        Reward = Reader->get_value_int(0);
        return;
    }
    if (Reader->is_value("rep_reward"))
    {
        RepReward = Reader->get_value_float(0);
        return;
    }
    if (Reader->is_value("rep_hit"))
    {
        RepHit = Reader->get_value_float(0);
        return;
    }
    if (Reader->is_value("difficulty"))
    {
        Difficulty = Reader->get_value_float(0);
        return;
    }
    if (Reader->is_value("jump_pref"))
        JumpPref = Reader->get_value_int(0);
}

// =======================================================================================
// TU47 -- the random-mission loader (RandomMission.h)
// =======================================================================================

// FUN_06f4d220: operator new(0xc); returns 1 even when new fails.
bool __cdecl CreateRandomMissionLoader(char const* /*MissionType*/,
                                       FRandomMissionLoader** OutLoader)
{
    *OutLoader = new (std::nothrow) FRandomMissionLoader();
    return true;
}

// FUN_06f4d280: the mission is released through its interface at +0x04. The deleting dtor
// FUN_06f4d260 is the compiler's.
FRandomMissionLoader::~FRandomMissionLoader()
{
    if (Mission != nullptr)
    {
        Mission->Release();
        Mission = nullptr;
    }
}

// FUN_06ebf6f0: empty (ICF-shared slot).
void FRandomMissionLoader::ReleaseMission(FRandomMissionData* /*Mission*/)
{
}

// =======================================================================================
// TU47 -- systems loaded for random missions
// =======================================================================================

std::list<unsigned int> GRmDestSystems;   // DAT_06fd0c2c (head) / DAT_06fd0c30 (size)

// FUN_06f4d5e0; callers in TU27, TU34 and TU63. No null check on FindSystemInfo.
void __cdecl RegisterRmDestSystem(unsigned int SystemId)
{
    for (std::list<unsigned int>::iterator It = GRmDestSystems.begin();
         It != GRmDestSystems.end(); ++It)
    {
        if (*It == SystemId)
            return;
    }
    GRmDestSystems.push_back(SystemId);
    FindSystemInfo(&SystemId)->Load(false);
}

// FUN_06f4d650; callers BasePop and TU34.
void __cdecl ReleaseRmDestSystems()
{
    std::list<unsigned int>::iterator It = GRmDestSystems.begin();
    while (It != GRmDestSystems.end())
    {
        FindSystemInfo(&*It)->Unload();
        It = GRmDestSystems.erase(It);
    }
}

// =======================================================================================
// TU51 -- ship classes, ship mission properties, solar formations
// =======================================================================================

// .data PTR_s_big_solar_06fce748 (4 entries): read by TU51 FUN_06f58f30 (through
// FUN_06f59550) and inline by TU62 FUN_06f95040.
FRmNamedValue const GRmSolarTypes[4] = {
    { "big_solar", kRmSolarBig },
    { "defensive_solar", kRmSolarDefensive },
    { "killable_neutral", kRmSolarKillableNeutral },
    { "background_solar", kRmSolarBackground },
};

namespace
{
    // FUN_06f59550 (thiscall on a {char const*, int} table): stricmp over Count entries,
    // null names skipped; on a hit writes the value and returns true, else leaves *OutValue.
    bool LookupNamedValue(FRmNamedValue const* Table, char const* Name, int* OutValue,
                          unsigned int Count)
    {
        for (unsigned int Index = 0; Index < Count; ++Index)
        {
            if (Table[Index].Name != nullptr && _stricmp(Name, Table[Index].Name) == 0)
            {
                *OutValue = Table[Index].Value;
                return true;
            }
        }
        return false;
    }

    // .data PTR_s_big_solar_formation_06fce728 (4 entries).
    FRmNamedValue const GRmSolarFormationTypes[4] = {
        { "big_solar_formation", 0 },
        { "battle_background_formation", 1 },
        { "defensive_outpost_formation", 2 },
        { "loot_group_formation", 3 },
    };

    // DAT_06fd0e30 -- ships\shiparch.ini is read once.
    bool GbRmShipMissionPropertiesLoaded = false;

    // DAT_06fd0e34 (static init LAB_06f58e10, atexit FUN_06f58e40).
    std::map<unsigned int, FRmSolarFormation> GRmSolarFormations;

}

// DAT_06fd0ddc (static init LAB_06f57eb0, atexit FUN_06f57ee0).
std::map<unsigned int, std::vector<unsigned int>> GRmShipClasses;

// DAT_06fd0dc8 (static init LAB_06f583c0, atexit FUN_06f583f0).
std::map<unsigned int, std::vector<unsigned int>> GRmShipMissionProperties;

// FUN_06f58190. [ShipClass] nickname / member.
void __cdecl LoadShipClasses(INI_Reader* Reader)
{
    while (Reader->read_header())
    {
        if (!Reader->is_header("ShipClass"))
            continue;

        std::vector<unsigned int> Members;
        ID_String ClassId;
        ClassId.clear();

        while (Reader->read_value())
        {
            if (Reader->is_value("nickname"))
            {
                ClassId.Id = CreateID(Reader->get_value_string());
            }
            else if (Reader->is_value("member"))
            {
                unsigned int MemberId = CreateID(Reader->get_value_string());
                std::map<unsigned int, std::vector<unsigned int>>::iterator Found =
                    GRmShipClasses.find(MemberId);
                if (Found != GRmShipClasses.end())
                {
                    // A member naming an earlier class expands to its members.
                    std::vector<unsigned int> const& Nested = Found->second;
                    for (std::vector<unsigned int>::const_iterator It = Nested.begin();
                         It != Nested.end(); ++It)
                    {
                        AppendUnique(&Members, *It);
                    }
                }
                else
                {
                    AppendUnique(&Members, CreateID(Reader->get_value_string()));
                }
            }
        }

        // FUN_06f58870 is insert-unique: an existing class keeps its first definition.
        GRmShipClasses.insert(
            std::map<unsigned int, std::vector<unsigned int>>::value_type(ClassId.Id, Members));
    }
}

// FUN_06f57fc0 (called from FUN_06efe870).
void __cdecl ClearShipClasses()
{
    GRmShipClasses.clear();
}

// FUN_06f58080.
std::vector<unsigned int>* __cdecl FindShipClass(unsigned int const* ShipClassId)
{
    std::map<unsigned int, std::vector<unsigned int>>::iterator It =
        GRmShipClasses.find(*ShipClassId);
    if (It == GRmShipClasses.end())
        return nullptr;
    return &It->second;
}

// FUN_06f580d0: the first class, in key order, whose member list equals Members (same
// order).
bool __cdecl FindShipClassByMembers(unsigned int* OutShipClassId,
                                    std::vector<unsigned int> const& Members)
{
    for (std::map<unsigned int, std::vector<unsigned int>>::const_iterator It =
             GRmShipClasses.begin();
         It != GRmShipClasses.end(); ++It)
    {
        if (It->second == Members)
        {
            *OutShipClassId = It->first;
            return true;
        }
    }
    return false;
}

// FUN_06f584d0. [Ship] nickname / mission_property; runs once.
void __cdecl LoadShipMissionProperties(INI_Reader* Reader)
{
    if (GbRmShipMissionPropertiesLoaded)
        return;

    while (Reader->read_header())
    {
        if (!Reader->is_header("Ship"))
            continue;

        std::vector<unsigned int> Properties;
        unsigned int ShipArchId = 0;

        while (Reader->read_value())
        {
            if (Reader->is_value("nickname"))
            {
                pub::GetShipID(ShipArchId, Reader->get_value_string());
            }
            else if (Reader->is_value("mission_property"))
            {
                // Retail keys: "can_use_berths", "can_use_med_moors" (stored as the
                // can_use_medium_moors id), "can_use_large_moors"; anything else ignored.
                if (_stricmp(Reader->get_value_string(), "can_use_berths") == 0)
                    AppendUnique(&Properties, GIdCanUseBerths);
                else if (_stricmp(Reader->get_value_string(), "can_use_med_moors") == 0)
                    AppendUnique(&Properties, GIdCanUseMediumMoors);
                else if (_stricmp(Reader->get_value_string(), "can_use_large_moors") == 0)
                    AppendUnique(&Properties, GIdCanUseLargeMoors);
            }
        }

        GRmShipMissionProperties.insert(
            std::map<unsigned int, std::vector<unsigned int>>::value_type(ShipArchId, Properties));
    }

    // Set also when the file had no header at all.
    GbRmShipMissionPropertiesLoaded = true;
}

// FUN_06f587d0.
bool __cdecl GetShipMissionProperties(unsigned int ShipArchId,
                                      std::vector<unsigned int>* InOutProperties)
{
    std::map<unsigned int, std::vector<unsigned int>>::iterator Found =
        GRmShipMissionProperties.find(ShipArchId);
    if (Found == GRmShipMissionProperties.end())
        return false;

    std::vector<unsigned int> const& Properties = Found->second;
    for (std::vector<unsigned int>::const_iterator It = Properties.begin();
         It != Properties.end(); ++It)
    {
        AppendUnique(InOutProperties, *It);
    }
    return true;
}

// FUN_06f58f20.
std::map<unsigned int, FRmSolarFormation>* __cdecl GetSolarFormations()
{
    return &GRmSolarFormations;
}

// FUN_06f58f30. [SolarFormation] nickname / type / pos.
void __cdecl LoadSolarFormations(INI_Reader* Reader)
{
    // These live for the whole call: a "pos" line whose first value is neither "mandatory"
    // nor "optional", or whose solar type is unknown, reuses the value of the previous "pos"
    // line. Retail starts both uninitialized; the port starts at 0.
    unsigned char bMandatory = 0;
    int SolarType = 0;

    while (Reader->read_header())
    {
        if (!Reader->is_header("SolarFormation"))
            continue;

        // The section record is the one local with a dtor (FUN_06eb7d10); the slots are
        // appended to it directly, the nickname is copied in before the insert.
        ID_String Nickname;
        Nickname.clear();
        FRmSolarFormation Formation;
        Formation.Nickname = 0;
        Formation.Type = -1;
        std::vector<FRmSolarFormationSlot>& Slots = Formation.Slots;

        while (Reader->read_value())
        {
            if (Reader->is_value("nickname"))
            {
                Nickname.Id = CreateID(Reader->get_value_string());
            }
            else if (Reader->is_value("type"))
            {
                int Type = 0;
                if (LookupNamedValue(GRmSolarFormationTypes, Reader->get_value_string(), &Type, 4))
                    Formation.Type = Type;
            }
            else if (Reader->is_value("pos"))
            {
                FRmSolarFormationSlot Slot;
                // FUN_06efc7a0: identity.
                Slot.Orientation.E[0][0] = 1.0f;
                Slot.Orientation.E[0][1] = 0.0f;
                Slot.Orientation.E[0][2] = 0.0f;
                Slot.Orientation.E[1][0] = 0.0f;
                Slot.Orientation.E[1][1] = 1.0f;
                Slot.Orientation.E[1][2] = 0.0f;
                Slot.Orientation.E[2][0] = 0.0f;
                Slot.Orientation.E[2][1] = 0.0f;
                Slot.Orientation.E[2][2] = 1.0f;
                Slot.Position.x = 0.0f;
                Slot.Position.y = 0.0f;
                Slot.Position.z = 0.0f;

                if (_stricmp(Reader->get_value_string(0), "mandatory") == 0)
                    bMandatory = 1;
                else if (_stricmp(Reader->get_value_string(0), "optional") == 0)
                    bMandatory = 0;

                LookupNamedValue(GRmSolarTypes, Reader->get_value_string(1), &SolarType, 4);

                float const X = Reader->get_value_float(2);
                float const Y = Reader->get_value_float(3);
                float const Z = Reader->get_value_float(4);
                Slot.Position.x = X;
                Slot.Position.y = Y;
                Slot.Position.z = Z;

                if (!Reader->is_value_empty(5))
                {
                    // Quaternion (W, X, Y, Z) = values 5..8, normalized on x87 (sum of
                    // squares in order v8,v7,v6,v5 and 1/sqrt kept unrounded; each product
                    // rounded to float).
                    Quaternion Quat;
                    Quat.w = Reader->get_value_float(5);
                    Quat.x = Reader->get_value_float(6);
                    Quat.y = Reader->get_value_float(7);
                    float const LastZ = Reader->get_value_float(8);
                    double const Sum = static_cast<double>(LastZ) * LastZ +
                                       static_cast<double>(Quat.y) * Quat.y +
                                       static_cast<double>(Quat.x) * Quat.x +
                                       static_cast<double>(Quat.w) * Quat.w;
                    double const InvLength = 1.0 / std::sqrt(Sum);
                    Quat.w = static_cast<float>(Quat.w * InvLength);
                    Quat.x = static_cast<float>(Quat.x * InvLength);
                    Quat.y = static_cast<float>(Quat.y * InvLength);
                    Quat.z = static_cast<float>(InvLength * LastZ);

                    Matrix Rotation;
                    ContentMathEngine()->QuaternionToMatrix(Rotation, Quat);
                    Slot.Orientation = Rotation;
                }

                Slot.bMandatory = bMandatory;
                Slot.SolarType = SolarType;
                Slots.push_back(Slot);
            }
        }

        Formation.Nickname = Nickname.Id;
        // FUN_06f59620 is insert-unique; the pair dies before the record.
        GRmSolarFormations.insert(
            std::map<unsigned int, FRmSolarFormation>::value_type(Nickname.Id, Formation));
    }
}

// FUN_06f592f0.
void FRmSolarFormation::CollectOptionalSlotTypes(std::vector<int>* InOutTypes) const
{
    int Count = static_cast<int>(Slots.size());
    for (int Index = 0; Index < Count; ++Index)
    {
        if (Slots[Index].bMandatory == 0)
            AppendUniqueInt(InOutTypes, Slots[Index].SolarType);
    }
}

// FUN_06f593a0.
void FRmSolarFormation::CollectMandatorySlotTypes(std::vector<int>* InOutTypes) const
{
    int Count = static_cast<int>(Slots.size());
    for (int Index = 0; Index < Count; ++Index)
    {
        if (Slots[Index].bMandatory != 0)
            AppendUniqueInt(InOutTypes, Slots[Index].SolarType);
    }
}

// FUN_06f59450.
int FRmSolarFormation::GetSlotCount() const
{
    return static_cast<int>(Slots.size());
}

// FUN_06f59480.
FRmSolarFormationSlot* FRmSolarFormation::GetSlot(unsigned int Index)
{
    if (Index < static_cast<unsigned int>(Slots.size()))
        return &Slots[Index];
    return nullptr;
}
