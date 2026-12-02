// The TU61 state machine message types, the parametrised random-mission texts, the offer
// classes (CRmOffer, conversations, offer components, vignette offer) and the three name
// tables (text parameters, comm triggers, comm targets) declared in RandomMissionRuntime.h and
// RandomMissionOffer.h.
//
// Retail: Content.dll, TU61.

#include "RandomMissions/RandomMissionRuntime.h"

#include "Core/ContentMessageRouter.h"   // g_MessageRouter (DAT_06fcf254)
#include "NPCs/FactionProps.h"           // GetFactionNames, FactionNames
#include "NPCs/NpcArchetypes.h"               // GetSecondNameValues & co (TU42 name readers)
#include "Encounters/RandomEncounters.h"       // RmKillableSolar, RmCriticalLoot
#include "RandomMissions/RandomMissionGen.h"       // GetRmZoneAtPosition
#include "RandomMissions/RandomMissionOffer.h"
#include "Universe/SystemInfo.h"             // CSystemInfo::SystemId
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Net.h"
#include "Server/Pub.h"

#include <string.h>

// =======================================================================================
// TU61 message types (static initialisers LAB_06f842a0 ... LAB_06f84520, 0x20 apart, in
// this order). Retail increments the exported generator inline; the port calls the exported
// Common function that does the same.
// =======================================================================================

unsigned int const RM_MSG_START_MACHINE = CStateMachineMessage::GenerateUniqueMessageType();         // 06f842a0
unsigned int const RM_MSG_MACHINE_STARTED = CStateMachineMessage::GenerateUniqueMessageType();       // 06f842c0
unsigned int const RM_MSG_MACHINE_SUCCEEDED = CStateMachineMessage::GenerateUniqueMessageType();     // 06f842e0
unsigned int const RM_MSG_MACHINE_FAILED = CStateMachineMessage::GenerateUniqueMessageType();        // 06f84300
unsigned int const RM_MSG_REFRESH_OBJECTIVES = CStateMachineMessage::GenerateUniqueMessageType();    // 06f84320
unsigned int const RM_MSG_SHIP_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();        // 06f84340
unsigned int const RM_MSG_GROUP_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();       // 06f84360
unsigned int const RM_MSG_GROUP_TARGETS_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();// 06f84380
unsigned int const RM_MSG_SOLAR_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();       // 06f843a0
unsigned int const RM_MSG_CRITICAL_LOOT_SPAWNED = CStateMachineMessage::GenerateUniqueMessageType();  // 06f843c0
unsigned int const RM_MSG_LOOT_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();        // 06f843e0
unsigned int const RM_MSG_LOOT_PICKED_UP = CStateMachineMessage::GenerateUniqueMessageType();         // 06f84400
unsigned int const RM_MSG_CRITICAL_LOOT_GONE = CStateMachineMessage::GenerateUniqueMessageType();     // 06f84420
unsigned int const RM_MSG_LOOT_HOLDER_DOCKED = CStateMachineMessage::GenerateUniqueMessageType();     // 06f84440
unsigned int const RM_MSG_LOOT_DROPPED = CStateMachineMessage::GenerateUniqueMessageType();          // 06f84460
unsigned int const RM_MSG_LOOT_LOST = CStateMachineMessage::GenerateUniqueMessageType();             // 06f84480
unsigned int const RM_MSG_COUNTDOWN_TICK = CStateMachineMessage::GenerateUniqueMessageType();        // 06f844a0
unsigned int const RM_MSG_SPAWN_GROUP = CStateMachineMessage::GenerateUniqueMessageType();           // 06f844c0
unsigned int const RM_MSG_CONVERSATION = CStateMachineMessage::GenerateUniqueMessageType();         // 06f844e0
unsigned int const RM_MSG_PLAYER_LEFT = CStateMachineMessage::GenerateUniqueMessageType();           // 06f84500
unsigned int const RM_MSG_DROP_LOOT = CStateMachineMessage::GenerateUniqueMessageType();             // 06f84520

// FUN_06f86d90.
CRmMachineFailedMessage::CRmMachineFailedMessage(int inReason)
    : CStateMachineMessage(RM_MSG_MACHINE_FAILED)
    , m_Reason(inReason)
{
}

// FUN_06f86de0: StateMachineMessage::operator new(0x20); a failed new returns null.
CStateMachineMessage* CRmMachineFailedMessage::Clone() const
{
    return new CRmMachineFailedMessage(*this);
}

// FUN_06f86e40.
CRmPlayerLeftMessage::CRmPlayerLeftMessage(unsigned int inPlayerID)
    : CStateMachineMessage(RM_MSG_PLAYER_LEFT)
    , m_PlayerID(inPlayerID)
{
}

// FUN_06f86e70: as FUN_06f86de0.
CStateMachineMessage* CRmPlayerLeftMessage::Clone() const
{
    return new CRmPlayerLeftMessage(*this);
}

// =======================================================================================
// .data name tables shared by TU61 and TU63
// =======================================================================================

RmNamedValue const g_RmTextParamNames[15] = {
    {"FSTRING_PARAM_NONE", RM_TEXT_PARAM_NONE},
    {"OFFER_GROUP", RM_TEXT_PARAM_OFFER_GROUP},
    {"HOSTILE_GROUP", RM_TEXT_PARAM_HOSTILE_GROUP},
    {"BIG_SOLAR", RM_TEXT_PARAM_BIG_SOLAR},
    {"OTHER_SOLAR", RM_TEXT_PARAM_OTHER_SOLAR},
    {"CRITICAL_LOOT", RM_TEXT_PARAM_CRITICAL_LOOT},
    {"TARGET_FULL_NAME", RM_TEXT_PARAM_TARGET_FULL_NAME},
    {"REWARD_MONEY", RM_TEXT_PARAM_REWARD_MONEY},
    {"FACTION_REWARD", RM_TEXT_PARAM_FACTION_REWARD},
    {"FACTION_HIT", RM_TEXT_PARAM_FACTION_HIT},
    {"TIME_TO_RETURN_TO_BATTLE", RM_TEXT_PARAM_TIME_TO_RETURN_TO_BATTLE},
    {"MISSION_DIFFICULTY", RM_TEXT_PARAM_MISSION_DIFFICULTY},
    {"OFFER_BASE", RM_TEXT_PARAM_OFFER_BASE},
    {"TARGET_ZONE", RM_TEXT_PARAM_TARGET_ZONE},
    {"TARGET_SYSTEM", RM_TEXT_PARAM_TARGET_SYSTEM},
};

RmNamedValue const g_RmCommTriggerNames[17] = {
    {"NONE", 0},
    {"IN_SPACE_IN_SYSTEM", RM_COMM_IN_SPACE_IN_SYSTEM},
    {"IN_SPACE_NOT_IN_SYSTEM", RM_COMM_IN_SPACE_NOT_IN_SYSTEM},
    {"LEFT_COMBAT_AREA", RM_COMM_LEFT_COMBAT_AREA},
    {"REENTERED_COMBAT_AREA", RM_COMM_REENTERED_COMBAT_AREA},
    {"GLOBAL_SUCCESS", RM_COMM_GLOBAL_SUCCESS},
    {"GLOBAL_FAIL_COMBAT_RANGE", RM_COMM_GLOBAL_FAIL_COMBAT_RANGE},
    {"GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT", RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT},
    {"GLOBAL_FAIL_OTHER", RM_COMM_GLOBAL_FAIL_OTHER},
    {"PLAYER_IN_PRE_BATTLE_SPAWN_RANGE", RM_COMM_PRE_BATTLE_SPAWN_RANGE},
    {"SUCCESS_KILLED_ALL_GOING_TO_MAIN", RM_COMM_KILLED_ALL_GOING_TO_MAIN},
    {"SUCCESS_NOT_KILLED_ALL_GOING_TO_MAIN", RM_COMM_NOT_KILLED_ALL_GOING_TO_MAIN},
    {"PLAYER_IN_MAIN_BATTLE_SOLAR_SPAWN_RANGE", RM_COMM_MAIN_BATTLE_SOLAR_SPAWN_RANGE},
    {"PLAYER_IN_MAIN_BATTLE_SHIP_SPAWN_RANGE", RM_COMM_MAIN_BATTLE_SHIP_SPAWN_RANGE},
    {"FIRST_FRIENDLY_SPAWN", RM_COMM_FIRST_FRIENDLY_SPAWN},
    {"FIRST_BIG_SHIP_SPAWN", RM_COMM_FIRST_BIG_SHIP_SPAWN},
    {"FIRST_DEFENSIVE_SHIP_SPAWN", RM_COMM_FIRST_DEFENSIVE_SHIP_SPAWN},
};

RmNamedValue const g_RmCommTargetNames[12] = {
    {"NONE", RM_TARGET_NONE},
    {"BASE", RM_TARGET_BASE},
    {"BIG_SOLAR", RM_TARGET_BIG_SOLAR},
    {"BIG_SHIP", RM_TARGET_BIG_SHIP},
    {"DEFENSIVE_SHIP", RM_TARGET_DEFENSIVE_SHIP},
    {"FRIENDLY_SHIP", RM_TARGET_FRIENDLY_SHIP},
    {"PLAYER", RM_TARGET_PLAYER},
    {"ALL_PLAYERS", RM_TARGET_ALL_PLAYERS},
    {"PLAYERS_IN_RANGE", RM_TARGET_PLAYERS_IN_RANGE},
    {"PLAYERS_OUT_OF_RANGE", RM_TARGET_PLAYERS_OUT_OF_RANGE},
    {"PLAYERS_IN_SYSTEM", RM_TARGET_PLAYERS_IN_SYSTEM},
    {"PLAYERS_OUT_OF_SYSTEM", RM_TARGET_PLAYERS_OUT_OF_SYSTEM},
};

// =======================================================================================
// TU61 -- text with parameters (vtable 06fbc700)
// =======================================================================================

// Inlined at every owner (e.g. FUN_06f9efb0, FUN_06f99560).
CRmParamText::CRmParamText()
    : m_StrID(0)
{
}

// FUN_06f85550.
CRmParamText::~CRmParamText()
{
}

// FUN_06f84540. A name not in the table appends the previous lookup's value; for the first
// value that is retail's uninitialised stack slot, for which the port uses 0
// (FSTRING_PARAM_NONE).
void CRmParamText::Parse(INIReader* reader, unsigned int index)
{
    m_StrID = reader->GetValueInt(index);
    unsigned int valueIndex = index + 1;
    int param = 0;
    while (!reader->IsValueEmpty(valueIndex))
    {
        char const* name = reader->GetValueString(valueIndex);
        ++valueIndex;
        for (int row = 0; row < 15; ++row)
        {
            if (g_RmTextParamNames[row].name != nullptr &&
                _stricmp(name, g_RmTextParamNames[row].name) == 0)
            {
                param = g_RmTextParamNames[row].value;
                break;
            }
        }
        m_Params.insert(m_Params.end(), param);
    }
}

// LAB_06f84740.
FmtStr* CRmParamText::Build(IRmTextParamSource* source)
{
    if (m_Text.m_MadLibID != 0)
        return &m_Text;

    m_Text.BeginMadLib((unsigned int)m_StrID);
    for (std::vector<int>::iterator param = m_Params.begin(); param != m_Params.end(); ++param)
        source->GetTextParam(*param, &m_Text);
    m_Text.EndMadLib();
    return &m_Text;
}

// LAB_06f85430.
bool CRmParamText::IsEmpty() const
{
    return m_StrID == 0;
}

// =======================================================================================
// TU61 -- the random-mission offer (RandomMissionOffer.h)
// =======================================================================================

unsigned int g_RmShipGroupSerial = 0;                            // DAT_06fd3c08

// FUN_06f89400. The members' defaults are the ctor's stores; +0x2c..+0x38 are not written by
// retail (see the header).
CRmOffer::CRmOffer(int inMachineType)
    : m_MachineType(inMachineType)
{
}

// FUN_06f883e0.
CRmOffer::~CRmOffer()
{
}

// FUN_06f89550.
bool CRmOffer::GetTextParam(int param, FmtStr* out)
{
    switch (param)
    {
    case RM_TEXT_PARAM_OFFER_GROUP:
    {
        unsigned int const group = (unsigned int)m_OfferGroup;
        out->AppendRepGroup(group);
        return true;
    }
    case RM_TEXT_PARAM_HOSTILE_GROUP:
        out->AppendRepGroup(m_HostileGroup);
        return true;
    case RM_TEXT_PARAM_REWARD_MONEY:
        out->AppendInt((unsigned int)m_Reward);
        return true;
    case RM_TEXT_PARAM_FACTION_REWARD:     // x 100.0f (DAT_06fb8574) on x87, exact in double
        out->AppendInt((unsigned int)(
            (int)((double)m_RepReward * 100.0)));
        return true;
    case RM_TEXT_PARAM_FACTION_HIT:
        out->AppendInt((unsigned int)(
            (int)((double)m_RepHit * 100.0)));
        return true;
    case RM_TEXT_PARAM_MISSION_DIFFICULTY:
        out->AppendInt((unsigned int)(int)m_Difficulty);
        return true;
    case RM_TEXT_PARAM_OFFER_BASE:
        out->AppendBase(m_OfferBase);
        return true;
    case RM_TEXT_PARAM_TARGET_SYSTEM:
    {
        unsigned int nameID = (unsigned int)param;    // the argument slot
        pub::System::GetName(m_System->m_SystemID, nameID);
        out->AppendString(nameID);
        return true;
    }
    default:    // 3, 4, 5, 6, 10, 13 and everything outside 1..14
        return false;
    }
}

// =======================================================================================
// TU61 comm sequence lines and conversations
// =======================================================================================

// FUN_06f84790.
CRmLine::CRmLine()
    : CGcsPlayerListLine(nullptr)
    , m_SpeakerKind(0)
    , m_TargetKind(0)
    , m_Prepared(0)
{
    m_Text.length = 0;
    m_Text.data[0] = '\0';
}

// FUN_06f849c0; the base CanPlay (FUN_06ed6710) is called directly.
bool CRmLine::CanPlay()
{
    if (CGcsPlayerListLine::CanPlay() && m_Prepared != 0)
        return true;
    return false;
}

// FUN_06f84820: new 0x90 member-wise copy; a failed new returns null.
CGcsCloneableLine* CRmLine::Clone()
{
    return new CRmLine(*this);
}

// FUN_06f84a20. The old line pointers are not deleted.
void CRmConversationBase::CloneLines()
{
    std::vector<CGcsLine*> copies;
    for (std::vector<CGcsLine*>::iterator it = m_Lines.begin(); it != m_Lines.end(); ++it)
    {
        CGcsLine* const copy = static_cast<CGcsCloneableLine*>(*it)->Clone();
        copies.insert(copies.end(), 1, copy);
    }
    m_Lines = copies;
}

// FUN_06f84c00.
bool CRmConversation::IsValid()
{
    if (!m_Ready)
        return false;
    for (std::vector<CGcsLine*>::iterator it = m_Lines.begin(); it != m_Lines.end(); ++it)
    {
        if (!(*it)->CanPlay())
            return false;
    }
    return true;
}

// FUN_06f84c40: new 0x24 member copy, then the copy's slot 6.
CRmConversationBase* CRmConversation::Clone()
{
    CRmConversation* const copy = new CRmConversation(*this);
    copy->CloneLines();
    return copy;
}

// FUN_06f71080 (one ICF body for every class storing its argument at +0x20).
void CRmConversation::SetTrigger(int inTrigger)
{
    m_Trigger = inTrigger;
}

// LAB_06f84d30.
int CRmConversation::GetTrigger()
{
    return m_Trigger;
}

// LAB_06f84d40.
void CRmConversation::MarkReady()
{
    m_Ready = true;
}

// LAB_06f84d50.
float CRmConversation::GetDelay()
{
    return m_Delay;
}

// LAB_06f84d60.
void CRmConversation::SetDelay(float inDelay)
{
    m_Delay = inDelay;
}

// FUN_06f89230.
CRmObjectiveMap::~CRmObjectiveMap()
{
    for (std::map<int, CRmParamText*>::iterator it = m_Objectives.begin(); it != m_Objectives.end();
         ++it)
    {
        if (it->second != nullptr)
        {
            delete it->second;
            it->second = nullptr;
        }
    }
}

// FUN_06f84d70: MessageHandler(DAT_06fcf254) registers with the router.
CRmOfferComponent::CRmOfferComponent()
    : CMessageHandler(g_MessageRouter)
{
}

// FUN_06f84e60.
CRmOfferComponent::~CRmOfferComponent()
{
}

// FUN_06ebf6f0: empty.
void CRmOfferComponent::ReceiveMessage(CStateMachineMessage* /*Msg*/)
{
}

// FUN_06f88500.
CRmShipComponent::~CRmShipComponent()
{
}

// FUN_06f88500 through vtable 06fbc8dc (ICF with the ship component's).
CRmTargetShipComponent::~CRmTargetShipComponent()
{
}

// FUN_06f88620.
CRmSolarComponent::~CRmSolarComponent()
{
}

// FUN_06f862e0.
CRmShipSpawn::CRmShipSpawn()
{
}

// FUN_06f86420.
CRmShipSpawn::~CRmShipSpawn()
{
}

// FUN_06f865e0.
RmShipGroup::RmShipGroup()
{
    MatrixSetIdentity(orientation);
    position = {0.0f, 0.0f, 0.0f};
    name.length = 0;
    name.data[0] = '\0';
    formation.m_ID = CreateID("transport_liberty");
    ++g_RmShipGroupSerial;
    serial = g_RmShipGroupSerial;
}

// FUN_06f88240; the component ctors are inlined. Unwind states 1..0xc follow the member order.
CRmVignetteOffer::CRmVignetteOffer(int inMachineType)
    : CRmOffer(inMachineType)
{
}

// FUN_06f88710; the member dtors are inlined.
CRmVignetteOffer::~CRmVignetteOffer()
{
    ReleaseTargetName();
}

// FUN_06f88940. The first ship carrying the name, in a spawned group, keeps it; otherwise the
// faction's name tables (GetFactionNames, not null-tested) get the parts back.
void CRmVignetteOffer::ReleaseTargetName()
{
    if (m_TargetName.first.m_MadLibID == 0 && m_TargetName.second.m_MadLibID == 0)
        return;

    bool found = false;
    unsigned char keep = 0;
    std::vector<RmShipGroup> const* const groupLists[2] = {&m_TargetShips.m_Groups, &m_Ships.m_Groups};
    for (int listIndex = 0; listIndex < 2 && !found; ++listIndex)
    {
        std::vector<RmShipGroup> const* const groups = groupLists[listIndex];
        for (std::vector<RmShipGroup>::const_iterator group = groups->begin();
             group != groups->end() && !found; ++group)
        {
            for (std::vector<CRmShipSpawn>::const_iterator ship = group->ships.begin();
                 ship != group->ships.end(); ++ship)
            {
                if (ship->m_TargetName != nullptr)
                {
                    keep = group->spawned;
                    found = true;
                    break;
                }
            }
        }
    }
    if (found && keep != 0)
        return;

    FactionNames* const names = GetFactionNames(&m_TargetName.affiliation);
    int pilotFirst = 0;
    int pilotLast = 0;
    GetSecondNameValues(&m_TargetName.first, &m_TargetName.second, &pilotFirst, &pilotLast);
    if (pilotFirst != 0 && pilotLast != 0)
    {
        names->ReleasePilotName(pilotFirst, pilotLast, true);
    }
    else
    {
        int largeShipName = 0;
        GetSecondNameThirdValue(&m_TargetName.first, &m_TargetName.second, &largeShipName);
        if (largeShipName != 0)
            names->ReleaseLargeShipName(largeShipName, true);
    }

    int desig = 0;
    GetFirstNameValue(&m_TargetName.first, &m_TargetName.second, &desig);
    int desigNumber = -1;
    GetFirstNameLastValue(&m_TargetName.first, &m_TargetName.second, &desigNumber);
    names->ReleaseFormationDesig(desig, desigNumber, true);
}

// FUN_06f89650.
void CRmVignetteOffer::CountCriticalLoot(std::vector<RmShipGroup> const* groups,
                                         RmCriticalLoot const** outLoot,
                                         int* inOutCount) const
{
    for (std::vector<RmShipGroup>::const_iterator group = groups->begin();
         group != groups->end(); ++group)
    {
        for (std::vector<CRmShipSpawn>::const_iterator ship = group->ships.begin();
             ship != group->ships.end(); ++ship)
        {
            for (std::vector<RmLootSpawn>::const_iterator loot = ship->m_Loot.begin();
                 loot != ship->m_Loot.end(); ++loot)
            {
                if (loot->kind != RM_LOOT_CRITICAL)
                    continue;
                *outLoot = loot->criticalLoot;
                *inOutCount += loot->m_Info.units;
                if (*inOutCount > 1)
                    break;
            }
        }
    }
}

// LAB_06f896f0. OTHER_SOLAR with more than one solar uses the second one's string id + 1
// (the plural text). TARGET_FULL_NAME for a large ship appends the second value the first
// reader left, as retail.
bool CRmVignetteOffer::GetTextParam(int param, FmtStr* out)
{
    if (CRmOffer::GetTextParam(param, out))
        return true;

    switch (param)
    {
    case RM_TEXT_PARAM_BIG_SOLAR:
    {
        for (std::list<RmSolarSpawn>::const_iterator solar = m_Solars.m_Solars.begin();
             solar != m_Solars.m_Solars.end(); ++solar)
        {
            if (solar->solarType == RM_SOLAR_BIG)
            {
                out->AppendInstallation(solar->arch->stringID);
                return true;
            }
        }
        return false;
    }
    case RM_TEXT_PARAM_OTHER_SOLAR:
    {
        int count = 0;
        RmKillableSolar const* arch = nullptr;
        for (std::list<RmSolarSpawn>::const_iterator solar = m_Solars.m_Solars.begin();
             solar != m_Solars.m_Solars.end(); ++solar)
        {
            if (solar->solarType != RM_SOLAR_DEFENSIVE && solar->solarType != RM_SOLAR_KILLABLE_NEUTRAL)
                continue;

            arch = solar->arch;
            ++count;
            if (count > 1)
            {
                out->AppendInstallation(arch->stringID + 1);
                return true;
            }
        }
        if (count == 0)
            return false;
        out->AppendInstallation(arch->stringID);
        return true;
    }
    case RM_TEXT_PARAM_CRITICAL_LOOT:
    {
        RmCriticalLoot const* loot = nullptr;
        int count = 0;
        CountCriticalLoot(&m_TargetShips.m_Groups, &loot, &count);
        if (count <= 1)
        {
            CountCriticalLoot(&m_Ships.m_Groups, &loot, &count);
            if (count <= 1)
            {
                for (std::list<RmSolarSpawn>::const_iterator solar = m_Solars.m_Solars.begin();
                     solar != m_Solars.m_Solars.end(); ++solar)
                {
                    for (std::vector<RmLootSpawn>::const_iterator it = solar->loot.begin();
                         it != solar->loot.end(); ++it)
                    {
                        if (it->kind != RM_LOOT_CRITICAL)
                            continue;
                        count += it->m_Info.units;
                        loot = it->criticalLoot;
                        if (count > 1)
                            break;
                    }
                }
            }
        }
        if (count == 0)
            return false;
        out->AppendLoot(loot->name);
        return true;
    }
    case RM_TEXT_PARAM_TARGET_FULL_NAME:
    {
        int first = 0;
        int second = 0;
        GetSecondNameValues(&m_TargetName.first, &m_TargetName.second, &first, &second);
        if (first != 0 && second != 0)
        {
            out->AppendString((unsigned int)first);
            out->AppendString((unsigned int)second);
            return true;
        }
        int largeShipName = 0;
        GetSecondNameThirdValue(&m_TargetName.first, &m_TargetName.second, &largeShipName);
        if (largeShipName == 0)
            return false;
        FactionNames* const names = GetFactionNames(&m_TargetName.affiliation);
        out->AppendString((unsigned int)names->GetLargeShipDesig());
        out->AppendString((unsigned int)second);
        return true;
    }
    case RM_TEXT_PARAM_TARGET_ZONE:
    {
        Vector position;
        if (m_TargetShips.m_Active)
            position = m_TargetShips.m_Position;
        else if (m_Ships.m_Active)
            position = m_Ships.m_Position;
        else
            position = m_Solars.m_Position;
        unsigned int const zone = GetRmZoneAtPosition(m_System, &position);
        out->AppendZoneID(zone);
        return true;
    }
    default:
        return false;
    }
}
