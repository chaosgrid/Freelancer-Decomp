// Faction, NPC ship arch and cargo helpers: which factions own a ship line, feeling masks, and
// the cargo generator that fills an NPC ship's hold from a base market.
//
// Used by the encounter spawn path (TU29), the random missions (TU31, TU61, TU63) and
// m_SystemInfo (TU58). All free functions are cdecl in retail.
//
// Retail: Content.dll, TU44 (06f34ef0-06f36f10).

#pragma once

#include "Common/WeightedVector.h"     // weighted_vector<unsigned int>

#include <list>
#include <vector>

struct BaseCommodity;          // BaseDB.h (TU17 market list element, 8 bytes)
struct CContentNpcShipParams;   // ContentNpcShip.h (TU43)
struct EncounterShip;          // EncounterParameters.h (TU29 ship line, 0x38)
struct NpcShipArch;            // NpcArchetypes.h (TU42)
struct CSystemInfo;             // SystemInfo.h (TU58)

// A cargo candidate of the TU44 generator, retail 12 bytes (element copy FUN_06f36ef0).
struct CargoPick
{
    unsigned int goodID;    // +0x00
    unsigned int count;     // +0x04 FitCargoToHold rewrites it
    float weight;           // +0x08 the market count (1 when 0) as a float; 1.0f for the pick

    CargoPick() = default;
    // FUN_06f36cf0 (RET 8): the good and count of a market entry, then the weight.
    CargoPick(BaseCommodity const* entry, float const* inWeight);
    CargoPick(unsigned int inGoodID, unsigned int inCount, float inWeight)
        : goodID(inGoodID)
        , count(inCount)
        , weight(inWeight)
    {
    }
};

// FUN_06f35bf0 (cdecl; callers TU29 06ef5098, GenerateCargo 06f36bfd): shares 80% of the
// cargo hold of ShipArchId (pub::GetCargoHoldSize) minus the volume already listed among the
// picks by weight, turns each share into a count (share / good volume), and drops the picks
// left with none.
void __cdecl FitCargoToHold(unsigned int shipArchID, std::vector<CargoPick>* cargo);

// FUN_06f35db0 (cdecl; callers GenerateCargo 06f36a2a / 06f36abc): for every good of Goods
// (outer) and every market entry of Market with that good (inner), Out gets {good, count,
// count or 1 as the weight}. Out is appended to.
void __cdecl FilterCargoPicks(std::vector<unsigned int> const* goods,
                              std::vector<BaseCommodity> const* market,
                              std::vector<CargoPick>* out);

// FUN_06f36c60 (thiscall on Picks; callers GenerateCargo 06f36a4e / 06f36ae0; the same pick
// is inlined four more times there): a pick chosen by weight (rand() / 32768 of the total).
CargoPick const* __cdecl PickWeightedCargo(std::vector<CargoPick> const* picks);

// FUN_06f36050 (cdecl; caller TU29 06ef4ff4 for trade-guided ships): picks the good an NPC
// ship carries from the markets of its guide's two bases (CGuideDesc +0x5c / +0x60) and the
// m_MarketGoods of its faction, stores the pick in the guide description (+0x4c, +0x50), and
// fills Out and Params->Cargo with it fitted to the hold. The system argument is not read.
void __cdecl GenerateCargo(CSystemInfo* unused, CContentNpcShipParams* params,
                           std::vector<CargoPick>* out);

// The feeling masks GetFactionFeelingMask / GetVibeFeelingMask return.
enum FeelingMask
{
    FEELING_FRIENDLY = 1,   // reputation >= 0.2
    FEELING_NEUTRAL = 2,    // above -0.2
    FEELING_HOSTILE = 4     // below that (and NaN)
};

// FUN_06f350f0: pub::Reputation::GetReputation(From, To) (group / group) >= 0.2 -> 1
// (friendly), > -0.2 -> 2 (neutral), else 4 (hostile). Callers TU29 06ef4559, TU58 06f787f4 /
// 06f788f4.
unsigned int __cdecl GetFactionFeelingMask(unsigned int fromGroup, unsigned int toGroup);

// FUN_06f35140: the same thresholds over pub::Reputation::GetReputation(VibeHandle, Group)
// (vibe / group). Callers TU35 06f043fb, RM 06f80cb9 / 06f80d6c / 06f828b9.
unsigned int __cdecl GetVibeFeelingMask(unsigned int group, int vibeHandle);

// FUN_06f35190: of the total weight of Factions, *OutHostileFrom = the share of the factions
// Group is hostile to, *OutHostileTo = the share of the factions hostile to Group; both 0 for
// an empty list. Callers TU58 06f779e0 / 06f77a7e.
void __cdecl GetHostileFactionShares(WeightedVector<unsigned int> const* factions,
                                     unsigned int const* group, float* outHostileFrom,
                                     float* outHostileTo);

// FUN_06f35310: Out = every faction group (GetFactionGroups order) whose FactionProps
// npc_ship list holds every id of NpcArchs, each once. Caller TU29 06ef42fe.
void __cdecl GetNpcArchFactions(std::vector<unsigned int> const* npcArchs,
                                std::vector<unsigned int>* out);

// FUN_06f35400: Out = every faction group (GetFactionGroups order) with an npc_ship arch
// whose npc classes share an id with ClassIds, each once. Callers RM 06f80afc / 06f82757.
void __cdecl GetNpcClassFactions(std::vector<unsigned int> const* classIDs,
                                 std::vector<unsigned int>* out);

// FUN_06f35540: Out = every faction group with an npc_ship arch that fits Ship
// (NpcArchFitsShipLine), each once. Caller TU29 06ef4272.
void __cdecl GetShipLineFactions(EncounterShip const* ship, std::vector<unsigned int>* out);

// FUN_06f35640: every class of Ship->shipClasses is matched by Arch: a ship class (TU51
// FindShipClass) through one of its members in Arch->m_NpcClasses; any other id through
// Arch->m_NpcClasses or the arch ship's mission properties (TU51 g_RmShipMissionProperties).
bool __cdecl NpcArchFitsShipLine(EncounterShip const* ship, NpcShipArch const* arch);

// FUN_06f35740: one of Group's npc_ship archs has one of ClassIds among its npc classes.
// Callers RM 06f80e28 / 06f82978.
bool __cdecl FactionHasNpcClass(unsigned int group, std::vector<unsigned int> const* classIDs);

// FUN_06f357d0: Out = Group's npc_ship archs that fit Ship, in npc_ship order. Caller TU63
// 06f9884d.
void __cdecl GetFactionShipLineArchs(unsigned int group, EncounterShip const* ship,
                                     std::list<NpcShipArch*>* out);

// FUN_06f35890: a random npc_ship arch of Group fitting Ship; with Level > 0 only archs within
// one level of it, or else the closest one. Null when Group has no FactionProps or nothing
// fits. Callers TU29 06ef5738, TU31 06efbf2e / 06efbf46, RM 06f8364f / 06f97740.
NpcShipArch* __cdecl PickFactionShipLineArch(unsigned int group, EncounterShip const* ship,
                                              int level);
