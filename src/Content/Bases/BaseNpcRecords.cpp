// Parsers and offer tests of the GF_NPC "bribe" / "know" / "rumor" records of
// missions\mbases.ini.
//
// The record types are in BaseDB.h; their loader (FUN_06ea7f60) is in BaseDB.cpp. The unit
// opens with its own 16 static-ID initializers 06ed3d90..06ed3f70 (DAT_06fcf058..DAT_06fcf01c),
// which are ContentStaticIds.h.
//
// Retail: Content.dll, TU22 (06ed3d90-06ed4220).

#include "Core/ContentStaticIds.h"

#include "Bases/BaseDB.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentStageNames.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <cstdint>
#include <cstring>

namespace
{
    // Inlined twice in FUN_06ed4010: the value of the first
    // g_ContentStageNames entry whose name matches (all 43 entries, null names skipped);
    // Default when none does.
    int FindStageValue(char const* name, int defaultValue)
    {
        for (int index = 0; index < 43; ++index)
        {
            if (g_ContentStageNames[index].name != nullptr &&
                _stricmp(name, g_ContentStageNames[index].name) == 0)
            {
                return g_ContentStageNames[index].value;
            }
        }
        return defaultValue;
    }
}

// DAT_06fce350 (read only by FUN_06ed3f90 06ed3f97 and FUN_06ed4100 06ed411d).
float const g_BaseNpcRepThresholds[4] = { 0.0f, 0.2f, 0.4f, 0.6f };

// FUN_06ed41c0 (06ed41c0-06ed4215).
bool BaseNpcBribe::Parse(INIReader* reader)
{
    if (pub::Reputation::GetReputationGroup(m_Group, reader->GetValueString(0)) != 0)
        return false;
    m_Cost = reader->GetValueInt(1);
    if (m_Cost == 0)
        return false;
    m_TextIDs = reader->GetValueInt(2);
    return true;
}

// FUN_06ed4160 (06ed4160-06ed41ae). The GetReputation result is ignored; 0.6 is
// DAT_06fb60ac, and an unordered feeling is not offered.
bool BaseNpcBribe::IsOffered(CContentPlayerStateBase const* player) const
{
    float feeling = 0.0f;
    int reputation = player->GetReputation();
    pub::Reputation::GetReputation(reputation, m_Group, feeling);
    return feeling < 0.6f;
}

// FUN_06ed3f90 (06ed3f90-06ed3fc0). An unordered feeling is not offered.
bool BaseNpcKnow::IsOffered(CContentPlayerState const* player, float feeling) const
{
    if (!(feeling >= g_BaseNpcRepThresholds[m_RepLevel]))
        return false;
    return player->FindRumor((unsigned int)m_InfoIDs) == 0;
}

// FUN_06ed3fd0 (06ed3fd0-06ed400b).
bool BaseNpcKnow::Parse(INIReader* reader)
{
    m_OfferIDs = reader->GetValueInt(0);
    m_InfoIDs = reader->GetValueInt(1);
    m_Price = reader->GetValueInt(2);
    m_RepLevel = (unsigned int)reader->GetValueInt(3);
    return m_RepLevel < 4;
}

// FUN_06ed4010 (06ed4010-06ed40f5).
bool BaseNpcRumor::Parse(INIReader* reader)
{
    // Retail keeps the stage in the stack slot of the Reader argument, never
    // initialised: a name missing from the table leaves the Reader pointer bits, and a
    // missing second name repeats the first result.
    int stage = (int)reinterpret_cast<intptr_t>(reader);
    stage = FindStageValue(reader->GetValueString(0), stage);
    m_FromStage = stage;
    stage = FindStageValue(reader->GetValueString(1), stage);
    m_ToStage = stage;
    m_RepLevel = reader->GetValueInt(2);

    // Retail has no bound on the 8 slots; missions\mbases.ini never gives more than one id.
    unsigned int index = 3;
    while (!reader->IsValueEmpty(index))
    {
        m_IDs[index - 3] = reader->GetValueInt(index);
        ++index;
    }
    return true;
}

// FUN_06ed4100 (06ed4100-06ed415b). Stage bounds are signed; the rumor test is unsigned.
int BaseNpcRumor::GetWeight(CContentPlayerState const* player, float feeling) const
{
    int stage = (int)player->m_MissionNumber;
    if (stage < m_FromStage || stage > m_ToStage)
        return 0;
    if (!(feeling >= g_BaseNpcRepThresholds[m_RepLevel]))
        return 0;
    if (player->FindRumor((unsigned int)m_IDs[0]) >= 1)
        return 0;
    if (m_FromStage > 0 && m_ToStage < 0x2a)
        return 0x40;
    return (m_RepLevel + 1) * 5;
}
