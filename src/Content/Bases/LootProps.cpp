// Loot property loaders and lookups, and the bar and vendor mission offer builders declared
// in LootProps.h.
//
// Retail: Content.dll, TU35 (06f03fa0-06f056d0).

#include "Bases/LootProps.h"
#include "Bases/BaseDB.h"
#include "Bases/BaseSupport.h"        // BaseVisit, BaseVendorOffer
#include "NPCs/Cargo.h"              // GetVibeFeelingMask (FUN_06f35140)
#include "Core/ContentPlayerState.h"
#include "Core/ContentStaticIds.h"   // TU35 static IDs 06f03fa0..06f04180
#include "Core/ContentDefaultId.h"   // TU35 06f041a0 (CreateID("default") -> DAT_06fd0590)
#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"         // CSystemInfo::SystemId
#include "common_goods.h"       // MissionVendorOfferDescription
#include "common_ini.h"
#include "server_pub.h"      // pub::GF::MissionVendorOffer*, ReportWhyMissionVendorEmpty
#include "common_text.h"        // FmtStr
#include "common_weighted_vector.h" // weighted_vector<unsigned int> (vendor candidates)

#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

namespace
{
    // DAT_06fd05ec (static init 06f04c20, atexit 06f04c50).
    std::vector<FLootProps> g_LootProps;

    // DAT_06fd05e8 (06f04c70) and DAT_06fd05e4 (06f04c90).
    unsigned int const ID_DEFAULT_COMMODITY = CreateID("default_commodity");
    unsigned int const ID_DEFAULT_EQUIPMENT = CreateID("default_equipment");

    // DAT_06fd05d4 (static init 06f05090, atexit 06f050c0).
    std::vector<PhantomLoot> g_PhantomLoots;

    // Shared body of FUN_06f05000 / FUN_06f05030 / FUN_06f05060: linear scan.
    FLootProps* FindLootPropsByID(unsigned int id)
    {
        for (int index = 0; index < (int)g_LootProps.size(); ++index)
        {
            if (g_LootProps[index].nickname.m_ID == id)
                return &g_LootProps[index];
        }
        return nullptr;
    }
}

// FUN_06f04cb0 (06f04cb0-06f04ff8).
void __cdecl LoadLootProps(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("mLootProps"))
            continue;

        FLootProps record;
        record.nickname.Clear();
        record.dropChance = 0.0f;
        record.minWorth = 0;
        record.worthPerUnit = 0;
        record.bonusCount = 0;
        record.maxCandidates = 0;
        record.maxDrops = 0;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                record.nickname.m_ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("drop_properties"))
            {
                // 0.01f = DAT_06fb8064.
                record.dropChance = reader->GetValueFloat(0) * 0.01f;
                record.minWorth = reader->GetValueInt(1);
                record.worthPerUnit = reader->GetValueInt(2);
                record.bonusCount = reader->GetValueInt(3);
                record.maxCandidates = reader->GetValueInt(4);
                record.maxDrops = reader->GetValueInt(5);
            }
        }

        g_LootProps.push_back(record);
    }
}

// FUN_06f050e0 (06f050e0-06f05436).
void __cdecl LoadPhantomLoot(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("PhantomLoot"))
            continue;

        PhantomLoot record;
        record.nickname.Clear();
        record.toughnessMin = 0;
        record.toughnessMax = 0;
        record.percentChance = 0.0f;
        record.numToDropMin = 0;
        record.numToDropMax = 0;

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
            {
                record.nickname.m_ID = CreateID(reader->GetValueString());
            }
            else if (reader->IsValue("toughness_range"))
            {
                record.toughnessMin = reader->GetValueInt(0);
                record.toughnessMax = reader->GetValueInt(1);
                if (record.toughnessMax == -1)
                    record.toughnessMax = 0x7fffffff;
            }
            else if (reader->IsValue("percent_chance"))
            {
                record.percentChance = reader->GetValueFloat(0) * 0.01f;
            }
            else if (reader->IsValue("num_to_drop"))
            {
                record.numToDropMin = reader->GetValueInt(0);
                record.numToDropMax = reader->GetValueInt(1);
            }
        }

        g_PhantomLoots.push_back(record);
    }
}

// FUN_06f05000 (06f05000-06f05022).
FLootProps* __cdecl FindDefaultCommodityLootProps()
{
    return FindLootPropsByID(ID_DEFAULT_COMMODITY);
}

// FUN_06f05030 (06f05030-06f05052).
FLootProps* __cdecl FindDefaultEquipmentLootProps()
{
    return FindLootPropsByID(ID_DEFAULT_EQUIPMENT);
}

// FUN_06f05060 (06f05060-06f05082).
FLootProps* __cdecl FindLootProps(unsigned int const* nickname)
{
    return FindLootPropsByID(*nickname);
}

// FUN_06f05440 (06f05440-06f05621).
void __cdecl CollectPhantomLoot(int const* toughness, std::vector<PhantomLoot const*>* out)
{
    for (std::vector<PhantomLoot>::const_iterator it = g_PhantomLoots.begin();
         it != g_PhantomLoots.end(); ++it)
    {
        if (it->toughnessMin > *toughness || it->toughnessMax < *toughness)
            continue;
        out->insert(out->end(), 1, &*it);
    }
}

// FUN_06f041c0 (06f041c0-06f042c2).
bool __cdecl CreateBarMissionOffer(BaseNpcMission const* mission, CContentPlayerState* player,
                                   unsigned int baseID, unsigned int group,
                                   BarMissionOfferData* out)
{
    out->type = mission->type.data;
    bool const loaderCreated = CreateRandomMissionLoader(mission->type.data, &out->loader);

    // Difficulty 0.0 = DAT_06fb8030.
    RmMissionRequest request;
    request.playerID = player->m_PlayerID;
    request.offerBase = baseID;
    request.offerGroup = (int)group;
    request.difficulty = 0.0f;

    // 2 ("no offer") is retried up to five attempts in all; 0, 1 and 3 end the loop.
    int result = 0;
    for (int attempt = 0; attempt < 5; ++attempt)
    {
        request.difficulty = PickRmMissionDifficulty(player, mission->minDifficulty,
                                                     mission->maxDifficulty);
        if (0.0f == request.difficulty)
            return false;
        result = out->loader->CreateMission(&request, &out->mission);
        if (result == RM_CREATE_OK || result == RM_CREATE_NO_ENEMY_GROUP || result == RM_CREATE_NO_OBJECTIVE)
            break;
    }

    if (!loaderCreated)
        return false;
    return result == 0;
}

namespace
{
    // {[BaseFaction] faction, its weight}: the 8-byte candidate of FUN_06f042d0 /
    // FUN_06f04450 -- an element of Common's weighted_vector<unsigned int> (the local of
    // FUN_06f047e0 unwinds through the ~weighted_vector import). Retail calls no other
    // weighted_vector member, not even Pick: every use is inline vector code on the pairs.
    typedef std::pair<unsigned int, float> VendorFaction;

    // FUN_06f042d0 (06f042d0-06f04449, cdecl): one candidate per [BaseFaction] of Base that
    // has a mission_type, minus those the player's reputation is hostile to.
    void __cdecl CollectVendorFactions(CContentBase* base, CContentPlayerState* state,
                                       WeightedVector<unsigned int>* factions)
    {
        std::vector<VendorFaction>& items = factions->m_Items;

        items.reserve(base->m_Factions.size());

        for (std::vector<BaseFaction>::iterator it = base->m_Factions.begin();
             it != base->m_Factions.end(); ++it)
        {
            if (!it->missionTypes.empty())
                items.insert(items.end(), 1, VendorFaction(it->group, it->weight));
        }

        // Friendly (1) and neutral (2) keep the candidate; anything else is erased in place.
        std::vector<VendorFaction>::iterator faction = items.begin();
        while (faction != items.end())
        {
            unsigned int const mask = GetVibeFeelingMask(faction->first, state->GetReputation());
            if (mask == FEELING_FRIENDLY || mask == FEELING_NEUTRAL)
                ++faction;
            else
                faction = items.erase(faction);
        }
    }

    // FUN_06f04450 (06f04450-06f047d0, cdecl): up to Count random missions for Factions into
    // Out (the offers own their loader reference). Returns 0 when Out is not empty, else the
    // last failure: 2 no difficulty, 3 no objective zone (CreateMission 3), 4 any other
    // CreateMission failure; 0 also when nothing was tried.
    int __cdecl GenerateVendorMissions(std::vector<BarMissionOfferData>* out,
                                       CContentPlayerState* state, CContentBase* base,
                                       WeightedVector<unsigned int> const* factionList,
                                       int count)
    {
        std::vector<VendorFaction> const* factions = &factionList->m_Items;
        int result = 0;

        // A negative Count reserves 0.
        out->reserve((size_t)(count >= 0 ? count : 0));

        if (!factions->empty())
        {
            // 2 * Count attempts, at least 20 (unsigned compare).
            unsigned int maxAttempts = 0x14;
            if ((unsigned int)(count * 2) >= 0x14)
                maxAttempts = (unsigned int)(count * 2);
            unsigned int attempt = 0;

            // FUN_06f4d5e0 loads the player's system for the missions.
            RegisterRmDestSystem(state->GetSystemRecord()->m_SystemID);

            while (count != 0 && attempt <= maxAttempts)
            {
                // A faction by weight. The sum and the running total are x87 doubles; the
                // roll is (float)(rand() * 1/32768 * (float)sum); a zero sum skips the roll.
                // No roll, or none taken, leaves the pointer at end() and retail reads that
                // slot as a candidate -- the stale copy an erase left there, or the bytes
                // past the block; the port reads the same slot.
                VendorFaction const* picked = factions->data() + factions->size();
                double factionSum = 0.0;
                for (std::vector<VendorFaction>::const_iterator it = factions->begin();
                     it != factions->end(); ++it)
                    factionSum += it->second;
                if (factionSum != 0.0)
                {
                    float const sumValue = (float)factionSum;
                    float const roll = (float)(
                        (double)rand() * (1.0f / 32768.0f) * sumValue);
                    double running = 0.0;
                    for (size_t index = 0; index < factions->size(); ++index)
                    {
                        running += (*factions)[index].second;
                        if (roll <= running)
                        {
                            picked = factions->data() + index;
                            break;
                        }
                    }
                }

                // Then a mission_type by its weight the same way; none -> the attempt is
                // spent. FindFaction's result is not null-tested.
                BaseFaction* faction = base->FindFaction(picked->first);
                std::vector<BaseMissionType>::iterator pickedType =
                    faction->missionTypes.end();
                double typeSum = 0.0;
                for (std::vector<BaseMissionType>::iterator it = faction->missionTypes.begin();
                     it != faction->missionTypes.end(); ++it)
                    typeSum += it->weight;
                if (typeSum != 0.0)
                {
                    float const sumValue = (float)typeSum;
                    float const roll = (float)(
                        (double)rand() * (1.0f / 32768.0f) * sumValue);
                    double running = 0.0;
                    for (std::vector<BaseMissionType>::iterator it =
                             faction->missionTypes.begin();
                         it != faction->missionTypes.end(); ++it)
                    {
                        running += it->weight;
                        if (roll <= running)
                        {
                            pickedType = it;
                            break;
                        }
                    }
                }

                if (pickedType != faction->missionTypes.end())
                {
                    BarMissionOfferData offer;
                    offer.type = pickedType->type.data;

                    // A failed loader spends the attempt.
                    if (CreateRandomMissionLoader(offer.type.data, &offer.loader))
                    {
                        // Difficulty 0.0 = DAT_06fb8030.
                        RmMissionRequest request;
                        request.playerID = state->m_PlayerID;
                        request.offerBase = base->m_BaseID;
                        request.offerGroup = (int)picked->first;
                        request.difficulty = 0.0f;
                        request.difficulty = PickRmMissionDifficulty(
                            state, pickedType->minDifficulty, pickedType->maxDifficulty);

                        bool kept = false;
                        if (0.0f == request.difficulty)
                        {
                            if (result == 0)
                                result = 2;
                        }
                        else
                        {
                            // Loader slot 3.
                            int const code = offer.loader->CreateMission(&request, &offer.mission);
                            bool const created = code == RM_CREATE_OK;
                            if (code == RM_CREATE_NO_OBJECTIVE)
                                result = code;
                            else if (code != RM_CREATE_OK)
                                result = 4;
                            if (created)
                            {
                                // The loader reference moves into Out.
                                out->insert(out->end(), 1, offer);
                                --count;
                                kept = true;
                            }
                        }

                        if (!kept)
                        {
                            offer.loader->ReleaseMission(offer.mission);
                            offer.loader->Release();
                        }
                    }
                }

                ++attempt;
            }

            ReleaseRmDestSystems();                                         // FUN_06f4d650
        }

        if (!out->empty())
            return 0;
        return result;
    }

    // The reset of one FmtStr inlined three times in FUN_06f04ab0: FmtStr::destroy, then all
    // 0x18 bytes zeroed.
    void ResetVendorFmtStr(FmtStr& str)
    {
        str.Destroy();
        str.m_Head = nullptr;
        str.m_MadLibID = 0;
        memset(str.m_ValueIndex, 0, sizeof(str.m_ValueIndex));
    }

    // FUN_06f04ab0 (06f04ab0-06f04b03, thiscall; runs after the three FmtStr default ctors).
    void InitMissionVendorOfferDescription(MissionVendorOfferDescription* desc)
    {
        desc->baseID = 0;
        desc->offerID = 0;
        desc->offerKind = 0;
        desc->missionClass = 0;
        ResetVendorFmtStr(desc->title);
        ResetVendorFmtStr(desc->description);
        ResetVendorFmtStr(desc->briefing);
        desc->iconTextureID = 0;
        desc->filter = 0;
    }
}

// FUN_06f047e0 (06f047e0-06f04a21).
void __cdecl BuildMissionVendorOffers(CContentBase* base, BaseVisit* visit,
                                      CContentPlayerState* state)
{
    // No candidate faction -> reason 1 and nothing else.
    WeightedVector<unsigned int> factions;
    CollectVendorFactions(base, state, &factions);
    if (factions.m_Items.empty())
    {
        pub::GF::ReportWhyMissionVendorEmpty(state->m_PlayerID, (MVEmptyReason)1);
        return;
    }

    // The offer count divides signed.
    std::vector<BarMissionOfferData> offers;
    int const range = base->m_VendorOffersMax - base->m_VendorOffersMin + 1;
    int const count = rand() * range / 32768 + base->m_VendorOffersMin;
    int const reason = GenerateVendorMissions(&offers, state, base, &factions, count);

    // The reason is reported whatever it is.
    factions.m_Items.clear();
    pub::GF::ReportWhyMissionVendorEmpty(state->m_PlayerID, (MVEmptyReason)reason);

    for (std::vector<BarMissionOfferData>::iterator offer = offers.begin();
         offer != offers.end(); ++offer)
    {
        // Dtor ~MissionVendorOfferDescription = FUN_06f04b10 (common_goods.h).
        MissionVendorOfferDescription desc;
        InitMissionVendorOfferDescription(&desc);

        // Loader slot 6 fills the description from the mission.
        offer->loader->GetOfferDescription(offer->mission, &desc);
        // OfferKind = 2 (BaseSupport msg 0x2c reads it back as 2 = vendor offer), OfferId = the
        // player's next offer id (FUN_06f48c50).
        desc.offerKind = pub::Controller::MISSION_OFFER_VENDOR;
        desc.offerID = state->AllocateVendorOfferID();

        // The loader reference moves into the record; nothing is AddRef'd.
        BaseVendorOffer record;
        record.vendorHandle = pub::GF::MissionVendorOfferCreate(desc);
        record.offerID = desc.offerID;
        record.data = *offer;

        visit->vendorOffers.push_back(record);                              // FUN_06f04b90
    }

    // Retail frees both blocks without element dtors.
}

// FUN_06f04a40 (06f04a40-06f04aad). Neither loop tests the loader for null.
void __cdecl ClearMissionVendorOffers(BaseVisit* visit)
{
    for (std::list<BaseVendorOffer>::iterator it = visit->vendorOffers.begin();
         it != visit->vendorOffers.end(); ++it)
    {
        pub::GF::MissionVendorOfferDestroy(&it->vendorHandle);
        it->data.loader->ReleaseMission(it->data.mission);                         // +0x14
        it->data.loader->Release();                                        // +0x04
    }
    visit->vendorOffers.clear();
}
