// The "DestroyMission" controller (CDestroyMission): the random mission controller that
// CreateInstance builds, its create parameters, and the random mission loader slots 3, 4, 6 and
// 7 with their helpers.
//
// The base class CRandomMissionObject is in RandomMissionObject.cpp; both are declared in
// RandomMissionObject.h.
//
// Retail: Content.dll, TU27 (06eef190-06ef2070).

#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionObject.h"
#include "Core/ContentMessageRouter.h"
#include "Common/CmnMisc.h"
#include "Common/Net.h"

#include "Bases/BaseDB.h"
#include "Core/ContentStaticIds.h"   // TU27 static IDs 06eef190..06eef370 (DAT_06fcf24c..DAT_06fcf210)
#include "Core/ContentDefaultId.h"   // TU27 06eef390 (CreateID("default") -> DAT_06fcf20c)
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

namespace
{

    // .rdata DAT_06fb7608: game units per range unit (300).
    float const RM_RANGE_SCALE = 300.0f;

    // Zone enumerator of FUN_06ef1810 (vtable 06fb782c, 0x14 bytes); the reader is unused.
    struct CRmZoneEnumerator : public pub::System::CZoneEnumerator
    {
        std::vector<unsigned int> m_Zones;            // +0x04 (alloc byte) / +0x08..+0x10

        void OnZone(unsigned int const* zoneID, INIReader* /*Reader*/) override
        {
            m_Zones.push_back(*zoneID);
        }
    };

    // The zone filter inlined in FUN_06ef0e30 / FUN_06ef0f20 / FUN_06ef1240: every zone of
    // the InZones result that System knows and whose mission_type is lawful or unlawful
    // (+0x12 / +0x13) is appended once (FUN_06f95e00).
    void CollectMissionZones(CSystemInfo* system, Vector const& position, float radius,
                             std::vector<unsigned int>* outZones)
    {
        unsigned int zoneIDs[0x100];
        // Retail leaves the count uninitialised; pub::System::InZones always writes it.
        unsigned int count = 0;
        pub::System::InZones(system->m_SystemID, position, radius, zoneIDs, 0x100, count);
        for (unsigned int index = 0; index < count; ++index)
        {
            SystemZone* zone = system->FindZone(zoneIDs[index]);
            if (zone != nullptr && (zone->m_Lawful || zone->m_Unlawful))
                RmInsertUnique(outZones, zoneIDs[index]);
        }
    }

    // The population filter inlined twice in FUN_06ef1810: every populating group except
    // 0x62e8 that OfferGroup feels at or below -0.2 (DAT_06fb75e0; greater and unordered skip)
    // is appended once (FUN_06f95e00). pub::Zone::GetPopulation's result is not tested.
    void CollectHostileGroups(unsigned int zoneID, int offerGroup,
                              std::vector<unsigned int>* outGroups)
    {
        WeightedVector<unsigned int> const* population = nullptr;
        pub::Zone::GetPopulation(zoneID, population);
        unsigned int const offerGroupID = (unsigned int)offerGroup;
        for (std::vector<std::pair<unsigned int, float>>::const_iterator it =
                 population->m_Items.begin();
             it != population->m_Items.end(); ++it)
        {
            // TODO: which reputation group 0x62e8 is (an id constant in the listing).
            if (it->first == 0x62e8)
                continue;
            // Retail keeps the previous stack value when GetReputation fails (-4, unknown
            // group) without writing it; the port starts from 0.
            float feeling = 0.0f;
            pub::Reputation::GetReputation(offerGroupID, it->first, feeling);
            if (feeling < -0.2f || feeling == -0.2f)
                RmInsertUnique(outGroups, it->first);
        }
    }

    // The random pick inlined in FUN_06ef15b0 and FUN_06ef1810, the same expression as
    // FUN_06f4d200 (signed division).
    unsigned int PickRandomID(std::vector<unsigned int> const& ids)
    {
        int const count = (int)ids.size();
        int index = 0;
        if (count - 1 != 0)
            index = (std::rand() * count) / 32768;
        return ids[index];
    }
}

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

// FUN_06ef00d0.
bool CContentPlayerState::HasShip() const
{
    return m_ShipObject != nullptr;
}

// Inlined in FUN_06eeec50: operator new(0x29c). The parms are the TU27 mission (CreateParms
// at +0).
IDLL* CreateDestroyMission(char const* /*Name*/, unsigned int controllerID, void const* parms)
{
    pub::Controller::CCreateParms* base =
        const_cast<pub::Controller::CCreateParms*>(static_cast<pub::Controller::CCreateParms const*>(parms));
    return new (std::nothrow) CDestroyMission(&controllerID, static_cast<CRandomMissionData*>(base));
}

// =======================================================================================
// CRandomMissionData
// =======================================================================================

// FUN_06ef0600 (cdecl): operator new(0x88); always returns true, *OutMission 0 on failure.
bool CRandomMissionData::Create(CRandomMissionData** outMission)
{
    *outMission = new (std::nothrow) CRandomMissionData();
    return true;
}

// FUN_06ef06d0 (deleting dtor FUN_06ef0550, thunk LAB_06ef2060). The list, tree path and
// base (~FmtStr +0x24) then die in the port's member order.
CRandomMissionData::~CRandomMissionData()
{
    if (m_ObjectiveZone != 0)
    {
        std::vector<unsigned int>::iterator it =
            std::find(g_RmObjectiveZones.begin(), g_RmObjectiveZones.end(), m_ObjectiveZone);
        if (it != g_RmObjectiveZones.end())
            g_RmObjectiveZones.erase(it);
    }
    for (std::list<CRmOffer*>::iterator it = m_Offers.begin(); it != m_Offers.end(); ++it)
        (*it)->Release();
}

// FUN_06ef0810. The tree path is not saved.
void CRandomMissionData::Save(FILE* file)
{
    CRmMissionDataBase::Save(file);
    fprintf(file, "enemy_group = %u\n", m_EnemyGroup);
    fprintf(file, "dest_sys = %u\n", m_DestSys);
    fprintf(file, "objective_pos = %g,%g,%g\n", (double)m_ObjectivePos.x,
            (double)m_ObjectivePos.y, (double)m_ObjectivePos.z);
    fprintf(file, "objective_zone = %u\n", m_ObjectiveZone);
    fprintf(file, "random_seed = %u\n", m_RandomSeed);
    fprintf(file, "\n");
}

// LAB_06ef0890. The base's result is not read. The position values are read as integers
// (FILD). FUN_06f937c0 appends the zone; the find that follows it in retail has no effect.
void CRandomMissionData::LoadValue(INIReader* reader)
{
    CRmMissionDataBase::LoadValue(reader);
    if (reader->IsValue("enemy_group"))
    {
        m_EnemyGroup = (unsigned int)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("dest_sys"))
    {
        m_DestSys = (unsigned int)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("objective_pos"))
    {
        m_ObjectivePos = {(float)reader->GetValueInt(0),
                        (float)reader->GetValueInt(1),
                        (float)reader->GetValueInt(2)};
        return;
    }
    if (reader->IsValue("objective_zone"))
    {
        m_ObjectiveZone = (unsigned int)reader->GetValueInt(0);
        if (std::find(g_RmObjectiveZones.begin(), g_RmObjectiveZones.end(), m_ObjectiveZone) ==
            g_RmObjectiveZones.end())
            g_RmObjectiveZones.insert(g_RmObjectiveZones.end(), m_ObjectiveZone);
        return;
    }
    if (reader->IsValue("random_seed"))
        m_RandomSeed = (unsigned int)reader->GetValueInt(0);
}

// =======================================================================================
// CRandomMissionLoader -- TU27 slots and helpers
// =======================================================================================

// FUN_06ef09c0. The argument is not read (Load passes 1, CreateMission 0). srand(m_RandomSeed)
// makes the tree walk repeat the saved mission. 2 when the offer list is still empty, else 0.
int CRandomMissionLoader::FinalizeMission(int /*Unused*/)
{
    int result = 0;
    RmOfferQuery query;
    query.offerGroup = m_Mission->m_OfferGroup;
    query.enemyGroup = m_Mission->m_EnemyGroup;
    query.reward = m_Mission->m_Reward;
    query.repReward = m_Mission->m_RepReward;
    query.repHit = m_Mission->m_RepHit;
    query.offerBase = m_Mission->m_OfferBase;
    query.difficulty = m_Mission->m_Difficulty;
    query.objectiveZone = m_Mission->m_ObjectiveZone;
    query.objectivePos = m_Mission->m_ObjectivePos;
    query.playerID = m_Mission->m_PlayerID;
    query.destSys = m_Mission->m_DestSys;

    RmRef<CRmOffer> offer;
    std::srand(m_Mission->m_RandomSeed);
    // DAT_06fcf25c vtable +0xc.
    if (g_RandomMissionGenerator->BuildOffer(&query, offer.GetAddress(), &m_Mission->m_TreePath))
    {
        m_Mission->m_Offers.push_back(offer.Get());           // FUN_06f1e390 at the end
        offer->AddRef();
        m_Mission->m_Description = offer->m_Text;                 // FmtStr::operator= (offer +0x3c)
    }

    if (m_Mission->m_Offers.empty())
        result = 2;
    return result;
}

// LAB_06ef0b00. The new mission is not null-tested; *OutMission gets it without an AddRef.
bool CRandomMissionLoader::Load(INIReader* reader, CRandomMissionData** outMission,
                                unsigned int playerID)
{
    bool loaded = false;
    INIReader::State savedState;
    reader->GetState(savedState);
    reader->Reset();

    if (m_Mission != nullptr)
    {
        m_Mission->Release();
        m_Mission = nullptr;
    }
    CRandomMissionData::Create(&m_Mission);
    m_Mission->m_PlayerID = playerID;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("RandomMission"))
            continue;
        while (reader->ReadValue())
            m_Mission->LoadValue(reader);
        loaded = FinalizeMission(1) == 0;
    }

    reader->SetState(savedState);
    *outMission = m_Mission;
    return loaded;
}

// FUN_06ef0be0. The title uses the LOADER's mission's system (retail reads [this + 8], not the
// argument). +0x58 (IconTextureId) carries the reward and +0x5c (Filter) the player; OfferId
// and OfferKind are not written.
void CRandomMissionLoader::GetOfferDescription(CRandomMissionData const* inMission,
                                               MissionVendorOfferDescription* outDescription)
{
    outDescription->baseID = inMission->m_OfferBase;
    outDescription->missionClass =
        (unsigned int)inMission->m_Offers.front()->m_Type + 1;

    outDescription->title.BeginMadLib(0x734);
    outDescription->title.AppendSystem(m_Mission->m_DestSys);
    outDescription->title.EndMadLib();

    outDescription->description.BeginMadLib(0x72a);
    // Retail reuses the argument slot for the name id; GetGroupName always writes it.
    unsigned int groupNameID = 0;
    pub::Reputation::GetGroupName((unsigned int)inMission->m_OfferGroup, groupNameID);
    outDescription->description.AppendString(groupNameID);
    outDescription->description.EndMadLib();

    outDescription->briefing = inMission->m_Description;
    outDescription->iconTextureID = (unsigned int)inMission->m_Reward;
    outDescription->filter = inMission->m_PlayerID;
}

// FUN_06ef0c90. The route is walked one connection at a time (TU41 FUN_06f29c10 /
// FUN_06f2a240); a missing hop or a gate locked for the player or everybody (TU53
// FUN_06f6d2b0) blocks it.
bool CRandomMissionLoader::IsRouteBlocked(unsigned int fromSystem, unsigned int toSystem,
                                          unsigned int playerID)
{
    if (fromSystem == toSystem)
        return false;
    if (fromSystem == 0 || toSystem == 0 || playerID == 0)
        return true;

    bool blocked = false;
    std::vector<unsigned int> lockedGates;
    CollectContentGateLocks(playerID, lockedGates);
    unsigned int current = fromSystem;
    while (current != toSystem)
    {
        unsigned int const connection =
            GetNextHopConnectionObject(current, toSystem, m_Mission->m_JumpPref);
        if (connection == 0)
        {
            blocked = true;
            break;
        }
        if (std::find(lockedGates.begin(), lockedGates.end(), connection) != lockedGates.end())
        {
            blocked = true;
            break;
        }
        GetConnectionGotoSystem(current, connection, &current);
    }
    return blocked;
}

// LAB_06ef0dc0.
bool CRandomMissionLoader::CanAccept(CRandomMissionData const* /*Unused*/, FmtStr* outReason,
                                     int* outCode)
{
    bool blocked = false;
    // Retail's slot holds the pushed ECX until pub::GetSystem writes it.
    unsigned int offerSystem = 0;
    pub::GetSystem(offerSystem, m_Mission->m_OfferBase);
    if (offerSystem == m_Mission->m_DestSys)
        return !blocked;

    blocked = IsRouteBlocked(offerSystem, m_Mission->m_DestSys, m_Mission->m_PlayerID);
    if (blocked)
    {
        outReason->BeginMadLib(0x740);
        outReason->EndMadLib();
        *outCode = 2;
    }
    return !blocked;
}

// FUN_06ef0e30. Returns on Range <= 0 and unordered (DAT_06fb444c).
void CRandomMissionLoader::CollectZonesInRange(unsigned int /*PlayerId*/, CSystemInfo* system,
                                               Vector const* position, float range,
                                               std::vector<unsigned int>* outZones)
{
    if (!(range > 0.0f))
        return;
    CollectMissionZones(system, *position, range * RM_RANGE_SCALE, outZones);
}

// FUN_06ef0f20. Range > 10 (DAT_06fb7614). For every trade lane within Range * 300
// (FUN_06f767d0) the nearer end is the entry and the other the exit; the exit is searched
// again with the range left (the recursion also runs when it is <= 0 and returns at once).
void CRandomMissionLoader::CollectZonesAlongTradeLanes(unsigned int playerID,
                                                       CSystemInfo* system,
                                                       Vector const* position, float range,
                                                       std::vector<unsigned int>* outZones)
{
    if (!(range > 10.0f))
        return;

    std::vector<TradeLane*> lanes;
    system->FindTradeLanesNear(position, range * RM_RANGE_SCALE, &lanes);
    for (std::vector<TradeLane*>::iterator laneIt = lanes.begin(); laneIt != lanes.end();
         ++laneIt)
    {
        TradeLane const* lane = *laneIt;
        Vector const& start = lane->startPosition;
        Vector const& end = lane->endPosition;
        // Retail builds Start - End (FUN_06eb7810) and never reads it.

        // Each difference is stored as a float; the sums of squares (z, y, x order) are
        // stored as floats too.
        float const startDx = start.x - position->x;
        float const startDy = start.y - position->y;
        float const startDz = start.z - position->z;
        float const startDistSq = (float)(
            (double)startDz * startDz + (double)startDy * startDy +
            (double)startDx * startDx);
        float const endDx = end.x - position->x;
        float const endDy = end.y - position->y;
        float const endDz = end.z - position->z;
        float const endDistSq = (float)(
            (double)endDz * endDz + (double)endDy * endDy +
            (double)endDx * endDx);


        // The start only when strictly nearer; unordered takes the end branch.
        float distance = 0.0f;
        Vector exit;
        if (startDistSq < endDistSq)
        {
            ContentMathEngine()->Sqrt(distance, startDistSq);
            exit = end;
        }
        else
        {
            ContentMathEngine()->Sqrt(distance, endDistSq);
            exit = start;
        }

        if (!(distance > 0.0f))
            continue;
        double const remaining = (double)range -
                                 (double)distance / RM_RANGE_SCALE - 10.0;
        if (!(remaining > 0.0))
            continue;

        // DAT_06fb7610: the recursion gets the float, the compare uses the unrounded value.
        double const exitRangeExact = remaining - 10.0;
        float const exitRange = (float)exitRangeExact;
        if (exitRangeExact > 0.0)
            CollectMissionZones(system, exit, exitRange * RM_RANGE_SCALE, outZones);

        CollectZonesAlongTradeLanes(playerID, system, &exit, exitRange, outZones);
        CollectZonesThroughJumps(playerID, system, &exit, exitRange, outZones);
    }
}

// FUN_06ef1240. Range > 45 (DAT_06fb7618). For every usable jump the far system is loaded
// (FUN_06f4d5e0) and its jump back (ObjectId == gotoObject) is the arrival point, searched
// again with the range left.
void CRandomMissionLoader::CollectZonesThroughJumps(unsigned int playerID, CSystemInfo* system,
                                                    Vector const* position, float range,
                                                    std::vector<unsigned int>* outZones)
{
    if (!(range > 45.0f))
        return;

    // Retail builds an empty std::list (FUN_06f93790; 0xc-byte node, so a 4-byte element)
    // and never uses it; unsigned int stands in for the unknowable element type.
    std::list<unsigned int> unusedList;

    // TU48 FUN_06f50650 (no null test) +0x58, 0 = any jump type.
    unsigned int offerGroupID = (unsigned int)m_Mission->m_OfferGroup;
    int const jumpPreference = GetFactionProps(&offerGroupID)->m_JumpPreference;

    for (unsigned int jumpIndex = 0; jumpIndex < system->m_Jumps.size(); ++jumpIndex)
    {
        SystemJump const jump = system->m_Jumps[jumpIndex];

        float const dx = position->x - jump.position.x;
        float const dy = position->y - jump.position.y;
        float const dz = position->z - jump.position.z;
        double const distanceExact =
            std::sqrt((double)dz * dz + (double)dy * dy +
                      (double)dx * dx);
        float const distance = (float)distanceExact;
        if (!(distanceExact > 0.0))
            continue;
        if (jumpPreference != 0 && jumpPreference != jump.type)
            continue;

        double const remainingExact = (double)range -
                                      (double)distance / RM_RANGE_SCALE - 45.0;
        float const remaining = (float)remainingExact;
        if (!(remainingExact > 0.0))
            continue;

        // TU53 FUN_06f6ce90: the gate locked for this player or for everybody.
        if (IsContentGateLocked(&playerID, &jump.gotoObject))
            continue;

        CSystemInfo* target = FindSystemInfo(&jump.gotoSystem);
        RegisterRmDestSystem(target->m_SystemID);

        bool found = false;
        Vector arrival;
        arrival = {1e10f, 1e10f, 1e10f};                          // 0x501502f9
        for (unsigned int backIndex = 0; backIndex < target->m_Jumps.size(); ++backIndex)
        {
            if (target->m_Jumps[backIndex].objectID == jump.gotoObject)
            {
                arrival = target->m_Jumps[backIndex].position;
                found = true;
                break;
            }
        }
        if (!found)
            continue;
        // DAT_06fb781c: equal skips, unordered goes on.
        if (arrival.x == 1e10f || arrival.y == 1e10f || arrival.z == 1e10f)
            continue;

        double const arrivalRangeExact = (double)remaining - 10.0;
        float const arrivalRange = (float)arrivalRangeExact;
        if (arrivalRangeExact > 0.0)
            CollectMissionZones(target, arrival, arrivalRange * RM_RANGE_SCALE, outZones);

        CollectZonesAlongTradeLanes(playerID, target, &arrival, arrivalRange, outZones);
        CollectZonesThroughJumps(playerID, target, &arrival, arrivalRange, outZones);
    }
}

// FUN_06ef15b0. A candidate survives when it is not already an objective and the offering
// faction's legality (TU48 record +0x94) matches the zone's mission_type. 0 when none
// survives or the picked zone's route is blocked.
unsigned int CRandomMissionLoader::PickObjectiveZone(unsigned int playerID, CSystemInfo* system,
                                                     Vector const* position, float range)
{
    RegisterRmDestSystem(system->m_SystemID);
    std::vector<unsigned int> zones;
    unsigned int picked = 0;

    float const searchRange = range - 10.0f;
    CollectZonesInRange(playerID, system, position, searchRange, &zones);
    CollectZonesAlongTradeLanes(playerID, system, position, searchRange, &zones);
    CollectZonesThroughJumps(playerID, system, position, searchRange, &zones);

    std::vector<unsigned int>::iterator it = zones.begin();
    while (it != zones.end())
    {
        unsigned int zoneSystemID = pub::Zone::GetSystem(*it);
        SystemZone* zone = FindSystemInfo(&zoneSystemID)->FindZone(*it);
        bool keep = false;
        if (std::find(g_RmObjectiveZones.begin(), g_RmObjectiveZones.end(), *it) ==
            g_RmObjectiveZones.end())
        {
            // TU48 FUN_06f50650 (no null test), looked up twice.
            unsigned int offerGroupID = (unsigned int)m_Mission->m_OfferGroup;
            if (GetFactionProps(&offerGroupID)->m_Legality == FACTION_LEGALITY_LAWFUL &&
                zone->m_Lawful)
                keep = true;
            else if (GetFactionProps(&offerGroupID)->m_Legality == FACTION_LEGALITY_UNLAWFUL &&
                     zone->m_Unlawful)
                keep = true;
        }
        if (keep)
            ++it;
        else
            it = zones.erase(it);
    }

    if (!zones.empty())
    {
        picked = PickRandomID(zones);
        if (IsRouteBlocked(system->m_SystemID, pub::Zone::GetSystem(picked), playerID))
            picked = 0;
    }
    return picked;
}

// FUN_06ef1810. Hostile groups of the zones within 7500 (DAT_06fb761c), else of every zone
// of the system; -1 when there is none.
unsigned int CRandomMissionLoader::PickEnemyGroup(CSystemInfo* system, Vector const* position,
                                                  int offerGroup)
{
    RegisterRmDestSystem(system->m_SystemID);
    std::vector<unsigned int> groups;

    unsigned int zoneIDs[0x100];
    unsigned int count = 0;
    pub::System::InZones(system->m_SystemID, *position, 7500.0f, zoneIDs, 0x100, count);
    for (unsigned int index = 0; index < count; ++index)
        CollectHostileGroups(zoneIDs[index], offerGroup, &groups);

    if (groups.empty())
    {
        CRmZoneEnumerator enumerator;
        unsigned int systemID = system->m_SystemID;
        pub::System::EnumerateZones(systemID, enumerator);
        for (std::vector<unsigned int>::iterator it = enumerator.m_Zones.begin();
             it != enumerator.m_Zones.end(); ++it)
        {
            CollectHostileGroups(*it, offerGroup, &groups);
        }
    }

    if (groups.empty())
        return 0xffffffff;
    return PickRandomID(groups);
}

// LAB_06ef1c70. The new mission is not null-tested. The search starts at the base's dock
// object (FUN_06eac0c0 -> FUN_06eac4d0, no null test) in the player's system with range 90,
// in multiplayer 90 + 30 per other player there, at most 300 (<= and unordered keep it). No
// zone -> 3, no enemy group -> 1, else FinalizeMission's 0 / 2. *OutMission = the mission in
// every case (no AddRef).
int CRandomMissionLoader::CreateMission(RmMissionRequest const* request,
                                        CRandomMissionData** outMission)
{
    int const noObjective = RM_CREATE_NO_OBJECTIVE;
    if (m_Mission != nullptr)
    {
        m_Mission->Release();
        m_Mission = nullptr;
    }
    CRandomMissionData::Create(&m_Mission);
    m_Mission->m_RandomSeed = (unsigned int)std::rand();
    std::srand(m_Mission->m_RandomSeed);
    m_Mission->m_PlayerID = request->playerID;
    m_Mission->m_OfferBase = request->offerBase;
    m_Mission->m_OfferGroup = request->offerGroup;
    m_Mission->m_Difficulty = request->difficulty;
    m_Mission->m_Reward = (int)RmDifficultyToMoney(m_Mission->m_Difficulty);
    m_Mission->m_RepReward = 0.15f;
    m_Mission->m_RepHit = -0.15f;

    // Retail's local is uninitialised when the base has no dock object.
    Vector dockPosition = {};
    FindContentBaseInfo(&m_Mission->m_OfferBase)->FindDockObject(&dockPosition);

    CSystemInfo* system = FindContentPlayerState(m_Mission->m_PlayerID)->GetSystemRecord();
    RegisterRmDestSystem(system->m_SystemID);

    float range = 90.0f;                                            // 0x42b40000
    if (!pub::SinglePlayer())
    {
        // FUN_06f78ee0 = &m_SystemInfo +0xb8 (the players); a null begin counts 0.
        int const otherPlayers = (int)(
            FindContentPlayerState(m_Mission->m_PlayerID)->GetSystemRecord()->m_Players.size()) - 1;
        double scaled = (double)otherPlayers * 30.0 + 90.0; // DAT_06fb7828/7824
        if (scaled > 300.0)                                             // DAT_06fb7820
            scaled = 300.0;
        range = (float)scaled;
    }

    unsigned int const zone = PickObjectiveZone(m_Mission->m_PlayerID, system, &dockPosition, range);
    if (zone == 0)
    {
        *outMission = m_Mission;
        return noObjective;
    }

    RmInsertUnique(&g_RmObjectiveZones, zone);
    m_Mission->m_DestSys = pub::Zone::GetSystem(zone);
    CSystemInfo* destSystem = FindSystemInfo(&m_Mission->m_DestSys);
    m_Mission->m_ObjectiveZone = zone;
    m_Mission->m_ObjectivePos = pub::Zone::GetPos(zone);
    m_Mission->m_EnemyGroup = PickEnemyGroup(destSystem, &m_Mission->m_ObjectivePos, m_Mission->m_OfferGroup);
    if (m_Mission->m_EnemyGroup == 0xffffffff)
    {
        unsigned int baseSystemID = 0;
        pub::GetSystem(baseSystemID, m_Mission->m_OfferBase);
        CSystemInfo* baseSystem = FindSystemInfo(&baseSystemID);
        if (baseSystem == nullptr)
        {
            m_Mission->m_EnemyGroup = 0xffffffff;
        }
        else
        {
            Vector origin;
            origin = {0.0f, 0.0f, 0.0f};
            m_Mission->m_EnemyGroup = PickEnemyGroup(baseSystem, &origin, m_Mission->m_OfferGroup);
        }
    }

    if (m_Mission->m_EnemyGroup != 0xffffffff)
    {
        int const result = FinalizeMission(0);
        *outMission = m_Mission;
        return result;
    }
    *outMission = m_Mission;
    return RM_CREATE_NO_ENEMY_GROUP;
}
