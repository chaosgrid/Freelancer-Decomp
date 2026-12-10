// The "DestroyMission" controller (CDestroyMission): the random mission controller that
// CreateInstance builds. Its create parameters (CRandomMissionData) and the random mission
// loader are in RandomMission.cpp.
//
// The base class CRandomMissionObject is in RandomMissionObject.cpp; both are declared in
// RandomMissionObject.h.
//
// Retail: Content.dll.

#include "RandomMission.h"
#include "RandomMissionObject.h"
#include "RandomMissionEvents.h"
#include "Core/ContentMessageRouter.h"
#include "Common/CmnMisc.h"

#include "Bases/BaseDB.h"
#include "Core/StaticIDs.h"
#include "Core/DefaultID.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/ContentPlayerState.h"
#include "NPCs/FactionProps.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissionDB.h"
#include "RandomMissionGen.h"
#include "RandomMissionMachine.h"
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

// Only the random mission code reads it, so its place in the static-init order does not
// matter.
std::vector<unsigned int> g_RmObjectiveZones;

// =======================================================================================
// CDestroyMission (RandomMissionObject.h)
// =======================================================================================

// This file's message type. Nothing reads it; creating it only advances the generator.
unsigned int const DESTROY_MISSION_MESSAGE_TYPE = CStateMachineMessage::GenerateUniqueMessageType();

// Helpers local to this file.
namespace
{
    // The "any state" passed to CRandomMissionObject::OnStateEvent.
    int const DM_ANY_STATE = -1;

    // The router lookup of a runtime machine id; a missing id gives null, which the callers
    // then call through, as in the original.
    CRmRuntimeMachine* DmLookupMachine(unsigned int id)
    {
        CMessageHandler* const handler = g_MessageRouter->LookupHandlerByID(id);
        if (handler == nullptr)
            return nullptr;
        return static_cast<CRmRuntimeMachine*>(handler);
    }

    // Erases the first element equal to id, if any.
    void DmEraseFirst(std::vector<unsigned int>* ids, unsigned int id)
    {
        std::vector<unsigned int>::iterator it = std::find(ids->begin(), ids->end(), id);
        if (it != ids->end())
            ids->erase(it);
    }
} // namespace

// Keeps the parms (AddRef when non-null), the destination system and the first offer's type
// (no empty-list test); then runs the group's Process directly with the enter event.
// Retail: 0x06eef3d0
CDestroyMission::CDestroyMission(unsigned int const* inControllerID, CRandomMissionData* inData)
    : CRandomMissionObject(inControllerID, inData)
    , m_MissionData(inData)
{
    m_DestSystem = FindSystemInfo(&m_MissionData->DestSys);
    MissionType = m_MissionData->Offers.front()->Type;
    CSMEventData const enter(SMET_ENTER);
    CStateMachineGroup::Process(&enter);
}

// Every running machine is removed from the group, then RemoveDyingMachines runs. The members
// then die in reverse declaration order, which gives the original order (three vectors, the
// objective list, the parms holder, the base class).
// Retail: 0x06eef550
CDestroyMission::~CDestroyMission()
{
    for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
        CStateMachineGroup::RemoveStateMachine(m_RunningMachines[index]);
    RemoveDyingMachines();
}

// The first running machine's system, else that of m_DestSystem.
// Retail: 0x06eef6e0
int CDestroyMission::GetTargetSystemID()
{
    if (!m_RunningMachines.empty())
        return (int)DmLookupMachine(m_RunningMachines[0])->GetSystemID();
    return (int)m_DestSystem->GetSystemID();
}

// Retail: 0x06eef730
int CDestroyMission::GetJumpPreference()
{
    return m_MissionData->JumpPref;
}

// Retail: 0x06ea1480
bool CDestroyMission::FailOnPlayerDeath()
{
    return false;
}

// Retail: 0x06ef0480
void CDestroyMission::EndMission()
{
    for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
        DmLookupMachine(m_RunningMachines[index])->Shutdown();
    CMissionObject::EndMission();
}

// Reward is the amount the CMissionObject body splits.
// Retail: 0x06ef0460
void CDestroyMission::OnMissionSucceed()
{
    Reward = (unsigned int)m_MissionData->Reward;
    CRandomMissionObject::OnMissionSucceed();
}

// The reason text (BeginMadLib only) goes to the first player, broadcast; then the
// CRandomMissionObject body runs.
// Retail: 0x06ef02a0
void CDestroyMission::FailMission(int reason)
{
    FmtStr text;
    text.BeginMadLib(GetReasonIDs(reason));
    if (!m_PlayerStates.empty())
    {
        unsigned int const target = m_PlayerStates[0]->GetPlayerID();
        pub::Player::DisplayMissionMessage(target, text, MISSION_MSG_RANDOM_FAILURE, true);
    }
    CRandomMissionObject::FailMission(reason);
}

// Retail: 0x06ef0390
void CDestroyMission::RemoveMissionPlayer(unsigned int inPlayerID, int reason)
{
    FmtStr text;
    text.BeginMadLib(GetReasonIDs(reason));
    pub::Player::DisplayMissionMessage(inPlayerID, text, MISSION_MSG_RANDOM_FAILURE, false);
    CRandomMissionObject::RemoveMissionPlayer(inPlayerID, reason);
}

// RM_FAIL_LEFT_COMBAT_SP and RM_FAIL_DOCKED share one text.
// Retail: 0x06ef01d0
unsigned int CDestroyMission::GetReasonIDs(int reason)
{
    switch (reason)
    {
    case RM_FAIL_UNKNOWN_0: return 0x331d;
    case RM_FAIL_LEFT_GROUP: return 0x331e;
    case RM_FAIL_PLAYER_LOST_SP: return 0x331f;
    case RM_FAIL_PLAYER_LOST_MP: return 0x3320;
    case RM_FAIL_TRACTOR_LOOT_DESTROYED: return 0x3321;
    case RM_FAIL_RETURN_LOOT_DESTROYED: return 0x3322;
    case RM_FAIL_DESTROY_LOOT_LOST: return 0x3328;
    case RM_FAIL_TRACTOR_LOOT_LOST: return 0x3329;
    case RM_FAIL_RETURN_LOOT_LOST: return 0x332a;
    case RM_FAIL_LOOT_HOLDER_DIED: return 0x3323;
    case RM_FAIL_LOOT_DOCKED_ELSEWHERE: return 0x3324;
    case RM_FAIL_LEFT_COMBAT_SP: return 0x3325;
    case RM_FAIL_LEFT_COMBAT_MP: return 0x3326;
    case RM_FAIL_DOCKED: return 0x3325;
    case RM_FAIL_LOGGED_OUT: return 0x3327;
    default: return 1;
    }
}

// CreateRmRuntimeMachine builds the runtime machine for offer types 1..3; its id is appended
// to m_PendingMachines when absent.
// Retail: 0x06ef0100
void CDestroyMission::CreateRuntimeMachines()
{
    for (std::list<CRmOffer*>::iterator it = m_MissionData->Offers.begin();
         it != m_MissionData->Offers.end(); ++it)
    {
        CRmOffer* const offer = *it;
        CRmRuntimeMachine* machine = nullptr;
        offer->Mission = this;
        CreateRmRuntimeMachine(offer, &machine);
        // No null test, as in the original: an offer type outside 1..3 leaves machine null
        // and GetID is called through it.
        unsigned int const id = static_cast<CMessageHandler*>(machine)->GetID();
        AddStateMachine(machine);
        AppendUnique(&m_PendingMachines, id);
    }
}

// States: DM_STATE_BRIEF shows the title and waits 1.1 s; DM_STATE_LAUNCH creates the runtime
// machines and starts the first pending one; DM_STATE_RUNNING runs them one after another
// (RM_MSG_MACHINE_FAILED -> DM_STATE_FAILED, RM_MSG_MACHINE_SUCCEEDED -> next pending or
// DM_STATE_SUCCEEDED); DM_STATE_SUCCEEDED succeeds; DM_STATE_FAILED fails with the machine's
// reason (m_FailReason). Every handled message answers true, anything else false.
// Retail: 0x06eef740
bool CDestroyMission::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0)
    {
        using pub::Controller::Message;
        if (event->GetEventType() == SMET_CONTROLLER)
        {
            // CSMControllerEvent::ControllerID is the controller message id
            // (CRandomMissionObject::HandleMissionMessage).
            CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
            switch ((Message)controller->ControllerID)
            {
            case Message::HEARTBEAT:
                RefreshAllObjectives();
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            case Message::OBJECT_DESTROYED:
                if (m_RunningMachines.empty())
                    CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            case Message::DOCK_REQUEST:
            case Message::SHIP_LEFT_SYSTEM:
                // As in the original, the players are scanned for one with a ship and the
                // result is never read.
                for (int index = 0; index < (int)m_PlayerStates.size(); ++index)
                {
                    if (m_PlayerStates[index]->HasShip())
                        break;
                }
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            case Message::DOCK_EVENT:
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            case Message::GROUP_MEMBER_LEFT:
            {
                CRmPlayerLeftMessage left(*static_cast<unsigned int const*>(controller->DataPtr));
                for (int index = 0; index < (int)m_RunningMachines.size(); ++index)
                    SendImmediateMessage(&left, m_RunningMachines[index]);
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            }
            case Message::PLAYER_SAVE:
            {
                pub::Controller::PlayerSaveMessage const* save =
                    static_cast<pub::Controller::PlayerSaveMessage const*>(controller->DataPtr);
                if (pub::SinglePlayer() && save->PlayerID == PlayerState->GetPlayerID())
                {
                    if (m_RunningMachines.empty() || DmLookupMachine(m_RunningMachines[0])->CanSave())
                    {
                        FILE* file = save->File;
                        fprintf(file, "[RandomMission]\n");
                        fprintf(file, "type = %s\n", "DestroyMission");
                        m_MissionData->Save(file);
                    }
                }
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            }
            default:
                CRandomMissionObject::OnStateEvent(event, DM_ANY_STATE);
                return true;
            }
        }
        CStateMachineMessage const* started = RmMessageOf(this, event, RM_MSG_MACHINE_STARTED);
        if (started != nullptr)
        {
            if (m_RunningMachines.empty())
                SetState(DM_STATE_RUNNING);
            unsigned int const sender = started->Sender;
            DmEraseFirst(&m_StartingMachines, sender);
            AppendUnique(&m_RunningMachines, sender);
            return true;
        }
        if (IsRmMessage(this, event, RM_MSG_REFRESH_OBJECTIVES))
        {
            RefreshAllObjectives();
            return true;
        }
        return false;
    }

    if (state == DM_STATE_BRIEF)
    {
        if (RmIsEnterEvent(event))
        {
            MissionTitle.Destroy();
            MissionTitle = FmtStr();
            MissionOffer.Destroy();
            MissionOffer = FmtStr();
            MissionTitle.BeginMadLib(0x32fa + m_MissionData->Offers.front()->Type);
            MissionTitle.EndMadLib();
            MissionOffer = m_MissionData->Description;
            CStateMachineMessage timeout(SMM_TIMEOUT);
            SendDelayedMessageToMe(&timeout, 1.1f, SMMS_SELF, 0);
            return true;
        }
        if (IsRmMessage(this, event, SMM_TIMEOUT))
        {
            SetState(DM_STATE_LAUNCH);
            return true;
        }
        return false;
    }

    if (state == DM_STATE_LAUNCH)
    {
        if (!RmIsEnterEvent(event))
            return false;
        CreateRuntimeMachines();
        if (m_PendingMachines.empty())
            return true;

        unsigned int const id = m_PendingMachines[0];
        AppendUnique(&m_StartingMachines, id);
        DmEraseFirst(&m_PendingMachines, id);
        CStateMachineMessage start(RM_MSG_START_MACHINE);
        SendDelayedMessage(&start, 0.01f, id);
        return true;
    }

    if (state == DM_STATE_SUCCEEDED)
    {
        if (!RmIsEnterEvent(event))
            return false;
        OnMissionSucceed();
        return true;
    }

    if (state == DM_STATE_FAILED)
    {
        if (!RmIsEnterEvent(event))
            return false;
        FailMission(m_FailReason);
        return true;
    }

    if (state != DM_STATE_RUNNING)
        return false;

    CStateMachineMessage const* failed = RmMessageOf(this, event, RM_MSG_MACHINE_FAILED);
    if (failed != nullptr)
    {
        DmEraseFirst(&m_RunningMachines, failed->Sender);
        RemoveStateMachine(failed->Sender);
        m_FailReason = static_cast<CRmMachineFailedMessage const*>(failed)->Reason;
        SetState(DM_STATE_FAILED);
        return true;
    }
    CStateMachineMessage const* succeeded = RmMessageOf(this, event, RM_MSG_MACHINE_SUCCEEDED);
    if (succeeded == nullptr)
        return false;
    DmEraseFirst(&m_RunningMachines, succeeded->Sender);
    RemoveStateMachine(succeeded->Sender);
    if (!m_RunningMachines.empty() || !m_StartingMachines.empty())
        return true;
    if (m_PendingMachines.empty())
    {
        SetState(DM_STATE_SUCCEEDED);
        return true;
    }
    unsigned int const id = m_PendingMachines[0];
    AppendUnique(&m_StartingMachines, id);
    DmEraseFirst(&m_PendingMachines, id);
    CStateMachineMessage start(RM_MSG_START_MACHINE);
    SendDelayedMessage(&start, 0.01f, id);
    return true;
}

// The parms are a CRandomMissionData passed as its CCreateParms base.
IDLL* CreateDestroyMission(char const* /*Name*/, unsigned int controllerID, void const* parms)
{
    pub::Controller::CCreateParms* base =
        const_cast<pub::Controller::CCreateParms*>(static_cast<pub::Controller::CCreateParms const*>(parms));
    return new (std::nothrow) CDestroyMission(&controllerID, static_cast<CRandomMissionData*>(base));
}
