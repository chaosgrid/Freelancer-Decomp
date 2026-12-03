// The random-mission runtime machine and the runtime slots of the offer components, declared
// in RandomMissionMachine.h, RandomMissionOffer.h and RandomMissionRuntime.h.
//
// The vignette machine's state machine is in RandomMissionVignette.cpp.
//
// Retail: Content.dll, TU61.

#include "Core/StaticIDs.h"       // TU61's 16 static-init thunks
#include "Core/DefaultID.h"       // TU61 LAB_06f84260: CreateID("default") -> DAT_06fd3bc4

#include "RandomMissions/RandomMissionMachine.h"

#include "Core/ContentInternal.h"        // SubtractVectors
#include "SpaceSupport/SpacePop.h"     // the SpacePop flag and sphere accessors
#include "Core/ContentMessageRouter.h"   // g_MessageRouter (DAT_06fcf254)
#include "Core/ContentPlayerState.h"     // CContentPlayerState
#include "SpaceSupport/DockQueues.h"             // PlaceFormationBlocks
#include "Encounters/Formations.h"             // FindFormation
#include "Comms/Gcs.h"                    // MakeVoiceLineName
#include "Guides/Guides.h"                 // CGuideDesc
#include "Missions/MissionObject.h"          // CreateMissionObjective, CNNObjectiveType7
#include "Missions/MissionObjList.h"         // CreateObjListDirective, CObjListStayInRange, CObjListGotoVec
#include "NPCs/ContentSpaceObj.h"                // CContentSpaceObj::GetPosition
#include "NPCs/NpcNames.h"               // NpcNameRequest, BuildNpcName, Create*Reputation
#include "NPCs/ContentNpcShip.h"                // CContentNpcShip, ApplyNpcShipArchByID, ApplyNpcShipFaction
#include "Core/ContentRef.h"              // RefHandle
#include "Encounters/RandomEncounters.h"       // RmKillableSolar, RmCriticalLoot
#include "RandomMissions/RandomMissionObject.h"    // CRandomMissionObject
#include "SpaceSupport/SpacePaths.h"             // BuildNNPath
#include "Universe/SystemInfo.h"             // CSystemInfo, FindSystemInfo
#include "Common/Csys.h"            // Transform (pub::SpaceObj::GetEmptyPos)
#include "Common/CmnMisc.h"            // SUBOBJ_ID_NONE
#include "Common/NewCharDB.h"         // pub::StateGraph::GetStateGraph
#include "Common/PubAI.h"             // SetZoneBehaviorParams, SetPersonalityParams
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"         // SolarInfo, LootInfo, CreateSolar, CreateLoot
#include "Resources/StringIDs.h"

#include <cstdlib>
#include <cstring>

// =======================================================================================
// CRmObjective (vtable 06fbc6d8)
// =======================================================================================

// FUN_06f85440: operator new(0x48); a failed new returns null.
CRmObjective* CRmObjective::Clone() const
{
    return new CRmObjective(*this);
}

// LAB_06ee9e10 (ICF).
int CRmObjective::GetType() const
{
    return 1;
}

// LAB_06f85590. The factory's out-parameter is the argument slot of InMission (overwritten;
// type 7 always builds).
CMissionObjective* CRmObjective::CreateMissionObjective(CMissionObject* inMission,
                                                        CRmRuntimeMachine* machine)
{
    CMissionObjective* created = nullptr;
    ::CreateMissionObjective(NNOBJ_TYPE7, inMission, &created);
    created->m_Objective.type = (unsigned int)m_ObjectiveType;
    IRmTextParamSource* source = nullptr;
    if (machine != nullptr)
        source = machine;
    static_cast<CNNObjectiveType7*>(created)->m_Text = *Build(source);
    created->m_Hidden = 0;
    return created;
}

// LAB_06ea1470 (ICF).
bool CRmObjective::GetPosition(Vector* /*Out*/)
{
    return false;
}

// LAB_06f85580.
void CRmObjective::SetPosition(Vector /*InPosition*/)
{
}

// LAB_06ea1470 (ICF).
bool CRmObjective::GetSystemID(unsigned int* /*Out*/)
{
    return false;
}

// =======================================================================================
// CRmObjectiveType2 (vtable 06fbc710)
// =======================================================================================

// FUN_06f855f0; the VC6 vector operator= is inlined.
CRmObjectiveType2::CRmObjectiveType2(CRmParamText const* source)
{
    m_StrID = source->m_StrID;
    if (&m_Params != &source->m_Params)
        m_Params = source->m_Params;
}

// LAB_06f860a0.
FmtStr* CRmObjectiveType2::Build(IRmTextParamSource* source)
{
    if (m_Text.m_MadLibID == 0)
    {
        m_Text.BeginMadLib((unsigned int)m_StrID);
        for (std::vector<int>::iterator param = m_Params.begin(); param != m_Params.end(); ++param)
            source->GetTextParam(*param, &m_Text);
        m_Text.EndMadLib();
        FmtStr::NavMarker marker;
        marker.systemID = m_MarkerSystemID;
        marker.field04 = m_MarkerValue;
        marker.position = m_MarkerPosition;
        m_Text.AppendNavMarker(marker);
    }
    return &m_Text;
}

// FUN_06f85790: operator new(0x5c); null when new fails.
CRmObjective* CRmObjectiveType2::Clone() const
{
    return new CRmObjectiveType2(*this);
}

// LAB_06ee9660 (ICF).
int CRmObjectiveType2::GetType() const
{
    return 2;
}

// LAB_06f86060.
bool CRmObjectiveType2::GetPosition(Vector* out)
{
    *out = m_MarkerPosition;
    return true;
}

// LAB_06f86080.
void CRmObjectiveType2::SetPosition(Vector inPosition)
{
    m_MarkerPosition = inPosition;
}

// LAB_06f858b0.
bool CRmObjectiveType2::GetSystemID(unsigned int* out)
{
    *out = m_MarkerSystemID;
    return true;
}

// LAB_06f86030.
void CRmObjectiveType2::SetMarker(unsigned int inSystemID, int inValue, Vector inPosition)
{
    m_MarkerSystemID = inSystemID;
    m_MarkerValue = inValue;
    m_MarkerPosition = inPosition;
}

// =======================================================================================
// CRmObjectiveType3 (vtable 06fbc73c)
// =======================================================================================

// FUN_06f858c0; the base part is inline.
CRmObjectiveType3::CRmObjectiveType3(CRmParamText const* source)
{
    m_StrID = source->m_StrID;
    if (&m_Params != &source->m_Params)
        m_Params = source->m_Params;
}

// FUN_06f85f60. Players is not null-tested.
CRmObjectiveType3::~CRmObjectiveType3()
{
    for (std::vector<unsigned int>::iterator id = m_IDs.begin(); id != m_IDs.end(); ++id)
    {
        for (std::vector<CContentPlayerState*>::iterator player = m_Players->begin();
             player != m_Players->end(); ++player)
            pub::Player::MarkObj((*player)->m_PlayerID, *id, 0);
    }
}

// FUN_06f85aa0: operator new(0x70).
CRmObjective* CRmObjectiveType3::Clone() const
{
    return new CRmObjectiveType3(*this);
}

// LAB_06f5e540 (ICF).
int CRmObjectiveType3::GetType() const
{
    return 3;
}

// LAB_06f85d90. The text is reset so the next Build rebuilds it.
void CRmObjectiveType3::SetTargets(std::vector<unsigned int> const* inIDs,
                                   std::vector<CContentPlayerState*>* inPlayers,
                                   unsigned int inSystemID, Vector inPosition)
{
    m_MarkerPosition = inPosition;
    m_MarkerSystemID = inSystemID;
    m_MarkerValue = 0;
    m_Players = inPlayers;
    m_Text.Destroy();
    m_Text = FmtStr();
    for (std::vector<unsigned int>::iterator id = m_IDs.begin(); id != m_IDs.end(); ++id)
    {
        for (std::vector<CContentPlayerState*>::iterator player = inPlayers->begin();
             player != inPlayers->end(); ++player)
            pub::Player::MarkObj((*player)->m_PlayerID, *id, 0);
    }
    if (&m_IDs != inIDs)
        m_IDs = *inIDs;
    for (std::vector<unsigned int>::const_iterator id = inIDs->begin(); id != inIDs->end(); ++id)
    {
        for (std::vector<CContentPlayerState*>::iterator player = inPlayers->begin();
             player != inPlayers->end(); ++player)
            pub::Player::MarkObj((*player)->m_PlayerID, *id, 1);
    }
}

// LAB_06f85c40.
void CRmObjectiveType3::SetTargetRecords(CRmRecordList* records,
                                         std::vector<CContentPlayerState*>* inPlayers,
                                         unsigned int mask, unsigned int inSystemID,
                                         Vector inPosition)
{
    std::vector<unsigned int> found;
    found.reserve(records->m_Records.size());
    for (std::list<CRmSpawnRecord*>::iterator it = records->m_Records.begin();
         it != records->m_Records.end(); ++it)
    {
        CRmSpawnRecord* const record = *it;
        if ((record->m_Flags & mask) != 0 && record->m_State == RM_RECORD_ALIVE)
            found.push_back(record->m_ObjectID);
    }
    SetTargets(&found, inPlayers, inSystemID, inPosition);
}

// =======================================================================================
// CRmObjectiveType4 (vtable 06fbc770)
// =======================================================================================

namespace
{
    // The "away from the origin" test, inlined three times: per coordinate, a square greater
    // than 1.0 (DAT_06fb5810) or unordered is away.
    bool RmIsAwayFromOrigin(Vector const& at)
    {
        double const x = at.x;
        double const y = at.y;
        double const z = at.z;
        return !(x * x <= 1.0) || !(y * y <= 1.0) || !(z * z <= 1.0);
    }
}

// LAB_06f86230.
FmtStr* CRmObjectiveType4::Build(IRmTextParamSource* source)
{
    if (m_Text.m_MadLibID != 0)
        return &m_Text;

    m_Text.BeginMadLib((unsigned int)m_StrID);
    for (std::vector<int>::iterator param = m_Params.begin(); param != m_Params.end(); ++param)
        source->GetTextParam(*param, &m_Text);
    m_Text.EndMadLib();
    if (RmIsAwayFromOrigin(m_MarkerPosition))
    {
        FmtStr::NavMarker marker;
        marker.systemID = m_MarkerSystemID;
        marker.field04 = m_MarkerValue;
        marker.position = m_MarkerPosition;
        m_Text.AppendNavMarker(marker);
    }
    m_Text.AppendInt((unsigned int)m_Seconds);
    return &m_Text;
}

// LAB_06f25080 (ICF).
int CRmObjectiveType4::GetType() const
{
    return 4;
}

// LAB_06f861c0.
bool CRmObjectiveType4::GetPosition(Vector* out)
{
    if (!RmIsAwayFromOrigin(m_MarkerPosition))
        return false;
    *out = m_MarkerPosition;
    return true;
}

// LAB_06f86120.
void CRmObjectiveType4::SetCountdown(int inSeconds, unsigned int inSystemID, int inValue,
                                     Vector inPosition)
{
    m_Text.Destroy();
    m_Text = FmtStr();
    if (RmIsAwayFromOrigin(inPosition))
    {
        m_MarkerSystemID = inSystemID;
        m_MarkerValue = inValue;
        m_MarkerPosition = inPosition;
    }
    m_Seconds = inSeconds;
}

// =======================================================================================
// CRmRuntimeMachine helpers
// =======================================================================================

// FUN_06f8a570: mission slot 29.
std::vector<CContentPlayerState*>* CRmRuntimeMachine::GetMissionPlayers()
{
    return m_Mission->GetPlayerStates();
}

// FUN_06f8a580: mission slot 30.
std::map<unsigned int, CContentPlayerState*>* CRmRuntimeMachine::GetMissionPlayerMap()
{
    return m_Mission->GetPlayerStateMap();
}

// =======================================================================================
// CRmConversationMessage (vtable 06fbc6d0)
// =======================================================================================

// Inlined in FUN_06f84f10.
CRmConversationMessage::CRmConversationMessage(CRmConversationBase* source)
    : CStateMachineMessage(RM_MSG_CONVERSATION)
    , m_Conversation(source->Clone())
{
}

// FUN_06f87dc0.
CRmConversationMessage::~CRmConversationMessage()
{
    if (m_Conversation != nullptr)
        delete m_Conversation;
}

// FUN_06f87e10: StateMachineMessage::operator new(0x20). No null test: a failed new reads
// +0x1c of null.
CStateMachineMessage* CRmConversationMessage::Clone() const
{
    CRmConversationMessage* const copy = new CRmConversationMessage(*this);
    copy->m_Conversation = copy->m_Conversation->Clone();
    return copy;
}

// =======================================================================================
// CRmOfferComponent slots 5-7 (vtable 06fbc6ac) and the slot 7 overrides
// =======================================================================================

// FUN_06f84f10. The message carries a clone of the conversation; its dtor deletes it.
void CRmOfferComponent::SendConversations(int trigger, CRmRuntimeMachine* machine,
                                          CContentPlayerState* player)
{
    for (std::list<CRmConversation>::iterator it = m_Conversations.begin();
         it != m_Conversations.end(); ++it)
    {
        CRmConversation* conversation = &*it;
        if (conversation->GetTrigger() != trigger)
            continue;
        PrepareConversation(conversation, machine, player);
        CRmConversationMessage message(conversation);
        unsigned int const target = static_cast<CMessageHandler*>(machine)->GetID();
        SendDelayedMessage(&message, conversation->GetDelay(), target);
    }
}

// LAB_06f85020. Retail resolves with bSpeaker 1 first, then 0.
void CRmOfferComponent::PrepareConversation(CRmConversation* conversation,
                                            CRmRuntimeMachine* machine,
                                            CContentPlayerState* player)
{
    conversation->MarkReady();
    for (std::vector<CGcsLine*>::iterator it = conversation->m_Lines.begin();
         it != conversation->m_Lines.end(); ++it)
    {
        CRmLine* line = static_cast<CRmLine*>(*it);
        line->m_TextIDs.clear();
        line->m_PlayerIDs.clear();
        ResolveLine(true, line, machine, player);
        ResolveLine(false, line, machine, player);
        if (line->m_VoiceID == 0)
            pub::SpaceObj::GetVoiceID(line->m_Speaker, line->m_VoiceID);
        FixedString<0x40> const name = MakeVoiceLineName(line->m_Text.data, "-", line->m_VoiceID);
        unsigned int const textID = pub::GetNicknameID(name.data);
        line->m_TextIDs.push_back(textID);
        line->m_PermutationIDs = IDS_COMM_ORDER_1;
        line->m_Prepared = 1;
    }
}

// LAB_06f852b0.
bool CRmOfferComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                    CContentPlayerState* player)
{
    return machine->ResolveLine(speaker, line, player);
}

namespace
{
    // The ship and solar slot 7 bodies (LAB_06f88df0 / LAB_06f88af0) differ in two places:
    // the kind 8 range test (ship <, solar <=) and the bSpeaker argument passed to the machine
    // without Player (ship 1, solar 0).
    bool RmResolveRangeLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                            CContentPlayerState* player, bool solar)
    {
        if (speaker)
            return machine->ResolveLine(true, line, player);
        int const kind = line->m_TargetKind;
        if (kind != RM_TARGET_PLAYERS_IN_RANGE && kind != RM_TARGET_PLAYERS_OUT_OF_RANGE)
            return machine->ResolveLine(false, line, player);
        if (player == nullptr)
            return machine->ResolveLine(!solar, line, nullptr);

        std::vector<CContentPlayerState*>* players = machine->GetMissionPlayers();
        line->m_PlayerIDs.reserve(players->size());
        Vector center;
        player->m_ShipObject->GetPosition(&center);
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
        {
            CContentPlayerState* const other = *it;
            if (other->m_ShipObject == nullptr)
                continue;
            Vector position;
            other->m_ShipObject->GetPosition(&position);
            if (kind == RM_TARGET_PLAYERS_OUT_OF_RANGE)
            {
                // Float differences (FUN_06eb7810), summed unrounded against 1e8
                // (DAT_06fbc2ac); the player is kept when farther.
                float const dx = position.x - center.x;
                float const dy = position.y - center.y;
                float const dz = position.z - center.z;
                double const distanceSq = (double)dz * dz +
                                          (double)dy * dy +
                                          (double)dx * dx;
                if (distanceSq > 100000000.0)
                    line->m_PlayerIDs.push_back(other->m_PlayerID);
            }
            else
            {
                // SubtractVectors is FUN_06eeaee0.
                Vector const delta = SubtractVectors(position, center);
                double const distanceSq = (double)delta.z * delta.z +
                                          (double)delta.y * delta.y +
                                          (double)delta.x * delta.x;
                bool const inRange = solar ? distanceSq <= 100000000.0
                                             : distanceSq < 100000000.0;
                if (inRange)
                    line->m_PlayerIDs.push_back(other->m_PlayerID);
            }
        }
        return true;
    }
}

// LAB_06f88df0.
bool CRmShipComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                   CContentPlayerState* player)
{
    return RmResolveRangeLine(speaker, line, machine, player, false);
}

// LAB_06f88af0.
bool CRmSolarComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                    CContentPlayerState* player)
{
    return RmResolveRangeLine(speaker, line, machine, player, true);
}

// =======================================================================================
// Sub-machine messages
// =======================================================================================

// Inlined in LAB_06f86a00.
CRmSolarMessage::CRmSolarMessage(unsigned int type, unsigned int inObjectID)
    : CStateMachineMessage(type)
    , m_ObjectID(inObjectID)
{
}

// FUN_06f87cb0.
CStateMachineMessage* CRmSolarMessage::Clone() const
{
    return new CRmSolarMessage(*this);
}

// FUN_06f86c80.
CRmLootMessage::CRmLootMessage(unsigned int type, unsigned int inObjectID, unsigned int inValue)
    : CStateMachineMessage(type)
    , m_ObjectID(inObjectID)
    , m_Value(inValue)
{
}

// FUN_06f86cb0.
CStateMachineMessage* CRmLootMessage::Clone() const
{
    return new CRmLootMessage(*this);
}

// Inlined in LAB_06f86fb0.
CRmLootPlayerMessage::CRmLootPlayerMessage(unsigned int type, unsigned int inObjectID,
                                           unsigned int inValue0, unsigned int inValue1)
    : CStateMachineMessage(type)
    , m_ObjectID(inObjectID)
    , m_Value0(inValue0)
    , m_Value1(inValue1)
{
}

// FUN_06f86d20.
CStateMachineMessage* CRmLootPlayerMessage::Clone() const
{
    return new CRmLootPlayerMessage(*this);
}

// Inlined in LAB_06f87e90.
CRmShipMessage::CRmShipMessage(unsigned int type, unsigned int inGroup, unsigned int inObjectID)
    : CStateMachineMessage(type)
    , m_Group(inGroup)
    , m_ObjectID(inObjectID)
{
}

// FUN_06f87c40.
CStateMachineMessage* CRmShipMessage::Clone() const
{
    return new CRmShipMessage(*this);
}

// FUN_06f87d10.
CRmCookieMessage::CRmCookieMessage(unsigned int inCookie)
    : CStateMachineMessage(RM_MSG_SPAWN_GROUP)
    , m_Cookie(inCookie)
{
}

// FUN_06f87d40.
CStateMachineMessage* CRmCookieMessage::Clone() const
{
    return new CRmCookieMessage(*this);
}

// =======================================================================================
// Records
// =======================================================================================

// FUN_06f866a0.
CRmSpawnRecord::CRmSpawnRecord()
{
    m_Name.length = 0;
    m_Name.data[0] = '\0';
}

// FUN_06f86700 / FUN_06f87bf0.
CRmSpawnRecord::~CRmSpawnRecord()
{
}

// FUN_06f86820.
void CRmRecordList::DeleteAll()
{
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.begin(); it != m_Records.end(); ++it)
    {
        if (*it != nullptr)
            delete *it;
    }
}

// FUN_06f86850.
CRmSpawnRecord* CRmRecordList::FindByID(unsigned int id)
{
    if (id == 0)
        return nullptr;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.begin(); it != m_Records.end(); ++it)
    {
        if (id == (*it)->m_ObjectID)
            return *it;
    }
    return nullptr;
}

// FUN_06f86880 (strcmp inlined).
CRmSpawnRecord* CRmRecordList::FindByName(FixedString<0x30> inName)
{
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.begin(); it != m_Records.end(); ++it)
    {
        if (std::strcmp(inName.data, (*it)->m_Name.data) == 0)
            return *it;
    }
    return nullptr;
}

// =======================================================================================
// Sub-machines
// =======================================================================================

// Inlined in the runtime machine ctor.
CRmSubMachine::CRmSubMachine(unsigned int inOwnerID)
    : CStateMachineMessageHandler(g_MessageRouter)
    , m_OwnerID(inOwnerID)
{
}

void CRmSubMachine::SendToOwner(CStateMachineMessage* message)
{
    SendImmediateMessage(message, m_OwnerID);
}

CRmSolarMachine::CRmSolarMachine(unsigned int inOwnerID)
    : CRmSubMachine(inOwnerID)
{
}

// FUN_06f86920.
CRmSolarMachine::~CRmSolarMachine()
{
    m_Records.DeleteAll();
}

// LAB_06f86a00. True for every message 0x39 in state 0.
bool CRmSolarMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0 || state != 0)
        return false;
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
    // The type 4 event's int +0x08 is the controller message id (CRandomMissionObject::
    // HandleMissionMessage), cast back after the type test.
    if (event->GetEventType() != SMET_CONTROLLER ||
        (pub::Controller::Message)controller->m_ControllerID !=
            pub::Controller::Message::OBJECT_DESTROYED)
        return false;
    unsigned int const id = *static_cast<unsigned int const*>(controller->m_DataPtr);
    CRmSpawnRecord* record = m_Records.FindByID(id);
    if (record == nullptr)
        return true;

    unsigned int const objectID = record->m_ObjectID;
    record->m_State = RM_RECORD_DESTROYED;
    CRmSolarMessage message(RM_MSG_SOLAR_DESTROYED, objectID);
    SendImmediateMessage(&message, m_OwnerID);
    return true;
}

// FUN_06f86ae0: a local list, returned as a copy.
CRmRecordList CRmSolarMachine::Query(int kind, int inState, unsigned int mask)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.m_Records.begin();
         it != m_Records.m_Records.end(); ++it)
    {
        CRmSolarRecord* const record = static_cast<CRmSolarRecord*>(*it);
        if (kind != -1 && record->m_SolarType != kind)
            continue;
        if (inState != 0 && record->m_State != inState)
            continue;
        if (mask != 0 && (record->m_Flags & mask) == 0)
            continue;
        result.m_Records.push_back(record);
    }
    return result;
}

CRmShipMachine::CRmShipMachine(unsigned int inOwnerID)
    : CRmSubMachine(inOwnerID)
{
}

// FUN_06f87990.
CRmShipMachine::~CRmShipMachine()
{
    m_Records.DeleteAll();
}

// LAB_06f87e90. DAT_06fd3ba4: every member of the group destroyed; DAT_06fd3ba0: the last
// alive flagged (Flags bit 1) member died. True for every message 0x39 in state 0.
bool CRmShipMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0 || state != 0)
        return false;
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
    // The type 4 event's int +0x08 is the controller message id, cast back after the type test.
    if (event->GetEventType() != SMET_CONTROLLER ||
        (pub::Controller::Message)controller->m_ControllerID !=
            pub::Controller::Message::OBJECT_DESTROYED)
        return false;
    unsigned int const id = *static_cast<unsigned int const*>(controller->m_DataPtr);
    CRmShipRecord* record = static_cast<CRmShipRecord*>(m_Records.FindByID(id));
    if (record == nullptr)
        return true;

    unsigned int const group = record->m_Group;
    unsigned int const objectID = record->m_ObjectID;
    record->m_State = RM_RECORD_DESTROYED;
    // FuncInfo 06fc627c: the destroyed message lives to the exit; the group list and the two
    // later messages nest inside it.
    CRmShipMessage destroyed(RM_MSG_SHIP_DESTROYED, group, objectID);
    SendImmediateMessage(&destroyed, m_OwnerID);

    CRmRecordList members = QueryGroup(record->m_Group);
    bool const flagged = ((record->m_Flags >> 1) & 1) != 0;
    bool noFlaggedAlive = true;
    unsigned int deadCount = 0;
    for (std::list<CRmSpawnRecord*>::iterator it = members.m_Records.begin();
         it != members.m_Records.end(); ++it)
    {
        int const memberState = (*it)->m_State;
        if (memberState == RM_RECORD_DESTROYED)
            ++deadCount;
        if (memberState == RM_RECORD_ALIVE && ((*it)->m_Flags & RM_RECORD_FLAG_TARGET) != 0)
            noFlaggedAlive = false;
    }
    if (deadCount == members.m_Records.size())
    {
        CRmShipMessage message(RM_MSG_GROUP_DESTROYED, record->m_Group, record->m_ObjectID);
        SendImmediateMessage(&message, m_OwnerID);
    }
    if (flagged && noFlaggedAlive)
    {
        CRmShipMessage message(RM_MSG_GROUP_TARGETS_DESTROYED, record->m_Group, record->m_ObjectID);
        SendImmediateMessage(&message, m_OwnerID);
    }
    return true;
}

// FUN_06f87a50.
CRmRecordList CRmShipMachine::Query(int kind, int inState, unsigned int mask)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.m_Records.begin();
         it != m_Records.m_Records.end(); ++it)
    {
        CRmShipRecord* const record = static_cast<CRmShipRecord*>(*it);
        if (kind != 0 && record->m_Kind != kind)
            continue;
        if (inState != 0 && record->m_State != inState)
            continue;
        if (mask != 0 && (record->m_Flags & mask) == 0)
            continue;
        result.m_Records.push_back(record);
    }
    return result;
}

// FUN_06f880c0.
CRmRecordList CRmShipMachine::QueryGroup(unsigned int group)
{
    CRmRecordList result;
    if (group != 0xffffffff)
    {
        for (std::list<CRmSpawnRecord*>::iterator it = m_Records.m_Records.begin();
             it != m_Records.m_Records.end(); ++it)
        {
            CRmShipRecord* const record = static_cast<CRmShipRecord*>(*it);
            if (group == record->m_Group)
                result.m_Records.push_back(record);
        }
    }
    return result;
}

CRmLootMachine::CRmLootMachine(unsigned int inOwnerID)
    : CRmSubMachine(inOwnerID)
{
}

// FUN_06f86ef0.
CRmLootMachine::~CRmLootMachine()
{
    m_Records.DeleteAll();
}

// LAB_06f86fb0. State 0 only; every handled message answers true.
bool CRmLootMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0 || state != 0)
        return false;

    // Message DAT_06fd3b6c {+0x1c loot id, +0x20 ship id}: the loot is taken from its holder
    // and created again next to the ship. Record and player are not null-tested.
    if (event->GetEventType() == SMET_MESSAGE)
    {
        CStateMachineMessage const* message = static_cast<CSMMessage const*>(event)->m_Message;
        if ((message->m_DeliveryState == -1 || message->m_DeliveryState == GetState()) &&
            message->m_MessageType == RM_MSG_DROP_LOOT)
        {
            CRmLootMessage const* drop = static_cast<CRmLootMessage const*>(message);
            unsigned int const* shipID = &drop->m_Value;
            CContentPlayerState* player = FindContentPlayerStateByShip(shipID);
            CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Records.FindByID(drop->m_ObjectID));
            pub::Player::RemoveCargo(record->m_HolderID, record->m_CargoSlot, 1);

            pub::SpaceObj::LootInfo info;
            info.systemID = 0;
            info.equipArchID = 0;
            info.nameID = 0;
            info.ownerObjID = 0;
            info.velocity = Vector{0.0f, 0.0f, 0.0f};
            info.position = Vector{0.0f, 0.0f, 0.0f};
            info.angularVelocity = Vector{0.0f, 0.0f, 0.0f};
            std::memset(&info.orientation, 0, sizeof(info.orientation));
            info.orientation.e[0][0] = 1.0f;
            info.orientation.e[1][1] = 1.0f;
            info.orientation.e[2][2] = 1.0f;
            info.units = 0;
            info.hitPtsScale = 0.0f;
            info.canAITractor = 1;
            info.mission = 0;
            info.markForPlayer = 0;

            info.systemID = player->GetSystemRecord()->m_SystemID;
            pub::SpaceObj::GetArchetypeID(record->m_GoodID, info.equipArchID);
            unsigned int const playerShip = player->GetShipID();
            info.ownerObjID = playerShip;
            Vector linear;
            Vector angular;
            pub::SpaceObj::GetMotion(playerShip, linear, angular);
            Vector shipPosition;
            player->m_ShipObject->GetPosition(&shipPosition);
            // 10.0 is DAT_06fb4438.
            info.position = Vector{shipPosition.x, shipPosition.y + 10.0f, shipPosition.z};
            info.velocity = Vector{linear.x, linear.y + 10.0f, linear.z};
            info.angularVelocity = angular;
            info.units = 1;
            // 2^-15 is DAT_06fb4448, the double 0.5 DAT_06fb74e0.
            int const roll = std::rand();
            float const scaled = (float)roll * 3.0517578125e-05f;
            info.hitPtsScale = (float)((double)scaled * 0.5 + 0.5);
            info.canAITractor = 0;
            info.mission = 1;
            pub::SpaceObj::CreateLoot(record->m_ObjectID, info);

            unsigned int const lootID = record->m_ObjectID;
            record->m_State = RM_RECORD_ALIVE;
            record->m_Units = (int)info.units;
            record->m_HolderID = 0;
            record->m_CargoSlot = SUBOBJ_ID_NONE;
            CRmLootMessage reply(RM_MSG_LOOT_DROPPED, lootID, *shipID);
            SendImmediateMessage(&reply, m_OwnerID);
            return true;
        }
    }

    using pub::Controller::Message;
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);
    // A type 4 event's int +0x08 is the controller message id, cast back after the type test.

    // Message 0x39 {id, ..., +0x10 cause}: the loot is gone.
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)controller->m_ControllerID == Message::OBJECT_DESTROYED)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Records.FindByID(parms[0]));
        if (record == nullptr)
            return true;
        int const cause = (int)parms[4];
        if (cause == DESTROY_FUSE || cause == DESTROY_VANISH)
            record->m_State = RM_RECORD_DESTROYED;
        else
            record->m_State = RM_RECORD_TRACTORED;
        if (cause == DESTROY_FUSE)
        {
            CRmLootMessage message(RM_MSG_LOOT_DESTROYED, record->m_ObjectID, 0);
            SendImmediateMessage(&message, m_OwnerID);
        }
        else if (cause == DESTROY_VANISH)
        {
            CRmLootMessage message(RM_MSG_LOOT_LOST, record->m_ObjectID, 0);
            SendImmediateMessage(&message, m_OwnerID);
        }
        if (record->m_Kind != RM_LOOT_CRITICAL)
            return true;

        bool noneLeft = false;
        {
            CRmRecordList alive = Query(0, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
            noneLeft = alive.m_Records.empty();
        }
        if (noneLeft)
        {
            CRmLootMessage message(RM_MSG_CRITICAL_LOOT_GONE, record->m_ObjectID, parms[1]);
            SendImmediateMessage(&message, m_OwnerID);
        }
        return true;
    }

    // Message 0x18 {id, ship, word slot, good, units}: picked up.
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)controller->m_ControllerID == Message::LOOT_ACQUIRED)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Records.FindByID(parms[0]));
        if (record == nullptr)
            return true;
        record->m_Units -= (int)parms[4];
        record->m_GoodID = parms[3];
        record->m_CargoSlot = *reinterpret_cast<unsigned short const*>(&parms[2]);
        unsigned int const* shipID = &parms[1];
        record->m_HolderID = FindContentPlayerStateByShip(shipID)->m_PlayerID;
        if (record->m_Units != 0)
            return true;

        // FuncInfo 06fc6100: the picked-up message outlives the critical-loot test, the
        // query and the 3b8c message.
        CRmLootMessage pickedUp(RM_MSG_LOOT_PICKED_UP, record->m_ObjectID, *shipID);
        SendImmediateMessage(&pickedUp, m_OwnerID);
        if (record->m_Kind == RM_LOOT_CRITICAL)
        {
            bool noneLeft = false;
            {
                CRmRecordList alive = Query(0, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
                noneLeft = alive.m_Records.empty();
            }
            if (noneLeft)
            {
                CRmLootMessage message(RM_MSG_CRITICAL_LOOT_GONE, record->m_ObjectID, *shipID);
                SendImmediateMessage(&message, m_OwnerID);
            }
        }
        return true;
    }

    // Message 0x27 {ship, word 1}: the critical loot the player holds.
    if (event->GetEventType() == SMET_CONTROLLER &&
        (Message)controller->m_ControllerID == Message::Msg0x27)
    {
        unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
        CContentPlayerState* player = FindContentPlayerStateByShip(parms);
        if (player == nullptr)
            return true;
        CRmRecordList held = Query(0, RM_LOOT_CRITICAL, 0, 4, player->m_PlayerID);
        if (held.m_Records.empty())
            return true;

        for (std::list<CRmSpawnRecord*>::iterator it = held.m_Records.begin();
             it != held.m_Records.end(); ++it)
        {
            CRmLootPlayerMessage message(RM_MSG_LOOT_HOLDER_DOCKED, (*it)->m_ObjectID, parms[0],
                                         parms[1]);
            SendImmediateMessage(&message, m_OwnerID);
        }
        return true;
    }

    // Message 0x3d {system}: the first alive critical loot, if in that system, is destroyed.
    if (event->GetEventType() != SMET_CONTROLLER ||
        (Message)controller->m_ControllerID != Message::SYSTEM_UNLOADED)
        return false;

    unsigned int const* parms = static_cast<unsigned int const*>(controller->m_DataPtr);
    CRmRecordList alive = Query(0, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
    if (alive.m_Records.empty())
        return true;

    CRmSpawnRecord* const first = alive.m_Records.front();
    unsigned int system = 0;
    pub::SpaceObj::GetSystem(first->m_ObjectID, system);
    if (parms[0] == system)
        pub::SpaceObj::Destroy(first->m_ObjectID, DESTROY_VANISH);
    return true;
}

// =======================================================================================
// CRmRuntimeMachine
// =======================================================================================

float g_RmMultiplayerDelay = 30.0f;

namespace
{
    // The x87 squared distance of FUN_06f89e90 / FUN_06f8bb80: the three differences kept in
    // extended precision, summed (x*x + z*z) + y*y.
    double RmDistanceSq(Vector const& a, Vector const& b)
    {
        double const dx = (double)a.x - (double)b.x;
        double const dy = (double)a.y - (double)b.y;
        double const dz = (double)a.z - (double)b.z;
        return (dx * dx + dz * dz) + dy * dy;
    }
}

// FUN_06f89a00. The three sub-machines are added with the StateMachineGroup import (not
// CRmMachineGroup::AddMachine).
CRmRuntimeMachine::CRmRuntimeMachine(CRmOffer* inOffer)
    : CRmMachineGroup(g_MessageRouter)
    , m_Mission(inOffer->m_Mission)
    , m_Offer(inOffer)
{
    if (!pub::SinglePlayer())
        g_RmMultiplayerDelay = 45.0f;
    m_Solars = new CRmSolarMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Solars);
    m_Ships = new CRmShipMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Ships);
    m_Loot = new CRmLootMachine(GetID());
    CStateMachineGroup::AddStateMachine(m_Loot);
}

// FUN_06f89cc0: the member destructors, then ~CRmMachineGroup.
CRmRuntimeMachine::~CRmRuntimeMachine()
{
}

// LAB_06f8a5c0.
bool CRmRuntimeMachine::OnStateEvent(CSMEventData const* event, int const& state)
{
    if (state < 0)
        return false;
    if (state == 0)
        OnState0(event, state);
    else if (state == 1)
        OnState1(event, state);
    else if (state == 2)
        OnState2(event, state);
    return false;
}

// LAB_06ebf720.
void CRmRuntimeMachine::Shutdown()
{
}

// FUN_06f89dc0.
unsigned int CRmRuntimeMachine::GetSystemID()
{
    if (m_Objectives.m_Objectives.empty())
        return m_Offer->m_System->m_SystemID;
    unsigned int systemID = 0;
    std::vector<CRmObjective*>::iterator it = m_ActiveObjectives.begin();
    for (; it != m_ActiveObjectives.end(); ++it)
    {
        if ((*it)->GetSystemID(&systemID))
            break;
    }
    if (it != m_ActiveObjectives.end())
        return systemID;
    return m_Offer->m_System->m_SystemID;
}

// FUN_06f89e30.
CRmSpawnRecord* CRmRuntimeMachine::FindSolarByName(FixedString<0x30> inName)
{
    return m_Solars->m_Records.FindByName(inName);
}

// FUN_06f89e60.
CRmSpawnRecord* CRmRuntimeMachine::FindShipByName(FixedString<0x30> inName)
{
    return m_Ships->m_Records.FindByName(inName);
}

// LAB_06f89e90 (jump tables 06f8a53c / 06f8a550). Speaker kinds: 1 BASE, 2 BIG_SOLAR,
// 3 BIG_SHIP, 4 DEFENSIVE_SHIP, 5 FRIENDLY_SHIP. Listener kinds: 6 PLAYER, 7 ALL_PLAYERS,
// 8 / 9 PLAYERS_IN_RANGE / _OUT_OF_RANGE, 10 / 11 PLAYERS_IN_SYSTEM / _OUT_OF_SYSTEM.
bool CRmRuntimeMachine::ResolveLine(bool speaker, CRmLine* line, CContentPlayerState* player)
{
    if (speaker)
    {
        switch (line->m_SpeakerKind)
        {
        case RM_TARGET_BASE:
            line->m_Speaker = 0;
            line->m_CostumeID = m_Offer->m_McCostume;
            line->m_VoiceID = m_Offer->m_VoiceID;
            line->m_CaptionIDs = 0x32d7;
            return true;
        case RM_TARGET_BIG_SOLAR:
        {
            CRmRecordList found = m_Solars->Query(0, RM_RECORD_ALIVE, 0);
            if (found.m_Records.empty())
                return false;
            line->m_Speaker = found.m_Records.front()->m_ObjectID;
            return true;
        }
        case RM_TARGET_BIG_SHIP:
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->m_Records.m_Records.begin();
                 it != m_Ships->m_Records.m_Records.end(); ++it)
            {
                if (static_cast<CRmShipRecord*>(*it)->m_Kind == RM_SHIP_KIND_BIG)
                {
                    line->m_Speaker = (*it)->m_ObjectID;
                    return true;
                }
            }
            return false;
        case RM_TARGET_DEFENSIVE_SHIP:
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->m_Records.m_Records.begin();
                 it != m_Ships->m_Records.m_Records.end(); ++it)
            {
                if (static_cast<CRmShipRecord*>(*it)->m_Kind == RM_SHIP_KIND_DEFENSIVE &&
                    (*it)->m_State == RM_RECORD_ALIVE)
                {
                    line->m_Speaker = (*it)->m_ObjectID;
                    return true;
                }
            }
            return false;
        case RM_TARGET_FRIENDLY_SHIP:
            // 0.0 is DAT_06fbc29c; unordered skips.
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->m_Records.m_Records.begin();
                 it != m_Ships->m_Records.m_Records.end(); ++it)
            {
                if ((*it)->m_Attitude > 0.0f && (*it)->m_State == RM_RECORD_ALIVE)
                {
                    line->m_Speaker = (*it)->m_ObjectID;
                    return true;
                }
            }
            return false;
        default:
            return false;
        }
    }

    switch (line->m_TargetKind)
    {
    case RM_TARGET_PLAYER:
        line->m_PlayerIDs.push_back(player->m_PlayerID);
        return true;
    case RM_TARGET_ALL_PLAYERS:
    {
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
            line->m_PlayerIDs.push_back((*it)->m_PlayerID);
        return true;
    }
    case RM_TARGET_PLAYERS_IN_RANGE:
    case RM_TARGET_PLAYERS_OUT_OF_RANGE:
    {
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        Vector center;
        if (player != nullptr)
            player->m_ShipObject->GetPosition(&center);
        else
            center = m_Position;
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
        {
            if ((*it)->m_ShipObject == nullptr)
                continue;
            Vector other;
            (*it)->m_ShipObject->GetPosition(&other);
            double const distanceSq = RmDistanceSq(other, center);
            // 1e8 is DAT_06fbc2ac; unordered is skipped by both kinds.
            bool const keep = line->m_TargetKind == RM_TARGET_PLAYERS_IN_RANGE ? distanceSq <= 100000000.0
                                                     : distanceSq > 100000000.0;
            if (keep)
                line->m_PlayerIDs.push_back((*it)->m_PlayerID);
        }
        return true;
    }
    case RM_TARGET_PLAYERS_IN_SYSTEM:
    case RM_TARGET_PLAYERS_OUT_OF_SYSTEM:
    {
        // Retail (06f8a191 / 06f8a129) advances the player index only past a player without a
        // ship, so the loop never ends once a mission player has one. The port steps past every
        // player, like the range kinds above.
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        std::vector<CContentPlayerState*>::iterator it = players->begin();
        while (it != players->end())
        {
            if ((*it)->m_ShipObject == nullptr)
            {
                ++it;
                continue;
            }
            unsigned int const playerSystem = (*it)->GetSystemRecord()->m_SystemID;
            bool const same = playerSystem == GetSystemID();
            if (same == (line->m_TargetKind == RM_TARGET_PLAYERS_IN_SYSTEM))
                line->m_PlayerIDs.push_back((*it)->m_PlayerID);
            ++it;
        }
        return true;
    }
    default:
        return false;
    }
}

// LAB_06f8a590.
bool CRmRuntimeMachine::CanSave()
{
    if (GetState() == RM_STATE_SUCCEEDED || GetState() == RM_STATE_FAILED ||
        GetState() == RM_STATE_DONE)
        return false;
    return true;
}

// LAB_06f71100 (ICF with CRmTrigger::OnIdle).
bool CRmRuntimeMachine::OnState0(CSMEventData const* event, int const& state)
{
    if (state == RM_STATE_IDLE && event->GetEventType() < SMET_CONTROLLER &&
        event->GetEventType() == SMET_ENTER)
    {
        SetState(RM_STATE_WAIT_START);
        return true;
    }
    return false;
}

// LAB_06f8a610.
bool CRmRuntimeMachine::OnState1(CSMEventData const* event, int const& state)
{
    if (state != RM_STATE_WAIT_START || event->GetEventType() != SMET_MESSAGE)
        return false;
    CStateMachineMessage const* message = static_cast<CSMMessage const*>(event)->m_Message;
    if (message->m_DeliveryState != -1 && GetState() != message->m_DeliveryState)
        return false;
    if (message->m_MessageType != RM_MSG_START_MACHINE)
        return false;
    SetState(RM_STATE_STARTED);
    return true;
}

// LAB_06f8a670.
bool CRmRuntimeMachine::OnState2(CSMEventData const* event, int const& state)
{
    if (state == RM_STATE_STARTED && event->GetEventType() < SMET_CONTROLLER &&
        event->GetEventType() == SMET_ENTER)
    {
        SetState(RM_STATE_START);
        return true;
    }
    return false;
}

// FUN_06f8b160: over a copy of the mission's players.
void CRmRuntimeMachine::RefreshObjectives()
{
    std::vector<CContentPlayerState*> players = *GetMissionPlayers();
    for (std::vector<CContentPlayerState*>::iterator it = players.begin(); it != players.end();
         ++it)
    {
        unsigned int const machineSystem = GetSystemID();
        if ((*it)->GetSystemID() == machineSystem)
            UpdatePlayerObjectives((*it)->m_PlayerID);
    }
    m_ObjectivesChanged = false;
}

// FUN_06f8b250: over a copy of the mission's players.
void CRmRuntimeMachine::SendPlaceholderObjectives()
{
    std::vector<CContentPlayerState*> players = *GetMissionPlayers();
    for (std::vector<CContentPlayerState*>::iterator it = players.begin(); it != players.end();
         ++it)
        m_Mission->GetOrCreatePlayer((*it)->m_PlayerID)->SendPlaceholderObjective();
}

// FUN_06f8b330.
void CRmRuntimeMachine::UpdatePlayerObjectives(unsigned int inPlayerID)
{
    CMissionPlayer* player = m_Mission->GetOrCreatePlayer(inPlayerID);
    if (player == nullptr)
        return;
    std::list<CMissionObjective*>& list = player->m_Objectives.m_Objectives;

    // The machine's run starts after the first objective of a player without a ship and
    // after the type 5 path objectives; it ends at a type 8 or 5 objective.
    std::list<CMissionObjective*>::iterator first = list.begin();
    bool replaced = false;
    // Deviation (CONTENT-OBJECTIVE-END-ITERATOR, docs/deviations.md): retail 06f8b376 has
    // no end check and steps through the VC6 ring node (on an empty list, onto itself);
    // std::list forbids ++end(), so the port stays at end().
    if (player->m_PlayerState->m_ShipObject == nullptr && first != list.end())
        ++first;
    while (first != list.end() && (*first)->GetType() == NNOBJ_TYPE5)
        ++first;
    std::list<CMissionObjective*>::iterator last = first;
    while (last != list.end() && (*last)->GetType() != NNOBJ_TYPE8 &&
           (*last)->GetType() != NNOBJ_TYPE5)
        ++last;

    // The run is replaced by clones of the machine's objectives unless it already matches
    // them one by one (IsSame, slot 6).
    bool same = true;
    {
        std::list<CMissionObjective*>::iterator mine = m_Objectives.m_Objectives.begin();
        std::list<CMissionObjective*>::iterator theirs = first;
        for (; theirs != last; ++theirs, ++mine)
        {
            if (mine == m_Objectives.m_Objectives.end() || !(*theirs)->IsSame(*mine))
            {
                same = false;
                break;
            }
        }
        if (same && mine != m_Objectives.m_Objectives.end())
            same = false;
    }
    if (!same)
    {
        player->m_Objectives.EraseRange(first, last);
        player->m_Objectives.InsertClones(last, &m_Objectives, m_Mission);
        replaced = true;
    }

    // Only a player in this machine's system gets anything sent.
    CContentPlayerState* state = player->m_PlayerState;
    if (state->GetSystemRecord()->m_SystemID != GetSystemID())
        return;

    bool pathChanged = false;
    if (state->m_ShipObject != nullptr && state->m_ShipObject->IsInTradeLane())
    {
        // Once per launch, a reached first path objective is dropped (1e6 is DAT_06fb8570;
        // unordered skips).
        if (player->m_TradelanePathChecked == 0)
        {
            player->m_TradelanePathChecked = 1;
            if (!list.empty())
            {
                CMissionObjective* front = player->m_Objectives.GetFront();
                if (front->GetType() == NNOBJ_TYPE5)
                {
                    Vector now;
                    state->GetPosition(&now);
                    CNNObjectiveType5 const* leg = static_cast<CNNObjectiveType5 const*>(front);
                    Vector const legPoint = leg->m_Marker.position;
                    Vector delta;
                    Vec3Assign(&delta, now.x - legPoint.x, now.y - legPoint.y,
                               now.z - legPoint.z);
                    double const distanceSq = (double)delta.z * delta.z +
                                              (double)delta.y * delta.y +
                                              (double)delta.x * delta.x;
                    if (distanceSq < 1000000.0)
                    {
                        player->m_Objectives.PopFront();
                        pathChanged = true;
                    }
                }
            }
        }
    }
    else
    {
        // A single path objective makes the objective after it carry flags 0x50.
        player->m_TradelanePathChecked = 0;
        UpdatePathObjectives(player, &pathChanged);
        if (pathChanged)
        {
            std::list<CMissionObjective*>::iterator it = list.begin();
            int pathCount = 0;
            while (it != list.end() && (*it)->GetType() == NNOBJ_TYPE5)
            {
                ++it;
                ++pathCount;
            }
            if (pathCount == 1 && it != list.end())
                (*it)->m_Objective.type |= 0x50;
        }
    }

    bool countChanged = false;
    if (!pub::SinglePlayer())
        m_Mission->UpdatePlayerCountObjective(player, &countChanged);
    if (replaced || pathChanged || countChanged)
        player->SendObjectives();
}

// FUN_06f8b620.
bool CRmRuntimeMachine::UpdatePathObjectives(CMissionPlayer* player, bool* changed)
{
    MissionObjectiveList* list = &player->m_Objectives;
    Vector target;
    if (!m_ActiveObjectives.empty() && m_ActiveObjectives[0]->GetPosition(&target))
    {
        CRmObjective* const first = m_ActiveObjectives[0];
        std::list<NNPathLeg> legs;
        unsigned int systemID = GetSystemID();
        CSystemInfo* system = FindSystemInfo(&systemID);
        CContentPlayerState* state = player->m_PlayerState;
        Vector playerPosition;
        state->GetPosition(&playerPosition);
        // A player at the origin (every coordinate squared <= 1.0) gets no path; unordered
        // builds.
        bool const placed =
            !((double)playerPosition.x * playerPosition.x <= 1.0) ||
            !((double)playerPosition.y * playerPosition.y <= 1.0) ||
            !((double)playerPosition.z * playerPosition.z <= 1.0);
        if (placed)
        {
            float const range = 0.1f;
            Vector from;
            state->GetPosition(&from);
            BuildNNPath(system, &from, &target, &legs, 0x19, &range, 1);

            int ids = 0;
            int const machineType = m_Offer->m_MachineType;
            if (machineType == 1)
                ids = ((std::rand() * 3) >> 15) + 0x3307;
            else if (machineType == 2)
                ids = ((std::rand() * 3) >> 15) + 0x3304;
            else if (machineType == 3)
                ids = ((std::rand() * 3) >> 15) + 0x330a;

            bool whereFlag = false;
            if (state->m_ShipObject == nullptr && !list->m_Objectives.empty())
                whereFlag = true;
            std::list<CMissionObjective*>::iterator where = list->m_Objectives.begin();

            // RM_OBJ_RETURN_LOOT: the first object found at the target. Retail reads the
            // buffer's first word even when nothing was found (stack garbage); the port's
            // buffer is 0.
            unsigned int targetObjectID = 0;
            if (first->m_Key == RM_OBJ_RETURN_LOOT)
            {
                unsigned int scanSystem = system->m_SystemID;
                unsigned int buffer[0x20] = {};
                unsigned int count = 0;
                pub::System::ScanObjects(scanSystem, buffer, 0x20, target, 0.0f,
                                         OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION |
                                         OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING, count);   // 0x600de0
                targetObjectID = buffer[0];
            }
            int const firstType = state->m_ShipObject != nullptr ? 0x5a : 0x0a;
            *changed = m_Mission->BuildPathObjectives(system, &legs, list, ids, IDS_BLANK, IDS_BLANK,
                                                     targetObjectID, firstType, 9, 0xa,
                                                     whereFlag ? &where : nullptr);
        }
        return *changed;
    }

    // No target: the path objectives at the front are dropped.
    if (list->m_Objectives.empty())
        return *changed;

    if (list->GetFrontType() == NNOBJ_TYPE5)
        *changed = true;
    while (!list->m_Objectives.empty() && list->GetFrontType() == NNOBJ_TYPE5)
        list->PopFront();
    return *changed;
}

// FUN_06f8bac0. The vector index stays valid across
// RebuildObjective (erase + insert at the same place, no reallocation).
void CRmRuntimeMachine::OnPlayerJoined(unsigned int inPlayerID)
{
    SetPlayerAttitudes(FindContentPlayerState(inPlayerID));
    for (size_t index = 0; index < m_ActiveObjectives.size(); ++index)
    {
        CRmObjective* const objective = m_ActiveObjectives[index];
        if (objective->GetType() != 3)
            continue;
        CRmObjectiveType3* const targets = static_cast<CRmObjectiveType3*>(objective);
        unsigned int systemID = 0;
        targets->GetSystemID(&systemID);
        Vector where;
        targets->GetPosition(&where);
        targets->SetTargets(&targets->m_IDs, GetMissionPlayers(), systemID, where);
        RebuildObjective(targets->m_Key);
    }
    RefreshObjectives();
}

// FUN_06f8b930. An attitude of -2.0 (DAT_06fbc2e8) means none.
void CRmRuntimeMachine::SetPlayerAttitudes(CContentPlayerState* player)
{
    CRmRecordList shipList = m_Ships->Query(0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.m_Records.begin();
         it != shipList.m_Records.end(); ++it)
    {
        CRmSpawnRecord* const record = *it;
        if (record->m_Attitude == -2.0f)
            continue;
        int const playerRep = player->GetReputation();
        int const shipRep = record->m_NpcShip->GetReputation();
        pub::Reputation::SetAttitude(shipRep, playerRep, record->m_Attitude);
    }
    CRmRecordList solarList = m_Solars->Query(-1, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.m_Records.begin();
         it != solarList.m_Records.end(); ++it)
    {
        CRmSolarRecord* const record = static_cast<CRmSolarRecord*>(*it);
        if (record->m_Attitude == -2.0f)
            continue;
        int const playerRep = player->GetReputation();
        pub::Reputation::SetAttitude(record->m_Reputation, playerRep, record->m_Attitude);
    }
}

// FUN_06f92680.
void CRmRuntimeMachine::SpawnSolars(std::list<RmSolarSpawn>* inSolars)
{
    for (std::list<RmSolarSpawn>::iterator it = inSolars->begin(); it != inSolars->end(); ++it)
        SpawnSolar(&*it);
}

// FUN_06f926b0.
bool CRmRuntimeMachine::SpawnSolar(RmSolarSpawn* solar)
{
    if (m_Offer->m_System == nullptr)
        return false;
    bool created = false;

    pub::SpaceObj::SolarInfo info;
    std::memset(&info, 0, sizeof(info));
    info.orientation.e[0][0] = 1.0f;
    info.orientation.e[1][1] = 1.0f;
    info.orientation.e[2][2] = 1.0f;
    info.vibeGroupID = -1;
    info.visitValue = 1;
    info.hitPts = -1;
    Costume solarCostume;
    CSystemInfo* system = FindSystemInfo(&solar->destSys);
    std::strcpy(info.nickname, solar->m_Nickname.data);
    info.controllerID = m_Mission->m_ControllerID;
    info.solarArchID = solar->m_ArchetypeID;
    info.systemID = system != nullptr ? system->m_SystemID : 0;
    info.position = solar->m_Position;
    info.hitPts = solar->hitpoints;
    info.orientation = solar->m_Orientation;
    info.loadoutID = solar->m_LoadoutID;
    info.voiceID = solar->m_VoiceID;
    info.dockingBaseID = solar->m_BaseID;
    if (solar->m_CostumeID != 0)
    {
        pub::GF::GetCostumeByID((int)solar->m_CostumeID, solarCostume);
        info.costumeHead = solarCostume.m_PartIDs[0];
        info.costumeBody = solarCostume.m_PartIDs[1];
        info.costumeLeftHand = solarCostume.m_PartIDs[2];
        info.costumeRightHand = solarCostume.m_PartIDs[3];
        for (int index = 0; index < 8; ++index)
            info.costumeAccessory[index] = solarCostume.m_AccessoryIDs[index];
        info.costumeAccessoryCount = (int)solarCostume.m_AccessoryCount;
    }
    info.visitValue = 0;

    // The reputation is named by the killable solar's string (+0x507d0).
    FmtStr name;
    name.BeginMadLib((unsigned int)(solar->arch->stringID + 0x507d0));
    name.EndMadLib();
    {
        FmtStr empty;
        pub::Reputation::Alloc(info.vibeGroupID, name, empty);
    }

    CRmSolarRecord record;
    record.m_Name = solar->m_Nickname.data;
    record.m_State = RM_RECORD_ALIVE;
    record.m_Loot = solar->loot;
    record.m_Flags = (unsigned int)solar->modeFlag;
    record.m_Attitude = solar->attitude;
    record.m_SolarType = solar->solarType;
    record.m_Reputation = info.vibeGroupID;
    record.m_Hostile = true;
    pub::Reputation::SetAffiliation(info.vibeGroupID, solar->m_Faction);

    if (pub::SpaceObj::CreateSolar(record.m_ObjectID, info) == 0)
    {
        pub::AI::CSetPersonalityParams op;
        op.m_StateGraphID = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
        op.m_DirectiveCallbackObject = nullptr;
        op.m_ContentCallbackObject = nullptr;
        if (solar->m_Pilot != 0)
        {
            op.m_SetPersonality = 1;
            op.m_Value = solar->m_Personality;
        }
        pub::AI::SubmitState(record.m_ObjectID, &op);
        if ((solar->modeFlag & 1) != 0)
        {
            pub::SpaceObj::SetInvincible(record.m_ObjectID, true, solar->playerCanDamage != 0,
                                         solar->maxHPLoss);
        }
        if (!(record.m_Attitude == -2.0f))
        {
            std::vector<CContentPlayerState*>* players = GetMissionPlayers();
            for (std::vector<CContentPlayerState*>::iterator it = players->begin();
                 it != players->end(); ++it)
            {
                int const playerRep = (*it)->GetReputation();
                pub::Reputation::SetAttitude(info.vibeGroupID, playerRep, record.m_Attitude);
            }
        }
        m_Solars->m_Records.m_Records.push_back(new CRmSolarRecord(record));
        system->AddMissionObject(record.m_ObjectID);
        created = true;
    }
    return created;
}

namespace
{
    // FUN_06efc7a0.
    void RmSetIdentity(Matrix* out)
    {
        std::memset(out, 0, sizeof(Matrix));
        out->e[0][0] = 1.0f;
        out->e[1][1] = 1.0f;
        out->e[2][2] = 1.0f;
    }

    // The spawn point search of FUN_06f915a0: on success a second search from a point raised
    // by Lift (FUN_06f0bb80, float adds) with SecondClearance. The second result is not
    // tested.
    void RmFindSpawnPoint(RmShipGroup const* group, float startRadius, float clearance,
                          float secondClearance, float lift,
                          pub::SpaceObj::PosSelectionType selection, Vector* outPosition)
    {
        Transform base;
        RmSetIdentity(&base.rotation);
        base.translation = group->position;
        unsigned int systemID = group->system->m_SystemID;
        if (pub::SpaceObj::GetEmptyPos(systemID, base, startRadius, clearance, selection,
                                       *outPosition) == 0)
            return;
        clearance = secondClearance;
        Vector raised;
        raised.x = group->position.x + 0.0f;
        raised.y = group->position.y + lift;
        raised.z = group->position.z + 0.0f;
        RmSetIdentity(&base.rotation);
        base.translation = raised;
        systemID = group->system->m_SystemID;
        pub::SpaceObj::GetEmptyPos(systemID, base, startRadius, clearance, selection,
                                   *outPosition);
    }

    // The stores into the copied JobStruct (personality +0x2a0) inlined in FUN_06f915a0, in
    // retail order; attackPreferences gets four rows and the terminator class 12.
    void RmTuneShipJob(pub::AI::Personality::JobStruct* job)
    {
        float const range = 2000.0f + 2000.0f;          // DAT_06fbc2cc doubled
        int const kinds[4] = {8, 0xa, 0xb, 0xc};
        int const flags = 0xf;
        pub::AI::Personality::JobStruct::AttackPreference* const prefs = job->attackPreferences;
        job->fleeSceneThreatStyle = 4;                  // +0x3c4
        job->sceneToughnessThreshold = 4;               // +0x2a4
        job->rangeThreshold = 0;                              // +0x2a0
        prefs[0].shipClass = 0;                         // +0x2b0
        prefs[0].range = range;                         // +0x2b4
        prefs[1].range = range;                         // +0x2c0
        prefs[2].range = range;                         // +0x2cc
        prefs[3].range = range;                         // +0x2d8
        job->fleeWhenHullDamagedPercent = 0.0f;         // +0x3c8
        job->fleeWhenLeaderFleesStyle = 0;             // +0x3cc
        job->fleeNoWeaponsStyle = 0;                   // +0x3cd
        prefs[0].weaponFlags = 1;                       // +0x2b8
        prefs[1].shipClass = kinds[0];                  // +0x2bc
        prefs[1].weaponFlags = flags;                   // +0x2c4
        prefs[2].shipClass = kinds[1];                  // +0x2c8
        prefs[2].weaponFlags = flags;                   // +0x2d0
        prefs[3].shipClass = kinds[2];                  // +0x2d4
        prefs[3].weaponFlags = flags;                   // +0x2dc
        prefs[4].shipClass = kinds[3];                  // +0x2e0
    }
}

// FUN_06f915a0. Locals in retail's construction order. Ships launched from a dock
// (DockTarget != 0) get no record here and the result is false.
bool CRmRuntimeMachine::SpawnShipGroup(RmShipGroup* group, bool notFirst)
{
    bool spawnedFlag = false;
    std::list<CContentNpcShipParams> blocks;
    std::vector<CRmShipRecord> records;
    group->spawned = 1;
    if (!group->ships.empty())
        records.reserve(group->ships.size());

    // Retail does not initialise the point, and need not: GetEmptyPos (Server 06cf9bd0) fails
    // only on a negative radius / clearance or a selection type above 3, and every other exit
    // writes the point.
    Vector spawnPoint;
    if (!notFirst)
        RmFindSpawnPoint(group, 350.0f, 50.0f, 50.0f, 250.0f,
                         pub::SpaceObj::POS_SEL_3D_VOLUME, &spawnPoint);
    else
        RmFindSpawnPoint(group, 2625.0f, 1000.0f, 250.0f, 150.0f,
                         pub::SpaceObj::POS_SEL_XZ_PLANE, &spawnPoint);

    for (std::vector<CRmShipSpawn>::iterator ship = group->ships.begin();
         ship != group->ships.end(); ++ship)
    {
        blocks.push_back(CContentNpcShipParams());
        records.push_back(CRmShipRecord());
        CContentNpcShipParams* block = &blocks.back();
        CRmShipRecord* record = &records.back();

        // The name: the offer's target name on the target ship, a random name, or the [NPC]
        // block's.
        NpcNameParams name;
        if (ship->m_TargetName != nullptr)
        {
            name.first = ship->m_TargetName->first;
            name.second = ship->m_TargetName->second;
            name.affiliation = ship->m_TargetName->affiliation;
            name.gender = ship->m_TargetName->gender;
        }
        if (ship->m_TargetName != nullptr || ship->m_RandomName != 0)
        {
            if (ship->m_TargetName == nullptr)
            {
                PickNpcNameGender(ship->m_Npc.affiliation, &name);             // FUN_06f319b0
                NpcNameRequest request;                                    // FUN_06f31650
                BuildNpcName(ship->m_Npc.affiliation, &request, &name, true); // FUN_06f319d0
            }
            if (block->m_ReputationHandle != nullptr)
            {
                block->m_ReputationHandle->Release();
                block->m_ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &block->m_ReputationHandle);       // FUN_06f31910
        }
        else
        {
            if (block->m_ReputationHandle != nullptr)
            {
                block->m_ReputationHandle->Release();
                block->m_ReputationHandle = nullptr;
            }
            CreateMsnNpcReputation(&ship->m_Npc, &block->m_ReputationHandle);   // FUN_06f31d40
        }

        // The npc_ship_arch result is not tested.
        block->m_Nickname = ship->m_Nickname.data;                              // FUN_06ed0160
        ApplyNpcShipArchByID(block, &ship->m_Npc.npcShipArch.m_ID, nullptr, nullptr);
        ApplyNpcShipFaction(ship->m_Npc.affiliation, name.gender, block);
        block->m_CreationType = NPC_CREATION_RANDOM_MISSION;
        block->m_Orientation = group->orientation;
        block->m_ControllerID = m_Mission->m_ControllerID;
        block->m_LabelIDs = ship->m_LabelIDs;
        block->m_DockIndex = group->arrivalDockIndex;
        block->m_Cargo.clear();
        for (std::vector<MissionShipCargo>::iterator cargo = ship->m_Cargo.begin();
             cargo != ship->m_Cargo.end(); ++cargo)
        {
            pub::SpaceObj::CargoDesc desc;
            desc.goodID = cargo->goodID;
            desc.count = (unsigned int)cargo->count;
            block->m_Cargo.push_back(desc);
        }
        block->m_Priority = ship->m_Priority;
        block->m_HitPoints = ship->m_HitPoints;

        record->m_Name = ship->m_Nickname.data;
        record->m_State = RM_RECORD_ALIVE;
        record->m_Loot = ship->m_Loot;
        record->m_Group = group->serial;
        record->m_Flags = (unsigned int)ship->m_TargetFlags;
        record->m_Attitude = group->attitude;
        record->m_Kind = ship->m_ShipKind;
        record->m_Hostile = ship->m_Npc.affiliation == m_Offer->m_HostileGroup;

        // 2000 is DAT_06fbc2cc.
        RefHandle<CObjListDirective> stayInRange;
        CreateObjListDirective(OBJLIST_STAY_IN_RANGE, &stayInRange.pointer);
        static_cast<CObjListStayInRange*>(stayInRange.pointer)->SetSphere(&group->position, 2000.0f);
        {
            CObjListDirective* const added = stayInRange.pointer;
            block->m_Directives.m_Items.push_back(added);
            added->AddRef();
        }
        if (!(ship == group->ships.begin()))
            continue;

        RefHandle<CObjListDirective> gotoGroup;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &gotoGroup.pointer);
        CObjListGotoVec* const objListGotoVec = static_cast<CObjListGotoVec*>(gotoGroup.pointer);
        objListGotoVec->SetDestination(&group->position, 500.0f, -1.0f, 0, false, false);
        objListGotoVec->m_Op.m_Priority = 1;
        CObjListDirective* const added = gotoGroup.pointer;
        block->m_Directives.m_Items.push_back(added);
        added->AddRef();
    }

    // Retail does not test FindFormation's (FUN_06efd1a0) result here.
    if (!group->formation.IsEmpty())
    {
        Transform placement;
        std::memset(&placement.rotation, 0, sizeof(placement.rotation));
        placement.rotation.e[0][0] = 1.0f;
        placement.rotation.e[1][1] = 1.0f;
        placement.rotation.e[2][2] = 1.0f;
        placement.translation = spawnPoint;
        PlaceFormationBlocks(&blocks, FindFormation(&group->formation.m_ID), &placement);
    }

    // The dock target: the solar of the group's name (not null-tested), else arrivalObjID.
    // CreateNpcShips is TU58 FUN_06f73810.
    unsigned int dockTarget = (unsigned int)group->arrivalObjID;
    if (group->name.length != 0)
        dockTarget = m_Solars->m_Records.FindByName(group->name)->m_ObjectID;
    std::list<CContentNpcShip*> created;
    group->system->CreateNpcShips(&blocks, dockTarget, &created);
    if (dockTarget != 0)
        return spawnedFlag;

    // Block i's ship goes with record i (retail walks the created list without an end test).
    // The record copy is FUN_06f92440.
    std::list<CContentNpcShip*>::iterator spawned = created.begin();
    for (std::vector<CRmShipRecord>::iterator record = records.begin(); record != records.end();
         ++record, ++spawned)
    {
        CContentNpcShip* const npc = *spawned;
        record->m_ObjectID = npc->m_SpaceObjID;
        record->m_NpcShip = npc;
        pub::AI::Personality tuned = *npc->GetPersonality();
        RmTuneShipJob(&tuned.m_JobParams);
        pub::AI::CSetPersonalityParams op;
        op.m_SetPersonality = 1;
        op.m_Value = tuned;
        op.m_StateGraphID = pub::AI::GetStateGraphID(npc->m_SpaceObjID);
        pub::AI::SubmitState(npc->m_SpaceObjID, &op);
        m_Ships->m_Records.m_Records.push_back(new CRmShipRecord(*record));
    }

    // -0.9 is DAT_06fbc2b8, set both ways with every other alive ship of a different
    // attitude.
    std::vector<CContentPlayerState*>* players = GetMissionPlayers();
    for (std::vector<CRmShipRecord>::iterator record = records.begin(); record != records.end();
         ++record)
    {
        if (record->m_Attitude == -2.0f)
            continue;
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
        {
            int const playerRep = (*player)->GetReputation();
            int const shipRep = record->m_NpcShip->GetReputation();
            pub::Reputation::SetAttitude(shipRep, playerRep, record->m_Attitude);
        }
        for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->m_Records.m_Records.begin();
             it != m_Ships->m_Records.m_Records.end(); ++it)
        {
            CRmSpawnRecord* const other = *it;
            if (other->m_State != RM_RECORD_ALIVE)
                continue;
            if (other->m_ObjectID == record->m_ObjectID)
                continue;
            if (other->m_Attitude == record->m_Attitude)
                continue;
            {
                int const otherRep = other->m_NpcShip->GetReputation();
                int const shipRep = record->m_NpcShip->GetReputation();
                pub::Reputation::SetAttitude(shipRep, otherRep, -0.9f);
            }
            {
                int const shipRep = record->m_NpcShip->GetReputation();
                int const otherRep = other->m_NpcShip->GetReputation();
                pub::Reputation::SetAttitude(otherRep, shipRep, -0.9f);
            }
        }
    }
    spawnedFlag = true;
    return spawnedFlag;
}

// FUN_06f90f60. Only a critical loot (Kind 2) gets a record and a
// message; every loot is created (a relative one only when its parent object exists).
bool CRmRuntimeMachine::SpawnLoot(RmLootSpawn* inLoot)
{
    CSystemInfo* system = m_Offer->m_System;
    if (system == nullptr)
        return false;
    pub::SpaceObj::LootInfo* info = &inLoot->m_Info;
    info->systemID = system->m_SystemID;
    if (inLoot->kind == RM_LOOT_CRITICAL)
        info->mission = 1;
    if (inLoot->criticalLoot != nullptr)
        info->nameID = (unsigned int)(inLoot->criticalLoot->name + 0x50bb8);
    if (inLoot->m_RelPos != 0)
    {
        unsigned int const parent = info->ownerObjID;
        if ((parent & ID_VALUE_MASK) != 0)
        {
            Vector parentPosition;
            Matrix parentOrientation;
            pub::SpaceObj::GetLocation(parent, parentPosition, parentOrientation);
            Vector linear;
            Vector angular;
            pub::SpaceObj::GetMotion(parent, linear, angular);
            info->position.x = parentPosition.x + inLoot->m_RelPosOffset.x;
            info->position.y = parentPosition.y + inLoot->m_RelPosOffset.y;
            info->position.z = parentPosition.z + inLoot->m_RelPosOffset.z;
            info->velocity = linear;
            info->angularVelocity = angular;
            std::memset(&info->orientation, 0, sizeof(info->orientation));
            info->orientation.e[0][0] = 1.0f;
            info->orientation.e[1][1] = 1.0f;
            info->orientation.e[2][2] = 1.0f;
            pub::SpaceObj::CreateLoot(inLoot->m_SpaceObjID, *info);
        }
    }
    else
    {
        pub::SpaceObj::CreateLoot(inLoot->m_SpaceObjID, *info);
    }

    CRmLootRecord record;
    record.m_ObjectID = inLoot->m_SpaceObjID;
    record.m_ParentID = info->ownerObjID;
    record.m_Units = (int)info->units;
    record.m_CriticalLootMode = inLoot->criticalLootMode;
    record.m_Kind = inLoot->kind;
    record.m_HolderID = 0;
    record.m_CargoSlot = SUBOBJ_ID_NONE;
    record.m_GoodID = 0;
    if (inLoot->kind != RM_LOOT_CRITICAL)
        return true;

    record.m_Flags = RM_RECORD_FLAG_TARGET;
    if (inLoot->criticalLootMode != RM_CRITICAL_LOOT_DESTROY)
        pub::SpaceObj::SetInvincible2(record.m_ObjectID, false, true, 1.0f);
    m_Loot->m_Records.m_Records.push_back(new CRmLootRecord(record));
    CRmLootMessage message(RM_MSG_CRITICAL_LOOT_SPAWNED, record.m_ObjectID, 0);
    m_Loot->SendToOwner(&message);
    return true;
}

// FUN_06f90f20.
void CRmRuntimeMachine::SpawnRecordLoot(CRmSpawnRecord* record)
{
    for (std::vector<RmLootSpawn>::iterator it = record->m_Loot.begin(); it != record->m_Loot.end();
         ++it)
    {
        it->m_Info.ownerObjID = record->m_ObjectID;
        SpawnLoot(&*it);
    }
}

// FUN_06f8ade0.
void CRmRuntimeMachine::AddObjective(int key, CRmObjective* objective)
{
    objective->m_Key = key;
    CMissionObjective* built = objective->CreateMissionObjective(m_Mission, this);
    built->BuildDescription();
    m_ActiveObjectives.push_back(objective);
    m_Objectives.m_Objectives.push_back(built);
    m_ObjectivesChanged = true;
    RefreshObjectives();
}

// The Objectives node at the index of Where, one further when a type 5 objective is anywhere
// in the list.
std::list<CMissionObjective*>::iterator CRmRuntimeMachine::ObjectiveListPosition(
    std::vector<CRmObjective*>::iterator where)
{
    int offset = 0;
    for (std::list<CMissionObjective*>::iterator it = m_Objectives.m_Objectives.begin();
         it != m_Objectives.m_Objectives.end(); ++it)
    {
        if ((*it)->GetType() == NNOBJ_TYPE5)
        {
            offset = 1;
            break;
        }
    }
    int steps = (int)(where - m_ActiveObjectives.begin()) + offset;
    std::list<CMissionObjective*>::iterator node = m_Objectives.m_Objectives.begin();
    while (steps > 0)
    {
        --steps;
        ++node;
    }
    return node;
}

// FUN_06f8ae70. The list position is taken before the objective
// is built (the type 5 scan comes first in retail).
void CRmRuntimeMachine::InsertObjective(int key, CRmObjective* objective,
                                        std::vector<CRmObjective*>::iterator where)
{
    objective->m_Key = key;
    std::list<CMissionObjective*>::iterator node = ObjectiveListPosition(where);
    CMissionObjective* built = objective->CreateMissionObjective(m_Mission, this);
    built->BuildDescription();
    m_ActiveObjectives.insert(where, objective);
    m_Objectives.m_Objectives.insert(node, built);
    m_ObjectivesChanged = true;
    RefreshObjectives();
}

// FUN_06f8af40.
bool CRmRuntimeMachine::RebuildObjective(int key)
{
    std::vector<CRmObjective*>::iterator it = FindObjective(key);
    if (it == m_ActiveObjectives.end())
        return false;
    std::list<CMissionObjective*>::iterator node = ObjectiveListPosition(it);
    CRmObjective* const objective = *it;
    size_t const index = (size_t)(it - m_ActiveObjectives.begin());
    m_ActiveObjectives.erase(it);
    std::list<CMissionObjective*>::iterator next = node;
    ++next;
    m_Objectives.EraseRange(node, next);
    InsertObjective(key, objective, m_ActiveObjectives.begin() + index);
    return true;
}

// FUN_06f8b030.
bool CRmRuntimeMachine::RemoveObjective(int key)
{
    std::vector<CRmObjective*>::iterator it = FindObjective(key);
    if (it == m_ActiveObjectives.end())
        return false;
    std::list<CMissionObjective*>::iterator node = ObjectiveListPosition(it);
    m_ActiveObjectives.erase(it);
    std::list<CMissionObjective*>::iterator next = node;
    ++next;
    m_Objectives.EraseRange(node, next);
    m_ObjectivesChanged = true;
    RefreshObjectives();
    return true;
}

// FUN_06f8b110.
std::vector<CRmObjective*>::iterator CRmRuntimeMachine::FindObjective(int key)
{
    std::vector<CRmObjective*>::iterator it = m_ActiveObjectives.begin();
    for (; it != m_ActiveObjectives.end(); ++it)
    {
        if ((*it)->m_Key == key)
            break;
    }
    return it;
}

// =======================================================================================
// CRmVignetteMachine
// =======================================================================================

CRmVignetteMachine::CRmVignetteMachine(CRmVignetteOffer* inOffer)
    : CRmRuntimeMachine(inOffer)
    , m_VignetteOffer(inOffer)
{
}

// FUN_06f8a6d0.
CRmVignetteMachine::~CRmVignetteMachine()
{
}

// FUN_06f8b140 (on the +0x54 sub-object).
bool CRmVignetteMachine::GetTextParam(int param, FmtStr* out)
{
    return m_VignetteOffer->GetTextParam(param, out);
}

// LAB_06f8a820.
void CRmVignetteMachine::Shutdown()
{
    // The population exclusion spheres (10000.0, DAT_06fbc2ec).
    if (m_VignetteOffer->m_TargetShips.m_Active)
    {
        Vector const& center = m_VignetteOffer->m_TargetShips.m_Position;
        SpacePopRemoveExclusionSphere(center.x, center.y, center.z, 10000.0f);
    }
    {
        Vector const& center = m_VignetteOffer->m_Solars.m_Active ? m_VignetteOffer->m_Solars.m_Position
                                                              : m_VignetteOffer->m_Ships.m_Position;
        SpacePopRemoveExclusionSphere(center.x, center.y, center.z, 10000.0f);
    }

    // A ship that is not a formation wingman also gets a type 4 guide.
    CRmRecordList shipList = m_Ships->Query(0, RM_RECORD_ALIVE, 0);
    pub::AI::CSetZoneBehaviorParams zoneParams;
    zoneParams.m_InvertMode = 2;
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.m_Records.begin();
         it != shipList.m_Records.end(); ++it)
    {
        CContentNpcShip* const ship = (*it)->m_NpcShip;
        ship->m_Longevity = 24.0f;
        pub::AI::SubmitState(ship->m_SpaceObjID, &zoneParams);
        if (ship->m_FormationSlot == 0 || ship->m_FormationID == NO_FORMATION_ID)
        {
            CGuideDesc desc(GUIDE_TYPE_WANDER, ship);
            ship->SetGuideFromDesc(&desc, true);
        }
    }

    CRmRecordList solarList = m_Solars->Query(-1, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.m_Records.begin();
         it != solarList.m_Records.end(); ++it)
        m_VignetteOffer->m_System->SetObjectFlag((*it)->m_ObjectID, true);

    CRmRecordList lootList = m_Loot->Query(0, 0, 0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.m_Records.begin();
         it != lootList.m_Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        if (record->m_Kind == RM_LOOT_CRITICAL)
            pub::SpaceObj::Destroy(record->m_ObjectID, DESTROY_VANISH);
        else
            pub::SpaceObj::SetInvincible(record->m_ObjectID, false, true, 0.0f);
    }

    UnmarkObjects(GetMissionPlayers());
}

// LAB_06f8bb80. No empty test on the players.
void CRmVignetteMachine::OnSucceeded()
{
    FmtStr* text = m_VignetteOffer->m_RewardText.Build(this);
    std::vector<CContentPlayerState*>* players = GetMissionPlayers();
    for (std::vector<CContentPlayerState*>::iterator it = players->begin(); it != players->end();
         ++it)
    {
        CContentPlayerState* const player = *it;
        // Only strictly closer players; unordered is far.
        bool nearFlag = false;
        if (player->m_ShipObject != nullptr)
        {
            Vector where;
            player->GetPosition(&where);
            double const limit = 10000.0 * 10000.0;
            nearFlag = RmDistanceSq(where, m_Position) < limit;
        }
        if (nearFlag)
        {
            player->SetFlags(PLAYER_FLAG_MISSION_AREA);
            player->SetCountdown(120.0f);
        }
        else
        {
            player->SetFlags(0);
        }
    }
    unsigned int const firstPlayer = (*players->begin())->m_PlayerID;
    pub::Player::DisplayMissionMessage(firstPlayer, *text, MISSION_MSG_TYPE_3,
                                       true);
}

// FUN_06f8ab10.
void CRmVignetteMachine::UnmarkObjects(std::vector<CContentPlayerState*> const* players)
{
    CRmRecordList shipList = m_Ships->Query(0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.m_Records.begin();
         it != shipList.m_Records.end(); ++it)
    {
        CContentNpcShip* const ship = (*it)->m_NpcShip;
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->m_PlayerID, ship->m_SpaceObjID, 0);
    }
    CRmRecordList solarList = m_Solars->Query(-1, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.m_Records.begin();
         it != solarList.m_Records.end(); ++it)
    {
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->m_PlayerID, (*it)->m_ObjectID, 0);
    }
    CRmRecordList lootList = m_Loot->Query(0, 0, 0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.m_Records.begin();
         it != lootList.m_Records.end(); ++it)
    {
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->m_PlayerID, (*it)->m_ObjectID, 0);
    }
    // The held critical loot (State 4) leaves its holder's cargo. Retail assigns the query
    // into the loot list above (FuncInfo 06fc6698 has no fourth list).
    lootList.m_Records = m_Loot->Query(0, 0, 0, 4, 0).m_Records;
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.m_Records.begin();
         it != lootList.m_Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        pub::Player::RemoveCargo(record->m_HolderID, record->m_CargoSlot, 1);
    }
}

// FUN_06f8c460 (the vignette machine's slot 2) and its helpers: RandomMissionVignette.cpp.

// FUN_06f890f0.
bool __cdecl CreateRmRuntimeMachine(CRmOffer* offer, CRmRuntimeMachine** out)
{
    CRmRuntimeMachine* machine = nullptr;
    if (offer->m_MachineType > 0 && offer->m_MachineType <= 3)
        machine = new CRmVignetteMachine(static_cast<CRmVignetteOffer*>(offer));
    *out = machine;
    return machine != nullptr;
}

// FUN_06f877c0.
CRmRecordList CRmLootMachine::Query(int inCriticalLootMode, int kind, unsigned int inParentID,
                                    int inState, unsigned int inHolderID)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.m_Records.begin();
         it != m_Records.m_Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        if (inParentID != 0 && record->m_ParentID != inParentID)
            continue;
        if (inHolderID != 0 && record->m_HolderID != inHolderID)
            continue;
        if (inCriticalLootMode != 0 && record->m_CriticalLootMode != inCriticalLootMode)
            continue;
        if (kind != 0 && record->m_Kind != kind)
            continue;
        if (inState != 0 && record->m_State != inState)
            continue;
        result.m_Records.push_back(record);
    }
    return result;
}
