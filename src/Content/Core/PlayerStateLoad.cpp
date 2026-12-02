// Per-player content state, load half: [mPlayer] loading, the toughness scale and rank
// recalculation, and the mission number.
//
// The rest of the player state (construction, save, access checks) is in m_PlayerState.cpp.
// The class is declared in ContentPlayerState.h.
//
// Retail: Content.dll, TU46 (06f46940-06f4a780).

#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "common_id.h"
#include "common_ini.h"
#include "server_pub.h"
#include "server_controller.h"
#include "common_misc.h" // SinglePlayer
#include "common_text.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <vector>

// TU46 player-state loading, stats and rank (the rest of TU46 is m_PlayerState.cpp).

namespace
{
    // One ptough_graph_pt element of DAT_06fd0bd0 (8 bytes): +0 experience (worth), +4 rank.
    struct PlayerToughPt
    {
        int experience;
        int toughness;
    };

    // Retail DAT_06fd0bd0 vector<{exp, rank}> — filled by FUN_06f49c50, read by FUN_06f49440.
    std::vector<PlayerToughPt> g_PlayerToughnessScale;
}

namespace
{
    void AddVisitedUnique(std::vector<unsigned int>& visited, unsigned int id)
    {
        for (int index = 0; index < (int)visited.size(); ++index)
        {
            if (visited[index] == id)
                return;
        }
        visited.push_back(id);
    }

    // Parms of message 0x100b, broadcast (controller 0) after a saved random mission is
    // re-created (FUN_06f483d0).
    struct RandomMissionAttachMessage
    {
        unsigned int missionControllerID;
        unsigned int playerID;
    };
}

namespace
{
    // Content.dll FUN_06f49780, called by FUN_06f483d0 for unhandled [mPlayer] keys.
    void LoadContentPlayerStatsValue(ContentPlayerStats& stats, INIReader* reader)
    {
        if (reader->IsValue("ship_type_killed"))
        {
            int count = reader->GetValueInt(1);
            unsigned int shipType = (unsigned int)reader->GetValueInt(0);
            stats.m_ShipTypesKilled.emplace(shipType, count);
            return;
        }
        if (reader->IsValue("rm_completed"))
        {
            int count = reader->GetValueInt(1);
            unsigned char missionType = (unsigned char)reader->GetValueInt(0);
            stats.m_RandomMissionsCompleted.emplace(missionType, count);
            return;
        }
        if (reader->IsValue("rm_aborted"))
        {
            int count = reader->GetValueInt(1);
            unsigned char missionType = (unsigned char)reader->GetValueInt(0);
            stats.m_RandomMissionsAborted.emplace(missionType, count);
            return;
        }
        if (reader->IsValue("rm_failed"))
        {
            int count = reader->GetValueInt(1);
            unsigned char missionType = (unsigned char)reader->GetValueInt(0);
            stats.m_RandomMissionsFailed.emplace(missionType, count);
            return;
        }
        if (reader->IsValue("total_cash_earned"))
        {
            stats.m_TotalCashEarned = reader->GetValueFloat(0);
            return;
        }
        if (reader->IsValue("total_time_played"))
        {
            stats.m_TotalTimePlayed = reader->GetValueFloat(0);
            return;
        }
        if (reader->IsValue("sys_visited"))
        {
            AddVisitedUnique(stats.m_SystemsVisited,
                             (unsigned int)reader->GetValueInt(0));
            return;
        }
        if (reader->IsValue("base_visited"))
        {
            AddVisitedUnique(stats.m_BasesVisited,
                             (unsigned int)reader->GetValueInt(0));
            return;
        }
        if (reader->IsValue("holes_visited"))
        {
            AddVisitedUnique(stats.m_HolesVisited,
                             (unsigned int)reader->GetValueInt(0));
        }
    }
}

void LoadPlayerToughnessScale(INIReader* reader)
{
    // FUN_06f49c50 (06f49c50-06f49f8c).
    int maxExperience = 0;
    if (reader->ReadHeader())
    {
        for (;;)
        {
            if (reader->IsHeader("PlayerToughnessScale"))
            {
                // Retail reallocates the VC6 vector to 0x29 slots when capacity is
                // below that; std::vector::reserve is the same capacity contract.
                if (g_PlayerToughnessScale.capacity() < 0x29)
                    g_PlayerToughnessScale.reserve(0x29u);

                while (reader->ReadValue())
                {
                    if (!reader->IsValue("ptough_graph_pt"))
                        continue;

                    int experience = reader->GetValueInt(0);
                    int toughness = reader->GetValueInt(1);
                    if ((unsigned int)experience <
                        (unsigned int)maxExperience)
                        experience = maxExperience;
                    maxExperience = experience;

                    if (toughness > 0x28)
                        toughness = 0x28;
                    else if (toughness < 1)
                        toughness = 1;

                    PlayerToughPt point;
                    point.experience = experience;
                    point.toughness = toughness;
                    g_PlayerToughnessScale.push_back(point);
                }
                break;
            }

            if (!reader->ReadHeader())
                break;
        }
    }

    // Retail skips the extrapolation fill when SinglePlayer() is true.
    if (SinglePlayer())
        return;

    while (maxExperience < 999999999)
    {
        maxExperience = maxExperience + (maxExperience / 8);

        PlayerToughPt point;
        point.experience = maxExperience;
        point.toughness = (int)g_PlayerToughnessScale.size();
        g_PlayerToughnessScale.push_back(point);
    }
}

void CContentPlayerState::RecalculateRank()
{
    // FUN_06f49440 (06f49440-06f495e4).
    int cash = 0;
    float assetValue = 0.0f;
    pub::Player::InspectCash(m_PlayerID, cash);
    pub::Player::GetAssetValue(m_PlayerID, assetValue);
    unsigned int worth = (unsigned int)(
        (int)((double)cash + (double)assetValue));

    float nextThreshold = 0.0f;
    unsigned int tableRank = 0;

    PlayerToughPt const* begin =
        g_PlayerToughnessScale.empty() ? nullptr : &g_PlayerToughnessScale[0];
    PlayerToughPt const* end = begin + g_PlayerToughnessScale.size();
    PlayerToughPt const* lastAtOrBelow = begin;
    PlayerToughPt const* cursor = begin;

    if (begin != end)
    {
        while (cursor != end)
        {
            if ((unsigned int)cursor->experience > worth)
            {
                nextThreshold =
                    (float)(unsigned int)cursor->experience;
                break;
            }
            lastAtOrBelow = cursor;
            ++cursor;
        }

        if (lastAtOrBelow != cursor)
            tableRank = (unsigned int)lastAtOrBelow->toughness;
        else
            tableRank = 0;
    }

    int reputationID = m_Reputation;
    pub::Reputation::SetRank(reputationID, (float)tableRank);

    if (m_MissionNumber != STORY_CHAPTER_COMPLETE)
        return;

    int playerRank = 0;
    pub::Player::GetRank(m_PlayerID, playerRank);
    unsigned int playerRankU = (unsigned int)playerRank;

    int moneyNeeded = 0x7fffffff;
    if (tableRank < playerRankU)
    {
        unsigned int wantedRank = playerRankU + 1;
        PlayerToughPt const* found = nullptr;
        for (PlayerToughPt const* entry = begin; entry != end; ++entry)
        {
            if ((unsigned int)entry->toughness == wantedRank)
            {
                found = entry;
                break;
            }
        }
        if (found != nullptr)
        {
            nextThreshold =
                (float)(unsigned int)found->experience;
            if (nextThreshold != 0.0f)
            {
                // The difference stays on the x87 stack (double, not float).
                double remainder = (double)nextThreshold - (double)worth;
                if (remainder < 1.0)
                    remainder = 1.0;
                moneyNeeded = (int)remainder;
            }
        }
    }
    else if (nextThreshold != 0.0f)
    {
        double remainder = (double)nextThreshold - (double)worth;
        if (remainder < 1.0)
            remainder = 1.0;
        moneyNeeded = (int)remainder;
    }

    pub::Player::SetMoneyNeededToNextRank(m_PlayerID, moneyNeeded);
    if (tableRank > playerRankU)
        pub::Player::SetRank(m_PlayerID, (int)tableRank);
}

void CContentPlayerState::Load(INIReader* reader)
{
    // Content.dll FUN_06f483d0: both collections are empty after construction,
    // and the retail loader erases their full old ranges before scanning.
    m_Vnpcs.clear();
    m_Rumors.clear();

    INIReader::State savedState;
    reader->GetState(savedState);
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("mPlayer"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("locked_gate"))
                {
                    RegisterContentGateLock(m_PlayerID,
                                            (unsigned int)reader->GetValueInt(0));
                }
                else if (reader->IsValue("vnpc"))
                {
                    VnpcRecord record;
                    record.npcID = (unsigned int)reader->GetValueInt(1);
                    record.missionState = (unsigned int)reader->GetValueInt(3);
                    record.talkCount = (unsigned int)reader->GetValueInt(2);
                    record.baseID = (unsigned int)reader->GetValueInt(0);
                    m_Vnpcs.push_back(record);
                }
                else if (reader->IsValue("can_dock"))
                {
                    m_CanDock = reader->GetValueBool(0) ? 1 : 0;
                }
                else if (reader->IsValue("dock_exception"))
                {
                    m_DockExceptions.push_back(
                        (unsigned int)reader->GetValueInt(0));
                }
                else if (reader->IsValue("can_tl"))
                {
                    m_CanTradelane = reader->GetValueBool(0) ? 1 : 0;
                }
                else if (reader->IsValue("tlr_exception"))
                {
                    TlrException record = {};
                    record.firstRingID = (unsigned int)reader->GetValueInt(0);
                    record.secondRingID = (unsigned int)reader->GetValueInt(1);
                    m_TradelaneExceptions.push_back(record);
                }
                else if (reader->IsValue("rumor"))
                {
                    RumorRecord record;
                    record.count = (unsigned int)reader->GetValueInt(1);
                    record.rumorID = (unsigned int)reader->GetValueInt(0);
                    m_Rumors.push_back(record);
                }
                else
                {
                    LoadContentPlayerStatsValue(m_Stats, reader);
                }
            }
        }
        else if (reader->IsHeader("RandomMission"))
        {
            // The type string is copied, then ignored by FUN_06f4d220.
            while (reader->ReadValue())
            {
                if (!reader->IsValue("type"))
                    continue;

                char missionType[0x3c];
                std::strncpy(missionType, reader->GetValueString(0), sizeof(missionType));

                // FUN_06f4d220 always produces a loader; retail calls through it
                // without a null check.
                CRandomMissionLoader* loader = nullptr;
                CreateRandomMissionLoader(missionType, &loader);

                CRandomMissionData* mission = nullptr;
                if (loader->Load(reader, &mission, m_PlayerID))
                {
                    unsigned int controllerID = pub::Controller::Create(
                        "content.dll", missionType, mission, pub::Controller::ABOVE_NORMAL);
                    m_LiveMissionID = controllerID;

                    RandomMissionAttachMessage attachMessage;
                    attachMessage.missionControllerID = controllerID;
                    attachMessage.playerID = m_PlayerID;
                    unsigned int broadcastFlid = 0;
                    pub::Controller::_SendMessage(broadcastFlid,
                                                  pub::Controller::Message::PLAYER_MISSION_CHANGED,
                                                  &attachMessage);
                    pub::Player::SetMsnID(m_PlayerID, controllerID, m_PlayerID, false,
                                         0);
                }

                loader->Release();
            }
        }
    }

    RecalculateRank();                                       // FUN_06f49440
    reader->SetState(savedState);
}

void CContentPlayerState::SetMissionNumber(unsigned int missionNumber, unsigned int advanceRank)
{
    if ((advanceRank & 0xff) != 0)
    {
        switch (missionNumber)
        {
        case 3:
        case 5:
        case 7:
        case 9:
        case 10:
        case 12:
        case 13:
        case 15:
        case 16:
        case 18:
        case 19:
        case 22:
        case 24:
        case 25:
        case 27:
        case 28:
        case 31:
        case STORY_CHAPTER_COMPLETE:
        {
            int rank;
            pub::Player::GetRank(m_PlayerID, rank);
            pub::Player::SetRank(m_PlayerID, rank + 1);
            break;
        }
        default:
            break;
        }
    }

    this->m_MissionNumber = missionNumber;
}
