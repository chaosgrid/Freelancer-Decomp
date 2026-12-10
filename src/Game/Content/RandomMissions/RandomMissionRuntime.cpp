// The state machine message types, the parametrised random-mission texts, the offer
// classes (CRmOffer, conversations, offer components, vignette offer) and the three name
// tables (text parameters, comm triggers, comm targets) declared in RandomMissionRuntime.h and
// RandomMissionOffer.h.
//
// Retail: Content.dll.

#include "RandomMissionRuntime.h"

#include "Core/ContentMessageRouter.h"
#include "NPCs/FactionProps.h"
#include "NPCs/NpcArchetypes.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissionGen.h"
#include "RandomMissionOffer.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <string.h>

// =======================================================================================
// Message types, made in this order at static initialisation. The original increments the
// exported generator inline; here the exported Common function that does the same is called.
// =======================================================================================

unsigned int const RM_MSG_START_MACHINE = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_MACHINE_STARTED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_MACHINE_SUCCEEDED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_MACHINE_FAILED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_REFRESH_OBJECTIVES = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_SHIP_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_GROUP_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_GROUP_TARGETS_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_SOLAR_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_CRITICAL_LOOT_SPAWNED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_LOOT_DESTROYED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_LOOT_PICKED_UP = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_CRITICAL_LOOT_GONE = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_LOOT_HOLDER_DOCKED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_LOOT_DROPPED = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_LOOT_LOST = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_COUNTDOWN_TICK = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_SPAWN_GROUP = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_CONVERSATION = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_PLAYER_LEFT = CStateMachineMessage::GenerateUniqueMessageType();
unsigned int const RM_MSG_DROP_LOOT = CStateMachineMessage::GenerateUniqueMessageType();

// Retail: 0x06f86d90
CRmMachineFailedMessage::CRmMachineFailedMessage(int inReason)
    : CStateMachineMessage(RM_MSG_MACHINE_FAILED)
    , Reason(inReason)
{
}

// A failed new returns null.
// Retail: 0x06f86de0
CStateMachineMessage* CRmMachineFailedMessage::Clone() const
{
    return new CRmMachineFailedMessage(*this);
}

// Retail: 0x06f86e40
CRmPlayerLeftMessage::CRmPlayerLeftMessage(unsigned int inPlayerID)
    : CStateMachineMessage(RM_MSG_PLAYER_LEFT)
    , PlayerID(inPlayerID)
{
}

// As CRmMachineFailedMessage::Clone.
// Retail: 0x06f86e70
CStateMachineMessage* CRmPlayerLeftMessage::Clone() const
{
    return new CRmPlayerLeftMessage(*this);
}

// =======================================================================================
// Name tables shared by the runtime and the generator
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
// Text with parameters
// =======================================================================================

CRmParamText::CRmParamText()
    : StrID(0)
{
}

// Retail: 0x06f85550
CRmParamText::~CRmParamText()
{
}

// A name not in the table appends the previous lookup's value. The original leaves the value
// unset before the first lookup; here it is 0 (RM_TEXT_PARAM_NONE).
// Retail: 0x06f84540
void CRmParamText::Parse(INIReader* reader, unsigned int index)
{
    StrID = reader->GetValueInt(index);
    unsigned int valueIndex = index + 1;
    int param = 0;
    while (!reader->IsValueEmpty(valueIndex))
    {
        char const* name = reader->GetValueString(valueIndex);
        ++valueIndex;
        for (int row = 0; row < 15; ++row)
        {
            if (g_RmTextParamNames[row].Name != nullptr &&
                _stricmp(name, g_RmTextParamNames[row].Name) == 0)
            {
                param = g_RmTextParamNames[row].Value;
                break;
            }
        }
        m_Params.insert(m_Params.end(), param);
    }
}

// Retail: 0x06f84740
FmtStr* CRmParamText::Build(IRmTextParamSource* source)
{
    if (m_Text.GetMadLibID() != 0)
        return &m_Text;

    m_Text.BeginMadLib((unsigned int)StrID);
    for (std::vector<int>::iterator param = m_Params.begin(); param != m_Params.end(); ++param)
        source->GetTextParam(*param, &m_Text);
    m_Text.EndMadLib();
    return &m_Text;
}

// Retail: 0x06f85430
bool CRmParamText::IsEmpty() const
{
    return StrID == 0;
}

// =======================================================================================
// The random-mission offer (RandomMissionOffer.h)
// =======================================================================================

unsigned int g_RmShipGroupSerial = 0;

// The members' defaults are the constructor's stores; Difficulty, Reward, RepHit and
// RepReward are not written by the original (see the header).
// Retail: 0x06f89400
CRmOffer::CRmOffer(RmMachineType inMachineType)
    : MachineType(inMachineType)
{
}

// Retail: 0x06f883e0
CRmOffer::~CRmOffer()
{
}

// Retail: 0x06f89550
bool CRmOffer::GetTextParam(int param, FmtStr* out)
{
    switch (param)
    {
    case RM_TEXT_PARAM_OFFER_GROUP:
    {
        unsigned int const group = (unsigned int)OfferGroup;
        out->AppendRepGroup(group);
        return true;
    }
    case RM_TEXT_PARAM_HOSTILE_GROUP:
        out->AppendRepGroup(HostileGroup);
        return true;
    case RM_TEXT_PARAM_REWARD_MONEY:
        out->AppendInt((unsigned int)Reward);
        return true;
    // x 100.0f on x87, exact in double.
    case RM_TEXT_PARAM_FACTION_REWARD:
        out->AppendInt((unsigned int)(
            (int)((double)RepReward * 100.0)));
        return true;
    case RM_TEXT_PARAM_FACTION_HIT:
        out->AppendInt((unsigned int)(
            (int)((double)RepHit * 100.0)));
        return true;
    case RM_TEXT_PARAM_MISSION_DIFFICULTY:
        out->AppendInt((unsigned int)(int)Difficulty);
        return true;
    case RM_TEXT_PARAM_OFFER_BASE:
        out->AppendBase(OfferBase);
        return true;
    case RM_TEXT_PARAM_TARGET_SYSTEM:
    {
        unsigned int nameID = (unsigned int)param;    // GetName overwrites it
        pub::System::GetName(MissionSystem->GetSystemID(), nameID);
        out->AppendString(nameID);
        return true;
    }
    // RM_TEXT_PARAM_BIG_SOLAR, _OTHER_SOLAR, _CRITICAL_LOOT, _TARGET_FULL_NAME,
    // _TIME_TO_RETURN_TO_BATTLE, _TARGET_ZONE and everything outside 1..14.
    default:
        return false;
    }
}

// =======================================================================================
// Comm sequence lines and conversations
// =======================================================================================

// Retail: 0x06f84790
CRmLine::CRmLine()
    : CGcsPlayerListLine(nullptr)
    , SpeakerKind(0)
    , TargetKind(0)
    , Prepared(0)
{
    Text.Clear();
}

// The base CanPlay is called directly.
// Retail: 0x06f849c0
bool CRmLine::CanPlay()
{
    if (CGcsPlayerListLine::CanPlay() && Prepared != 0)
        return true;
    return false;
}

// A new member-wise copy; a failed new returns null.
// Retail: 0x06f84820
CGcsCloneableLine* CRmLine::Clone()
{
    return new CRmLine(*this);
}

// The old line pointers are not deleted.
// Retail: 0x06f84a20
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

// Retail: 0x06f84c00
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

// A new member copy, then the copy's CloneLines.
// Retail: 0x06f84c40
CRmConversationBase* CRmConversation::Clone()
{
    CRmConversation* const copy = new CRmConversation(*this);
    copy->CloneLines();
    return copy;
}

// The original shares this body with CRmTrigger::SetActivator.
// Retail: 0x06f71080
void CRmConversation::SetTrigger(int inTrigger)
{
    m_Trigger = inTrigger;
}

// Retail: 0x06f84d30
int CRmConversation::GetTrigger()
{
    return m_Trigger;
}

// Retail: 0x06f84d40
void CRmConversation::MarkReady()
{
    m_Ready = true;
}

// Retail: 0x06f84d50
float CRmConversation::GetDelay()
{
    return m_Delay;
}

// Retail: 0x06f84d60
void CRmConversation::SetDelay(float inDelay)
{
    m_Delay = inDelay;
}

// Retail: 0x06f89230
CRmObjectiveMap::~CRmObjectiveMap()
{
    for (std::map<int, CRmParamText*>::iterator it = Objectives.begin(); it != Objectives.end();
         ++it)
    {
        if (it->second != nullptr)
        {
            delete it->second;
            it->second = nullptr;
        }
    }
}

// CMessageHandler(g_MessageRouter) registers with the router.
// Retail: 0x06f84d70
CRmOfferComponent::CRmOfferComponent()
    : CMessageHandler(g_MessageRouter)
{
}

// Retail: 0x06f84e60
CRmOfferComponent::~CRmOfferComponent()
{
}

// Empty.
// Retail: 0x06ebf6f0
void CRmOfferComponent::ReceiveMessage(CStateMachineMessage* /*msg*/)
{
}

// Retail: 0x06f88500
CRmShipComponent::~CRmShipComponent()
{
}

// The original shares the ship component's destructor body.
// Retail: 0x06f88500
CRmTargetShipComponent::~CRmTargetShipComponent()
{
}

// Retail: 0x06f88620
CRmSolarComponent::~CRmSolarComponent()
{
}

// Retail: 0x06f862e0
CRmShipSpawn::CRmShipSpawn()
{
}

// Retail: 0x06f86420
CRmShipSpawn::~CRmShipSpawn()
{
}

// Retail: 0x06f865e0
RmShipGroup::RmShipGroup()
{
    MatrixSetIdentity(Orientation);
    Position = {0.0f, 0.0f, 0.0f};
    Name.Clear();
    Formation.ID = CreateID("transport_liberty");
    ++g_RmShipGroupSerial;
    Serial = g_RmShipGroupSerial;
}

// Retail: 0x06f88240
CRmVignetteOffer::CRmVignetteOffer(RmMachineType inMachineType)
    : CRmOffer(inMachineType)
{
}

// Retail: 0x06f88710
CRmVignetteOffer::~CRmVignetteOffer()
{
    ReleaseTargetName();
}

// The first ship carrying the name, in a spawned group, keeps it; otherwise the faction's
// name tables (GetFactionNames, not null-tested) get the parts back.
// Retail: 0x06f88940
void CRmVignetteOffer::ReleaseTargetName()
{
    if (TargetName.First.GetMadLibID() == 0 && TargetName.Second.GetMadLibID() == 0)
        return;

    bool found = false;
    unsigned char keep = 0;
    std::vector<RmShipGroup> const* const groupLists[2] = {&TargetShips.Groups, &Ships.Groups};
    for (int listIndex = 0; listIndex < 2 && !found; ++listIndex)
    {
        std::vector<RmShipGroup> const* const groups = groupLists[listIndex];
        for (std::vector<RmShipGroup>::const_iterator group = groups->begin();
             group != groups->end() && !found; ++group)
        {
            for (std::vector<CRmShipSpawn>::const_iterator ship = group->Ships.begin();
                 ship != group->Ships.end(); ++ship)
            {
                if (ship->TargetName != nullptr)
                {
                    keep = group->Spawned;
                    found = true;
                    break;
                }
            }
        }
    }
    if (found && keep != 0)
        return;

    FactionNames* const names = GetFactionNames(&TargetName.Affiliation);
    int pilotFirst = 0;
    int pilotLast = 0;
    GetSecondNameValues(&TargetName.First, &TargetName.Second, &pilotFirst, &pilotLast);
    if (pilotFirst != 0 && pilotLast != 0)
    {
        names->ReleasePilotName(pilotFirst, pilotLast, true);
    }
    else
    {
        int largeShipName = 0;
        GetSecondNameThirdValue(&TargetName.First, &TargetName.Second, &largeShipName);
        if (largeShipName != 0)
            names->ReleaseLargeShipName(largeShipName, true);
    }

    int desig = 0;
    GetFirstNameValue(&TargetName.First, &TargetName.Second, &desig);
    int desigNumber = -1;
    GetFirstNameLastValue(&TargetName.First, &TargetName.Second, &desigNumber);
    names->ReleaseFormationDesig(desig, desigNumber, true);
}

// Retail: 0x06f89650
void CRmVignetteOffer::CountCriticalLoot(std::vector<RmShipGroup> const* groups,
                                         RmCriticalLoot const** outLoot,
                                         int* inOutCount) const
{
    for (std::vector<RmShipGroup>::const_iterator group = groups->begin();
         group != groups->end(); ++group)
    {
        for (std::vector<CRmShipSpawn>::const_iterator ship = group->Ships.begin();
             ship != group->Ships.end(); ++ship)
        {
            for (std::vector<RmLootSpawn>::const_iterator loot = ship->Loot.begin();
                 loot != ship->Loot.end(); ++loot)
            {
                if (loot->Kind != RM_LOOT_CRITICAL)
                    continue;
                *outLoot = loot->CriticalLoot;
                *inOutCount += loot->Info.Units;
                if (*inOutCount > 1)
                    break;
            }
        }
    }
}

// RM_TEXT_PARAM_OTHER_SOLAR with more than one solar uses the second one's string id + 1 (the
// plural text). RM_TEXT_PARAM_TARGET_FULL_NAME for a large ship appends the second value the
// first reader left, as in the original.
// Retail: 0x06f896f0
bool CRmVignetteOffer::GetTextParam(int param, FmtStr* out)
{
    if (CRmOffer::GetTextParam(param, out))
        return true;

    switch (param)
    {
    case RM_TEXT_PARAM_BIG_SOLAR:
    {
        for (std::list<RmSolarSpawn>::const_iterator solar = Solars.Solars.begin();
             solar != Solars.Solars.end(); ++solar)
        {
            if (solar->SolarType == RM_SOLAR_BIG)
            {
                out->AppendInstallation(solar->Arch->StringID);
                return true;
            }
        }
        return false;
    }
    case RM_TEXT_PARAM_OTHER_SOLAR:
    {
        int count = 0;
        RmKillableSolar const* arch = nullptr;
        for (std::list<RmSolarSpawn>::const_iterator solar = Solars.Solars.begin();
             solar != Solars.Solars.end(); ++solar)
        {
            if (solar->SolarType != RM_SOLAR_DEFENSIVE && solar->SolarType != RM_SOLAR_KILLABLE_NEUTRAL)
                continue;

            arch = solar->Arch;
            ++count;
            if (count > 1)
            {
                out->AppendInstallation(arch->StringID + 1);
                return true;
            }
        }
        if (count == 0)
            return false;
        out->AppendInstallation(arch->StringID);
        return true;
    }
    case RM_TEXT_PARAM_CRITICAL_LOOT:
    {
        RmCriticalLoot const* loot = nullptr;
        int count = 0;
        CountCriticalLoot(&TargetShips.Groups, &loot, &count);
        if (count <= 1)
        {
            CountCriticalLoot(&Ships.Groups, &loot, &count);
            if (count <= 1)
            {
                for (std::list<RmSolarSpawn>::const_iterator solar = Solars.Solars.begin();
                     solar != Solars.Solars.end(); ++solar)
                {
                    for (std::vector<RmLootSpawn>::const_iterator it = solar->Loot.begin();
                         it != solar->Loot.end(); ++it)
                    {
                        if (it->Kind != RM_LOOT_CRITICAL)
                            continue;
                        count += it->Info.Units;
                        loot = it->CriticalLoot;
                        if (count > 1)
                            break;
                    }
                }
            }
        }
        if (count == 0)
            return false;
        out->AppendLoot(loot->Name);
        return true;
    }
    case RM_TEXT_PARAM_TARGET_FULL_NAME:
    {
        int first = 0;
        int second = 0;
        GetSecondNameValues(&TargetName.First, &TargetName.Second, &first, &second);
        if (first != 0 && second != 0)
        {
            out->AppendString((unsigned int)first);
            out->AppendString((unsigned int)second);
            return true;
        }
        int largeShipName = 0;
        GetSecondNameThirdValue(&TargetName.First, &TargetName.Second, &largeShipName);
        if (largeShipName == 0)
            return false;
        FactionNames* const names = GetFactionNames(&TargetName.Affiliation);
        out->AppendString((unsigned int)names->GetLargeShipDesig());
        out->AppendString((unsigned int)second);
        return true;
    }
    case RM_TEXT_PARAM_TARGET_ZONE:
    {
        Vector position;
        if (TargetShips.Active)
            position = TargetShips.Position;
        else if (Ships.Active)
            position = Ships.Position;
        else
            position = Solars.Position;
        unsigned int const zone = GetRmZoneAtPosition(MissionSystem, &position);
        out->AppendZoneID(zone);
        return true;
    }
    default:
        return false;
    }
}
