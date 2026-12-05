// The "Story" controller: the per-player campaign controller that creates the story mission
// controller of the current chapter, advances the campaign and saves and loads its progress.
//
// Retail object is 0x3c bytes: IDLL vptr +0 (06fb4274), story-event facet vptr +4 (06fb4270,
// one slot LAB_06ea6280), ControllerId +8, PlayerId +0xc, m_MissionNum +0x10, m_DeltaWorth +0x14,
// m_ShipBought +0x18, m_MissionName char[0x20] +0x19.
//
// Retail: Content.dll, TU15 (06ea5c10-06ea6d50).

#include "Core/ContentInternal.h"
#include "Core/StaticIDs.h" // TU15 static IDs 06ea5c10..06ea5df0
#include "Core/ContentPlayerState.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    // Retail DAT_06fced28, float[43] indexed by m_MissionNum. The Story ctor rewrites
    // indices 5/9/12/15/18/21/24/27/30/33/36/39/42; the rest stay zero (.bss).
    float g_StoryRankThresholds[43] = {};

    // Retail DAT_06fcf388; Story save and load share this process-wide flag.
    unsigned char g_StoryDebugFlag = 0;

    // Retail DAT_06fcee14, last campaign controller created by Story.
    unsigned int g_StoryMissionController = 0;

    // FUN_06ea6900 copies GenericMission's second token into the stack local right after its
    // CreateParms, which the GenericMission ctor reads as CreateParms+0xC. That buffer runs
    // up to the next local (0x3c bytes).
    struct CStoryOnLoadCreateParms final : pub::Controller::CCreateParms
    {
        unsigned int m_PlayerID;
        IStoryMissionEvents* m_StoryEvents;
        char m_GenericMissionPath[0x3c];
    };

    class CStory : public IDLL, public IStoryMissionEvents
    {
    public:
        CStory(unsigned int const* inControllerID,
               pub::Controller::CStoryCreateParms const* parms);
        ~CStory() override;

        void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;
        void OnMissionEvent(unsigned int eventKind, unsigned int chapter,
                            unsigned int controllerToDestroy) override;

    private:
        void AdvanceMission();
        void OnSave(FILE* file);
        void OnLoad(INIReader* reader);
        void StartMission(unsigned int chapter, char const* newMissionName);
        void FinishMission(unsigned int controllerToDestroy, unsigned int nextChapter);
        void SetMissionChapter(unsigned int chapter, unsigned int advanceRank);
        void SetNextRankWorth(CContentPlayerState* playerState, unsigned int chapter);
        void SetShipBoughtReputation();

        unsigned int m_ControllerID;
        unsigned int m_PlayerID;
        int m_MissionNum;
        float m_DeltaWorth;
        bool m_ShipBought;
        char m_MissionName[0x20];
    };

    // FUN_06ea5e10.
    CStory::CStory(unsigned int const* inControllerID,
                   pub::Controller::CStoryCreateParms const* parms)
        : m_ControllerID(*inControllerID)
    {
        g_StoryRankThresholds[5] = 3500.0f;
        g_StoryRankThresholds[9] = 5200.0f;
        g_StoryRankThresholds[12] = 7000.0f;
        g_StoryRankThresholds[15] = 10000.0f;
        g_StoryRankThresholds[18] = 16000.0f;
        g_StoryRankThresholds[21] = 0.0f;
        g_StoryRankThresholds[24] = 36000.0f;
        g_StoryRankThresholds[27] = 30000.0f;
        g_StoryRankThresholds[30] = 0.0f;
        g_StoryRankThresholds[33] = 0.0f;
        g_StoryRankThresholds[36] = 0.0f;
        g_StoryRankThresholds[39] = 0.0f;
        g_StoryRankThresholds[42] = 0.0f;

        m_PlayerID = parms->m_PlayerID;
        m_MissionNum = 0;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(0, 0);

        m_DeltaWorth = -1.0f;
        m_ShipBought = false;
        strncpy(m_MissionName, "No_Mission", 0x20);
        pub::Player::SetMoneyNeededToNextRank(m_PlayerID, 0);
        pub::Controller::SetHeartbeatInterval(m_ControllerID, 5.0f);
    }

    // FUN_06ea5f60 / FUN_06ea5f80: vptr resets only, no members to release.
    CStory::~CStory() = default;

    // FUN_06ea6d00.
    void CStory::SetMissionChapter(unsigned int chapter, unsigned int advanceRank)
    {
        m_MissionNum = (int)chapter;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(chapter, advanceRank);
    }

    // Shared tail of FUN_06ea6c70 and the chapter 4/8/11/14/17 arms of LAB_06ea6280
    // (worth = FUN_06f48070). The x87 sum is truncated unrounded for the rank money.
    void CStory::SetNextRankWorth(CContentPlayerState* /*PlayerState*/, unsigned int chapter)
    {
        int cash = 0;
        float assetValue = 0.0f;
        pub::Player::InspectCash(m_PlayerID, cash);
        pub::Player::GetAssetValue(m_PlayerID, assetValue);
        double const newWorth = (double)cash + (double)assetValue +
                                (double)g_StoryRankThresholds[chapter];
        m_DeltaWorth = (float)newWorth;
        pub::Player::SetMoneyNeededToNextRank(m_PlayerID, (int)newWorth);
    }

    // Inlined in message 0x35 and event 1 / chapter 23.
    void CStory::SetShipBoughtReputation()
    {
        m_ShipBought = true;
        int vibeHandle = -1;
        unsigned int groupID = 0xffffffff;
        pub::Player::GetRep(m_PlayerID, vibeHandle);
        pub::Reputation::GetReputationGroup(groupID, "gd_bh_grp");
        pub::Reputation::SetReputation(vibeHandle, groupID, -0.2f);
    }

    // FUN_06ea6ba0.
    void CStory::StartMission(unsigned int chapter, char const* newMissionName)
    {
        strncpy(m_MissionName, newMissionName, 0x20);
        m_DeltaWorth = -1.0f;
        pub::Player::SetMoneyNeededToNextRank(m_PlayerID, 0);
        SetMissionChapter(chapter, 1);

        CStoryMissionCreateParms createParms;
        createParms.m_PlayerID = m_PlayerID;
        createParms.m_StoryEvents = this;
        g_StoryMissionController = pub::Controller::Create(
            "Content.dll", m_MissionName, &createParms, pub::Controller::ABOVE_NORMAL);
        pub::Controller::_SendMessage(g_StoryMissionController, pub::Controller::Message::MISSION_START, nullptr);
    }

    // FUN_06ea6c70.
    void CStory::FinishMission(unsigned int controllerToDestroy, unsigned int nextChapter)
    {
        strcpy(m_MissionName, "No_Mission");
        pub::Controller::Destroy(controllerToDestroy);
        SetMissionChapter(nextChapter, 1);

        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState == nullptr)
            return;
        if (nextChapter == STORY_CHAPTER_COMPLETE)
        {
            playerState->RecalculateRank();
            return;
        }
        SetNextRankWorth(playerState, nextChapter);
    }

    // FUN_06ea5f90.
    void CStory::AdvanceMission()
    {
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState == nullptr)
            return;

        // Worth = FUN_06f48070 (x87); unordered does not exit.
        int cash = 0;
        float assetValue = 0.0f;
        pub::Player::InspectCash(m_PlayerID, cash);
        pub::Player::GetAssetValue(m_PlayerID, assetValue);
        double const currentWorth = (double)cash + (double)assetValue;
        if (currentWorth < (double)m_DeltaWorth)
            return;

        // The player's live mission controller (FUN_06f487c0).
        if ((playerState->m_LiveMissionID & ID_VALUE_MASK) != 0)
            return;

        switch (m_MissionNum)
        {
        case 5:
            StartMission(STORY_CHAPTER_MISSION02, "Mission_02");
            break;
        case 9:
            StartMission(STORY_CHAPTER_MISSION03, "Mission_03");
            break;
        case 12:
            StartMission(STORY_CHAPTER_MISSION04, "Mission_04");
            break;
        case 15:
            StartMission(STORY_CHAPTER_MISSION05, "Mission_05");
            break;
        case 18:
            StartMission(STORY_CHAPTER_MISSION06, "Mission_06");
            break;
        case 21:
            StartMission(STORY_CHAPTER_MISSION07, "Mission_07");
            break;
        case 24:
            StartMission(STORY_CHAPTER_MISSION08, "Mission_08");
            break;
        case 27:
            StartMission(STORY_CHAPTER_MISSION09, "Mission_09");
            break;
        case 30:
            StartMission(STORY_CHAPTER_MISSION10, "Mission_10");
            break;
        case 33:
            StartMission(STORY_CHAPTER_MISSION11, "Mission_11");
            break;
        case 36:
            StartMission(STORY_CHAPTER_MISSION12, "Mission_12");
            break;
        case 39:
            StartMission(STORY_CHAPTER_MISSION13, "Mission_13");
            break;
        default:
            break;
        }
    }

    // LAB_06ea6280 (secondary vtable 06fb4270).
    void CStory::OnMissionEvent(unsigned int eventKind, unsigned int chapter,
                                unsigned int controllerToDestroy)
    {
        if (eventKind == STORY_MISSION_EVENT_JOINED)
        {
            SetMissionChapter(chapter, 1);
            if (chapter == 23)
                SetShipBoughtReputation();
            return;
        }
        if (eventKind != STORY_MISSION_EVENT_SUCCEEDED)
            return;

        switch (chapter)
        {
        case 2:
        {
            pub::Controller::Destroy(controllerToDestroy);
            SetMissionChapter(3, 1);
            SetMissionChapter(4, 1);
            strcpy(m_MissionName, "Mission_01b");
            CStoryMissionCreateParms createParms;
            createParms.m_PlayerID = m_PlayerID;
            createParms.m_StoryEvents = this;
            g_StoryMissionController = pub::Controller::Create(
                "Content.dll", m_MissionName, &createParms, pub::Controller::ABOVE_NORMAL);
            pub::Controller::_SendMessage(g_StoryMissionController, pub::Controller::Message::MISSION_START, nullptr);
            break;
        }
        case 4:
        case 8:
        case 11:
        case 14:
        case 17:
        {
            strcpy(m_MissionName, "No_Mission");
            pub::Controller::Destroy(controllerToDestroy);
            SetMissionChapter(chapter + 1, 1);
            CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
            if (playerState != nullptr)
                SetNextRankWorth(playerState, chapter + 1);
            break;
        }
        case 20:
            FinishMission(controllerToDestroy, 21);
            StartMission(STORY_CHAPTER_MISSION07, "Mission_07");
            break;
        case 23:
            FinishMission(controllerToDestroy, 24);
            break;
        case 26:
            FinishMission(controllerToDestroy, 27);
            break;
        case 29:
            FinishMission(controllerToDestroy, 30);
            StartMission(STORY_CHAPTER_MISSION10, "Mission_10");
            break;
        case 32:
            FinishMission(controllerToDestroy, 33);
            StartMission(STORY_CHAPTER_MISSION11, "Mission_11");
            break;
        case 35:
            FinishMission(controllerToDestroy, 36);
            StartMission(STORY_CHAPTER_MISSION12, "Mission_12");
            break;
        case 38:
            FinishMission(controllerToDestroy, 39);
            StartMission(STORY_CHAPTER_MISSION13, "Mission_13");
            break;
        case 41:
            FinishMission(controllerToDestroy, 42);
            break;
        default:
            break;
        }
    }

    // FUN_06ea6830.
    void CStory::OnSave(FILE* file)
    {
        fprintf(file, "[%s]\n", "StoryInfo");
        fprintf(file, "%s = %s\n", "ship_bought", m_ShipBought ? "true" : "false");
        if (m_MissionNum != 0 || _stricmp(m_MissionName, "No_Mission") != 0)
        {
            fprintf(file, "%s = %s\n", "Mission", m_MissionName);
            fprintf(file, "%s = %d\n", "MissionNum", m_MissionNum);
            fprintf(file, "%s = %f\n", "delta_worth", (double)m_DeltaWorth);
        }
        fprintf(file, "%s = %d\n", "debug", g_StoryDebugFlag != 0 ? 1 : 0);
    }

    // FUN_06ea6900. Retail copies both values (m_MissionName, m_GenericMissionPath) with unbounded
    // inline loops; the port stops at the buffer sizes (0x1f / 0x3b characters).
    void CStory::OnLoad(INIReader* reader)
    {
        INIReader::State savedState;
        reader->GetState(savedState);
        reader->Reset();

        m_MissionNum = 0;
        CContentPlayerState* playerState = FindContentPlayerState(m_PlayerID);
        if (playerState != nullptr)
            playerState->SetMissionNumber(0, 0);

        while (reader->ReadHeader())
        {
            if (!reader->IsHeader("StoryInfo") || !reader->ReadValue())
                continue;
            do
            {
                if (reader->IsValue("Mission"))
                {
                    strncpy(m_MissionName, reader->GetValueString(0), sizeof(m_MissionName) - 1);
                    m_MissionName[sizeof(m_MissionName) - 1] = '\0';
                    if (_stricmp(m_MissionName, "No_Mission") != 0)
                    {
                        CStoryOnLoadCreateParms createParms;
                        if (_stricmp(m_MissionName, "GenericMission") == 0)
                        {
                            strncpy(createParms.m_GenericMissionPath, reader->GetValueString(1),
                                    sizeof(createParms.m_GenericMissionPath) - 1);
                            createParms.m_GenericMissionPath[sizeof(createParms.m_GenericMissionPath) - 1] = '\0';
                        }
                        createParms.m_PlayerID = m_PlayerID;
                        createParms.m_StoryEvents = this;
                        g_StoryMissionController = pub::Controller::Create(
                            "Content.dll", m_MissionName, &createParms, pub::Controller::NORMAL);
                    }
                }
                else if (reader->IsValue("MissionNum"))
                {
                    m_MissionNum = reader->GetValueInt(0);
                    CContentPlayerState* missionPlayerState = FindContentPlayerState(m_PlayerID);
                    if (missionPlayerState != nullptr)
                    {
                        missionPlayerState->SetMissionNumber((unsigned int)m_MissionNum, 0);
                    }
                    if ((g_StoryMissionController & ID_VALUE_MASK) != 0)
                    {
                        pub::Controller::PlayerLoadMessage loadMessage;
                        loadMessage.playerID = m_PlayerID;
                        loadMessage.reader = reader;
                        pub::Controller::_SendMessage(g_StoryMissionController, pub::Controller::Message::PLAYER_LOAD, &loadMessage);
                        pub::Controller::_SendMessage(g_StoryMissionController, pub::Controller::Message::MISSION_START, nullptr);
                    }
                }
                else if (reader->IsValue("delta_worth"))
                {
                    m_DeltaWorth = reader->GetValueFloat(0);
                    pub::Player::SetMoneyNeededToNextRank(m_PlayerID, (int)m_DeltaWorth);
                }
                else if (reader->IsValue("ship_bought"))
                {
                    m_ShipBought = reader->GetValueBool(0);
                }
                else if (reader->IsValue("debug"))
                {
                    g_StoryDebugFlag = reader->GetValueBool(0) ? 1 : 0;
                }
            } while (reader->ReadValue());
        }
        reader->SetState(savedState);
    }

    // LAB_06ea6120 (vtable 06fb4274 slot 0).
    void CStory::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
    {
        switch (messageID)
        {
        case pub::Controller::Message::PLAYER_WORTH_CHANGED:
            // x87: unordered does not exit.
            if (m_DeltaWorth != -1.0f && m_MissionNum != STORY_CHAPTER_COMPLETE &&
                *static_cast<unsigned int const*>(messageParms) == m_PlayerID)
                AdvanceMission();
            break;
        case pub::Controller::Message::PLAYER_SAVE:
        {
            pub::Controller::PlayerSaveMessage const* const save =
                static_cast<pub::Controller::PlayerSaveMessage const*>(messageParms);
            if (save->playerID == m_PlayerID)
                OnSave(save->file);
            break;
        }
        case pub::Controller::Message::PLAYER_LOAD:
        {
            pub::Controller::PlayerLoadMessage const* const load =
                static_cast<pub::Controller::PlayerLoadMessage const*>(messageParms);
            if (load->playerID == m_PlayerID)
                OnLoad(load->reader);
            break;
        }
        case pub::Controller::Message::PLAYER_SHIP_ARCH_SET:
            if (FindContentPlayerState(m_PlayerID) != nullptr && m_MissionNum >= 15 &&
                m_MissionNum < 23 && m_PlayerID == *static_cast<unsigned int const*>(messageParms) &&
                !m_ShipBought)
                SetShipBoughtReputation();
            break;
        case pub::Controller::Message::PLAYER_MISSION_CHANGED:
        {
            pub::Controller::PlayerMissionChangedMessage const* const changed =
                static_cast<pub::Controller::PlayerMissionChangedMessage const*>(messageParms);
            if (m_DeltaWorth != -1.0f && m_MissionNum != STORY_CHAPTER_COMPLETE &&
                changed->playerID == m_PlayerID && (changed->missionControllerID & ID_VALUE_MASK) == 0)
                AdvanceMission();
            break;
        }
        default:
            break;
        }
    }
} // namespace

IDLL* CreateStory(char const* /*Name*/, unsigned int controllerID, void const* parms)
{
    // FUN_06eeec50.
    return new (std::nothrow) CStory(
        &controllerID, static_cast<pub::Controller::CStoryCreateParms const*>(parms));
}
