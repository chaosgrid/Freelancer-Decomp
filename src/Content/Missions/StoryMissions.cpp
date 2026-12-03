// The story mission controllers Mission_01a, Mission_01b, Mission_02..13 and GenericMission,
// and the factory function CreateInstance calls for each.
//
// Each class derives from the script mission CMissionScript (MissionScript.h), sets its
// chapter numbers and loads its mission ini; a few add their own message handling or save
// block (Mission_01a, Mission_01b, Mission_13). The port merges the 15 retail mission
// translation units into this file.
//
// Retail: Content.dll, TU0-TU14 (06ea1000-06ea5c10).

#include "Core/ContentInternal.h"
#include "SpaceSupport/SpacePop.h"     // the SpacePop flag and sphere accessors
// TU0-14 static IDs (06ea1000..06ea58c0: 16 ids + "default" per retail TU; the port merges
// the 15 mission TUs into this file, so one copy stands for all 15).
#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"
#include "Bases/BaseDB.h"
#include "Core/ContentPlayerState.h"
#include "Missions/MissionScript.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/SpaceObjInfo.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <string.h>

// Mission_01a..Mission_13 / GenericMission (TU0-TU14) over the TU21 script mission
// CMissionScript (MissionScript.h); the TU38 base is CMissionObject (MissionObject.h).

namespace
{
    // Save message parms (msg 4) and load message parms (msg 5) of the mission overrides.
    struct MissionSaveParms
    {
        unsigned int playerID;
        FILE* file;
    };

    struct MissionLoadParms
    {
        unsigned int playerID;
        INIReader* reader;
    };

    // Retail DAT_06fce968 / DAT_06fce964: base ids looked up by the Mission_01a ctor.
    unsigned int g_Li0101BaseID = 0;
    unsigned int g_Li0102BaseID = 0;

    // GenericMission: 0x32c bytes, vtable 06fb37d0 (TU21 table, own dtor slot only).
    class CGenericMission : public CMissionScript
    {
    public:
        // FUN_06ea1220. The ini path is the char array that follows the CreateParms
        // (parms+0xc, laid out by CStory::OnLoad); no validation.
        CGenericMission(unsigned int const* inControllerID, CStoryMissionCreateParms const* parms)
            : CMissionScript(inControllerID, parms)
        {
            LoadMissionINI(reinterpret_cast<char const*>(parms) + 0xc);
        }
    };

    // Mission_01a: 0x440 bytes, vtable 06fb38a8 (slot 21 = 06ea1b60).
    class CMission01a : public CMissionScript
    {
    public:
        // FUN_06ea1880.
        CMission01a(unsigned int const* inControllerID, CStoryMissionCreateParms const* parms);
        // LAB_06ea1b60.
        void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms) override;

    private:
        // +0x32c once-flag: set when the player first enters Li01_01_Base; gates the
        // [Mission01aSave] block.
        unsigned char m_BaseEnterHandled;
        // Write-only in retail: only this ctor stores them, and neither overridden slot reads
        // +0x334..+0x43d. +0x334 and +0x3b8 are the first dwords of two 0x84-byte blocks
        // ending at +0x43c. With no reader their meaning cannot be derived.
        int Field_0x334;                              // +0x334 (ctor -1)
        int Field_0x3b8;                              // +0x3b8 (ctor -1)
        unsigned char Field_0x43c;                    // +0x43c (ctor 0)
        unsigned char Field_0x43d;                    // +0x43d (ctor 0)
    };

    // The heartbeat is set to 0.0333 again here.
    CMission01a::CMission01a(unsigned int const* inControllerID,
                             CStoryMissionCreateParms const* parms)
        : CMissionScript(inControllerID, parms)
        , m_BaseEnterHandled(0)
        , Field_0x334(-1)
        , Field_0x3b8(-1)
        , Field_0x43c(0)
        , Field_0x43d(0)
    {
        SetChapter(1, 2, 0x5528, 0x7d00);
        m_HeartbeatInterval = 0.0333333351f;
        pub::Controller::SetHeartbeatInterval(m_ControllerID, m_HeartbeatInterval);
        m_MissionState = 3;
        LoadMissionINI("Missions\\M01a\\m01a.ini");
        pub::GetBaseID(g_Li0101BaseID, "Li01_01_Base");
        pub::GetBaseID(g_Li0102BaseID, "Li01_02_Base");
    }

    void CMission01a::HandleMissionMessage(pub::Controller::Message messageID,
                                           void const* messageParms)
    {
        using pub::Controller::Message;
        if (messageID == Message::BASE_ENTER)
        {
            // Parms {BaseId, PlayerId}.
            CMissionScript::HandleMissionMessage(Message::BASE_ENTER, messageParms);
            unsigned int const* baseParms = static_cast<unsigned int const*>(messageParms);
            if (baseParms[1] != m_PlayerState->m_PlayerID)
                return;
            if (baseParms[0] != g_Li0101BaseID)
                return;
            if (m_BaseEnterHandled != 0)
                return;
            m_BaseEnterHandled = 1;
            // Virtual slot 30 (FUN_06eb9aa0).
            ApplyDesiredMissionState();
            return;
        }
        if (messageID == Message::PLAYER_SAVE)
        {
            MissionSaveParms const* save = static_cast<MissionSaveParms const*>(messageParms);
            if (save->playerID != m_PlayerState->m_PlayerID)
                return;
            if (!pub::SinglePlayer())
                return;
            CMissionScript::HandleMissionMessage(Message::PLAYER_SAVE, messageParms);
            if (m_BaseEnterHandled == 0)
                return;
            fprintf(save->file, "\n[Mission01aSave]\n");
            fprintf(save->file, "MissionStateNum = %d\n\n", m_PreviousMissionState);
            return;
        }
        if (messageID == Message::PLAYER_LOAD)
        {
            MissionLoadParms const* load = static_cast<MissionLoadParms const*>(messageParms);
            if (load->playerID != m_PlayerState->m_PlayerID)
                return;
            CMissionScript::HandleMissionMessage(Message::PLAYER_LOAD, messageParms);
            INIReader* reader = load->reader;
            INIReader::State savedState;
            reader->GetState(savedState);
            reader->Reset();
            while (reader->ReadHeader())
            {
                if (!reader->IsHeader("Mission01aSave"))
                    continue;
                while (reader->ReadValue())
                {
                    if (!reader->IsValue("MissionStateNum"))
                        continue;
                    int value = reader->GetValueInt(0);
                    m_PreviousMissionState = value;
                    m_MissionState = value;
                    // FUN_06f1b610.
                    if (value != 3)
                        RenumberAllObjectives();
                }
            }
            reader->SetState(savedState);
            return;
        }
        CMissionScript::HandleMissionMessage(messageID, messageParms);
    }

    // Mission_01b: 0x330 bytes, vtable 06fb3998 (slot 21 = 06ea21c0).
    class CMission01b : public CMissionScript
    {
    public:
        // FUN_06ea1f50.
        CMission01b(unsigned int const* inControllerID, CStoryMissionCreateParms const* parms);
        // LAB_06ea21c0.
        void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms) override;

    private:
        // FUN_06ea2410.
        void LoadSuccessState(INIReader* reader);

        // +0x32c once-flag: set by msg 1 after the group join, by msg 5 and by
        // LoadSuccessState.
        unsigned char m_BaseEnterHandled;
    };

    CMission01b::CMission01b(unsigned int const* inControllerID,
                             CStoryMissionCreateParms const* parms)
        : CMissionScript(inControllerID, parms)
        , m_BaseEnterHandled(0)
    {
        SetChapter(4, 4, 0x55f0, 0x7d64);
        m_PreviousMissionState = 4;
        m_MissionState = 4;
        LoadMissionINI("Missions\\M01b\\m01b.ini");
    }

    void CMission01b::HandleMissionMessage(pub::Controller::Message messageID,
                                           void const* messageParms)
    {
        using pub::Controller::Message;
        if (messageID == Message::BASE_ENTER)
        {
            // Parms {BaseId, PlayerId}.
            CMissionScript::HandleMissionMessage(Message::BASE_ENTER, messageParms);
            unsigned int const* baseParms = static_cast<unsigned int const*>(messageParms);
            if (m_PlayerState->m_PlayerID != baseParms[1])
                return;
            if (m_BaseEnterHandled != 0)
                return;
            unsigned int baseID = 0;
            pub::GetBaseID(baseID, "Li01_02_base");
            // JoinMissionAsGroup = FUN_06f488b0 (TU46).
            IDString vnpc;
            vnpc.Clear();
            m_PlayerState->JoinMissionAsGroup(m_ControllerID, 0, &vnpc, false, 0);
            m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_JOINED, (unsigned int)m_CampaignSlotSucceed,
                                        m_ControllerID);
            SpacePopSetAttackClamp(1);                // DAT_06fd1c78 = 1
            m_BaseEnterHandled = 1;
            MissionRTC node;
            char const* path = "missions\\m01a\\M001a_s006x_Li01_02_nrml.ini";
            size_t length = strlen(path);
            if (length >= 0x80)
                length = 0x7f;
            memcpy(node.path, path, length);
            node.path[length] = '\0';
            node.pathLength = (unsigned int)length;
            StartRTCScript(&node);
            m_RTCScripts.push_back(node);
            return;
        }
        if (messageID == Message::PLAYER_SAVE)
        {
            MissionSaveParms const* save = static_cast<MissionSaveParms const*>(messageParms);
            if (save->playerID != m_PlayerState->m_PlayerID)
                return;
            if (!pub::SinglePlayer())
                return;
            CMissionScript::HandleMissionMessage(Message::PLAYER_SAVE, messageParms);
            fprintf(save->file, "\n[Mission01bSave]\n");
            fprintf(save->file, "MissionStateNum = %d\n\n", m_PreviousMissionState);
            return;
        }
        if (messageID == Message::PLAYER_LOAD)
        {
            MissionLoadParms const* load = static_cast<MissionLoadParms const*>(messageParms);
            if (load->playerID != m_PlayerState->m_PlayerID)
                return;
            CMissionScript::HandleMissionMessage(Message::PLAYER_LOAD, messageParms);
            INIReader::State savedState;
            load->reader->GetState(savedState);
            load->reader->Reset();
            LoadSuccessState(load->reader);
            load->reader->SetState(savedState);
            m_BaseEnterHandled = 1;
            return;
        }
        CMissionScript::HandleMissionMessage(messageID, messageParms);
    }

    void CMission01b::LoadSuccessState(INIReader* reader)
    {
        m_BaseEnterHandled = 1;
        IDString vnpc;
        vnpc.Clear();
        m_PlayerState->JoinMissionAsGroup(m_ControllerID, 0, &vnpc, false, 0);
        m_StoryEvents->OnMissionEvent(STORY_MISSION_EVENT_JOINED, (unsigned int)m_CampaignSlotSucceed,
                                    m_ControllerID);
        SpacePopSetAttackClamp(1);                    // DAT_06fd1c78 = 1
        // CMissionScript::RemoveRTC = FUN_06eba430.
        FixedString<0x80> rtcPath;
        rtcPath = "missions\\m01a\\rtc_success.ini";
        RemoveRTC(&rtcPath);
        while (reader->ReadHeader())
        {
            if (!reader->IsHeader("Mission01bSave"))
                continue;
            while (reader->ReadValue())
            {
                if (reader->IsValue("MissionStateNum"))
                    m_MissionState = reader->GetValueInt(0);
            }
        }
    }

    // Mission_02 .. Mission_12: vtable = the TU21 table with only the dtor slot changed;
    // the ctors (FUN_06ea2760, 06ea2be0, 06ea3060, 06ea34e0, 06ea3960, 06ea3de0, 06ea4260,
    // 06ea46e0, 06ea4b60, 06ea4fe0, 06ea5460) differ only in the four stores and the ini.
    class CMission02 : public CMissionScript
    {
    public:
        CMission02(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(7, 8, 0x56b8, 0x7dc8);
            LoadMissionINI("Missions\\M02\\m02.ini");
        }
    };

    class CMission03 : public CMissionScript
    {
    public:
        CMission03(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(10, 11, 0x5780, 0x7e2c);
            LoadMissionINI("Missions\\M03\\m03.ini");
        }
    };

    class CMission04 : public CMissionScript
    {
    public:
        CMission04(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(13, 14, 0x5848, 0x7e90);
            LoadMissionINI("Missions\\M04\\m04.ini");
        }
    };

    class CMission05 : public CMissionScript
    {
    public:
        CMission05(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(16, 17, 0x5910, 0x7ef4);
            LoadMissionINI("Missions\\M05\\m05.ini");
        }
    };

    class CMission06 : public CMissionScript
    {
    public:
        CMission06(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(19, 20, 0x59d8, 0x7f58);
            LoadMissionINI("Missions\\M06\\m06.ini");
        }
    };

    class CMission07 : public CMissionScript
    {
    public:
        CMission07(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(22, 23, 0x5aa0, 0x7fbc);
            LoadMissionINI("Missions\\M07\\m07.ini");
        }
    };

    class CMission08 : public CMissionScript
    {
    public:
        CMission08(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(25, 26, 0x5b68, 0x8020);
            LoadMissionINI("Missions\\M08\\m08.ini");
        }
    };

    class CMission09 : public CMissionScript
    {
    public:
        CMission09(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(28, 29, 0x5c30, 0x8084);
            LoadMissionINI("Missions\\M09\\m09.ini");
        }
    };

    class CMission10 : public CMissionScript
    {
    public:
        CMission10(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(31, 32, 0x5cf8, 0x80e8);
            LoadMissionINI("Missions\\M10\\m10.ini");
        }
    };

    class CMission11 : public CMissionScript
    {
    public:
        CMission11(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(34, 35, 0x5dc0, 0x814c);
            LoadMissionINI("Missions\\M11\\m11.ini");
        }
    };

    class CMission12 : public CMissionScript
    {
    public:
        CMission12(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(37, 38, 0x5e88, 0x81b0);
            LoadMissionINI("Missions\\M12\\m12.ini");
        }
    };

    // Mission_13: vtable 06fb4198, slot 23 overridden by 06ea5b50.
    class CMission13 : public CMissionScript
    {
    public:
        // FUN_06ea58e0.
        CMission13(unsigned int const* id, CStoryMissionCreateParms const* parms)
            : CMissionScript(id, parms)
        {
            SetChapter(40, 41, 0x5f50, 0x8214);
            LoadMissionINI("Missions\\M13\\m13.ini");
        }

        // FUN_06ea5b50 (calls the base FUN_06eb9760 directly).
        void OnMissionSucceed() override
        {
            unsigned int const targetPlayerID = m_PlayerID;
            CMissionScript::OnMissionSucceed();
            FmtStr missionMsg;
            missionMsg.BeginMadLib(0x5faa);
            missionMsg.EndMadLib();
            pub::Player::DisplayMissionMessage(targetPlayerID, missionMsg,
                                               MISSION_MSG_OBJECTIVE_HISTORY, true);
        }
    };

    // FUN_06eeec50.
    template <class MissionType>
    IDLL* NewMission(unsigned int controllerID, void const* parms)
    {
        return new (std::nothrow)
            MissionType(&controllerID, static_cast<CStoryMissionCreateParms const*>(parms));
    }
}

IDLL* CreateGenericMission(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CGenericMission>(controllerID, parms);
}

IDLL* CreateMission01a(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission01a>(controllerID, parms);
}

IDLL* CreateMission01b(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission01b>(controllerID, parms);
}

IDLL* CreateMission02(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission02>(controllerID, parms);
}

IDLL* CreateMission03(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission03>(controllerID, parms);
}

IDLL* CreateMission04(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission04>(controllerID, parms);
}

IDLL* CreateMission05(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission05>(controllerID, parms);
}

IDLL* CreateMission06(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission06>(controllerID, parms);
}

IDLL* CreateMission07(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission07>(controllerID, parms);
}

IDLL* CreateMission08(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission08>(controllerID, parms);
}

IDLL* CreateMission09(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission09>(controllerID, parms);
}

IDLL* CreateMission10(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission10>(controllerID, parms);
}

IDLL* CreateMission11(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission11>(controllerID, parms);
}

IDLL* CreateMission12(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission12>(controllerID, parms);
}

IDLL* CreateMission13(char const*, unsigned int controllerID, void const* parms)
{
    return NewMission<CMission13>(controllerID, parms);
}
