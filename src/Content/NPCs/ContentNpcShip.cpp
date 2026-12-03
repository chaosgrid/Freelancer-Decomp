// Implementation of the NPC ship and its creation parameters declared in ContentNpcShip.h.
//
// SpaceSupport's NPC ship event list is in SpaceSupport/NpcShipEventList.cpp.
//
// Retail: Content.dll, TU43.

#include "ContentNpcShip.h"
#include "SpaceSupport/NpcShipEventList.h"
#include "Bases/BaseDB.h"               // CContentBase::BaseId
#include "Core/ContentInternal.h"      // g_SpaceSupportControllerID, g_ContentNextUniqueID, GetContentGameTime
#include "Core/ContentPlayerState.h"   // CContentPlayerStateBase
#include "SpaceSupport/DockQueues.h"           // RelocateShip (TU53 FUN_06f67740)
#include "FactionProps.h"         // GetFactionProps (TU48 FUN_06f50650)
#include "Comms/Gcs.h"                  // PickVoiceLine (TU25 FUN_06eeb010)
#include "Guides/Guides.h"               // CContentGuide, CGuideDesc, CreateGuide
#include "Missions/MissionObjList.h"       // CreateObjListDirective, the TU40 directive classes
#include "NpcArchetypes.h"             // NpcShipArch, FindNpcShipArch, g_NpcShipArchs
#include "Missions/ObjListDirective.h"
#include "PilotPersonalities.h"   // GetPilotPersonalityWithJob
#include "SpaceSupport/SpacePop.h"           // g_SpacePopControllerID
#include "RandomMissions/RandomMissionDB.h"      // GetShipMissionProperties
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"     // TU43's 16 static-init thunks 06f33300-06f334e0
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"   // pub::StateGraph::get_state_graph
#include "Server/Pub.h"
#include "Server/Controller.h"

#include <cstring>

namespace
{
    // FUN_06f34100's read: the dword at a fixed byte offset of the directive, the offset
    // chosen by its GetType() code alone (no cast in retail). MissionObjList.h pins every
    // class's member at these offsets with static_asserts.
    unsigned int ReadDirectiveDword(CObjListDirective const* directive, size_t offset)
    {
        unsigned int value;
        memcpy(&value, reinterpret_cast<unsigned char const*>(directive) + offset,
               sizeof(value));
        return value;
    }

    // Message 0x100e (ship_in_sights_event) to SpaceSupport.
    struct NpcShipSightMsg
    {
        unsigned int shipID;     // +0x00
        unsigned int objectID;   // +0x04
        unsigned int systemID;   // +0x08
    };

    // Message 0x1002 (combat_drift_event) to SpaceSupport; 0x100a (left the system) to the
    // owning controller.
    struct NpcShipSystemMsg
    {
        unsigned int shipID;     // +0x00
        unsigned int systemID;   // +0x04
    };

    // Message 0x1011 (tether_object_event) to the owning controller.
    struct NpcShipTetherMsg
    {
        unsigned int objectID1;  // +0x00
        unsigned int objectID2;  // +0x04
        unsigned int Field_0x08; // +0x08 always 0; Cnd_TetherBroke (LAB_06ec1330) does not read it
        // +0x0c: always 0 here; Cnd_TetherBroke (LAB_06ec1330) keeps its tether while it is 0.
        unsigned char tetherReleased;
    };

    // Message 0x1008 (lead_object_event) to the owning controller.
    struct NpcShipLeadMsg
    {
        unsigned int objectID1;  // +0x00
        unsigned int objectID2;  // +0x04
        unsigned int progress;   // +0x08
        float value;             // +0x0c
        Vector position;         // +0x10
    };

    // Message 0x1006 (comm lines used up) to the owning controller.
    struct NpcShipCommDoneMsg
    {
        unsigned int shipID;     // +0x00
        // +0x04: a field of the first queued directive, or 0. 0 fails the mission (FUN_06f0f150)
        // and lets FUN_06eb8f50 take +0x08.
        unsigned int noFailOnTimeout; // +0x04: the first queued directive's bNoFailOnTimeout (0 without one); 0 fails
                                       // the mission (FUN_06f0f150)
        // +0x08: always 1; FUN_06eb8f50 maps 1 to the state message 0x5462 and uses any other
        // value as the message itself.
        unsigned int failMessageID; // +0x08: the fail state message; always 1 here, FUN_06eb8f50 maps 1 to 0x5462, else
                                    // StateMessageId = it
    };

    // Message 0x1004 (request_flee_destination) to SpaceSupport.
    struct NpcShipFleeMsg
    {
        unsigned int shipID;     // +0x00
        unsigned int reason;     // +0x04
        unsigned int systemID;   // +0x08
    };
}

// ---------------------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------------------

// FUN_06f33500. The member initializers in ContentNpcShip.h carry the retail ctor values.
CContentNpcShipParams::CContentNpcShipParams()
{
    m_Pilot.Clear();
    m_Position = {0.0f, 0.0f, 0.0f};
    m_CommCostume.m_PartIDs[0] = 0;
    m_CommCostume.m_PartIDs[1] = 0;
    m_CommCostume.m_PartIDs[2] = 0;
    m_CommCostume.m_PartIDs[3] = 0;
    m_CommCostume.m_AccessoryCount = 0;
    m_Orientation = Matrix(1.0f, 0.0f, 0.0f,
                         0.0f, 1.0f, 0.0f,
                         0.0f, 0.0f, 1.0f);
}

// Inlined in TU58 FUN_06f732e0; members copied in declaration order.
CContentNpcShipParams::CContentNpcShipParams(CContentNpcShipParams const& other)
    : CContentShipParams(other)
    , m_ExcludeFromShipCount(other.m_ExcludeFromShipCount)
    , m_Loadout(other.m_Loadout)
    , m_Cargo(other.m_Cargo)
    , m_Orientation(other.m_Orientation)
    , m_Position(other.m_Position)
    , m_StateGraph(other.m_StateGraph)
    , m_CommCostume(other.m_CommCostume)
    , m_Voice(other.m_Voice)
    , m_GuideDesc(other.m_GuideDesc)
    , m_Pilot(other.m_Pilot)
    , m_Longevity(other.m_Longevity)
    , m_InitialLifeTime(other.m_InitialLifeTime)
    , Field_0x10c(other.Field_0x10c)
    , m_DockIndex(other.m_DockIndex)
    , m_GuideTargetID(other.m_GuideTargetID)
    , m_LabelIDs(other.m_LabelIDs)
    , m_Personality(other.m_Personality)
    , m_CreationType(other.m_CreationType)
    , m_Level(other.m_Level)
{
}

// FUN_06ef4bb0. The retail steps are the member destructors in reverse declaration order:
// LabelIds (+0x118), Pilot, m_GuideDesc (FUN_06f28e10), Cargo (+0x80), then the base.
CContentNpcShipParams::~CContentNpcShipParams() = default;

// FUN_06f348f0.
void __cdecl ApplyNpcShipArch(CContentNpcShipParams* params, NpcShipArch const* arch,
                              IDString* pilot, IDString const* job)
{
    if (arch == nullptr)
        return;

    params->m_Loadout = arch->m_Loadout;
    params->m_ShipArchID = arch->m_ShipArchetype;
    GetShipMissionProperties(arch->m_ShipArchetype, &params->m_ClassIDs);

    // An empty nickname takes the arch's (TString assign: null -> empty, else clamped to 0x2f).
    if (params->m_Nickname.length == 0)
        params->m_Nickname = arch->m_Nickname.GetString();

    params->m_StateGraph = arch->m_StateGraph;

    // Each npc_class not yet in m_ClassIDs is appended.
    for (std::vector<unsigned int>::const_iterator classObject = arch->m_NpcClasses.begin();
         classObject != arch->m_NpcClasses.end(); ++classObject)
    {
        std::vector<unsigned int>::iterator found = params->m_ClassIDs.begin();
        while (found != params->m_ClassIDs.end() && *found != *classObject)
            ++found;
        if (found == params->m_ClassIDs.end())
            params->m_ClassIDs.insert(params->m_ClassIDs.end(), 1, *classObject);
    }

    IDString jobID;
    jobID.Clear();
    if (job != nullptr)
        jobID = *job;

    if (!arch->m_Pilot.IsEmpty())
    {
        params->m_Pilot = arch->m_Pilot;
        GetPilotPersonalityWithJob(&params->m_Pilot.m_ID, &jobID, &params->m_Personality);
    }

    params->m_Level = arch->m_Level;

    if (pilot != nullptr && !pilot->IsEmpty())
    {
        params->m_Pilot = *pilot;
        GetPilotPersonalityWithJob(&pilot->m_ID, &jobID, &params->m_Personality);
    }
}

// FUN_06f34a40: the arch lookup result is passed on even when null.
bool __cdecl ApplyNpcShipArchByID(CContentNpcShipParams* params, unsigned int const* archID,
                                  IDString* pilot, IDString const* job)
{
    NpcShipArch* arch = FindNpcShipArch(archID, &g_NpcShipArchs);
    ApplyNpcShipArch(params, arch, pilot, job);
    return arch != nullptr;
}

// FUN_06f34a80. Both pick results are ignored.
bool __cdecl ApplyNpcShipFaction(unsigned int factionID, int gender, CContentNpcShipParams* params)
{
    CFactionProps* factionProps = GetFactionProps(&factionID);
    if (factionProps == nullptr)
        return false;
    factionProps->PickSpaceCostume(gender, &params->m_CommCostume);
    factionProps->PickVoice((unsigned int)((gender != GENDER_MALE) ? 1 : 0) + 1, &params->m_Voice);
    return true;
}

// ---------------------------------------------------------------------------------------
// The ship
// ---------------------------------------------------------------------------------------

// FUN_06f336a0.
CContentNpcShip::CContentNpcShip(CContentNpcShipParams const* params)
    : CContentShipBase(params)
    , m_CreationKind(params->m_CreationType)
    , m_Longevity(params->m_Longevity)
    , Field_0x1c0(params->Field_0x10c)
    , m_Loadout(params->m_Loadout)
    , m_LifeTime(params->m_InitialLifeTime)
    , m_ExcludeFromShipCount(params->m_ExcludeFromShipCount)
{
    m_PilotID.Clear();
    m_EncounterParamsID.Clear();

    // The TU20 base copied the handle raw; the NPC ship takes a reference (released by the
    // dtor). No null check.
    m_ReputationHandle->AddRef();

    pub::SpaceObj::ShipInfo info;
    info.controllerID = 0;
    info.systemID = 0;
    info.shipArchID = 0;
    info.position = {0.0f, 0.0f, 0.0f};
    info.angularVelocity = {0.0f, 0.0f, 0.0f};
    info.velocity = {0.0f, 0.0f, 0.0f};
    info.groupNameID = 0;
    info.loadoutID = 0;
    info.costumeHead = 0;
    info.costumeBody = 0;
    info.costumeLeftHand = 0;
    info.costumeRightHand = 0;
    for (int index = 0; index < 8; ++index)
        info.costumeAccessory[index] = 0;   // retail leaves these unset (FUN_06eac5b0)
    info.costumeAccessoryCount = 0;
    info.vibeGroupID = -1;
    info.voiceID = 0;
    info.dockingBaseID = 0;
    info.hitPts = -1;
    info.Field_0xb4 = 0;
    info.markPlayerID = 0;
    info.reputationRank = 0;
    info.orientation = Matrix(1.0f, 0.0f, 0.0f,
                              0.0f, 1.0f, 0.0f,
                              0.0f, 0.0f, 1.0f);

    // No null check on the system.
    info.shipArchID = m_ShipArchID;
    info.loadoutID = params->m_Loadout;
    info.hitPts = params->m_HitPoints;
    info.systemID = params->m_System->m_SystemID;
    info.position = params->m_Position;
    info.orientation = params->m_Orientation;
    info.controllerID = m_ControllerID;

    if (params->m_Base != nullptr)
        info.dockingBaseID = params->m_Base->m_BaseID;
    else
        info.dockingBaseID = 0;

    // A new CargoDesc per cargo entry (MetaList node reuse through FreeList inlined).
    for (std::vector<pub::SpaceObj::CargoDesc>::const_iterator cargo = params->m_Cargo.begin();
         cargo != params->m_Cargo.end(); ++cargo)
    {
        pub::SpaceObj::CargoDesc* copy = new pub::SpaceObj::CargoDesc(*cargo);
        info.cargo.Append(copy);
    }

    info.costumeHead = params->m_CommCostume.m_PartIDs[0];
    info.costumeBody = params->m_CommCostume.m_PartIDs[1];
    info.costumeLeftHand = params->m_CommCostume.m_PartIDs[2];
    info.costumeRightHand = params->m_CommCostume.m_PartIDs[3];
    info.costumeAccessoryCount = (int)params->m_CommCostume.m_AccessoryCount;
    for (int index = 0; index < info.costumeAccessoryCount; ++index)
        info.costumeAccessory[index] = params->m_CommCostume.m_AccessoryIDs[index];

    // FUN_06f33f80, no null check on the handle.
    info.vibeGroupID = params->m_ReputationHandle->GetReputation();
    info.voiceID = params->m_Voice;
    info.reputationRank = (unsigned int)params->m_Level;

    m_LabelIDs = params->m_LabelIDs;

    m_CreationKind = params->m_CreationType;
    pub::SpaceObj::Create(m_SpaceObjID, info);

    pub::AI::CSetPersonalityParams personalize;
    personalize.m_SetPersonality = 1;
    personalize.m_Value = params->m_Personality;

    // The faction's scan_for_cargo archetypes (at most 16) go into the personality, which
    // the copy from the parameters right after overwrites again. No null check on the
    // faction properties.
    unsigned int affiliation = m_ReputationHandle->GetAffiliation();
    CFactionProps* factionProps = GetFactionProps(&affiliation);
    m_Personality.m_JobParams.scanForCargoCount = 0;
    for (std::vector<FactionScanCargo>::const_iterator it = factionProps->m_ScanForCargo.begin();
         it != factionProps->m_ScanForCargo.end(); ++it)
    {
        if (m_Personality.m_JobParams.scanForCargoCount >= 16)
            break;
        m_Personality.m_JobParams.scanForCargo[m_Personality.m_JobParams.scanForCargoCount] = it->archetype;
        ++m_Personality.m_JobParams.scanForCargoCount;
    }
    m_Personality = params->m_Personality;

    int stateGraph = params->m_StateGraph;
    if (stateGraph == -1)
        stateGraph = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
    personalize.m_StateGraphID = stateGraph;
    personalize.m_ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(this);
    personalize.m_DirectiveCallbackObject = static_cast<pub::AI::CDirectiveCallback*>(this);
    pub::AI::SubmitState(m_SpaceObjID, &personalize);

    int zeroPriority = 0;
    SetPriority(&zeroPriority);
    SetDirectives(&params->m_Directives.m_Items, 0);

    CGuideDescBase* desc = params->m_GuideDesc;
    if (desc != nullptr)
    {
        if (desc->m_Type == GUIDE_TYPE_NONE)
        {
            if (m_Guide != nullptr)
            {
                m_Guide->Release();
                m_Guide = nullptr;
            }
        }
        else
        {
            desc->m_Ship = this;
            bool start = true;
            if (params->m_GuideTargetID != 0)
            {
                // The out-parameter is the stack slot that held the zero priority.
                unsigned int targetType = 0;
                pub::SpaceObj::GetType(params->m_GuideTargetID, targetType);
                if ((targetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
                    start = false;
            }
            if (m_Guide != nullptr)
            {
                pub::AI::CDirectiveCancelOp cancel;
                SubmitDirective(&cancel);
                if (m_Guide != nullptr)
                {
                    m_Guide->Release();
                    m_Guide = nullptr;
                }
            }
            // CreateGuide is FUN_06f05f00; no null check before Start().
            if (desc->m_Type != GUIDE_TYPE_NONE)
            {
                CreateGuide(desc, &m_Guide.pointer);
                if (start && m_Directives.m_Items.empty())
                    m_Guide->Start();
            }
        }
    }

    m_FleePosition = {0.0f, 0.0f, 0.0f};
    m_FleeState = FLEE_STATE_GUIDE;
    m_FleeObjectID = 0;
    m_FleeDistance = 0.0f;
}

// FUN_06f34680; deleting dtor 06f33d00. The reputation handle is released first (no null
// check); then the member destructors of LabelIds (+0x17c) and Guide (+0x178), as the unwind
// map FuncInfo 06fc3b8c orders them; the TU50 part (FUN_06f33d20, inlined) is the base dtor.
CContentNpcShip::~CContentNpcShip()
{
    m_ReputationHandle->Release();
}

// 06ea1460.
bool CContentNpcShip::IsNpcShip()
{
    return true;
}

// 06f33e70.
pub::AI::Personality* CContentNpcShip::GetPersonality()
{
    return &m_Personality;
}

// LAB_06f341f0. No null check on the faction properties.
int CContentNpcShip::GetScanForCargo(unsigned int* out, int maxCount)
{
    unsigned int affiliation = m_ReputationHandle->GetAffiliation();
    CFactionProps* factionProps = GetFactionProps(&affiliation);
    int count = 0;
    for (std::vector<FactionScanCargo>::const_iterator it = factionProps->m_ScanForCargo.begin();
         it != factionProps->m_ScanForCargo.end(); ++it)
    {
        if (count >= maxCount)
            break;
        out[count] = it->archetype;
        ++count;
    }
    return count;
}

// FUN_06f33f90; the base handling is FUN_06f57820.
void CContentNpcShip::OnDirectiveComplete(int completedBehavior, int directiveResult)
{
    CContentShipBase::OnDirectiveComplete(completedBehavior, directiveResult);
    if (HasNoDirectives() && m_Guide != nullptr)
        m_Guide->OnDirectivesDone(completedBehavior, directiveResult);
}

// LAB_06f34250. Unlike lead_object_event, the early returns skip the controller message too.
void CContentNpcShip::TetherObjectEvent(Uint objectID1, Uint objectID2, TetherStatusType status,
                                          Vector const& position)
{
    if (m_CommMuted)
        return;
    if (g_NpcShipEvents.m_LastTetherStatus == (unsigned int)status)
        return;
    CSystemInfo* sys = GetSystem();
    if (sys == nullptr)
        return;

    unsigned int lineID = 0;
    unsigned int shipID = m_SpaceObjID;
    unsigned int voice = 0;
    pub::SpaceObj::GetVoiceID(shipID, voice);

    // On a failed pick LineId stays 0.
    FixedString<0x40> line;
    line.length = 0;
    line.data[0] = '\0';
    switch ((int)status)
    {
    case TETHER_ENTER_NEAR:     // "bc_enter_near_teth" (PTR 06fce5a0)
        if (PickVoiceLine("bc_enter_near_teth", "", voice, &line) == 0)
            lineID = pub::GetNicknameID(line.data);
        g_NpcShipEvents.StartTimer(this, 1.0f);
        break;
    case TETHER_ENTER_FAR:     // "bc_enter_far_teth" (PTR 06fce5a4)
        if (PickVoiceLine("bc_enter_far_teth", "", voice, &line) == 0)
            lineID = pub::GetNicknameID(line.data);
        g_NpcShipEvents.StartTimer(this, 1.0f);
        break;
    case TETHER_EXIT_FAR:     // "bc_exit_far_teth" (PTR 06fce5a8)
        if (PickVoiceLine("bc_exit_far_teth", "", voice, &line) == 0)
            lineID = pub::GetNicknameID(line.data);
        g_NpcShipEvents.SetCommLine(this, lineID);
        g_NpcShipEvents.QueueTetherEvent(this, objectID2, TETHER_EXIT_FAR, &position);
        break;
    default:
        break;
    }

    if ((lineID & ID_VALUE_MASK) != 0)
        sys->SendComm(m_SpaceObjID, objectID2, lineID, 0, 0, nullptr, 0.5f);

    NpcShipTetherMsg msg;
    msg.objectID1 = objectID1;
    msg.objectID2 = objectID2;
    msg.Field_0x08 = 0;
    msg.tetherReleased = 0;
    unsigned int controller = m_ControllerID;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::TETHER_OBJECT, &msg);
}

// LAB_06f34400 (jump table 06f34644). The controller message goes out on every path.
void CContentNpcShip::LeadObjectEvent(Uint objectID1, Uint objectID2, LeadProgressType progress,
                                        float value, Vector const& position)
{
    unsigned int const progressValue = (unsigned int)progress;
    if (!m_CommMuted && g_NpcShipEvents.m_LastLeadProgress != progressValue)
    {
        CSystemInfo* sys = GetSystem();
        if (sys != nullptr)
        {
            unsigned int lineID = 0;
            unsigned int shipID = m_SpaceObjID;
            unsigned int voice = 0;
            pub::SpaceObj::GetVoiceID(shipID, voice);

            FixedString<0x40> line;
            line.length = 0;
            line.data[0] = '\0';
            bool sendComm = true;
            switch ((int)progressValue)
            {
            case LEAD_GOTO_POS:     // "bc_goto_pos"
                if (PickVoiceLine("bc_goto_pos", "", voice, &line) == 0)
                    lineID = pub::GetNicknameID(line.data);
                g_NpcShipEvents.StartTimer(this, 1.0f);
                break;
            case LEAD_GOTO_FLAT:     // "bc_goto_flat"
                if (g_NpcShipEvents.m_LastLeadProgress == LEAD_FOLLOW_FLAT)
                    break;
                if (PickVoiceLine("bc_goto_flat", "", voice, &line) == 0)
                    lineID = pub::GetNicknameID(line.data);
                g_NpcShipEvents.StartTimer(this, 1.0f);
                break;
            case LEAD_GOTO_NEG:     // "bc_goto_neg"
            case LEAD_FOLLOW_POS_APP_OFF:     // "bc_follow_pos_app_off"
            case LEAD_FOLLOW_NEG:     // "bc_follow_neg"
            {
                char const* const name = progressValue == LEAD_GOTO_NEG ? "bc_goto_neg" :
                                         progressValue == LEAD_FOLLOW_POS_APP_OFF ? "bc_follow_pos_app_off" :
                                                              "bc_follow_neg";
                if (PickVoiceLine(name, "", voice, &line) == 0)
                    lineID = pub::GetNicknameID(line.data);
                g_NpcShipEvents.SetCommLine(this, lineID);
                g_NpcShipEvents.QueueLeadEvent(this, objectID2, progressValue, value, &position);
                break;
            }
            case LEAD_FOLLOW_FLAT:     // "bc_follow_flat"
                if (g_NpcShipEvents.m_LastLeadProgress == LEAD_GOTO_FLAT)
                    break;
                if (PickVoiceLine("bc_follow_flat", "", voice, &line) == 0)
                    lineID = pub::GetNicknameID(line.data);
                g_NpcShipEvents.SetCommLine(this, lineID);
                g_NpcShipEvents.QueueLeadEvent(this, objectID2, progressValue, value, &position);
                break;
            case LEAD_SELF:
            case LEAD_FOLLOW_POS:
                g_NpcShipEvents.StartTimer(this, 1.0f);
                sendComm = false;
                break;
            default:
                break;
            }

            if (sendComm && (lineID & ID_VALUE_MASK) != 0)
                sys->SendComm(m_SpaceObjID, objectID2, lineID, 0, 0, nullptr, 0.5f);
        }
    }

    NpcShipLeadMsg msg;
    msg.objectID1 = objectID1;
    msg.objectID2 = objectID2;
    msg.progress = progressValue;
    msg.value = value;
    msg.position = position;
    unsigned int controller = m_ControllerID;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::LEAD_OBJECT, &msg);
}

// LAB_06f34000.
void CContentNpcShip::ShipInSightsEvent(Uint objectID)
{
    NpcShipSightMsg msg;
    msg.shipID = m_SpaceObjID;
    msg.objectID = objectID;
    msg.systemID = GetSystem()->m_SystemID;
    pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::SHIP_IN_SIGHTS,
                                  &msg);
}

// LAB_06f34ce0. m_FleeState 0 asks the guide; when it answers, a goto directive to the
// destination becomes the active directive. ObjectId is not read.
bool CContentNpcShip::RequestFleeDestination(Uint objectID, FleeReason reason,
                                               FleeDestinationType& outType,
                                               Vector& outPosition, Uint& outParam,
                                               float& outFloat)
{
    (void)objectID;
    bool result = false;
    switch (m_FleeState)
    {
    case FLEE_STATE_GUIDE:
        if (m_Guide != nullptr)
        {
            result = m_Guide->RequestFleeDestination(outType, outPosition, outParam, outFloat);
            if (result)
            {
                // Other kinds leave the destination unset in retail.
                Vector destination;
                destination = {0.0f, 0.0f, 0.0f};
                int kind = (int)outType;
                if (kind > 0)
                {
                    if (kind <= 2)
                    {
                        Matrix orientation;
                        pub::SpaceObj::GetLocation(outParam, destination, orientation);
                    }
                    else if (kind == 3)
                    {
                        destination = outPosition;
                    }
                }
                // Ref-holding local (EH state 0 of FuncInfo LAB_06faebf8); FUN_06f24870(5)
                // makes a GotoVec, set with FUN_06f26460 (no null check; -1.0f DAT_06fb9570).
                RefHandle<CObjListDirective> directive;
                CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.pointer);
                static_cast<CObjListGotoVec*>(directive.pointer)
                    ->SetDestination(&destination, outFloat, -1.0f, 0, false, false);
                if (m_ActiveDirective != directive.pointer)
                {
                    if (m_ActiveDirective != nullptr)
                    {
                        m_ActiveDirective->Release();
                        m_ActiveDirective = nullptr;
                    }
                    m_ActiveDirective = directive.pointer;
                    if (m_ActiveDirective != nullptr)
                        m_ActiveDirective->AddRef();
                }
            }
        }
        break;
    case FLEE_STATE_POSITION:
        outType = FLEE_DEST_POINT;
        outPosition = m_FleePosition;
        outFloat = m_FleeDistance;
        result = true;
        break;
    case FLEE_STATE_OBJECT:
        outType = FLEE_DEST_OBJECT;
        outParam = m_FleeObjectID;
        outFloat = m_FleeDistance;
        result = true;
        break;
    case FLEE_STATE_DOCK:
        outType = FLEE_DEST_DOCK;
        outParam = m_FleeObjectID;
        outFloat = m_FleeDistance;
        result = true;
        break;
    default:
        break;
    }

    NpcShipFleeMsg msg;
    msg.shipID = m_SpaceObjID;
    msg.reason = (unsigned int)reason;
    msg.systemID = GetSystem()->m_SystemID;
    pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::FLEE_REQUEST,
                                  &msg);
    return result;
}

// LAB_06f34ad0.
void CContentNpcShip::ScanStateChange(bool scanning)
{
    if (m_Guide != nullptr)
        m_Guide->OnScanStateChange(scanning);
}

// LAB_06f34090. The message goes to controller 0.
void CContentNpcShip::CombatStateNotification(CSNType type, Uint param1, Uint param2)
{
    SpaceObjCombatStateMsg msg;
    msg.type = (unsigned int)type;
    msg.param1 = param1;
    msg.param2 = param2;
    msg.systemID = GetSystem()->m_SystemID;
    m_InCombat = (type == CSN_ENGAGE) ? 1 : 0;
    unsigned int controller = 0;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::COMBAT_STATE, &msg);
}

// LAB_06f34050.
void CContentNpcShip::CombatDriftEvent()
{
    NpcShipSystemMsg msg;
    msg.shipID = m_SpaceObjID;
    msg.systemID = GetSystem()->m_SystemID;
    pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::COMBAT_DRIFT,
                                  &msg);
}

// LAB_06f34cb0.
pub::AI::CContentCallback::CreationType CContentNpcShip::GetCreationType()
{
    if (m_CreationKind == NPC_CREATION_MISSION)
        return CREATION_MISSION;
    if (m_CreationKind == NPC_CREATION_ENCOUNTER)
        return CREATION_ENCOUNTER;
    return m_CreationKind == NPC_CREATION_RANDOM_MISSION ? CREATION_RANDOM_MISSION : CREATION_NONE;
}

// FUN_06f33e80.
bool CContentNpcShip::IsSpacePopShip() const
{
    return m_ControllerID == g_SpacePopControllerID;
}

// FUN_06f33ea0.
void CContentNpcShip::SetFleePosition(Vector const* position, float const* distance)
{
    m_FleeState = FLEE_STATE_POSITION;
    m_FleePosition = *position;
    m_FleeDistance = *distance;
}

// FUN_06f33ee0.
void CContentNpcShip::SetFleeObject(unsigned int const* objectID, float const* distance, bool dock)
{
    m_FleeObjectID = *objectID;
    m_FleeDistance = *distance;
    m_FleeState = dock ? FLEE_STATE_DOCK : FLEE_STATE_OBJECT;
}

// FUN_06f33f20; the game time is FUN_06efec10.
void CContentNpcShip::SetLastHailPlayer(CContentPlayerState* player)
{
    m_LastHailTime = GetContentGameTime();
    m_LastHailPlayer = player;
}

// FUN_06f33f40.
void CContentNpcShip::ClearFlee()
{
    m_FleePosition = {0.0f, 0.0f, 0.0f};
    m_FleeState = FLEE_STATE_GUIDE;
    m_FleeObjectID = 0;
    m_FleeDistance = 0.0f;
}

// FUN_06f33fd0.
void CContentNpcShip::SetCommMuted(bool value)
{
    m_CommMuted = value;
    if (value)
        g_NpcShipEvents.ClearTimer(this);
}

// FUN_06f33ff0.
bool CContentNpcShip::IsCommMuted() const
{
    return m_CommMuted;
}

// FUN_06f34100. Retail reads the first directive's dword at a raw offset chosen by type
// code, with no cast: GetType 5 is reported by GotoVec and also by the Guide / GuideShip
// directives (shared vtable entry 06ee99a0), whose +0x17c is m_GotoParams.m_TetherFarRange (float
// bits); no directive reports 8 or 9. The offsets are pinned in MissionObjList.h.
void CContentNpcShip::OnCommLineDone()
{
    --m_CommLinesLeft;
    if (m_CommLinesLeft > 0)
        return;

    NpcShipCommDoneMsg msg;
    msg.shipID = m_SpaceObjID;
    msg.noFailOnTimeout = 0;
    msg.failMessageID = 1;
    if (!m_Directives.m_Items.empty())
    {
        CObjListDirective* first = m_Directives.m_Items.front();
        int directiveType = first->GetType();
        if (directiveType == OBJLIST_GOTO_SHIP || directiveType == OBJLIST_GOTO_SPLINE ||
            directiveType == OBJLIST_GOTO_VEC)
            msg.noFailOnTimeout = ReadDirectiveDword(first, 0x17c);
        else if (directiveType == OBJLIST_FOLLOW)
            msg.noFailOnTimeout = ReadDirectiveDword(first, 0x10c);
        else if (directiveType == OBJLIST_GUIDE || directiveType == OBJLIST_GUIDE_SHIP)
            msg.noFailOnTimeout = ReadDirectiveDword(first, 0x1c8);
    }
    unsigned int controller = m_ControllerID;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::Msg0x1006, &msg);
}

// FUN_06f34800.
void CContentNpcShip::Relocate(CSystemInfo* newSystem, Vector const* position,
                               Matrix const* orientation)
{
    if (m_System != nullptr)
        m_System->RemoveSpaceObj(m_SpaceObjID, false);

    // Leaving every system reports the old system to the owning controller.
    unsigned int newSystemID = 0;
    if (newSystem != nullptr)
    {
        newSystemID = newSystem->m_SystemID;
    }
    else if (m_System != nullptr)
    {
        NpcShipSystemMsg msg;
        msg.shipID = m_SpaceObjID;
        msg.systemID = m_System->m_SystemID;
        unsigned int controller = m_ControllerID;
        pub::Controller::_SendMessage(controller, pub::Controller::Message::NPC_SYSTEM_EXIT, &msg);
    }

    // Retail leaves the locals unset when no Position / Orientation is given; the port starts
    // them at zero / identity. Never read: the only callers passing null (TU38 06f14a67 /
    // 06f14b26) also pass no system, and pub::SpaceObj::Relocate ignores them for system 0.
    // RelocateShip (TU53 FUN_06f67740) is pub::SpaceObj::Relocate plus the dock queues.
    Vector localPosition;
    localPosition = {0.0f, 0.0f, 0.0f};
    Matrix localOrientation(1.0f, 0.0f, 0.0f,
                            0.0f, 1.0f, 0.0f,
                            0.0f, 0.0f, 1.0f);
    if (position != nullptr)
        localPosition = *position;
    if (orientation != nullptr)
        localOrientation = *orientation;
    unsigned int shipID = m_SpaceObjID;
    RelocateShip(&shipID, &newSystemID, &localPosition, &localOrientation);

    if (newSystem != nullptr)
        newSystem->AddSpaceObj(this);
    else
        m_System = nullptr;
}

// FUN_06f34af0.
void CContentNpcShip::SetGuideFromDesc(CGuideDescBase* desc, bool start)
{
    if (m_Guide != nullptr)
    {
        pub::AI::CDirectiveCancelOp cancel;
        SubmitDirective(&cancel);
        if (m_Guide != nullptr)
        {
            m_Guide->Release();
            m_Guide = nullptr;
        }
    }
    // No null check before Start().
    if (desc->m_Type == GUIDE_TYPE_NONE)
        return;
    CreateGuide(desc, &m_Guide.pointer);
    if (start && m_Directives.m_Items.empty())
        m_Guide->Start();
}

// FUN_06f34b70.
void CContentNpcShip::SetGuide(CContentGuide* newGuide, bool start, bool reset)
{
    if (newGuide != nullptr)
    {
        if (m_Guide != newGuide)
        {
            if (m_Guide != nullptr)
            {
                m_Guide->Release();
                m_Guide = nullptr;
            }
            m_Guide = newGuide;
            newGuide->AddRef();
        }
        m_Guide->SetShip(this);
        if (reset)
            m_Guide->Reset();
        if (start && m_Directives.m_Items.empty())
            m_Guide->Start();
        return;
    }

    if (m_Guide != nullptr)
    {
        pub::AI::CDirectiveCancelOp cancel;
        SubmitDirective(&cancel);
    }
    if (m_Guide != nullptr)
    {
        m_Guide->Release();
        m_Guide = nullptr;
    }
}

// FUN_06f34c30.
void CContentNpcShip::ForwardToGuide(pub::Controller::Message msgID, void const* parms)
{
    if (m_Guide == nullptr)
        return;
    m_Guide->HandleEvent(msgID, parms);
    if (m_Guide->IsDone() && m_Guide != nullptr)
    {
        m_Guide->Release();
        m_Guide = nullptr;
    }
}

// FUN_06f34c80.
int CContentNpcShip::GetGuideType() const
{
    if (m_Guide == nullptr)
        return 0;
    return m_Guide->GetType();
}

// FUN_06f34ca0.
CContentGuide* CContentNpcShip::GetGuide() const
{
    return m_Guide;
}
