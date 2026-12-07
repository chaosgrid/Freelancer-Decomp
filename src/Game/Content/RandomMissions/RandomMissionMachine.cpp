// The random-mission runtime machine and the runtime slots of the offer components, declared
// in RandomMissionMachine.h, RandomMissionOffer.h and RandomMissionRuntime.h.
//
// The vignette machine's state machine is in RandomMissionVignette.cpp.
//
// Retail: Content.dll, TU61.

#include "Core/StaticIDs.h"       // TU61's 16 static-init thunks
#include "Core/DefaultID.h"       // TU61 LAB_06f84260: CreateID("default") -> DAT_06fd3bc4

#include "RandomMissionMachine.h"

#include "RandomMissionEvents.h"       // RmControllerOf, IsRmControllerEvent, RmMessageOf, IsRmMessage, RmIsEnterEvent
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
#include "RandomMissionObject.h"    // CRandomMissionObject
#include "SpaceSupport/SpacePaths.h"             // BuildNNPath
#include "Universe/SystemInfo.h"             // CSystemInfo, FindSystemInfo
#include "Common/Csys.h"            // Transform (pub::SpaceObj::GetEmptyPos)
#include "Common/CmnMisc.h"            // SUBOBJ_ID_NONE
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"     // pub::StateGraph::GetStateGraph
#include "Common/PubAI.h"             // SetZoneBehaviorParams, SetPersonalityParams
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"         // SolarInfo, LootInfo, CreateSolar, CreateLoot
#include "Server/GameObjectEvents.h"     // the records of controller messages 0x18, 0x39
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
    created->SetObjectiveType((unsigned int)m_ObjectiveType);
    IRmTextParamSource* source = nullptr;
    if (machine != nullptr)
        source = machine;
    static_cast<CNNObjectiveType7*>(created)->SetText(*Build(source));
    created->SetHidden(0);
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
    m_StrID = source->GetStrID();
    if (&m_Params != &source->GetParams())
        m_Params = source->GetParams();
}

// LAB_06f860a0.
FmtStr* CRmObjectiveType2::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() == 0)
    {
        m_Text.BeginMadLib((unsigned int)m_StrID);
        for (std::vector<int>::iterator param = m_Params.begin(); param != m_Params.end(); ++param)
            source->GetTextParam(*param, &m_Text);
        m_Text.EndMadLib();
        FmtStr::NavMarker marker;
        marker.SystemID = m_MarkerSystemID;
        marker.Field04 = m_MarkerValue;
        marker.Position = m_MarkerPosition;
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
    m_StrID = source->GetStrID();
    if (&m_Params != &source->GetParams())
        m_Params = source->GetParams();
}

// FUN_06f85f60. Players is not null-tested.
CRmObjectiveType3::~CRmObjectiveType3()
{
    for (std::vector<unsigned int>::iterator id = m_IDs.begin(); id != m_IDs.end(); ++id)
    {
        for (std::vector<CContentPlayerState*>::iterator player = m_Players->begin();
             player != m_Players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), *id, 0);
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
            pub::Player::MarkObj((*player)->GetPlayerID(), *id, 0);
    }
    if (&m_IDs != inIDs)
        m_IDs = *inIDs;
    for (std::vector<unsigned int>::const_iterator id = inIDs->begin(); id != inIDs->end(); ++id)
    {
        for (std::vector<CContentPlayerState*>::iterator player = inPlayers->begin();
             player != inPlayers->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), *id, 1);
    }
}

// LAB_06f85c40.
void CRmObjectiveType3::SetTargetRecords(CRmRecordList* records,
                                         std::vector<CContentPlayerState*>* inPlayers,
                                         unsigned int mask, unsigned int inSystemID,
                                         Vector inPosition)
{
    std::vector<unsigned int> found;
    found.reserve(records->Records.size());
    for (std::list<CRmSpawnRecord*>::iterator it = records->Records.begin();
         it != records->Records.end(); ++it)
    {
        CRmSpawnRecord* const record = *it;
        if ((record->Flags & mask) != 0 && record->State == RM_RECORD_ALIVE)
            found.push_back(record->ObjectID);
    }
    SetTargets(&found, inPlayers, inSystemID, inPosition);
}

// =======================================================================================
// CRmObjectiveType4 (vtable 06fbc770)
// =======================================================================================

// Helpers local to this file.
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
} // namespace

// LAB_06f86230.
FmtStr* CRmObjectiveType4::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() != 0)
        return &m_Text;

    m_Text.BeginMadLib((unsigned int)m_StrID);
    for (std::vector<int>::iterator param = m_Params.begin(); param != m_Params.end(); ++param)
        source->GetTextParam(*param, &m_Text);
    m_Text.EndMadLib();
    if (RmIsAwayFromOrigin(m_MarkerPosition))
    {
        FmtStr::NavMarker marker;
        marker.SystemID = m_MarkerSystemID;
        marker.Field04 = m_MarkerValue;
        marker.Position = m_MarkerPosition;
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
    , Conversation(source->Clone())
{
}

// FUN_06f87dc0.
CRmConversationMessage::~CRmConversationMessage()
{
    if (Conversation != nullptr)
        delete Conversation;
}

// FUN_06f87e10: StateMachineMessage::operator new(0x20). No null test: a failed new reads
// +0x1c of null.
CStateMachineMessage* CRmConversationMessage::Clone() const
{
    CRmConversationMessage* const copy = new CRmConversationMessage(*this);
    copy->Conversation = copy->Conversation->Clone();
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
    for (std::vector<CGcsLine*>::const_iterator it = conversation->GetLines().begin();
         it != conversation->GetLines().end(); ++it)
    {
        CRmLine* line = static_cast<CRmLine*>(*it);
        line->ClearTextIDs();
        line->ClearPlayerIDs();
        ResolveLine(true, line, machine, player);
        ResolveLine(false, line, machine, player);
        if (line->GetVoiceID() == 0)
            line->FetchSpeakerVoiceID();
        FixedString<0x40> const name = MakeVoiceLineName(line->GetText().Data, "-", line->GetVoiceID());
        unsigned int const textID = pub::GetNicknameID(name.Data);
        line->AddTextID(textID);
        line->SetPermutationIDs(IDS_COMM_ORDER_1);
        line->SetPrepared(1);
    }
}

// LAB_06f852b0.
bool CRmOfferComponent::ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                                    CContentPlayerState* player)
{
    return machine->ResolveLine(speaker, line, player);
}

// Helpers local to this file.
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
        int const kind = line->GetTargetKind();
        if (kind != RM_TARGET_PLAYERS_IN_RANGE && kind != RM_TARGET_PLAYERS_OUT_OF_RANGE)
            return machine->ResolveLine(false, line, player);
        if (player == nullptr)
            return machine->ResolveLine(!solar, line, nullptr);

        std::vector<CContentPlayerState*>* players = machine->GetMissionPlayers();
        line->ReservePlayerIDs(players->size());
        Vector center;
        player->GetShipObject()->GetPosition(&center);
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
        {
            CContentPlayerState* const other = *it;
            if (other->GetShipObject() == nullptr)
                continue;
            Vector position;
            other->GetShipObject()->GetPosition(&position);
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
                    line->AddPlayerID(other->GetPlayerID());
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
                    line->AddPlayerID(other->GetPlayerID());
            }
        }
        return true;
    }
} // namespace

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
    , ObjectID(inObjectID)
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
    , ObjectID(inObjectID)
    , Value(inValue)
{
}

// FUN_06f86cb0.
CStateMachineMessage* CRmLootMessage::Clone() const
{
    return new CRmLootMessage(*this);
}

// Inlined in LAB_06f86fb0.
CRmLootPlayerMessage::CRmLootPlayerMessage(unsigned int type, unsigned int inObjectID,
                                           unsigned int inShipID, unsigned int inBaseID)
    : CStateMachineMessage(type)
    , ObjectID(inObjectID)
    , ShipID(inShipID)
    , BaseID(inBaseID)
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
    , Group(inGroup)
    , ObjectID(inObjectID)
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
    , Cookie(inCookie)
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
    Name.Clear();
}

// FUN_06f86700 / FUN_06f87bf0.
CRmSpawnRecord::~CRmSpawnRecord()
{
}

// FUN_06f86820.
void CRmRecordList::DeleteAll()
{
    for (std::list<CRmSpawnRecord*>::iterator it = Records.begin(); it != Records.end(); ++it)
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
    for (std::list<CRmSpawnRecord*>::iterator it = Records.begin(); it != Records.end(); ++it)
    {
        if (id == (*it)->ObjectID)
            return *it;
    }
    return nullptr;
}

// FUN_06f86880 (strcmp inlined).
CRmSpawnRecord* CRmRecordList::FindByName(FixedString<0x30> inName)
{
    for (std::list<CRmSpawnRecord*>::iterator it = Records.begin(); it != Records.end(); ++it)
    {
        if (std::strcmp(inName.Data, (*it)->Name.Data) == 0)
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
    CSMControllerEvent const* controller =
        RmControllerOf(event, pub::Controller::Message::OBJECT_DESTROYED);
    if (controller == nullptr)
        return false;
    unsigned int const id =
        static_cast<ObjectDestroyedMessage const*>(controller->DataPtr)->ObjID;
    CRmSpawnRecord* record = m_Records.FindByID(id);
    if (record == nullptr)
        return true;

    unsigned int const objectID = record->ObjectID;
    record->State = RM_RECORD_DESTROYED;
    CRmSolarMessage message(RM_MSG_SOLAR_DESTROYED, objectID);
    SendImmediateMessage(&message, GetOwnerID());
    return true;
}

// FUN_06f86ae0: a local list, returned as a copy.
CRmRecordList CRmSolarMachine::Query(int kind, int inState, unsigned int mask)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.Records.begin();
         it != m_Records.Records.end(); ++it)
    {
        CRmSolarRecord* const record = static_cast<CRmSolarRecord*>(*it);
        if (kind != -1 && record->SolarType != kind)
            continue;
        if (inState != 0 && record->State != inState)
            continue;
        if (mask != 0 && (record->Flags & mask) == 0)
            continue;
        result.Records.push_back(record);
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
    CSMControllerEvent const* controller =
        RmControllerOf(event, pub::Controller::Message::OBJECT_DESTROYED);
    if (controller == nullptr)
        return false;
    unsigned int const id =
        static_cast<ObjectDestroyedMessage const*>(controller->DataPtr)->ObjID;
    CRmShipRecord* record = static_cast<CRmShipRecord*>(m_Records.FindByID(id));
    if (record == nullptr)
        return true;

    unsigned int const group = record->Group;
    unsigned int const objectID = record->ObjectID;
    record->State = RM_RECORD_DESTROYED;
    // FuncInfo 06fc627c: the destroyed message lives to the exit; the group list and the two
    // later messages nest inside it.
    CRmShipMessage destroyed(RM_MSG_SHIP_DESTROYED, group, objectID);
    SendImmediateMessage(&destroyed, GetOwnerID());

    CRmRecordList members = QueryGroup(record->Group);
    bool const flagged = ((record->Flags >> 1) & 1) != 0;
    bool noFlaggedAlive = true;
    unsigned int deadCount = 0;
    for (std::list<CRmSpawnRecord*>::iterator it = members.Records.begin();
         it != members.Records.end(); ++it)
    {
        int const memberState = (*it)->State;
        if (memberState == RM_RECORD_DESTROYED)
            ++deadCount;
        if (memberState == RM_RECORD_ALIVE && ((*it)->Flags & RM_RECORD_FLAG_TARGET) != 0)
            noFlaggedAlive = false;
    }
    if (deadCount == members.Records.size())
    {
        CRmShipMessage message(RM_MSG_GROUP_DESTROYED, record->Group, record->ObjectID);
        SendImmediateMessage(&message, GetOwnerID());
    }
    if (flagged && noFlaggedAlive)
    {
        CRmShipMessage message(RM_MSG_GROUP_TARGETS_DESTROYED, record->Group, record->ObjectID);
        SendImmediateMessage(&message, GetOwnerID());
    }
    return true;
}

// FUN_06f87a50.
CRmRecordList CRmShipMachine::Query(int kind, int inState, unsigned int mask)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.Records.begin();
         it != m_Records.Records.end(); ++it)
    {
        CRmShipRecord* const record = static_cast<CRmShipRecord*>(*it);
        if (kind != 0 && record->Kind != kind)
            continue;
        if (inState != 0 && record->State != inState)
            continue;
        if (mask != 0 && (record->Flags & mask) == 0)
            continue;
        result.Records.push_back(record);
    }
    return result;
}

// FUN_06f880c0.
CRmRecordList CRmShipMachine::QueryGroup(unsigned int group)
{
    CRmRecordList result;
    if (group != 0xffffffff)
    {
        for (std::list<CRmSpawnRecord*>::iterator it = m_Records.Records.begin();
             it != m_Records.Records.end(); ++it)
        {
            CRmShipRecord* const record = static_cast<CRmShipRecord*>(*it);
            if (group == record->Group)
                result.Records.push_back(record);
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
    CStateMachineMessage const* dropMessage = RmMessageOf(this, event, RM_MSG_DROP_LOOT);
    if (dropMessage != nullptr)
    {
        CRmLootMessage const* drop = static_cast<CRmLootMessage const*>(dropMessage);
        unsigned int const* shipID = &drop->Value;
        CContentPlayerState* player = FindContentPlayerStateByShip(shipID);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Records.FindByID(drop->ObjectID));
        pub::Player::RemoveCargo(record->HolderID, record->CargoSlot, 1);

        pub::SpaceObj::LootInfo info;
        info.SystemID = 0;
        info.EquipArchID = 0;
        info.NameID = 0;
        info.OwnerObjID = 0;
        info.Velocity = Vector{0.0f, 0.0f, 0.0f};
        info.Position = Vector{0.0f, 0.0f, 0.0f};
        info.AngularVelocity = Vector{0.0f, 0.0f, 0.0f};
        std::memset(&info.Orientation, 0, sizeof(info.Orientation));
        info.Orientation.e[0][0] = 1.0f;
        info.Orientation.e[1][1] = 1.0f;
        info.Orientation.e[2][2] = 1.0f;
        info.Units = 0;
        info.HitPtsScale = 0.0f;
        info.CanAITractor = 1;
        info.Mission = 0;
        info.MarkForPlayer = 0;

        info.SystemID = player->GetSystemRecord()->GetSystemID();
        pub::SpaceObj::GetArchetypeID(record->GoodID, info.EquipArchID);
        unsigned int const playerShip = player->GetShipID();
        info.OwnerObjID = playerShip;
        Vector linear;
        Vector angular;
        pub::SpaceObj::GetMotion(playerShip, linear, angular);
        Vector shipPosition;
        player->GetShipObject()->GetPosition(&shipPosition);
        // 10.0 is DAT_06fb4438.
        info.Position = Vector{shipPosition.x, shipPosition.y + 10.0f, shipPosition.z};
        info.Velocity = Vector{linear.x, linear.y + 10.0f, linear.z};
        info.AngularVelocity = angular;
        info.Units = 1;
        // 2^-15 is DAT_06fb4448, the double 0.5 DAT_06fb74e0.
        int const roll = std::rand();
        float const scaled = (float)roll * 3.0517578125e-05f;
        info.HitPtsScale = (float)((double)scaled * 0.5 + 0.5);
        info.CanAITractor = 0;
        info.Mission = 1;
        pub::SpaceObj::CreateLoot(record->ObjectID, info);

        unsigned int const lootID = record->ObjectID;
        record->State = RM_RECORD_ALIVE;
        record->Units = (int)info.Units;
        record->HolderID = 0;
        record->CargoSlot = SUBOBJ_ID_NONE;
        CRmLootMessage reply(RM_MSG_LOOT_DROPPED, lootID, *shipID);
        SendImmediateMessage(&reply, GetOwnerID());
        return true;
    }

    using pub::Controller::Message;
    CSMControllerEvent const* controller = static_cast<CSMControllerEvent const*>(event);

    // OBJECT_DESTROYED: the loot is gone.
    if (IsRmControllerEvent(event, Message::OBJECT_DESTROYED))
    {
        ObjectDestroyedMessage const* destroyed =
            static_cast<ObjectDestroyedMessage const*>(controller->DataPtr);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Records.FindByID(destroyed->ObjID));
        if (record == nullptr)
            return true;
        int const cause = destroyed->Kind;
        if (cause == DESTROY_FUSE || cause == DESTROY_VANISH)
            record->State = RM_RECORD_DESTROYED;
        else
            record->State = RM_RECORD_TRACTORED;
        if (cause == DESTROY_FUSE)
        {
            CRmLootMessage message(RM_MSG_LOOT_DESTROYED, record->ObjectID, 0);
            SendImmediateMessage(&message, GetOwnerID());
        }
        else if (cause == DESTROY_VANISH)
        {
            CRmLootMessage message(RM_MSG_LOOT_LOST, record->ObjectID, 0);
            SendImmediateMessage(&message, GetOwnerID());
        }
        if (record->Kind != RM_LOOT_CRITICAL)
            return true;

        bool noneLeft = false;
        {
            CRmRecordList alive = Query(0, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
            noneLeft = alive.Records.empty();
        }
        if (noneLeft)
        {
            CRmLootMessage message(RM_MSG_CRITICAL_LOOT_GONE, record->ObjectID,
                                   destroyed->KillerID);
            SendImmediateMessage(&message, GetOwnerID());
        }
        return true;
    }

    // LOOT_ACQUIRED: picked up.
    if (IsRmControllerEvent(event, Message::LOOT_ACQUIRED))
    {
        LootAcquiredMessage const* acquired =
            static_cast<LootAcquiredMessage const*>(controller->DataPtr);
        CRmLootRecord* record = static_cast<CRmLootRecord*>(m_Records.FindByID(acquired->LootID));
        if (record == nullptr)
            return true;
        record->Units -= (int)acquired->Count;
        record->GoodID = acquired->GoodID;
        record->CargoSlot = acquired->SubObjID;
        unsigned int const* shipID = &acquired->ShipID;
        record->HolderID = FindContentPlayerStateByShip(shipID)->GetPlayerID();
        if (record->Units != 0)
            return true;

        // FuncInfo 06fc6100: the picked-up message outlives the critical-loot test, the
        // query and the 3b8c message.
        CRmLootMessage pickedUp(RM_MSG_LOOT_PICKED_UP, record->ObjectID, *shipID);
        SendImmediateMessage(&pickedUp, GetOwnerID());
        if (record->Kind == RM_LOOT_CRITICAL)
        {
            bool noneLeft = false;
            {
                CRmRecordList alive = Query(0, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
                noneLeft = alive.Records.empty();
            }
            if (noneLeft)
            {
                CRmLootMessage message(RM_MSG_CRITICAL_LOOT_GONE, record->ObjectID, *shipID);
                SendImmediateMessage(&message, GetOwnerID());
            }
        }
        return true;
    }

    // Message 0x27, a ship docked: the critical loot its player holds.
    if (IsRmControllerEvent(event, Message::Msg0x27))
    {
        pub::Controller::DockEventMessage const* const dock =
            static_cast<pub::Controller::DockEventMessage const*>(controller->DataPtr);
        CContentPlayerState* player = FindContentPlayerStateByShip(&dock->ShipID);
        if (player == nullptr)
            return true;
        CRmRecordList held = Query(0, RM_LOOT_CRITICAL, 0, 4, player->GetPlayerID());
        if (held.Records.empty())
            return true;

        for (std::list<CRmSpawnRecord*>::iterator it = held.Records.begin();
             it != held.Records.end(); ++it)
        {
            CRmLootPlayerMessage message(RM_MSG_LOOT_HOLDER_DOCKED, (*it)->ObjectID, dock->ShipID,
                                         dock->BaseID);
            SendImmediateMessage(&message, GetOwnerID());
        }
        return true;
    }

    // Message 0x3d {system}: the first alive critical loot, if in that system, is destroyed.
    if (!IsRmControllerEvent(event, Message::SYSTEM_UNLOADED))
        return false;

    unsigned int const* parms = static_cast<unsigned int const*>(controller->DataPtr);
    CRmRecordList alive = Query(0, RM_LOOT_CRITICAL, 0, RM_RECORD_ALIVE, 0);
    if (alive.Records.empty())
        return true;

    CRmSpawnRecord* const first = alive.Records.front();
    unsigned int system = 0;
    pub::SpaceObj::GetSystem(first->ObjectID, system);
    if (parms[0] == system)
        pub::SpaceObj::Destroy(first->ObjectID, DESTROY_VANISH);
    return true;
}

// =======================================================================================
// CRmRuntimeMachine
// =======================================================================================

float g_RmMultiplayerDelay = 30.0f;

// Helpers local to this file.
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
} // namespace

// FUN_06f89a00. The three sub-machines are added with the StateMachineGroup import (not
// CRmMachineGroup::AddMachine).
CRmRuntimeMachine::CRmRuntimeMachine(CRmOffer* inOffer)
    : CRmMachineGroup(g_MessageRouter)
    , m_Mission(inOffer->Mission)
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
    if (m_Objectives.IsEmpty())
        return m_Offer->MissionSystem->GetSystemID();
    unsigned int systemID = 0;
    std::vector<CRmObjective*>::iterator it = m_ActiveObjectives.begin();
    for (; it != m_ActiveObjectives.end(); ++it)
    {
        if ((*it)->GetSystemID(&systemID))
            break;
    }
    if (it != m_ActiveObjectives.end())
        return systemID;
    return m_Offer->MissionSystem->GetSystemID();
}

// FUN_06f89e30.
CRmSpawnRecord* CRmRuntimeMachine::FindSolarByName(FixedString<0x30> inName)
{
    return m_Solars->GetMutableRecords().FindByName(inName);
}

// FUN_06f89e60.
CRmSpawnRecord* CRmRuntimeMachine::FindShipByName(FixedString<0x30> inName)
{
    return m_Ships->GetMutableRecords().FindByName(inName);
}

// LAB_06f89e90 (jump tables 06f8a53c / 06f8a550). Speaker kinds: 1 BASE, 2 BIG_SOLAR,
// 3 BIG_SHIP, 4 DEFENSIVE_SHIP, 5 FRIENDLY_SHIP. Listener kinds: 6 PLAYER, 7 ALL_PLAYERS,
// 8 / 9 PLAYERS_IN_RANGE / _OUT_OF_RANGE, 10 / 11 PLAYERS_IN_SYSTEM / _OUT_OF_SYSTEM.
bool CRmRuntimeMachine::ResolveLine(bool speaker, CRmLine* line, CContentPlayerState* player)
{
    if (speaker)
    {
        switch (line->GetSpeakerKind())
        {
        case RM_TARGET_BASE:
            line->SetSpeaker(0);
            line->SetCostumeID(m_Offer->McCostume);
            line->SetVoiceID(m_Offer->VoiceID);
            line->SetCaptionIDs(0x32d7);
            return true;
        case RM_TARGET_BIG_SOLAR:
        {
            CRmRecordList found = m_Solars->Query(0, RM_RECORD_ALIVE, 0);
            if (found.Records.empty())
                return false;
            line->SetSpeaker(found.Records.front()->ObjectID);
            return true;
        }
        case RM_TARGET_BIG_SHIP:
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->GetMutableRecords().Records.begin();
                 it != m_Ships->GetMutableRecords().Records.end(); ++it)
            {
                if (static_cast<CRmShipRecord*>(*it)->Kind == RM_SHIP_KIND_BIG)
                {
                    line->SetSpeaker((*it)->ObjectID);
                    return true;
                }
            }
            return false;
        case RM_TARGET_DEFENSIVE_SHIP:
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->GetMutableRecords().Records.begin();
                 it != m_Ships->GetMutableRecords().Records.end(); ++it)
            {
                if (static_cast<CRmShipRecord*>(*it)->Kind == RM_SHIP_KIND_DEFENSIVE &&
                    (*it)->State == RM_RECORD_ALIVE)
                {
                    line->SetSpeaker((*it)->ObjectID);
                    return true;
                }
            }
            return false;
        case RM_TARGET_FRIENDLY_SHIP:
            // 0.0 is DAT_06fbc29c; unordered skips.
            for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->GetMutableRecords().Records.begin();
                 it != m_Ships->GetMutableRecords().Records.end(); ++it)
            {
                if ((*it)->Attitude > 0.0f && (*it)->State == RM_RECORD_ALIVE)
                {
                    line->SetSpeaker((*it)->ObjectID);
                    return true;
                }
            }
            return false;
        default:
            return false;
        }
    }

    switch (line->GetTargetKind())
    {
    case RM_TARGET_PLAYER:
        line->AddPlayerID(player->GetPlayerID());
        return true;
    case RM_TARGET_ALL_PLAYERS:
    {
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
            line->AddPlayerID((*it)->GetPlayerID());
        return true;
    }
    case RM_TARGET_PLAYERS_IN_RANGE:
    case RM_TARGET_PLAYERS_OUT_OF_RANGE:
    {
        std::vector<CContentPlayerState*>* players = GetMissionPlayers();
        Vector center;
        if (player != nullptr)
            player->GetShipObject()->GetPosition(&center);
        else
            center = m_Position;
        for (std::vector<CContentPlayerState*>::iterator it = players->begin();
             it != players->end(); ++it)
        {
            if ((*it)->GetShipObject() == nullptr)
                continue;
            Vector other;
            (*it)->GetShipObject()->GetPosition(&other);
            double const distanceSq = RmDistanceSq(other, center);
            // 1e8 is DAT_06fbc2ac; unordered is skipped by both kinds.
            bool const keep = line->GetTargetKind() == RM_TARGET_PLAYERS_IN_RANGE ? distanceSq <= 100000000.0
                                                     : distanceSq > 100000000.0;
            if (keep)
                line->AddPlayerID((*it)->GetPlayerID());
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
            if ((*it)->GetShipObject() == nullptr)
            {
                ++it;
                continue;
            }
            unsigned int const playerSystem = (*it)->GetSystemRecord()->GetSystemID();
            bool const same = playerSystem == GetSystemID();
            if (same == (line->GetTargetKind() == RM_TARGET_PLAYERS_IN_SYSTEM))
                line->AddPlayerID((*it)->GetPlayerID());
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
    if (state == RM_STATE_IDLE && RmIsEnterEvent(event))
    {
        SetState(RM_STATE_WAIT_START);
        return true;
    }
    return false;
}

// LAB_06f8a610.
bool CRmRuntimeMachine::OnState1(CSMEventData const* event, int const& state)
{
    if (state != RM_STATE_WAIT_START || !IsRmMessage(this, event, RM_MSG_START_MACHINE))
        return false;
    SetState(RM_STATE_STARTED);
    return true;
}

// LAB_06f8a670.
bool CRmRuntimeMachine::OnState2(CSMEventData const* event, int const& state)
{
    if (state == RM_STATE_STARTED && RmIsEnterEvent(event))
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
            UpdatePlayerObjectives((*it)->GetPlayerID());
    }
    m_ObjectivesChanged = false;
}

// FUN_06f8b250: over a copy of the mission's players.
void CRmRuntimeMachine::SendPlaceholderObjectives()
{
    std::vector<CContentPlayerState*> players = *GetMissionPlayers();
    for (std::vector<CContentPlayerState*>::iterator it = players.begin(); it != players.end();
         ++it)
        m_Mission->GetOrCreatePlayer((*it)->GetPlayerID())->SendPlaceholderObjective();
}

// FUN_06f8b330.
void CRmRuntimeMachine::UpdatePlayerObjectives(unsigned int inPlayerID)
{
    CMissionPlayer* player = m_Mission->GetOrCreatePlayer(inPlayerID);
    if (player == nullptr)
        return;
    std::list<CMissionObjective*>& list = player->GetObjectives().GetMutableObjectives();

    // The machine's run starts after the first objective of a player without a ship and
    // after the type 5 path objectives; it ends at a type 8 or 5 objective.
    std::list<CMissionObjective*>::iterator first = list.begin();
    bool replaced = false;
    // Deviation (CONTENT-OBJECTIVE-END-ITERATOR, docs/deviations.md): retail 06f8b376 has
    // no end check and steps through the VC6 ring node (on an empty list, onto itself);
    // std::list forbids ++end(), so the port stays at end().
    if (player->GetPlayerState()->GetShipObject() == nullptr && first != list.end())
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
        std::list<CMissionObjective*>::const_iterator mine = m_Objectives.GetObjectives().begin();
        std::list<CMissionObjective*>::iterator theirs = first;
        for (; theirs != last; ++theirs, ++mine)
        {
            if (mine == m_Objectives.GetObjectives().end() || !(*theirs)->IsSame(*mine))
            {
                same = false;
                break;
            }
        }
        if (same && mine != m_Objectives.GetObjectives().end())
            same = false;
    }
    if (!same)
    {
        player->GetObjectives().EraseRange(first, last);
        player->GetObjectives().InsertClones(last, &m_Objectives, m_Mission);
        replaced = true;
    }

    // Only a player in this machine's system gets anything sent.
    CContentPlayerState* state = player->GetPlayerState();
    if (state->GetSystemRecord()->GetSystemID() != GetSystemID())
        return;

    bool pathChanged = false;
    if (state->GetShipObject() != nullptr && state->GetShipObject()->IsInTradeLane())
    {
        // Once per launch, a reached first path objective is dropped (1e6 is DAT_06fb8570;
        // unordered skips).
        if (!player->IsTradelanePathChecked())
        {
            player->MarkTradelanePathChecked();
            if (!list.empty())
            {
                CMissionObjective* front = player->GetObjectives().GetFront();
                if (front->GetType() == NNOBJ_TYPE5)
                {
                    Vector now;
                    state->GetPosition(&now);
                    CNNObjectiveType5 const* leg = static_cast<CNNObjectiveType5 const*>(front);
                    Vector const legPoint = leg->GetMarker().Position;
                    Vector delta;
                    Vec3Assign(&delta, now.x - legPoint.x, now.y - legPoint.y,
                               now.z - legPoint.z);
                    double const distanceSq = (double)delta.z * delta.z +
                                              (double)delta.y * delta.y +
                                              (double)delta.x * delta.x;
                    if (distanceSq < 1000000.0)
                    {
                        player->GetObjectives().PopFront();
                        pathChanged = true;
                    }
                }
            }
        }
    }
    else
    {
        // A single path objective makes the objective after it carry flags 0x50.
        player->ClearTradelanePathChecked();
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
                (*it)->AddObjectiveTypeFlags(0x50);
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
    MissionObjectiveList* list = &player->GetObjectives();
    Vector target;
    if (!m_ActiveObjectives.empty() && m_ActiveObjectives[0]->GetPosition(&target))
    {
        CRmObjective* const first = m_ActiveObjectives[0];
        std::list<NNPathLeg> legs;
        unsigned int systemID = GetSystemID();
        CSystemInfo* system = FindSystemInfo(&systemID);
        CContentPlayerState* state = player->GetPlayerState();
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
            RmMachineType const machineType = m_Offer->MachineType;
            if (machineType == RM_MACHINE_DESTROY_SOLARS)
                ids = ((std::rand() * 3) >> 15) + 0x3307;
            else if (machineType == RM_MACHINE_ASSASSINATE_SHIP)
                ids = ((std::rand() * 3) >> 15) + 0x3304;
            else if (machineType == RM_MACHINE_ASSASSINATE_SOLAR)
                ids = ((std::rand() * 3) >> 15) + 0x330a;

            bool whereFlag = false;
            if (state->GetShipObject() == nullptr && !list->IsEmpty())
                whereFlag = true;
            std::list<CMissionObjective*>::iterator where = list->GetMutableObjectives().begin();

            // RM_OBJ_RETURN_LOOT: the first object found at the target. Retail reads the
            // buffer's first word even when nothing was found (stack garbage); the port's
            // buffer is 0.
            unsigned int targetObjectID = 0;
            if (first->GetKey() == RM_OBJ_RETURN_LOOT)
            {
                unsigned int scanSystem = system->GetSystemID();
                unsigned int buffer[0x20] = {};
                unsigned int count = 0;
                pub::System::ScanObjects(scanSystem, buffer, 0x20, target, 0.0f,
                                         OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION |
                                         OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING, count);   // 0x600de0
                targetObjectID = buffer[0];
            }
            int const firstType = state->GetShipObject() != nullptr ? 0x5a : 0x0a;
            *changed = m_Mission->BuildPathObjectives(system, &legs, list, ids, IDS_BLANK, IDS_BLANK,
                                                     targetObjectID, firstType, 9, 0xa,
                                                     whereFlag ? &where : nullptr);
        }
        return *changed;
    }

    // No target: the path objectives at the front are dropped.
    if (list->IsEmpty())
        return *changed;

    if (list->GetFrontType() == NNOBJ_TYPE5)
        *changed = true;
    while (!list->IsEmpty() && list->GetFrontType() == NNOBJ_TYPE5)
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
        targets->SetTargets(&targets->GetIDs(), GetMissionPlayers(), systemID, where);
        RebuildObjective(targets->GetKey());
    }
    RefreshObjectives();
}

// FUN_06f8b930. An attitude of -2.0 (DAT_06fbc2e8) means none.
void CRmRuntimeMachine::SetPlayerAttitudes(CContentPlayerState* player)
{
    CRmRecordList shipList = m_Ships->Query(0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.Records.begin();
         it != shipList.Records.end(); ++it)
    {
        CRmSpawnRecord* const record = *it;
        if (record->Attitude == -2.0f)
            continue;
        int const playerRep = player->GetReputation();
        int const shipRep = record->NpcShip->GetReputation();
        pub::Reputation::SetAttitude(shipRep, playerRep, record->Attitude);
    }
    CRmRecordList solarList = m_Solars->Query(-1, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.Records.begin();
         it != solarList.Records.end(); ++it)
    {
        CRmSolarRecord* const record = static_cast<CRmSolarRecord*>(*it);
        if (record->Attitude == -2.0f)
            continue;
        int const playerRep = player->GetReputation();
        pub::Reputation::SetAttitude(record->Reputation, playerRep, record->Attitude);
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
    if (m_Offer->MissionSystem == nullptr)
        return false;
    bool created = false;

    pub::SpaceObj::SolarInfo info;
    std::memset(&info, 0, sizeof(info));
    info.Orientation.e[0][0] = 1.0f;
    info.Orientation.e[1][1] = 1.0f;
    info.Orientation.e[2][2] = 1.0f;
    info.VibeGroupID = -1;
    info.VisitValue = 1;
    info.HitPts = -1;
    Costume solarCostume;
    CSystemInfo* system = FindSystemInfo(&solar->DestSys);
    std::strcpy(info.Nickname, solar->Nickname.Data);
    info.ControllerID = m_Mission->GetControllerID();
    info.SolarArchID = solar->ArchetypeID;
    info.SystemID = system != nullptr ? system->GetSystemID() : 0;
    info.Position = solar->Position;
    info.HitPts = solar->Hitpoints;
    info.Orientation = solar->Orientation;
    info.LoadoutID = solar->LoadoutID;
    info.VoiceID = solar->VoiceID;
    info.DockingBaseID = solar->BaseID;
    if (solar->CostumeID != 0)
    {
        pub::GF::GetCostumeByID((int)solar->CostumeID, solarCostume);
        info.CostumeHead = solarCostume.PartIDs[0];
        info.CostumeBody = solarCostume.PartIDs[1];
        info.CostumeLeftHand = solarCostume.PartIDs[2];
        info.CostumeRightHand = solarCostume.PartIDs[3];
        for (int index = 0; index < 8; ++index)
            info.CostumeAccessory[index] = solarCostume.AccessoryIDs[index];
        info.CostumeAccessoryCount = (int)solarCostume.AccessoryCount;
    }
    info.VisitValue = 0;

    // The reputation is named by the killable solar's string (+0x507d0).
    FmtStr name;
    name.BeginMadLib((unsigned int)(solar->Arch->StringID + 0x507d0));
    name.EndMadLib();
    {
        FmtStr empty;
        pub::Reputation::Alloc(info.VibeGroupID, name, empty);
    }

    CRmSolarRecord record;
    record.Name = solar->Nickname.Data;
    record.State = RM_RECORD_ALIVE;
    record.Loot = solar->Loot;
    record.Flags = (unsigned int)solar->ModeFlag;
    record.Attitude = solar->Attitude;
    record.SolarType = solar->SolarType;
    record.Reputation = info.VibeGroupID;
    record.Hostile = true;
    pub::Reputation::SetAffiliation(info.VibeGroupID, solar->Faction);

    if (pub::SpaceObj::CreateSolar(record.ObjectID, info) == 0)
    {
        pub::AI::CSetPersonalityParams op;
        op.StateGraphID = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
        op.DirectiveCallbackObject = nullptr;
        op.ContentCallbackObject = nullptr;
        if (solar->Pilot != 0)
        {
            op.SetPersonality = 1;
            op.Value = solar->PilotPersonality;
        }
        pub::AI::SubmitState(record.ObjectID, &op);
        if ((solar->ModeFlag & RM_RECORD_FLAG_INVINCIBLE) != 0)
        {
            pub::SpaceObj::SetInvincible(record.ObjectID, true, solar->PlayerCanDamage != 0,
                                         solar->MaxHPLoss);
        }
        if (!(record.Attitude == -2.0f))
        {
            std::vector<CContentPlayerState*>* players = GetMissionPlayers();
            for (std::vector<CContentPlayerState*>::iterator it = players->begin();
                 it != players->end(); ++it)
            {
                int const playerRep = (*it)->GetReputation();
                pub::Reputation::SetAttitude(info.VibeGroupID, playerRep, record.Attitude);
            }
        }
        m_Solars->AddRecord(new CRmSolarRecord(record));
        system->AddMissionObject(record.ObjectID);
        created = true;
    }
    return created;
}

// Helpers local to this file.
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
        base.translation = group->Position;
        unsigned int systemID = group->System->GetSystemID();
        if (pub::SpaceObj::GetEmptyPos(systemID, base, startRadius, clearance, selection,
                                       *outPosition) == 0)
            return;
        clearance = secondClearance;
        Vector raised;
        raised.x = group->Position.x + 0.0f;
        raised.y = group->Position.y + lift;
        raised.z = group->Position.z + 0.0f;
        RmSetIdentity(&base.rotation);
        base.translation = raised;
        systemID = group->System->GetSystemID();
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
        pub::AI::Personality::JobStruct::AttackPreference* const prefs = job->AttackPreferences;
        job->FleeSceneThreatStyle = 4;                  // +0x3c4
        job->SceneToughnessThreshold = 4;               // +0x2a4
        job->RangeThreshold = 0;                              // +0x2a0
        prefs[0].ShipClass = 0;                         // +0x2b0
        prefs[0].Range = range;                         // +0x2b4
        prefs[1].Range = range;                         // +0x2c0
        prefs[2].Range = range;                         // +0x2cc
        prefs[3].Range = range;                         // +0x2d8
        job->FleeWhenHullDamagedPercent = 0.0f;         // +0x3c8
        job->FleeWhenLeaderFleesStyle = 0;             // +0x3cc
        job->FleeNoWeaponsStyle = 0;                   // +0x3cd
        prefs[0].WeaponFlags = 1;                       // +0x2b8
        prefs[1].ShipClass = kinds[0];                  // +0x2bc
        prefs[1].WeaponFlags = flags;                   // +0x2c4
        prefs[2].ShipClass = kinds[1];                  // +0x2c8
        prefs[2].WeaponFlags = flags;                   // +0x2d0
        prefs[3].ShipClass = kinds[2];                  // +0x2d4
        prefs[3].WeaponFlags = flags;                   // +0x2dc
        prefs[4].ShipClass = kinds[3];                  // +0x2e0
    }
} // namespace

// FUN_06f915a0. Locals in retail's construction order. Ships launched from a dock
// (DockTarget != 0) get no record here and the result is false.
bool CRmRuntimeMachine::SpawnShipGroup(RmShipGroup* group, bool notFirst)
{
    bool spawnedFlag = false;
    std::list<CContentNpcShipParams> blocks;
    std::vector<CRmShipRecord> records;
    group->Spawned = 1;
    if (!group->Ships.empty())
        records.reserve(group->Ships.size());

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

    for (std::vector<CRmShipSpawn>::iterator ship = group->Ships.begin();
         ship != group->Ships.end(); ++ship)
    {
        blocks.push_back(CContentNpcShipParams());
        records.push_back(CRmShipRecord());
        CContentNpcShipParams* block = &blocks.back();
        CRmShipRecord* record = &records.back();

        // The name: the offer's target name on the target ship, a random name, or the [NPC]
        // block's.
        NpcNameParams name;
        if (ship->TargetName != nullptr)
        {
            name.First = ship->TargetName->First;
            name.Second = ship->TargetName->Second;
            name.Affiliation = ship->TargetName->Affiliation;
            name.Gender = ship->TargetName->Gender;
        }
        if (ship->TargetName != nullptr || ship->RandomName != 0)
        {
            if (ship->TargetName == nullptr)
            {
                PickNpcNameGender(ship->Npc.Affiliation, &name);             // FUN_06f319b0
                NpcNameRequest request;                                    // FUN_06f31650
                BuildNpcName(ship->Npc.Affiliation, &request, &name, true); // FUN_06f319d0
            }
            if (block->ReputationHandle != nullptr)
            {
                block->ReputationHandle->Release();
                block->ReputationHandle = nullptr;
            }
            CreateNpcNameReputation(&name, &block->ReputationHandle);       // FUN_06f31910
        }
        else
        {
            if (block->ReputationHandle != nullptr)
            {
                block->ReputationHandle->Release();
                block->ReputationHandle = nullptr;
            }
            CreateMsnNpcReputation(&ship->Npc, &block->ReputationHandle);   // FUN_06f31d40
        }

        // The npc_ship_arch result is not tested.
        block->Nickname = ship->Nickname.Data;                              // FUN_06ed0160
        ApplyNpcShipArchByID(block, &ship->Npc.NpcShipArch.ID, nullptr, nullptr);
        ApplyNpcShipFaction(ship->Npc.Affiliation, name.Gender, block);
        block->CreationType = NPC_CREATION_RANDOM_MISSION;
        block->Orientation = group->Orientation;
        block->ControllerID = m_Mission->GetControllerID();
        block->LabelIDs = ship->LabelIDs;
        block->DockIndex = group->ArrivalDockIndex;
        block->Cargo.clear();
        for (std::vector<MissionShipCargo>::iterator cargo = ship->Cargo.begin();
             cargo != ship->Cargo.end(); ++cargo)
        {
            pub::SpaceObj::CargoDesc desc;
            desc.GoodID = cargo->GoodID;
            desc.Count = (unsigned int)cargo->Count;
            block->Cargo.push_back(desc);
        }
        block->Priority = ship->Priority;
        block->HitPoints = ship->HitPoints;

        record->Name = ship->Nickname.Data;
        record->State = RM_RECORD_ALIVE;
        record->Loot = ship->Loot;
        record->Group = group->Serial;
        record->Flags = (unsigned int)ship->TargetFlags;
        record->Attitude = group->Attitude;
        record->Kind = ship->ShipKind;
        record->Hostile = ship->Npc.Affiliation == m_Offer->HostileGroup;

        // 2000 is DAT_06fbc2cc.
        RefHandle<CObjListDirective> stayInRange;
        CreateObjListDirective(OBJLIST_STAY_IN_RANGE, &stayInRange.Pointer);
        static_cast<CObjListStayInRange*>(stayInRange.Pointer)->SetSphere(&group->Position, 2000.0f);
        {
            CObjListDirective* const added = stayInRange.Pointer;
            block->Directives.Items.push_back(added);
            added->AddRef();
        }
        if (!(ship == group->Ships.begin()))
            continue;

        RefHandle<CObjListDirective> gotoGroup;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &gotoGroup.Pointer);
        CObjListGotoVec* const objListGotoVec = static_cast<CObjListGotoVec*>(gotoGroup.Pointer);
        objListGotoVec->SetDestination(&group->Position, 500.0f, -1.0f, 0, false, false);
        objListGotoVec->Op.Priority = 1;
        CObjListDirective* const added = gotoGroup.Pointer;
        block->Directives.Items.push_back(added);
        added->AddRef();
    }

    // Retail does not test FindFormation's (FUN_06efd1a0) result here.
    if (!group->Formation.IsEmpty())
    {
        Transform placement;
        std::memset(&placement.rotation, 0, sizeof(placement.rotation));
        placement.rotation.e[0][0] = 1.0f;
        placement.rotation.e[1][1] = 1.0f;
        placement.rotation.e[2][2] = 1.0f;
        placement.translation = spawnPoint;
        PlaceFormationBlocks(&blocks, FindFormation(&group->Formation.ID), &placement);
    }

    // The dock target: the solar of the group's name (not null-tested), else arrivalObjID.
    // CreateNpcShips is TU58 FUN_06f73810.
    unsigned int dockTarget = (unsigned int)group->ArrivalObjID;
    if (group->Name.Length != 0)
        dockTarget = m_Solars->GetMutableRecords().FindByName(group->Name)->ObjectID;
    std::list<CContentNpcShip*> created;
    group->System->CreateNpcShips(&blocks, dockTarget, &created);
    if (dockTarget != 0)
        return spawnedFlag;

    // Block i's ship goes with record i (retail walks the created list without an end test).
    // The record copy is FUN_06f92440.
    std::list<CContentNpcShip*>::iterator spawned = created.begin();
    for (std::vector<CRmShipRecord>::iterator record = records.begin(); record != records.end();
         ++record, ++spawned)
    {
        CContentNpcShip* const npc = *spawned;
        record->ObjectID = npc->GetSpaceObjID();
        record->NpcShip = npc;
        pub::AI::Personality tuned = *npc->GetPersonality();
        RmTuneShipJob(&tuned.JobParams);
        pub::AI::CSetPersonalityParams op;
        op.SetPersonality = 1;
        op.Value = tuned;
        op.StateGraphID = pub::AI::GetStateGraphID(npc->GetSpaceObjID());
        pub::AI::SubmitState(npc->GetSpaceObjID(), &op);
        m_Ships->AddRecord(new CRmShipRecord(*record));
    }

    // -0.9 is DAT_06fbc2b8, set both ways with every other alive ship of a different
    // attitude.
    std::vector<CContentPlayerState*>* players = GetMissionPlayers();
    for (std::vector<CRmShipRecord>::iterator record = records.begin(); record != records.end();
         ++record)
    {
        if (record->Attitude == -2.0f)
            continue;
        for (std::vector<CContentPlayerState*>::iterator player = players->begin();
             player != players->end(); ++player)
        {
            int const playerRep = (*player)->GetReputation();
            int const shipRep = record->NpcShip->GetReputation();
            pub::Reputation::SetAttitude(shipRep, playerRep, record->Attitude);
        }
        for (std::list<CRmSpawnRecord*>::iterator it = m_Ships->GetMutableRecords().Records.begin();
             it != m_Ships->GetMutableRecords().Records.end(); ++it)
        {
            CRmSpawnRecord* const other = *it;
            if (other->State != RM_RECORD_ALIVE)
                continue;
            if (other->ObjectID == record->ObjectID)
                continue;
            if (other->Attitude == record->Attitude)
                continue;
            {
                int const otherRep = other->NpcShip->GetReputation();
                int const shipRep = record->NpcShip->GetReputation();
                pub::Reputation::SetAttitude(shipRep, otherRep, -0.9f);
            }
            {
                int const shipRep = record->NpcShip->GetReputation();
                int const otherRep = other->NpcShip->GetReputation();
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
    CSystemInfo* system = m_Offer->MissionSystem;
    if (system == nullptr)
        return false;
    pub::SpaceObj::LootInfo* info = &inLoot->Info;
    info->SystemID = system->GetSystemID();
    if (inLoot->Kind == RM_LOOT_CRITICAL)
        info->Mission = 1;
    if (inLoot->CriticalLoot != nullptr)
        info->NameID = (unsigned int)(inLoot->CriticalLoot->Name + 0x50bb8);
    if (inLoot->RelPos != 0)
    {
        unsigned int const parent = info->OwnerObjID;
        if ((parent & ID_VALUE_MASK) != 0)
        {
            Vector parentPosition;
            Matrix parentOrientation;
            pub::SpaceObj::GetLocation(parent, parentPosition, parentOrientation);
            Vector linear;
            Vector angular;
            pub::SpaceObj::GetMotion(parent, linear, angular);
            info->Position.x = parentPosition.x + inLoot->RelPosOffset.x;
            info->Position.y = parentPosition.y + inLoot->RelPosOffset.y;
            info->Position.z = parentPosition.z + inLoot->RelPosOffset.z;
            info->Velocity = linear;
            info->AngularVelocity = angular;
            std::memset(&info->Orientation, 0, sizeof(info->Orientation));
            info->Orientation.e[0][0] = 1.0f;
            info->Orientation.e[1][1] = 1.0f;
            info->Orientation.e[2][2] = 1.0f;
            pub::SpaceObj::CreateLoot(inLoot->SpaceObjID, *info);
        }
    }
    else
    {
        pub::SpaceObj::CreateLoot(inLoot->SpaceObjID, *info);
    }

    CRmLootRecord record;
    record.ObjectID = inLoot->SpaceObjID;
    record.ParentID = info->OwnerObjID;
    record.Units = (int)info->Units;
    record.CriticalLootMode = inLoot->CriticalLootMode;
    record.Kind = inLoot->Kind;
    record.HolderID = 0;
    record.CargoSlot = SUBOBJ_ID_NONE;
    record.GoodID = 0;
    if (inLoot->Kind != RM_LOOT_CRITICAL)
        return true;

    record.Flags = RM_RECORD_FLAG_TARGET;
    if (inLoot->CriticalLootMode != RM_CRITICAL_LOOT_DESTROY)
        pub::SpaceObj::SetInvincible2(record.ObjectID, false, true, 1.0f);
    m_Loot->AddRecord(new CRmLootRecord(record));
    CRmLootMessage message(RM_MSG_CRITICAL_LOOT_SPAWNED, record.ObjectID, 0);
    m_Loot->SendToOwner(&message);
    return true;
}

// FUN_06f90f20.
void CRmRuntimeMachine::SpawnRecordLoot(CRmSpawnRecord* record)
{
    for (std::vector<RmLootSpawn>::iterator it = record->Loot.begin(); it != record->Loot.end();
         ++it)
    {
        it->Info.OwnerObjID = record->ObjectID;
        SpawnLoot(&*it);
    }
}

// FUN_06f8ade0.
void CRmRuntimeMachine::AddObjective(int key, CRmObjective* objective)
{
    objective->SetKey(key);
    CMissionObjective* built = objective->CreateMissionObjective(m_Mission, this);
    built->BuildDescription();
    m_ActiveObjectives.push_back(objective);
    m_Objectives.PushBack(built);
    m_ObjectivesChanged = true;
    RefreshObjectives();
}

// The Objectives node at the index of Where, one further when a type 5 objective is anywhere
// in the list.
std::list<CMissionObjective*>::iterator CRmRuntimeMachine::ObjectiveListPosition(
    std::vector<CRmObjective*>::iterator where)
{
    int offset = 0;
    for (std::list<CMissionObjective*>::const_iterator it = m_Objectives.GetObjectives().begin();
         it != m_Objectives.GetObjectives().end(); ++it)
    {
        if ((*it)->GetType() == NNOBJ_TYPE5)
        {
            offset = 1;
            break;
        }
    }
    int steps = (int)(where - m_ActiveObjectives.begin()) + offset;
    std::list<CMissionObjective*>::iterator node = m_Objectives.GetMutableObjectives().begin();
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
    objective->SetKey(key);
    std::list<CMissionObjective*>::iterator node = ObjectiveListPosition(where);
    CMissionObjective* built = objective->CreateMissionObjective(m_Mission, this);
    built->BuildDescription();
    m_ActiveObjectives.insert(where, objective);
    m_Objectives.GetMutableObjectives().insert(node, built);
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
        if ((*it)->GetKey() == key)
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
    if (m_VignetteOffer->TargetShips.IsActive())
    {
        Vector const& center = m_VignetteOffer->TargetShips.Position;
        SpacePopRemoveExclusionSphere(center.x, center.y, center.z, 10000.0f);
    }
    {
        Vector const& center = m_VignetteOffer->Solars.IsActive() ? m_VignetteOffer->Solars.Position
                                                              : m_VignetteOffer->Ships.Position;
        SpacePopRemoveExclusionSphere(center.x, center.y, center.z, 10000.0f);
    }

    // A ship that is not a formation wingman also gets a type 4 guide.
    CRmRecordList shipList = m_Ships->Query(0, RM_RECORD_ALIVE, 0);
    pub::AI::CSetZoneBehaviorParams zoneParams;
    zoneParams.ZoneInvertMode = 2;
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.Records.begin();
         it != shipList.Records.end(); ++it)
    {
        CContentNpcShip* const ship = (*it)->NpcShip;
        ship->SetLongevity(24.0f);
        pub::AI::SubmitState(ship->GetSpaceObjID(), &zoneParams);
        if (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID)
        {
            CGuideDesc desc(GUIDE_TYPE_WANDER, ship);
            ship->SetGuideFromDesc(&desc, true);
        }
    }

    CRmRecordList solarList = m_Solars->Query(-1, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.Records.begin();
         it != solarList.Records.end(); ++it)
        m_VignetteOffer->MissionSystem->SetObjectFlag((*it)->ObjectID, true);

    CRmRecordList lootList = m_Loot->Query(0, 0, 0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.Records.begin();
         it != lootList.Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        if (record->Kind == RM_LOOT_CRITICAL)
            pub::SpaceObj::Destroy(record->ObjectID, DESTROY_VANISH);
        else
            pub::SpaceObj::SetInvincible(record->ObjectID, false, true, 0.0f);
    }

    UnmarkObjects(GetMissionPlayers());
}

// LAB_06f8bb80. No empty test on the players.
void CRmVignetteMachine::OnSucceeded()
{
    FmtStr* text = m_VignetteOffer->RewardText.Build(this);
    std::vector<CContentPlayerState*>* players = GetMissionPlayers();
    for (std::vector<CContentPlayerState*>::iterator it = players->begin(); it != players->end();
         ++it)
    {
        CContentPlayerState* const player = *it;
        // Only strictly closer players; unordered is far.
        bool nearFlag = false;
        if (player->GetShipObject() != nullptr)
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
    unsigned int const firstPlayer = (*players->begin())->GetPlayerID();
    pub::Player::DisplayMissionMessage(firstPlayer, *text, MISSION_MSG_RANDOM_SUCCESS,
                                       true);
}

// FUN_06f8ab10.
void CRmVignetteMachine::UnmarkObjects(std::vector<CContentPlayerState*> const* players)
{
    CRmRecordList shipList = m_Ships->Query(0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = shipList.Records.begin();
         it != shipList.Records.end(); ++it)
    {
        CContentNpcShip* const ship = (*it)->NpcShip;
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), ship->GetSpaceObjID(), 0);
    }
    CRmRecordList solarList = m_Solars->Query(-1, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = solarList.Records.begin();
         it != solarList.Records.end(); ++it)
    {
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), (*it)->ObjectID, 0);
    }
    CRmRecordList lootList = m_Loot->Query(0, 0, 0, RM_RECORD_ALIVE, 0);
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.Records.begin();
         it != lootList.Records.end(); ++it)
    {
        for (std::vector<CContentPlayerState*>::const_iterator player = players->begin();
             player != players->end(); ++player)
            pub::Player::MarkObj((*player)->GetPlayerID(), (*it)->ObjectID, 0);
    }
    // The held critical loot (State 4) leaves its holder's cargo. Retail assigns the query
    // into the loot list above (FuncInfo 06fc6698 has no fourth list).
    lootList.Records = m_Loot->Query(0, 0, 0, 4, 0).Records;
    for (std::list<CRmSpawnRecord*>::iterator it = lootList.Records.begin();
         it != lootList.Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        pub::Player::RemoveCargo(record->HolderID, record->CargoSlot, 1);
    }
}

// FUN_06f8c460 (the vignette machine's slot 2) and its helpers: RandomMissionVignette.cpp.

// FUN_06f890f0.
bool __cdecl CreateRmRuntimeMachine(CRmOffer* offer, CRmRuntimeMachine** out)
{
    CRmRuntimeMachine* machine = nullptr;
    if (offer->MachineType > 0 && offer->MachineType <= RM_MACHINE_ASSASSINATE_SOLAR)
        machine = new CRmVignetteMachine(static_cast<CRmVignetteOffer*>(offer));
    *out = machine;
    return machine != nullptr;
}

// FUN_06f877c0.
CRmRecordList CRmLootMachine::Query(int inCriticalLootMode, int kind, unsigned int inParentID,
                                    int inState, unsigned int inHolderID)
{
    CRmRecordList result;
    for (std::list<CRmSpawnRecord*>::iterator it = m_Records.Records.begin();
         it != m_Records.Records.end(); ++it)
    {
        CRmLootRecord* const record = static_cast<CRmLootRecord*>(*it);
        if (inParentID != 0 && record->ParentID != inParentID)
            continue;
        if (inHolderID != 0 && record->HolderID != inHolderID)
            continue;
        if (inCriticalLootMode != 0 && record->CriticalLootMode != inCriticalLootMode)
            continue;
        if (kind != 0 && record->Kind != kind)
            continue;
        if (inState != 0 && record->State != inState)
            continue;
        result.Records.push_back(record);
    }
    return result;
}
