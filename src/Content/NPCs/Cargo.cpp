// Implementation of the faction, NPC ship arch and cargo helpers declared in Cargo.h.
//
// Retail: Content.dll, TU44 (06f34ef0-06f36f10).

#include "NPCs/Cargo.h"

#include "Bases/BaseDB.h"             // CContentBase, BaseCommodity (TU17)
#include "Core/ContentPlayerState.h" // CContentPlayerStateBase::GetAffiliation (FUN_06eb6bb0)
#include "Core/ContentStaticIds.h"   // TU44's 16 static-init thunks 06f34ef0-06f350d0
#include "Encounters/EncounterParams.h"    // EncounterShip
#include "NPCs/FactionProps.h"       // GetFactionProps, GetFactionGroups (TU48)
#include "Guides/Guides.h"             // CGuideDesc (TU37)
#include "NPCs/NpcShip.h"            // CContentNpcShipParams (TU43)
#include "NPCs/NpcArchetypes.h"           // NpcShipArch, g_NpcShipArchs, FindNpcShipArch (TU42)
#include "RandomMissions/RandomMissionDB.h"    // FindShipClass, g_RmShipMissionProperties (TU51)
#include "Server/Pub.h"      // pub::Reputation::GetReputation, pub::GetCargoHoldSize
#include "Server/SpaceObjInfo.h"     // pub::SpaceObj::CargoDesc

#include <cstdlib>

namespace
{
    bool ContainsID(std::vector<unsigned int> const& ids, unsigned int id)
    {
        for (std::vector<unsigned int>::const_iterator it = ids.begin(); it != ids.end(); ++it)
        {
            if (*it == id)
                return true;
        }
        return false;
    }

    // The unique append of FUN_06f35310 / FUN_06f35540 (retail re-finds after the insert and
    // drops the result).
    void AddUniqueID(std::vector<unsigned int>* ids, unsigned int id)
    {
        if (!ContainsID(*ids, id))
            ids->insert(ids->end(), 1, id);
    }

    // The thresholds shared by FUN_06f350f0 / FUN_06f35140 / FUN_06f35190: 0.2f
    // (DAT_06fb95c0) and -0.2f (DAT_06fb95bc); both are ordered compares, so NaN is hostile.
    unsigned int GetFeelingMask(float feeling)
    {
        if (feeling >= 0.2f)
            return FEELING_FRIENDLY;
        if (feeling > -0.2f)
            return FEELING_NEUTRAL;
        return FEELING_HOSTILE;
    }
}

// FUN_06f350f0 (06f350f0-06f3513d, cdecl). A failed lookup leaves the local unset in
// retail; the port starts it at 0.
unsigned int __cdecl GetFactionFeelingMask(unsigned int fromGroup, unsigned int toGroup)
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(fromGroup, toGroup, feeling);
    return GetFeelingMask(feeling);
}

// FUN_06f35140 (06f35140-06f3518d, cdecl): the vibe is the second argument. The local is unset in retail on a failed lookup; the port starts it
// at 0.
unsigned int __cdecl GetVibeFeelingMask(unsigned int group, int vibeHandle)
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(vibeHandle, group, feeling);
    return GetFeelingMask(feeling);
}

// FUN_06f35190 (06f35190-06f35300, cdecl). The sums are float locals; the shares are
// (1.0f / Total) kept on the x87 stack times each sum, stored as floats.
void __cdecl GetHostileFactionShares(WeightedVector<unsigned int> const* factions,
                                     unsigned int const* group, float* outHostileFrom,
                                     float* outHostileTo)
{
    if (factions->m_Items.empty())
    {
        *outHostileFrom = 0.0f;
        *outHostileTo = 0.0f;
        return;
    }
    float hostileFrom = 0.0f;
    float hostileTo = 0.0f;
    float total = 0.0f;             // the reused argument slot
    for (std::vector<std::pair<unsigned int, float>>::const_iterator it = factions->m_Items.begin();
         it != factions->m_Items.end(); ++it)
    {
        float feeling = 0.0f;
        pub::Reputation::GetReputation(*group, it->first, feeling);
        if ((GetFeelingMask(feeling) & FEELING_HOSTILE) != 0)
            hostileFrom = hostileFrom + it->second;
        float back = 0.0f;
        pub::Reputation::GetReputation(it->first, *group, back);
        if ((GetFeelingMask(back) & FEELING_HOSTILE) != 0)
            hostileTo = hostileTo + it->second;
        total = total + it->second;
    }
    // 1.0f = DAT_06fb5810.
    double const scale = 1.0 / (double)total;
    *outHostileFrom = (float)((double)hostileFrom * scale);
    *outHostileTo = (float)(scale * (double)hostileTo);
}

// FUN_06f35310 (06f35310-06f353f3, cdecl).
void __cdecl GetNpcArchFactions(std::vector<unsigned int> const* npcArchs,
                                std::vector<unsigned int>* out)
{
    std::vector<unsigned int>* const groups = GetFactionGroups();         // FUN_06f50760
    out->clear();
    for (std::vector<unsigned int>::iterator group = groups->begin(); group != groups->end(); ++group)
    {
        CFactionProps* const props = GetFactionProps(&*group);             // FUN_06f50650
        if (props == nullptr)
            continue;
        bool all = true;
        for (std::vector<unsigned int>::const_iterator arch = npcArchs->begin();
             arch != npcArchs->end(); ++arch)
        {
            if (!ContainsID(props->m_NpcShips, *arch))
            {
                all = false;
                break;
            }
        }
        if (all)
            AddUniqueID(out, *group);
    }
}

// FUN_06f36d80 (06f36d80-06f36ecf, cdecl, returns the vector by value; caller 06f3547c):
// the ids of First that are also in Second, each once, in First's order.
static std::vector<unsigned int> IntersectIDs(std::vector<unsigned int> const* first,
                                              std::vector<unsigned int> const* second)
{
    std::vector<unsigned int> result;
    for (std::vector<unsigned int>::const_iterator id = first->begin(); id != first->end(); ++id)
    {
        if (!ContainsID(*second, *id))
            continue;
        AddUniqueID(&result, *id);
    }
    return result;
}

// FUN_06f35400 (06f35400-06f3553c, cdecl). The faction's props and the arch are read
// without a test; the intersection is built and freed for every arch.
void __cdecl GetNpcClassFactions(std::vector<unsigned int> const* classIDs,
                                 std::vector<unsigned int>* out)
{
    std::vector<unsigned int>* const groups = GetFactionGroups();         // FUN_06f50760
    out->clear();
    for (std::vector<unsigned int>::iterator group = groups->begin(); group != groups->end(); ++group)
    {
        CFactionProps* const props = GetFactionProps(&*group);             // FUN_06f50650
        for (std::vector<unsigned int>::iterator id = props->m_NpcShips.begin();
             id != props->m_NpcShips.end(); ++id)
        {
            NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs); // FUN_06f32480
            bool const shared = !IntersectIDs(classIDs, &arch->m_NpcClasses).empty();
            if (shared)
            {
                AddUniqueID(out, *group);
                break;
            }
        }
    }
}

// FUN_06f35540 (06f35540-06f35636, cdecl). The faction's props are read without a test.
void __cdecl GetShipLineFactions(EncounterShip const* ship, std::vector<unsigned int>* out)
{
    std::vector<unsigned int>* const groups = GetFactionGroups();
    out->clear();
    for (std::vector<unsigned int>::iterator group = groups->begin(); group != groups->end(); ++group)
    {
        CFactionProps* const props = GetFactionProps(&*group);
        for (std::vector<unsigned int>::iterator id = props->m_NpcShips.begin();
             id != props->m_NpcShips.end(); ++id)
        {
            NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs); // FUN_06f32480
            if (NpcArchFitsShipLine(ship, arch))                           // FUN_06f35640
            {
                AddUniqueID(out, *group);
                break;
            }
        }
    }
}

// FUN_06f35640 (06f35640-06f35739, cdecl). Arch is read without a test.
bool __cdecl NpcArchFitsShipLine(EncounterShip const* ship, NpcShipArch const* arch)
{
    for (std::vector<unsigned int>::const_iterator classObject = ship->shipClasses.begin();
         classObject != ship->shipClasses.end(); ++classObject)
    {
        std::vector<unsigned int>* const members = FindShipClass(&*classObject);   // FUN_06f58080
        if (members == nullptr)
        {
            // The arch's own npc classes, then the ship's mission properties (DAT_06fd0dc8).
            if (ContainsID(arch->m_NpcClasses, *classObject))
                continue;
            std::map<unsigned int, std::vector<unsigned int>>::const_iterator properties =
                g_RmShipMissionProperties.find(arch->m_ShipArchetype);
            if (properties != g_RmShipMissionProperties.end() &&
                ContainsID(properties->second, *classObject))
                continue;
            return false;
        }
        bool memberFlag = false;
        for (std::vector<unsigned int>::iterator member = members->begin();
             member != members->end(); ++member)
        {
            if (ContainsID(arch->m_NpcClasses, *member))
            {
                memberFlag = true;
                break;
            }
        }
        if (!memberFlag)
            return false;
    }
    return true;
}

// FUN_06f35740 (06f35740-06f357cb, cdecl): the arch is looked up again for every class id;
// a match ends the class loop of that arch only.
bool __cdecl FactionHasNpcClass(unsigned int group, std::vector<unsigned int> const* classIDs)
{
    bool result = false;
    CFactionProps* const props = GetFactionProps(&group);
    if (props == nullptr)
        return result;
    for (std::vector<unsigned int>::iterator id = props->m_NpcShips.begin();
         id != props->m_NpcShips.end(); ++id)
    {
        for (std::vector<unsigned int>::const_iterator classObject = classIDs->begin();
             classObject != classIDs->end(); ++classObject)
        {
            NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs);
            if (arch != nullptr && ContainsID(arch->m_NpcClasses, *classObject))
            {
                result = true;
                break;
            }
        }
    }
    return result;
}

// FUN_06f357d0 (06f357d0-06f35883, cdecl). The faction's props are read without a test.
void __cdecl GetFactionShipLineArchs(unsigned int group, EncounterShip const* ship,
                                     std::list<NpcShipArch*>* out)
{
    out->clear();
    CFactionProps* const props = GetFactionProps(&group);
    for (std::vector<unsigned int>::iterator id = props->m_NpcShips.begin();
         id != props->m_NpcShips.end(); ++id)
    {
        NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs);
        if (NpcArchFitsShipLine(ship, arch))
            out->push_back(arch);
    }
}

// FUN_06f35890 (06f35890-06f35b41, cdecl).
NpcShipArch* __cdecl PickFactionShipLineArch(unsigned int group, EncounterShip const* ship,
                                              int level)
{
    std::list<NpcShipArch*> candidates;
    NpcShipArch* closest = nullptr;
    if (GetFactionProps(&group) != nullptr)
    {
        // Retail looks the props up a second time for the loop.
        candidates.clear();
        CFactionProps* const props = GetFactionProps(&group);
        for (std::vector<unsigned int>::iterator id = props->m_NpcShips.begin();
             id != props->m_NpcShips.end(); ++id)
        {
            NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs);
            if (NpcArchFitsShipLine(ship, arch))
                candidates.push_back(arch);                                // FUN_06ecfc30
        }

        // With a level, drop archs more than one level off it and keep the closest one (only
        // a strictly closer one replaces it).
        std::list<NpcShipArch*>::iterator it = candidates.begin();
        while (it != candidates.end())
        {
            if (level <= 0)
            {
                ++it;
                continue;
            }
            int const archLevel = (*it)->GetLevel();                       // FUN_06f32910
            bool const keep = archLevel >= level - 1 && archLevel <= level + 1;
            if (closest == nullptr || abs(level - archLevel) < abs(level - closest->GetLevel()))
                closest = *it;
            if (keep)
                ++it;
            else
                it = candidates.erase(it);
        }

        // Nothing in range -> the closest one is the only candidate.
        if (closest != nullptr && candidates.empty())
            candidates.push_back(closest);                                 // FUN_06f1e390
    }

    // A random candidate: index 0 for a single one (no rand call), else
    // (rand() * count) / 0x8000.
    int const count = (int)candidates.size();
    if (count == 0)
        return closest;
    int index = 0;
    if (count - 1 != 0)
        index = (rand() * count) / 0x8000;
    std::list<NpcShipArch*>::iterator picked = candidates.begin();
    for (int step = index; step != 0; --step)
        ++picked;
    if (picked == candidates.end())
        return closest;
    return *picked;
}

// ---------------------------------------------------------------------------------------
// Cargo generation (06f35bf0-06f36d30).
// ---------------------------------------------------------------------------------------

// FUN_06f36cf0 (06f36cf0-06f36d09, RET 8).
CargoPick::CargoPick(BaseCommodity const* entry, float const* inWeight)
    : goodID(entry->goodID)
    , count(entry->count)
    , weight(*inWeight)
{
}

namespace
{
    // MSVCRT ftol: truncation to a 64-bit integer, the low dword kept.
    unsigned int FtolLow(double value)
    {
        return (unsigned int)(long long)value;
    }

    // The unsigned count (0 -> 1) as a float.
    float CargoWeightOf(unsigned int count)
    {
        unsigned int const weight = count == 0 ? 1 : count;
        return (float)(double)weight;
    }

    // The intersection GenerateCargo builds twice (inlined): over copies of both lists, for
    // every market entry (outer) each pick of the same good (inner) is appended.
    void MatchCargoPicks(std::vector<BaseCommodity> const& market,
                         std::vector<CargoPick> const& picks, std::vector<CargoPick>* out)
    {
        std::vector<CargoPick> const picksCopy(picks);                    // FUN_06f52f60
        std::vector<BaseCommodity> const marketCopy(market);              // FUN_06f55880
        for (std::vector<BaseCommodity>::const_iterator entry = marketCopy.begin();
             entry != marketCopy.end(); ++entry)
        {
            for (std::vector<CargoPick>::const_iterator pick = picksCopy.begin();
                 pick != picksCopy.end(); ++pick)
            {
                if (entry->goodID == pick->goodID)
                    out->insert(out->end(), *pick);
            }
        }
    }
}

// FUN_06f35bf0 (06f35bf0-06f35da1, cdecl). DAT_06fb95c8 = 0.8 (double). The mass out-param
// of pub::GetGoodProperties is a stack slot the function never reads.
void __cdecl FitCargoToHold(unsigned int shipArchID, std::vector<CargoPick>* cargo)
{
    unsigned int holdSize = 0;
    pub::GetCargoHoldSize(shipArchID, holdSize);
    unsigned int freeSpace = FtolLow((double)holdSize * 0.8);

    // The summed weights (truncated after every float add) and the volume the listed counts
    // already take.
    unsigned int totalWeight = 0;
    for (std::vector<CargoPick>::iterator it = cargo->begin(); it != cargo->end(); ++it)
    {
        totalWeight = FtolLow((double)totalWeight + it->weight);
        if (it->count == 0)
            continue;
        float volume = 0.0f;
        float mass;
        pub::GetGoodProperties(it->goodID, volume, mass);
        unsigned int const used = FtolLow((double)it->count * volume);
        if (used < freeSpace)
            freeSpace -= used;
        else
            freeSpace = 0;
    }

    // Each pick's share of the free space by weight becomes its count.
    std::vector<CargoPick>::iterator it = cargo->begin();
    while (it != cargo->end())
    {
        // A weight not greater than 0 (or unordered) keeps the count; so does a zero total.
        if (it->weight > 0.0f && totalWeight != 0)
        {
            // The free space multiplies as a signed int (FIMUL).
            float const share = (float)((double)it->weight
                                                   / (double)totalWeight
                                                   * (int)freeSpace);
            float volume = 0.0f;
            float mass;
            pub::GetGoodProperties(it->goodID, volume, mass);
            if (volume > 0.0f && volume <= share)
                it->count = FtolLow((double)share / volume);
            else
                it->count = 0;
        }
        if (it->count != 0)
            ++it;
        else
            it = cargo->erase(it);
    }
}

// FUN_06f35db0 (06f35db0-06f36048, cdecl).
void __cdecl FilterCargoPicks(std::vector<unsigned int> const* goods,
                              std::vector<BaseCommodity> const* market,
                              std::vector<CargoPick>* out)
{
    for (std::vector<unsigned int>::const_iterator good = goods->begin(); good != goods->end(); ++good)
    {
        for (std::vector<BaseCommodity>::const_iterator entry = market->begin();
             entry != market->end(); ++entry)
        {
            if (entry->goodID != *good)
                continue;
            float const weight = CargoWeightOf(entry->count);
            CargoPick const pick(&*entry, &weight);                       // FUN_06f36cf0
            out->insert(out->end(), 1, pick);
        }
    }
}

// FUN_06f36c60 (06f36c60-06f36cea). DAT_06fb4448 = 1 / 32768 (float). The total is the x87
// sum kept as a float; the roll is rand() * (1/32768) * total, kept as a float; the first
// pick whose running sum reaches the roll wins.
// Deviation: retail returns end() for an empty list, a zero total or a roll past the last
// sum, and every caller reads the good at the result. Callers always pass a non-empty list
// with weights >= 1, so end() is never reached; the port returns the last pick there instead
// of reading past the buffer.
CargoPick const* __cdecl PickWeightedCargo(std::vector<CargoPick> const* picks)
{
    double sum = 0.0;
    for (std::vector<CargoPick>::const_iterator it = picks->begin(); it != picks->end(); ++it)
        sum += it->weight;
    float const total = (float)sum;
    if (picks->empty() || total == 0.0f)
        return &picks->back();

    float const roll = (float)((double)rand() * 3.0517578125e-05f * total);
    double running = 0.0;
    for (std::vector<CargoPick>::const_iterator it = picks->begin(); it != picks->end(); ++it)
    {
        running += it->weight;
        if (roll <= running)
            return &*it;
    }
    return &picks->back();
}

// FUN_06f36050 (06f36050-06f36c5c, cdecl). The retail loop runs once (the counter is
// incremented first and compared with 1). Several PickWeightedCargo / FilterCargoPicks
// calls are inlined in retail.
void __cdecl GenerateCargo(CSystemInfo* unused, CContentNpcShipParams* params,
                           std::vector<CargoPick>* out)
{
    (void)unused;
    out->clear();                                                          // FUN_06f36d30
    // +0xfc taken as an CGuideDesc without a type check, as retail does: this path only runs
    // for encounter ships.
    CGuideDesc* const desc = static_cast<CGuideDesc*>(params->m_GuideDesc.pointer);  // +0xfc
    unsigned int fromTargetID;                                             // +0x54, unused
    unsigned int toTargetID;                                               // +0x58, unused
    CContentBase* fromBase = nullptr;                                      // +0x5c
    CContentBase* toBase = nullptr;                                        // +0x60
    desc->GetTargets(&fromTargetID, &toTargetID, &fromBase, &toBase);      // FUN_06f062d0

    int attempt = 0;
    do
    {
        ++attempt;
        unsigned int faction = params->m_ReputationHandle->GetAffiliation();  // FUN_06eb6bb0
        CFactionProps* const props = GetFactionProps(&faction);           // FUN_06f50650
        bool picked = false;
        unsigned int good = 0;                                             // -> +0x4c
        unsigned int returnGood = 0;                                       // -> +0x50

        if (fromBase != nullptr)
        {
            // The faction's goods FromBase sells.
            std::vector<BaseCommodity> fromSale;
            fromBase->GetCommoditiesForSale(&fromSale);
            std::vector<CargoPick> fromSalePicks;
            FilterCargoPicks(&props->m_MarketGoods, &fromSale, &fromSalePicks);
            // The goods ToBase asks for (empty without ToBase).
            std::vector<BaseCommodity> toDemand;
            if (toBase != nullptr)
                toBase->GetCommoditiesInDemand(&toDemand);
            // Bought here, wanted there.
            std::vector<CargoPick> trade;
            MatchCargoPicks(toDemand, fromSalePicks, &trade);
            if (!trade.empty())
            {
                picked = true;
                good = PickWeightedCargo(&trade)->goodID;
            }
            else
            {
                // The faction's goods FromBase asks for, wanted at ToBase.
                std::vector<BaseCommodity> fromDemand;
                fromBase->GetCommoditiesInDemand(&fromDemand);
                std::vector<CargoPick> fromDemandPicks;
                FilterCargoPicks(&props->m_MarketGoods, &fromDemand, &fromDemandPicks);
                std::vector<CargoPick> resale;
                MatchCargoPicks(toDemand, fromDemandPicks, &resale);
                if (!resale.empty())
                {
                    picked = true;
                    good = PickWeightedCargo(&resale)->goodID;
                }
                else
                {
                    // What ToBase sells -- the return load.
                    std::vector<BaseCommodity> toSale;
                    std::vector<CargoPick> toSalePicks;
                    bool returnPicked = false;
                    if (toBase != nullptr)
                    {
                        toBase->GetCommoditiesForSale(&toSale);
                        FilterCargoPicks(&props->m_MarketGoods, &toSale, &toSalePicks);
                        if (!toSalePicks.empty())
                        {
                            picked = true;
                            returnGood = PickWeightedCargo(&toSalePicks)->goodID;
                            returnPicked = true;
                        }
                    }
                    // Else anything FromBase sells, else anything it asks for.
                    if (!returnPicked)
                    {
                        if (!fromSalePicks.empty())
                        {
                            picked = true;
                            good = PickWeightedCargo(&fromSalePicks)->goodID;
                        }
                        else if (!fromDemandPicks.empty())
                        {
                            picked = true;
                            good = PickWeightedCargo(&fromDemandPicks)->goodID;
                        }
                    }
                }
            }
        }
        else if (toBase != nullptr)
        {
            // Only a destination -- its goods for sale, else its demand.
            std::vector<BaseCommodity> toSale;
            toBase->GetCommoditiesForSale(&toSale);
            std::vector<CargoPick> toSalePicks;
            FilterCargoPicks(&props->m_MarketGoods, &toSale, &toSalePicks);
            if (!toSalePicks.empty())
            {
                picked = true;
                returnGood = PickWeightedCargo(&toSalePicks)->goodID;
            }
            else
            {
                std::vector<BaseCommodity> toDemand;
                toBase->GetCommoditiesInDemand(&toDemand);
                std::vector<CargoPick> toDemandPicks;
                FilterCargoPicks(&props->m_MarketGoods, &toDemand, &toDemandPicks);
                if (!toDemandPicks.empty())
                {
                    picked = true;
                    good = PickWeightedCargo(&toDemandPicks)->goodID;
                }
            }
        }

        if (!picked)
        {
            // A random good of the faction; none -> nothing is written.
            if (props->m_MarketGoods.empty())
                continue;
            int const count = (int)props->m_MarketGoods.size(); // FUN_06fa3db0
            good = props->m_MarketGoods[(rand() * count) / 0x8000];
        }

        desc->m_TradeGood = good;                                            // +0x4c
        desc->m_ReturnGood = returnGood;                                     // +0x50
        if (good == 0)
            continue;

        // One unit of weight 1.0f, fitted to the hold, then appended to the ship's cargo.
        CargoPick const pick(good, 1, 1.0f);
        out->insert(out->end(), pick);                                     // FUN_06f38170
        FitCargoToHold(params->m_ShipArchID, out);
        for (std::vector<CargoPick>::const_iterator it = out->begin(); it != out->end(); ++it)
        {
            pub::SpaceObj::CargoDesc const entry = {it->goodID, it->count};
            params->m_Cargo.insert(params->m_Cargo.end(), entry);
        }
    } while (attempt < 1);
}
