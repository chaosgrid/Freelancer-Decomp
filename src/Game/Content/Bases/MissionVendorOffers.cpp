// The mission offers a bar character or a mission vendor makes from random missions, declared
// in MissionVendorOffers.h.
//
// Retail: Content.dll, TU35 (06f041c0-06f04be0).

#include "MissionVendorOffers.h"

#include "BaseDB.h"              // CContentBase, BaseFaction, BaseNpcMission
#include "BaseSupport.h"         // BaseVisit, BaseVendorOffer
#include "NPCs/Cargo.h"                // GetVibeFeelingMask (FUN_06f35140)
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"       // CSystemInfo::SystemId
#include "Server/Pub.h"                // pub::GF::MissionVendorOffer*, ReportWhyMissionVendorEmpty
#include "Common/WeightedVector.h"     // weighted_vector<unsigned int> (vendor candidates)

#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

// FUN_06f041c0 (06f041c0-06f042c2).
bool __cdecl CreateBarMissionOffer(BaseNpcMission const* mission, CContentPlayerState* player,
                                   unsigned int baseID, unsigned int group,
                                   BarMissionOfferData* out)
{
    out->Type = mission->Type.Data;
    bool const loaderCreated = CreateRandomMissionLoader(mission->Type.Data, &out->Loader);

    // Difficulty 0.0 = DAT_06fb8030.
    RmMissionRequest request;
    request.PlayerID = player->GetPlayerID();
    request.OfferBase = baseID;
    request.OfferGroup = (int)group;
    request.Difficulty = 0.0f;

    // 2 ("no offer") is retried up to five attempts in all; 0, 1 and 3 end the loop.
    int result = 0;
    for (int attempt = 0; attempt < 5; ++attempt)
    {
        request.Difficulty = PickRmMissionDifficulty(player, mission->MinDifficulty,
                                                     mission->MaxDifficulty);
        if (0.0f == request.Difficulty)
            return false;
        result = out->Loader->CreateMission(&request, &out->Mission);
        if (result == RM_CREATE_OK || result == RM_CREATE_NO_ENEMY_GROUP || result == RM_CREATE_NO_OBJECTIVE)
            break;
    }

    if (!loaderCreated)
        return false;
    return result == 0;
}

// Types and helpers local to this file.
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
        std::vector<VendorFaction>& items = factions->Items;

        items.reserve(base->GetFactions().size());

        for (std::vector<BaseFaction>::const_iterator it = base->GetFactions().begin();
             it != base->GetFactions().end(); ++it)
        {
            if (!it->MissionTypes.empty())
                items.insert(items.end(), 1, VendorFaction(it->Group, it->Weight));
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
        std::vector<VendorFaction> const* factions = &factionList->Items;
        int result = MV_EMPTY_REASON_NONE;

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
            RegisterRmDestSystem(state->GetSystemRecord()->GetSystemID());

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
                    faction->MissionTypes.end();
                double typeSum = 0.0;
                for (std::vector<BaseMissionType>::iterator it = faction->MissionTypes.begin();
                     it != faction->MissionTypes.end(); ++it)
                    typeSum += it->Weight;
                if (typeSum != 0.0)
                {
                    float const sumValue = (float)typeSum;
                    float const roll = (float)(
                        (double)rand() * (1.0f / 32768.0f) * sumValue);
                    double running = 0.0;
                    for (std::vector<BaseMissionType>::iterator it =
                             faction->MissionTypes.begin();
                         it != faction->MissionTypes.end(); ++it)
                    {
                        running += it->Weight;
                        if (roll <= running)
                        {
                            pickedType = it;
                            break;
                        }
                    }
                }

                if (pickedType != faction->MissionTypes.end())
                {
                    BarMissionOfferData offer;
                    offer.Type = pickedType->Type.Data;

                    // A failed loader spends the attempt.
                    if (CreateRandomMissionLoader(offer.Type.Data, &offer.Loader))
                    {
                        // Difficulty 0.0 = DAT_06fb8030.
                        RmMissionRequest request;
                        request.PlayerID = state->GetPlayerID();
                        request.OfferBase = base->GetBaseID();
                        request.OfferGroup = (int)picked->first;
                        request.Difficulty = 0.0f;
                        request.Difficulty = PickRmMissionDifficulty(
                            state, pickedType->MinDifficulty, pickedType->MaxDifficulty);

                        bool kept = false;
                        if (0.0f == request.Difficulty)
                        {
                            if (result == MV_EMPTY_REASON_NONE)
                                result = MV_EMPTY_REASON_LEVEL;
                        }
                        else
                        {
                            // Loader slot 3.
                            int const code = offer.Loader->CreateMission(&request, &offer.Mission);
                            bool const created = code == RM_CREATE_OK;
                            if (code == RM_CREATE_NO_OBJECTIVE)
                                result = code;
                            else if (code != RM_CREATE_OK)
                                result = MV_EMPTY_REASON_CREATE_FAILED;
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
                            offer.Loader->ReleaseMission(offer.Mission);
                            offer.Loader->Release();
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
} // namespace

// FUN_06f04ab0 (06f04ab0-06f04b03, thiscall; runs after the three FmtStr default ctors).
void MissionVendorOfferDescription::Init()
{
    BaseID = 0;
    OfferID = 0;
    OfferKind = 0;
    MissionClass = 0;
    Title.Reset();
    Description.Reset();
    Briefing.Reset();
    IconTextureID = 0;
    Filter = 0;
}

// FUN_06f047e0 (06f047e0-06f04a21).
void __cdecl BuildMissionVendorOffers(CContentBase* base, BaseVisit* visit,
                                      CContentPlayerState* state)
{
    // No candidate faction -> that reason and nothing else.
    WeightedVector<unsigned int> factions;
    CollectVendorFactions(base, state, &factions);
    if (factions.Items.empty())
    {
        pub::GF::ReportWhyMissionVendorEmpty(state->GetPlayerID(), MV_EMPTY_REASON_REPUTATION);
        return;
    }

    // The offer count divides signed.
    std::vector<BarMissionOfferData> offers;
    int const range = base->GetVendorOffersMax() - base->GetVendorOffersMin() + 1;
    int const count = RandomIndex(range) + base->GetVendorOffersMin();
    int const reason = GenerateVendorMissions(&offers, state, base, &factions, count);

    // The reason is reported whatever it is.
    factions.Items.clear();
    pub::GF::ReportWhyMissionVendorEmpty(state->GetPlayerID(), (MVEmptyReason)reason);

    for (std::vector<BarMissionOfferData>::iterator offer = offers.begin();
         offer != offers.end(); ++offer)
    {
        // Dtor ~MissionVendorOfferDescription = FUN_06f04b10 (BaseProperties.h).
        MissionVendorOfferDescription desc;
        desc.Init();

        // Loader slot 6 fills the description from the mission.
        offer->Loader->GetOfferDescription(offer->Mission, &desc);
        // OfferKind = 2 (BaseSupport msg 0x2c reads it back as 2 = vendor offer), OfferId = the
        // player's next offer id (FUN_06f48c50).
        desc.OfferKind = pub::Controller::MISSION_OFFER_VENDOR;
        desc.OfferID = state->AllocateVendorOfferID();

        // The loader reference moves into the record; nothing is AddRef'd.
        BaseVendorOffer record;
        record.VendorHandle = pub::GF::MissionVendorOfferCreate(desc);
        record.OfferID = desc.OfferID;
        record.Data = *offer;

        visit->VendorOffers.push_back(record);                              // FUN_06f04b90
    }

    // Retail frees both blocks without element dtors.
}

// FUN_06f04a40 (06f04a40-06f04aad). Neither loop tests the loader for null.
void __cdecl ClearMissionVendorOffers(BaseVisit* visit)
{
    for (std::list<BaseVendorOffer>::iterator it = visit->VendorOffers.begin();
         it != visit->VendorOffers.end(); ++it)
    {
        pub::GF::MissionVendorOfferDestroy(&it->VendorHandle);
        it->Data.Loader->ReleaseMission(it->Data.Mission);                         // +0x14
        it->Data.Loader->Release();                                        // +0x04
    }
    visit->VendorOffers.clear();
}
