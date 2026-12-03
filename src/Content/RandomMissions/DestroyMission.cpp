// The "DestroyMission" controller (CDestroyMission): the random mission controller that
// CreateInstance builds. Its create parameters (CRandomMissionData) and the random mission
// loader are in RandomMission.cpp.
//
// The base class CRandomMissionObject is in RandomMissionObject.cpp; both are declared in
// RandomMissionObject.h.
//
// Retail: Content.dll, TU27 (06eef190-06ef0550).

#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionObject.h"
#include "Core/ContentMessageRouter.h"
#include "Common/CmnMisc.h"
#include "Common/Net.h"

#include "Bases/BaseDB.h"
#include "Core/StaticIDs.h"   // TU27 static IDs 06eef190..06eef370 (DAT_06fcf24c..DAT_06fcf210)
#include "Core/DefaultID.h"   // TU27 06eef390 (CreateID("default") -> DAT_06fcf20c)
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "NPCs/FactionProps.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissions/RandomMissionDB.h"
#include "RandomMissions/RandomMissionGen.h"
#include "RandomMissions/RandomMissionMachine.h"   // CRmRuntimeMachine, CreateRmRuntimeMachine
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Common/Goods.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/Text.h"
#include "Common/WeightedVector.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

// DAT_06fcf1f8 (static init LAB_06ef04d0, atexit FUN_06ef04f0). Only TU27 reads it, so its
// place in the static-init order is free.
std::vector<unsigned int> g_RmObjectiveZones;

// =======================================================================================
// CDestroyMission (RandomMissionObject.h)
// =======================================================================================

// DAT_06fcf208: this TU's message type (static init LAB_06eef3b0). Retail never reads it; it
// only advances the generator.
unsigned int const DESTROY_MISSION_MESSAGE_TYPE = CStateMachineMessage::GenerateUniqueMessageType();

namespace
{
    // .rdata DAT_06fb75e4 (-1): the "any state" passed to the TU47 body.
    int const DM_ANY_STATE = -1;

    // The router lookup of a runtime machine id (DAT_06fcf254 slot 3, MessageHandler part
    // - 0x10); a missing id gives null, which retail then calls through.
    CRmRuntimeMachine* DmLookupMachine(unsigned int id)
    {
        CMessageHandler* const handler = g_MessageRouter->LookupHandlerByID(id);
        if (handler == nullptr)
            return nullptr;
        return static_cast<CRmRuntimeMachine*>(handler);
    }

    // The recurring test of LAB_06eef740: a message for any state (delivery state -1) or for
    // the machine's current state.
    bool DmIsForCurrentState(CStateMachine const* machine, CStateMachineMessage const* message)
    {
        return message->m_DeliveryState == -1 || machine->GetState() == message->m_DeliveryState;
    }

    // Inline find + erase of the first element equal to Id, if any.
    void DmEraseFirst(std::vector<unsigned int>* ids, unsigned int id)
    {
        std::vector<unsigned int>::iterator it = std::find(ids->begin(), ids->end(), id);
        if (it != ids->end())
            ids->erase(it);
    }

    // FUN_06eb5f30 + FUN_06eb5770: appended when absent (the second find is not read).
    void DmAppendUnique(std::vector<unsigned int>* ids, unsigned int id)
    {
        if (std::find(ids->begin(), ids->end(), id) == ids->end())
            ids->insert(ids->end(), id);
    }
}

// FUN_06eef3d0. TU47 base FUN_06f4b0d0; +0x240 = the parms (AddRef when non-null), +0x244 =
// the dest system, +0x248 objective list (vtable 06fb478c), +0x80 = the first offer's type
// byte (no empty-list test); then the group's process (called directly) with event type 1.
CDestroyMission::CDestroyMission(unsigned int const* inControllerID, CRandomMissionData* inData)
    : CRandomMissionObject(inControllerID, inData)
    , m_MissionData(inData)
{
    m_DestSystem = FindSystemInfo(&m_MissionData->m_DestSys);
    m_MissionType = m_MissionData->m_Offers.front()->m_Type;
    CSMEventData const enter(SMET_ENTER);
    CStateMachineGroup::Process(&enter);
}

// FUN_06eef550. Every +0x290 id is removed from the group, then remove_dying_machines; the
// members then die in retail order (three vectors, objective list, parms holder +0x240, TU47
// dtor FUN_06f4b460), which the port's reverse declaration order reproduces.
CDestroyMission::~CDestroyMission()
{
    for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
        CStateMachineGroup::RemoveStateMachine(m_RunningMachines[index]);
    RemoveDyingMachines();
}

// LAB_06eef6e0: the first running machine's system (slot 8), else that of +0x244.
int CDestroyMission::GetTargetSystemID()
{
    if (!m_RunningMachines.empty())
        return (int)DmLookupMachine(m_RunningMachines[0])->GetSystemID();
    return (int)m_DestSystem->m_SystemID;
}

// LAB_06eef730: +0x240 +0x50.
int CDestroyMission::GetJumpPreference()
{
    return m_MissionData->m_JumpPref;
}

// LAB_06ea1480.
bool CDestroyMission::FailOnPlayerDeath()
{
    return false;
}

// FUN_06ef0480: then the TU38 body (thunk_FUN_06f0fc40).
void CDestroyMission::EndMission()
{
    for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
        DmLookupMachine(m_RunningMachines[index])->Shutdown();
    CMissionObject::EndMission();
}

// LAB_06ef0460: +0x10 is the reward the TU38 body splits.
void CDestroyMission::OnMissionSucceed()
{
    m_Reward = (unsigned int)m_MissionData->m_Reward;
    CRandomMissionObject::OnMissionSucceed();
}

// FUN_06ef02a0: the reason text (slot 45; begin_mad_lib only) goes to the first player,
// broadcast; then the TU47 body FUN_06f4c6f0.
void CDestroyMission::FailMission(int reason)
{
    FmtStr text;
    text.BeginMadLib(GetReasonIDs(reason));
    if (!m_PlayerStates.empty())
    {
        unsigned int const target = m_PlayerStates[0]->m_PlayerID;
        pub::Player::DisplayMissionMessage(target, text, MISSION_MSG_TYPE_2, true);
    }
    CRandomMissionObject::FailMission(reason);
}

// FUN_06ef0390; then the TU47 body FUN_06f4c830.
void CDestroyMission::RemoveMissionPlayer(unsigned int inPlayerID, int reason)
{
    FmtStr text;
    text.BeginMadLib(GetReasonIDs(reason));
    pub::Player::DisplayMissionMessage(inPlayerID, text, MISSION_MSG_TYPE_2, false);
    CRandomMissionObject::RemoveMissionPlayer(inPlayerID, reason);
}

// LAB_06ef01d0 (jump table 06ef0258; 11 and 13 share 0x3325).
unsigned int CDestroyMission::GetReasonIDs(int reason)
{
    switch (reason)
    {
    case 0: return 0x331d;
    case 1: return 0x331e;
    case 2: return 0x331f;
    case 3: return 0x3320;
    case 4: return 0x3321;
    case 5: return 0x3322;
    case 6: return 0x3328;
    case 7: return 0x3329;
    case 8: return 0x332a;
    case 9: return 0x3323;
    case 10: return 0x3324;
    case 11: return 0x3325;
    case 12: return 0x3326;
    case 13: return 0x3325;
    case 14: return 0x3327;
    default: return 1;
    }
}

// FUN_06ef0100: FUN_06f890f0 builds the runtime machine (0xb4 bytes, FUN_06f89a00) for offer
// types 1..3; its id is appended to +0x26c when absent.
void CDestroyMission::CreateRuntimeMachines()
{
    for (std::list<CRmOffer*>::iterator it = m_MissionData->m_Offers.begin();
         it != m_MissionData->m_Offers.end(); ++it)
    {
        CRmOffer* const offer = *it;
        CRmRuntimeMachine* machine = nullptr;
        offer->m_Mission = this;
        CreateRmRuntimeMachine(offer, &machine);
        // No null test: an offer type outside 1..3 leaves Machine null and retail reads
        // get_id of null + 0x10.
        unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
        AddStateMachine(machine);
        if (std::find(m_PendingMachines.begin(), m_PendingMachines.end(), id) ==
            m_PendingMachines.end())
            m_PendingMachines.push_back(id);
    }
}

// LAB_06eef740. States: 0 shows the title and waits 1.1 s; 1 creates the runtime machines and
// starts the first pending one; 2 runs them one after another (DAT_06fd3bb8 started,
// DAT_06fd3bb0 failed -> 4, DAT_06fd3bb4 succeeded -> next pending or 3); 3 succeeds; 4 fails
// with the machine's reason (+0x23c). Every handled message answers true, anything else false.
bool CDestroyMission::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0)
    {
        using pub::Controller::Message;
        // A type 4 event's int +0x08 (SMControllerEvent::ControllerId) is the controller message
        // id (CRandomMissionObject::HandleMissionMessage), cast back after the type test.
        CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
        CSMMessage const* wrapped = static_cast<CSMMessage const*>(event);
        if (event->GetEventType() == SMET_CONTROLLER &&
            (Message)controller->m_ControllerID == Message::HEARTBEAT)
        {
            RefreshAllObjectives();
            CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
            return true;
        }
        if (event->GetEventType() == SMET_MESSAGE && DmIsForCurrentState(this, wrapped->m_Message) &&
            wrapped->m_Message->m_MessageType == RM_MSG_MACHINE_STARTED)
        {
            if (m_RunningMachines.empty())
                SetState(DM_STATE_RUNNING);
            unsigned int const sender = wrapped->m_Message->m_Sender;
            DmEraseFirst(&m_StartingMachines, sender);
            DmAppendUnique(&m_RunningMachines, sender);
            return true;
        }
        if (event->GetEventType() == SMET_MESSAGE && DmIsForCurrentState(this, wrapped->m_Message) &&
            wrapped->m_Message->m_MessageType == RM_MSG_REFRESH_OBJECTIVES)
        {
            Field_0x25c = 1;
            RefreshAllObjectives();
            return true;
        }
        if (event->GetEventType() == SMET_CONTROLLER &&
            (Message)controller->m_ControllerID == Message::OBJECT_DESTROYED)
        {
            if (m_RunningMachines.empty())
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
            return true;
        }
        if (event->GetEventType() == SMET_CONTROLLER &&
            ((Message)controller->m_ControllerID == Message::DOCK_REQUEST ||
             (Message)controller->m_ControllerID == Message::SHIP_LEFT_SYSTEM))
        {
            // Retail scans the players for one with a ship (FUN_06ef00d0) and never reads the
            // result.
            for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
            {
                if (m_PlayerStates[index]->HasShip())
                    break;
            }
            CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
            return true;
        }
        if (event->GetEventType() == SMET_CONTROLLER &&
            (Message)controller->m_ControllerID == Message::Msg0x27)
        {
            CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
            return true;
        }
        if (event->GetEventType() == SMET_CONTROLLER &&
            (Message)controller->m_ControllerID == Message::GROUP_MEMBER_LEFT)
        {
            CRmPlayerLeftMessage left(*static_cast<unsigned int const*>(controller->m_DataPtr));
            for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
                SendImmediateMessage(&left, m_RunningMachines[index]);
            CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
            return true;
        }
        if (event->GetEventType() == SMET_CONTROLLER &&
            (Message)controller->m_ControllerID == Message::PLAYER_SAVE)
        {
            unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
            if (pub::SinglePlayer() && parms[0] == m_PlayerState->m_PlayerID)
            {
                // CanSave: FUN_06f8a590.
                if (m_RunningMachines.empty() || DmLookupMachine(m_RunningMachines[0])->CanSave())
                {
                    FILE* file = reinterpret_cast<FILE*>((uintptr_t)parms[1]);
                    fprintf(file, "[RandomMission]\n");
                    fprintf(file, "type = %s\n", "DestroyMission");
                    m_MissionData->Save(file);
                }
            }
            CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
            return true;
        }
        if (event->GetEventType() == SMET_CONTROLLER)
        {
            CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
            return true;
        }
        return false;
    }

    if (state == DM_STATE_BRIEF)
    {
        if (event->GetEventType() < SMET_CONTROLLER && event->GetEventType() == SMET_ENTER)
        {
            m_MissionTitle.Destroy();
            m_MissionTitle = FmtStr();
            m_MissionOffer.Destroy();
            m_MissionOffer = FmtStr();
            m_MissionTitle.BeginMadLib(0x32fa + m_MissionData->m_Offers.front()->m_Type);
            m_MissionTitle.EndMadLib();
            m_MissionOffer = m_MissionData->m_Description;
            CStateMachineMessage timeout(SMM_TIMEOUT);
            SendDelayedMessageToMe(&timeout, 1.1f, SMMS_SELF, 0);
            return true;
        }
        CSMMessage const* wrapped = static_cast<CSMMessage const*>(event);
        if (event->GetEventType() == SMET_MESSAGE && DmIsForCurrentState(this, wrapped->m_Message) &&
            wrapped->m_Message->m_MessageType == SMM_TIMEOUT)
        {
            SetState(DM_STATE_LAUNCH);
            return true;
        }
        return false;
    }

    if (state == DM_STATE_LAUNCH)
    {
        if (event->GetEventType() >= SMET_CONTROLLER || event->GetEventType() != SMET_ENTER)
            return false;
        CreateRuntimeMachines();
        if (m_PendingMachines.empty())
            return true;

        unsigned int const id = m_PendingMachines[0];
        DmAppendUnique(&m_StartingMachines, id);
        DmEraseFirst(&m_PendingMachines, id);
        CStateMachineMessage start(RM_MSG_START_MACHINE);
        SendDelayedMessage(&start, 0.01f, id);
        return true;
    }

    if (state == DM_STATE_SUCCEEDED)
    {
        if (event->GetEventType() >= SMET_CONTROLLER || event->GetEventType() != SMET_ENTER)
            return false;
        OnMissionSucceed();
        return true;
    }

    if (state == DM_STATE_FAILED)
    {
        if (event->GetEventType() >= SMET_CONTROLLER || event->GetEventType() != SMET_ENTER)
            return false;
        FailMission(m_FailReason);
        return true;
    }

    if (state != DM_STATE_RUNNING)
        return false;

    if (event->GetEventType() != SMET_MESSAGE)
        return false;
    CSMMessage const* wrapped = static_cast<CSMMessage const*>(event);
    CStateMachineMessage const* message = wrapped->m_Message;
    if (DmIsForCurrentState(this, message) && message->m_MessageType == RM_MSG_MACHINE_FAILED)
    {
        DmEraseFirst(&m_RunningMachines, message->m_Sender);
        RemoveStateMachine(message->m_Sender);
        m_FailReason = static_cast<CRmMachineFailedMessage const*>(message)->m_Reason;
        SetState(DM_STATE_FAILED);
        return true;
    }
    if (event->GetEventType() != SMET_MESSAGE)
        return false;
    if (!DmIsForCurrentState(this, message) || message->m_MessageType != RM_MSG_MACHINE_SUCCEEDED)
        return false;
    DmEraseFirst(&m_RunningMachines, message->m_Sender);
    RemoveStateMachine(message->m_Sender);
    if (!m_RunningMachines.empty() || !m_StartingMachines.empty())
        return true;
    if (m_PendingMachines.empty())
    {
        SetState(DM_STATE_SUCCEEDED);
        return true;
    }
    unsigned int const id = m_PendingMachines[0];
    DmAppendUnique(&m_StartingMachines, id);
    DmEraseFirst(&m_PendingMachines, id);
    CStateMachineMessage start(RM_MSG_START_MACHINE);
    SendDelayedMessage(&start, 0.01f, id);
    return true;
}

// Inlined in FUN_06eeec50: operator new(0x29c). The parms are the TU27 mission (CreateParms
// at +0).
IDLL* CreateDestroyMission(char const* /*Name*/, unsigned int controllerID, void const* parms)
{
    pub::Controller::CCreateParms* base =
        const_cast<pub::Controller::CCreateParms*>(static_cast<pub::Controller::CCreateParms const*>(parms));
    return new (std::nothrow) CDestroyMission(&controllerID, static_cast<CRandomMissionData*>(base));
}
