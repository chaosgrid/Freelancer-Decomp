// Parsers and offer tests of the GF_NPC "bribe" / "know" / "rumor" records of
// missions\mbases.ini.
//
// The record types are in BaseDB.h; their loader (LoadBaseNpc) is in BaseDB.cpp. The unit
// opens with its own static IDs, which are StaticIDs.h.
//
// Retail: Content.dll.

#include "Core/StaticIDs.h"

#include "BaseDB.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentStageNames.h"
#include "Common/INIReader.h"
#include "Content/Content.h"
#include "Server/Pub.h"

#include <cstdint>
#include <cstring>

// Read only by BaseNpcKnow::IsOffered and BaseNpcRumor::GetWeight.
float const g_BaseNpcRepThresholds[4] = { 0.0f, 0.2f, 0.4f, 0.6f };

// Weight of a rumor whose stage window lies inside the story (starts after the first stage
// and ends before STORY_CHAPTER_COMPLETE).
constexpr int STORY_WINDOW_RUMOR_WEIGHT = 64;

// Retail: 0x06ed41c0
bool BaseNpcBribe::Parse(INIReader* reader)
{
    if (pub::Reputation::GetReputationGroup(Group, reader->GetValueString(0)) != 0)
        return false;
    Cost = reader->GetValueInt(1);
    if (Cost == 0)
        return false;
    TextIDs = reader->GetValueInt(2);
    return true;
}

// The GetReputation result is ignored, and an unordered feeling is not offered.
// Retail: 0x06ed4160
bool BaseNpcBribe::IsOffered(CContentPlayerStateBase const* player) const
{
    float feeling = 0.0f;
    int reputation = player->GetReputation();
    pub::Reputation::GetReputation(reputation, Group, feeling);
    return feeling < 0.6f;
}

// An unordered feeling is not offered.
// Retail: 0x06ed3f90
bool BaseNpcKnow::IsOffered(CContentPlayerState const* player, float feeling) const
{
    if (!(feeling >= g_BaseNpcRepThresholds[RepLevel]))
        return false;
    return player->FindRumor((unsigned int)InfoIDs) == 0;
}

// Retail: 0x06ed3fd0
bool BaseNpcKnow::Parse(INIReader* reader)
{
    OfferIDs = reader->GetValueInt(0);
    InfoIDs = reader->GetValueInt(1);
    Price = reader->GetValueInt(2);
    RepLevel = (unsigned int)reader->GetValueInt(3);
    return RepLevel < 4;
}

// Retail: 0x06ed4010
bool BaseNpcRumor::Parse(INIReader* reader)
{
    // The original reuses the storage of the reader argument for the stage, never
    // initialised: a name missing from the table leaves the reader pointer bits, and a
    // missing second name repeats the first result.
    int stage = (int)reinterpret_cast<intptr_t>(reader);
    stage = FindContentStageValue(reader->GetValueString(0), stage);
    FromStage = stage;
    stage = FindContentStageValue(reader->GetValueString(1), stage);
    ToStage = stage;
    RepLevel = reader->GetValueInt(2);

    // As in the original, no bound on the 8 slots; missions\mbases.ini never gives more
    // than one id.
    unsigned int index = 3;
    while (!reader->IsValueEmpty(index))
    {
        IDs[index - 3] = reader->GetValueInt(index);
        ++index;
    }
    return true;
}

// Stage bounds are signed; the rumor test is unsigned.
// Retail: 0x06ed4100
int BaseNpcRumor::GetWeight(CContentPlayerState const* player, float feeling) const
{
    int stage = (int)player->GetMissionNumber();
    if (stage < FromStage || stage > ToStage)
        return 0;
    if (!(feeling >= g_BaseNpcRepThresholds[RepLevel]))
        return 0;
    if (player->FindRumor((unsigned int)IDs[0]) >= 1)
        return 0;
    if (FromStage > 0 && ToStage < STORY_CHAPTER_COMPLETE)
        return STORY_WINDOW_RUMOR_WEIGHT;
    return (RepLevel + 1) * 5;
}
