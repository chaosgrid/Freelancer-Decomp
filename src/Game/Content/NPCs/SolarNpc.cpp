// Parsing of the solar NPC keys of an [Object] entry and the solar NPC class declared in
// SolarNpc.h.
//
// Retail: Content.dll, TU24 (06ed5390-06ed5a70).

#include "SolarNpc.h"
#include "Bases/BaseDB.h"               // FindContentBaseInfo (TU17 FUN_06eac0c0)
#include "PilotPersonalities.h"   // GetPilotPersonality (TU45 FUN_06f3e020)
#include "Universe/SystemInfo.h"           // CSystemInfo::SystemId
#include "Core/StaticIDs.h"     // TU24's 16 static-init thunks 06ed5390-06ed5570
#include "Core/ContentInternal.h"     // ID_VALUE_MASK
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"   // pub::StateGraph::GetStateGraph
#include "Server/Pub.h"

// FUN_06ed5590. "base" only takes the first one; read_comm_ini_data runs before "pilot" and
// "behavior".
bool __cdecl ParseSolarNpcKey(INIReader* reader, CSolarNpcDesc* desc)
{
    bool result = true;
    if (reader->IsValue("nickname"))
    {
        desc->m_Nickname = reader->GetValueString();
        return result;
    }
    if (reader->IsValue("base"))
    {
        if (desc->m_Base != nullptr)
            return result;
        unsigned int baseID;
        pub::GetBaseID(baseID, reader->GetValueString());
        desc->m_Base = FindContentBaseInfo(&baseID);
        return result;
    }
    if (reader->IsValue("reputation"))
    {
        pub::Reputation::GetReputationGroup(desc->m_ReputationGroup, reader->GetValueString());
        return result;
    }
    if (desc->ReadCommINIData(*reader))
        return result;
    if (reader->IsValue("pilot"))
    {
        unsigned int pilotID = CreateID(reader->GetValueString());
        if (GetPilotPersonality(&pilotID, &desc->m_Personality))
            desc->m_HasPersonality = true;
        return result;
    }
    if (reader->IsValue("behavior"))
    {
        desc->m_StateGraph = pub::StateGraph::GetStateGraph(reader->GetValueString(),
                                                            pub::StateGraph::LEADER);
        return result;
    }
    result = false;
    return result;
}

// Inlined in FUN_06ed5720 (the base ctor's unused argument is the Group local).
CSolarNpcReputation::CSolarNpcReputation(char const* nickname, unsigned int const& group)
{
    pub::Reputation::GetReputation(m_Reputation, nickname);
    pub::Reputation::SetAffiliation(m_Reputation, group);
}

// FUN_06ed5720. The handle copied raw from the parameters is overwritten, never released;
// without a reputation group it is cleared even when the parameters carried one.
CSolarNpc::CSolarNpc(CSolarNpcDesc const* desc)
    : CContentSpaceObj(desc)
    , m_StateGraph(desc->m_StateGraph)
    , m_HasPersonality(desc->m_HasPersonality)
{
    if (m_HasPersonality)
        m_Personality = desc->m_Personality;

    m_SpaceObjID = pub::GetNicknameID(GetNickname().data);
    SetMsgIDPrefix(desc->GetStoredMsgIDPrefix().data);

    if ((m_SpaceObjID & ID_VALUE_MASK) != 0 && desc->m_ReputationGroup != 0xffffffff)
    {
        unsigned int group = desc->m_ReputationGroup;
        m_ReputationHandle = new CSolarNpcReputation(GetNickname().data, group);
    }
    else
    {
        m_ReputationHandle = nullptr;
    }
}

// 06ed59f0.
bool CSolarNpc::IsInCombat()
{
    return m_InCombat;
}

// LAB_06ed5a00. The system is not null-tested.
void CSolarNpc::CombatStateNotification(CSNType type, Uint param1, Uint param2)
{
    pub::Controller::CombatStateMessage msg;
    msg.type = (unsigned int)type;
    msg.objectID = param1;
    msg.targetID = param2;
    msg.systemID = GetSystem()->GetSystemID();
    m_InCombat = (type == CSN_ENGAGE);
    unsigned int controller = 0;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::COMBAT_STATE, &msg);
}

// FUN_06ed5940.
void CSolarNpc::DeleteReputationHandle()
{
    if (m_ReputationHandle != nullptr)
        delete m_ReputationHandle;
    m_ReputationHandle = nullptr;
}

// FUN_06ed5960 (result dropped).
void CSolarNpc::SubmitPersonalityState(bool submit)
{
    if (m_ReputationHandle == nullptr || !submit || m_StateGraph == -1)
        return;
    pub::AI::CSetPersonalityParams params;
    params.m_StateGraphID = m_StateGraph;
    params.m_ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(this);
    params.m_DirectiveCallbackObject = nullptr;
    params.m_SetPersonality = m_HasPersonality ? 1 : 0;
    if (m_HasPersonality)
        params.m_Value = m_Personality;
    pub::AI::SubmitState(m_SpaceObjID, &params);
}
