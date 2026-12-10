// Implementation of the faction, NPC ship arch and cargo helpers declared in Cargo.h.
//
// Retail: Content.dll.

#include "Cargo.h"

#include "Bases/BaseDB.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "Encounters/EncounterParameters.h"
#include "FactionProps.h"
#include "Guides/Guides.h"
#include "ContentNpcShip.h"
#include "NpcArchetypes.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"

#include <cstdlib>

// Helpers local to this file.
namespace
{
    // The thresholds shared by GetFactionFeelingMask, GetVibeFeelingMask and
    // GetHostileFactionShares: 0.2f and -0.2f; both are ordered compares, so NaN is hostile.
    unsigned int GetFeelingMask(float feeling)
    {
        if (feeling >= 0.2f)
            return FEELING_FRIENDLY;
        if (feeling > -0.2f)
            return FEELING_NEUTRAL;
        return FEELING_HOSTILE;
    }
} // namespace

// The original leaves the local unset on a failed lookup; here it starts at 0.
// Retail: 0x06f350f0
unsigned int __cdecl GetFactionFeelingMask(unsigned int fromGroup, unsigned int toGroup)
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(fromGroup, toGroup, feeling);
    return GetFeelingMask(feeling);
}

// The vibe is the second argument. The original leaves the local unset on a failed lookup;
// here it starts at 0.
// Retail: 0x06f35140
unsigned int __cdecl GetVibeFeelingMask(unsigned int group, int vibeHandle)
{
    float feeling = 0.0f;
    pub::Reputation::GetReputation(vibeHandle, group, feeling);
    return GetFeelingMask(feeling);
}

// The sums are float locals; the shares are (1.0f / total) kept at x87 precision times each
// sum, stored as floats.
// Retail: 0x06f35190
void __cdecl GetHostileFactionShares(WeightedVector<unsigned int> const* factions,
                                     unsigned int const* group, float* outHostileFrom,
                                     float* outHostileTo)
{
    if (factions->Items.empty())
    {
        *outHostileFrom = 0.0f;
        *outHostileTo = 0.0f;
        return;
    }
    float hostileFrom = 0.0f;
    float hostileTo = 0.0f;
    float total = 0.0f;
    for (std::vector<std::pair<unsigned int, float>>::const_iterator it = factions->Items.begin();
         it != factions->Items.end(); ++it)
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
    double const scale = 1.0 / (double)total;
    *outHostileFrom = (float)((double)hostileFrom * scale);
    *outHostileTo = (float)(scale * (double)hostileTo);
}

// Retail: 0x06f35310
void __cdecl GetNpcArchFactions(std::vector<unsigned int> const* npcArchs,
                                std::vector<unsigned int>* out)
{
    std::vector<unsigned int>* const groups = GetFactionGroups();
    out->clear();
    for (std::vector<unsigned int>::iterator group = groups->begin(); group != groups->end(); ++group)
    {
        CFactionProps* const props = GetFactionProps(&*group);
        if (props == nullptr)
            continue;
        bool all = true;
        for (std::vector<unsigned int>::const_iterator arch = npcArchs->begin();
             arch != npcArchs->end(); ++arch)
        {
            if (!Contains(props->NpcShips, *arch))
            {
                all = false;
                break;
            }
        }
        if (all)
            AppendUnique(out, *group);
    }
}

// The faction's props and the arch are read without a test; the intersection is built and
// freed for every arch.
// Retail: 0x06f35400
void __cdecl GetNpcClassFactions(std::vector<unsigned int> const* classIDs,
                                 std::vector<unsigned int>* out)
{
    std::vector<unsigned int>* const groups = GetFactionGroups();
    out->clear();
    for (std::vector<unsigned int>::iterator group = groups->begin(); group != groups->end(); ++group)
    {
        CFactionProps* const props = GetFactionProps(&*group);
        for (std::vector<unsigned int>::const_iterator id = props->NpcShips.begin();
             id != props->NpcShips.end(); ++id)
        {
            NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs);
            bool const shared = !IntersectIDs(*classIDs, arch->NpcClasses).empty();
            if (shared)
            {
                AppendUnique(out, *group);
                break;
            }
        }
    }
}

// The faction's props are read without a test.
// Retail: 0x06f35540
void __cdecl GetShipLineFactions(EncounterShip const* ship, std::vector<unsigned int>* out)
{
    std::vector<unsigned int>* const groups = GetFactionGroups();
    out->clear();
    for (std::vector<unsigned int>::iterator group = groups->begin(); group != groups->end(); ++group)
    {
        CFactionProps* const props = GetFactionProps(&*group);
        for (std::vector<unsigned int>::const_iterator id = props->NpcShips.begin();
             id != props->NpcShips.end(); ++id)
        {
            NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs);
            if (NpcArchFitsShipLine(ship, arch))
            {
                AppendUnique(out, *group);
                break;
            }
        }
    }
}

// arch is read without a test.
// Retail: 0x06f35640
bool __cdecl NpcArchFitsShipLine(EncounterShip const* ship, NpcShipArch const* arch)
{
    for (std::vector<unsigned int>::const_iterator classObject = ship->ShipClasses.begin();
         classObject != ship->ShipClasses.end(); ++classObject)
    {
        std::vector<unsigned int>* const members = FindShipClass(&*classObject);
        if (members == nullptr)
        {
            // The arch's own npc classes, then the ship's mission properties.
            if (Contains(arch->NpcClasses, *classObject))
                continue;
            std::map<unsigned int, std::vector<unsigned int>>::const_iterator properties =
                g_RmShipMissionProperties.find(arch->ShipArchetype);
            if (properties != g_RmShipMissionProperties.end() &&
                Contains(properties->second, *classObject))
                continue;
            return false;
        }
        bool memberFlag = false;
        for (std::vector<unsigned int>::iterator member = members->begin();
             member != members->end(); ++member)
        {
            if (Contains(arch->NpcClasses, *member))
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

// The arch is looked up again for every class id; a match ends the class loop of that arch
// only.
// Retail: 0x06f35740
bool __cdecl FactionHasNpcClass(unsigned int group, std::vector<unsigned int> const* classIDs)
{
    bool result = false;
    CFactionProps* const props = GetFactionProps(&group);
    if (props == nullptr)
        return result;
    for (std::vector<unsigned int>::const_iterator id = props->NpcShips.begin();
         id != props->NpcShips.end(); ++id)
    {
        for (std::vector<unsigned int>::const_iterator classObject = classIDs->begin();
             classObject != classIDs->end(); ++classObject)
        {
            NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs);
            if (arch != nullptr && Contains(arch->NpcClasses, *classObject))
            {
                result = true;
                break;
            }
        }
    }
    return result;
}

// The faction's props are read without a test.
// Retail: 0x06f357d0
void __cdecl GetFactionShipLineArchs(unsigned int group, EncounterShip const* ship,
                                     std::list<NpcShipArch*>* out)
{
    out->clear();
    CFactionProps* const props = GetFactionProps(&group);
    for (std::vector<unsigned int>::const_iterator id = props->NpcShips.begin();
         id != props->NpcShips.end(); ++id)
    {
        NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs);
        if (NpcArchFitsShipLine(ship, arch))
            out->push_back(arch);
    }
}

// Retail: 0x06f35890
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
        for (std::vector<unsigned int>::const_iterator id = props->NpcShips.begin();
             id != props->NpcShips.end(); ++id)
        {
            NpcShipArch* const arch = FindNpcShipArch(&*id, &g_NpcShipArchs);
            if (NpcArchFitsShipLine(ship, arch))
                candidates.push_back(arch);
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
            int const archLevel = (*it)->GetLevel();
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
            candidates.push_back(closest);
    }

    // A random candidate: index 0 for a single one (no rand call), else
    // (rand() * count) / 0x8000.
    int const count = (int)candidates.size();
    if (count == 0)
        return closest;
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    std::list<NpcShipArch*>::iterator picked = candidates.begin();
    for (int step = index; step != 0; --step)
        ++picked;
    if (picked == candidates.end())
        return closest;
    return *picked;
}

// ---------------------------------------------------------------------------------------
// Cargo generation.
// ---------------------------------------------------------------------------------------

// Retail: 0x06f36cf0
CargoPick::CargoPick(BaseCommodity const* entry, float const* inWeight)
    : GoodID(entry->GoodID)
    , Count(entry->Count)
    , Weight(*inWeight)
{
}

// Helpers local to this file.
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

    // The intersection GenerateCargo builds twice: over copies of both lists, for
    // every market entry (outer) each pick of the same good (inner) is appended.
    void MatchCargoPicks(std::vector<BaseCommodity> const& market,
                         std::vector<CargoPick> const& picks, std::vector<CargoPick>* out)
    {
        std::vector<CargoPick> const picksCopy(picks);
        std::vector<BaseCommodity> const marketCopy(market);
        for (std::vector<BaseCommodity>::const_iterator entry = marketCopy.begin();
             entry != marketCopy.end(); ++entry)
        {
            for (std::vector<CargoPick>::const_iterator pick = picksCopy.begin();
                 pick != picksCopy.end(); ++pick)
            {
                if (entry->GoodID == pick->GoodID)
                    out->insert(out->end(), *pick);
            }
        }
    }
} // namespace

// The hold size is scaled by 0.8 in double. The mass out-param of pub::GetGoodProperties is
// never read.
// Retail: 0x06f35bf0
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
        totalWeight = FtolLow((double)totalWeight + it->Weight);
        if (it->Count == 0)
            continue;
        float volume = 0.0f;
        float mass;
        pub::GetGoodProperties(it->GoodID, volume, mass);
        unsigned int const used = FtolLow((double)it->Count * volume);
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
        if (it->Weight > 0.0f && totalWeight != 0)
        {
            // The free space multiplies as a signed int.
            float const share = (float)((double)it->Weight
                                                   / (double)totalWeight
                                                   * (int)freeSpace);
            float volume = 0.0f;
            float mass;
            pub::GetGoodProperties(it->GoodID, volume, mass);
            if (volume > 0.0f && volume <= share)
                it->Count = FtolLow((double)share / volume);
            else
                it->Count = 0;
        }
        if (it->Count != 0)
            ++it;
        else
            it = cargo->erase(it);
    }
}

// Retail: 0x06f35db0
void __cdecl FilterCargoPicks(std::vector<unsigned int> const* goods,
                              std::vector<BaseCommodity> const* market,
                              std::vector<CargoPick>* out)
{
    for (std::vector<unsigned int>::const_iterator good = goods->begin(); good != goods->end(); ++good)
    {
        for (std::vector<BaseCommodity>::const_iterator entry = market->begin();
             entry != market->end(); ++entry)
        {
            if (entry->GoodID != *good)
                continue;
            float const weight = CargoWeightOf(entry->Count);
            CargoPick const pick(&*entry, &weight);
            out->insert(out->end(), 1, pick);
        }
    }
}

// The total is the x87 sum kept as a float; the roll is rand() * (1/32768 as a float) *
// total, kept as a float; the first pick whose running sum reaches the roll wins.
// The original returns end() for an empty list, a zero total or a roll past the last sum, and
// every caller reads the good at the result. Callers always pass a non-empty list with
// weights >= 1, so end() is never reached; here the last pick is returned instead of reading
// past the buffer.
// Retail: 0x06f36c60
CargoPick const* __cdecl PickWeightedCargo(std::vector<CargoPick> const* picks)
{
    double sum = 0.0;
    for (std::vector<CargoPick>::const_iterator it = picks->begin(); it != picks->end(); ++it)
        sum += it->Weight;
    float const total = (float)sum;
    if (picks->empty() || total == 0.0f)
        return &picks->back();

    float const roll = (float)((double)rand() * 3.0517578125e-05f * total);
    double running = 0.0;
    for (std::vector<CargoPick>::const_iterator it = picks->begin(); it != picks->end(); ++it)
    {
        running += it->Weight;
        if (roll <= running)
            return &*it;
    }
    return &picks->back();
}

// The loop runs once, as in the original (the counter is incremented first and compared
// with 1).
// Retail: 0x06f36050
void __cdecl GenerateCargo(CSystemInfo* unused, CContentNpcShipParams* params,
                           std::vector<CargoPick>* out)
{
    (void)unused;
    out->clear();
    // params->GuideDesc taken as a CGuideDesc without a type check, as in the original: this
    // path only runs for encounter ships.
    CGuideDesc* const desc = static_cast<CGuideDesc*>(params->GuideDesc.Pointer);
    unsigned int fromTargetID;                                             // unused
    unsigned int toTargetID;                                               // unused
    CContentBase* fromBase = nullptr;
    CContentBase* toBase = nullptr;
    desc->GetTargets(&fromTargetID, &toTargetID, &fromBase, &toBase);

    int attempt = 0;
    do
    {
        ++attempt;
        unsigned int faction = params->ReputationHandle->GetAffiliation();
        CFactionProps* const props = GetFactionProps(&faction);
        bool picked = false;
        unsigned int good = 0;
        unsigned int returnGood = 0;

        if (fromBase != nullptr)
        {
            // The faction's goods fromBase sells.
            std::vector<BaseCommodity> fromSale;
            fromBase->GetCommoditiesForSale(&fromSale);
            std::vector<CargoPick> fromSalePicks;
            FilterCargoPicks(&props->MarketGoods, &fromSale, &fromSalePicks);
            // The goods toBase asks for (empty without toBase).
            std::vector<BaseCommodity> toDemand;
            if (toBase != nullptr)
                toBase->GetCommoditiesInDemand(&toDemand);
            // Bought here, wanted there.
            std::vector<CargoPick> trade;
            MatchCargoPicks(toDemand, fromSalePicks, &trade);
            if (!trade.empty())
            {
                picked = true;
                good = PickWeightedCargo(&trade)->GoodID;
            }
            else
            {
                // The faction's goods fromBase asks for, wanted at toBase.
                std::vector<BaseCommodity> fromDemand;
                fromBase->GetCommoditiesInDemand(&fromDemand);
                std::vector<CargoPick> fromDemandPicks;
                FilterCargoPicks(&props->MarketGoods, &fromDemand, &fromDemandPicks);
                std::vector<CargoPick> resale;
                MatchCargoPicks(toDemand, fromDemandPicks, &resale);
                if (!resale.empty())
                {
                    picked = true;
                    good = PickWeightedCargo(&resale)->GoodID;
                }
                else
                {
                    // What toBase sells -- the return load.
                    std::vector<BaseCommodity> toSale;
                    std::vector<CargoPick> toSalePicks;
                    bool returnPicked = false;
                    if (toBase != nullptr)
                    {
                        toBase->GetCommoditiesForSale(&toSale);
                        FilterCargoPicks(&props->MarketGoods, &toSale, &toSalePicks);
                        if (!toSalePicks.empty())
                        {
                            picked = true;
                            returnGood = PickWeightedCargo(&toSalePicks)->GoodID;
                            returnPicked = true;
                        }
                    }
                    // Else anything fromBase sells, else anything it asks for.
                    if (!returnPicked)
                    {
                        if (!fromSalePicks.empty())
                        {
                            picked = true;
                            good = PickWeightedCargo(&fromSalePicks)->GoodID;
                        }
                        else if (!fromDemandPicks.empty())
                        {
                            picked = true;
                            good = PickWeightedCargo(&fromDemandPicks)->GoodID;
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
            FilterCargoPicks(&props->MarketGoods, &toSale, &toSalePicks);
            if (!toSalePicks.empty())
            {
                picked = true;
                returnGood = PickWeightedCargo(&toSalePicks)->GoodID;
            }
            else
            {
                std::vector<BaseCommodity> toDemand;
                toBase->GetCommoditiesInDemand(&toDemand);
                std::vector<CargoPick> toDemandPicks;
                FilterCargoPicks(&props->MarketGoods, &toDemand, &toDemandPicks);
                if (!toDemandPicks.empty())
                {
                    picked = true;
                    good = PickWeightedCargo(&toDemandPicks)->GoodID;
                }
            }
        }

        if (!picked)
        {
            // A random good of the faction; none -> nothing is written.
            if (props->MarketGoods.empty())
                continue;
            int const count = (int)props->MarketGoods.size();
            good = props->MarketGoods[RandomIndex(count)];
        }

        desc->TradeGood = good;
        desc->ReturnGood = returnGood;
        if (good == 0)
            continue;

        // One unit of weight 1.0f, fitted to the hold, then appended to the ship's cargo.
        CargoPick const pick(good, 1, 1.0f);
        out->insert(out->end(), pick);
        FitCargoToHold(params->ShipArchID, out);
        for (std::vector<CargoPick>::const_iterator it = out->begin(); it != out->end(); ++it)
        {
            pub::SpaceObj::CargoDesc const entry = {it->GoodID, it->Count};
            params->Cargo.insert(params->Cargo.end(), entry);
        }
    } while (attempt < 1);
}
