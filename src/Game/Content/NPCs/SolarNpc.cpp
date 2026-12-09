// Parsing of the solar NPC keys of an [Object] entry and the solar NPC class declared in
// SolarNpc.h.
//
// Retail: Content.dll.

#include "SolarNpc.h"
#include "Bases/BaseDB.h"
#include "PilotPersonalities.h"
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"     // TU24's 16 static-init thunks 06ed5390-06ed5570
#include "Core/ContentInternal.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"

// "base" only takes the first one; read_comm_ini_data runs before "pilot" and
// "behavior".
// Retail: 0x06ed5590
bool __cdecl ParseSolarNpcKey(INIReader* reader, CSolarNpcDesc* desc)
{
    bool result = true;
    if (reader->IsValue("nickname"))
    {
        desc->Nickname = reader->GetValueString();
        return result;
    }
    if (reader->IsValue("base"))
    {
        if (desc->Base != nullptr)
            return result;
        unsigned int baseID;
        pub::GetBaseID(baseID, reader->GetValueString());
        desc->Base = FindContentBaseInfo(&baseID);
        return result;
    }
    if (reader->IsValue("reputation"))
    {
        pub::Reputation::GetReputationGroup(desc->ReputationGroup, reader->GetValueString());
        return result;
    }
    if (desc->ReadCommINIData(*reader))
        return result;
    if (reader->IsValue("pilot"))
    {
        unsigned int pilotID = CreateID(reader->GetValueString());
        if (GetPilotPersonality(&pilotID, &desc->PilotPersonality))
            desc->HasPersonality = true;
        return result;
    }
    if (reader->IsValue("behavior"))
    {
        desc->StateGraph = pub::StateGraph::GetStateGraph(reader->GetValueString(),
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

// The handle copied raw from the parameters is overwritten, never released;
// without a reputation group it is cleared even when the parameters carried one.
// Retail: 0x06ed5720
CSolarNpc::CSolarNpc(CSolarNpcDesc const* desc)
    : CContentSpaceObj(desc)
    , m_StateGraph(desc->StateGraph)
    , m_HasPersonality(desc->HasPersonality)
{
    if (m_HasPersonality)
        m_Personality = desc->PilotPersonality;

    SpaceObjID = pub::GetNicknameID(Nickname.Data);
    SetMsgIDPrefix(desc->GetStoredMsgIDPrefix().Data);

    if ((SpaceObjID & ID_VALUE_MASK) != 0 && desc->ReputationGroup != 0xffffffff)
    {
        unsigned int group = desc->ReputationGroup;
        ReputationHandle = new CSolarNpcReputation(Nickname.Data, group);
    }
    else
    {
        ReputationHandle = nullptr;
    }
}

// Retail: 0x06ed59f0
bool CSolarNpc::IsInCombat()
{
    return m_InCombat;
}

// The system is not null-tested.
// Retail: 0x06ed5a00
void CSolarNpc::CombatStateNotification(CSNType type, Uint objectID, Uint targetID)
{
    pub::Controller::CombatStateMessage msg;
    msg.Type = (unsigned int)type;
    msg.ObjectID = objectID;
    msg.TargetID = targetID;
    msg.SystemID = GetSystem()->GetSystemID();
    m_InCombat = (type == CSN_ENGAGE);
    unsigned int controller = 0;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::COMBAT_STATE, &msg);
}

// Retail: 0x06ed5940
void CSolarNpc::DeleteReputationHandle()
{
    if (ReputationHandle != nullptr)
        delete ReputationHandle;
    ReputationHandle = nullptr;
}

// FUN_06ed5960 (result dropped).
void CSolarNpc::SubmitPersonalityState(bool submit)
{
    if (ReputationHandle == nullptr || !submit || m_StateGraph == -1)
        return;
    pub::AI::CSetPersonalityParams params;
    params.StateGraphID = m_StateGraph;
    params.ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(this);
    params.DirectiveCallbackObject = nullptr;
    params.SetPersonality = m_HasPersonality ? 1 : 0;
    if (m_HasPersonality)
        params.Value = m_Personality;
    pub::AI::SubmitState(SpaceObjID, &params);
}
