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

// Helpers local to this file.
namespace
{
    // FUN_06f34100's read for GetType 5: the dword at a fixed byte offset of the directive,
    // whichever of the three classes that report 5 it is (no cast in retail). MissionObjList.h
    // pins the members at that offset with static_asserts.
    unsigned int ReadDirectiveDword(CObjListDirective const* directive, size_t offset)
    {
        unsigned int value;
        memcpy(&value, reinterpret_cast<unsigned char const*>(directive) + offset,
               sizeof(value));
        return value;
    }
} // namespace

// ---------------------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------------------

// FUN_06f33500. The member initializers in ContentNpcShip.h carry the retail ctor values.
CContentNpcShipParams::CContentNpcShipParams()
{
    Pilot.Clear();
    Position = {0.0f, 0.0f, 0.0f};
    CommCostume.PartIDs[0] = 0;
    CommCostume.PartIDs[1] = 0;
    CommCostume.PartIDs[2] = 0;
    CommCostume.PartIDs[3] = 0;
    CommCostume.AccessoryCount = 0;
    Orientation = Matrix(1.0f, 0.0f, 0.0f,
                         0.0f, 1.0f, 0.0f,
                         0.0f, 0.0f, 1.0f);
}

// Inlined in TU58 FUN_06f732e0; members copied in declaration order.
CContentNpcShipParams::CContentNpcShipParams(CContentNpcShipParams const& other)
    : CContentShipParams(other)
    , ExcludeFromShipCount(other.ExcludeFromShipCount)
    , Loadout(other.Loadout)
    , Cargo(other.Cargo)
    , Orientation(other.Orientation)
    , Position(other.Position)
    , StateGraph(other.StateGraph)
    , CommCostume(other.CommCostume)
    , Voice(other.Voice)
    , GuideDesc(other.GuideDesc)
    , Pilot(other.Pilot)
    , Longevity(other.Longevity)
    , InitialLifeTime(other.InitialLifeTime)
    , Field_0x10c(other.Field_0x10c)
    , DockIndex(other.DockIndex)
    , GuideTargetID(other.GuideTargetID)
    , LabelIDs(other.LabelIDs)
    , PilotPersonality(other.PilotPersonality)
    , CreationType(other.CreationType)
    , Level(other.Level)
{
}

// FUN_06ef4bb0. The retail steps are the member destructors in reverse declaration order:
// LabelIds (+0x118), Pilot, guideDesc (FUN_06f28e10), Cargo (+0x80), then the base.
CContentNpcShipParams::~CContentNpcShipParams() = default;

// FUN_06f348f0.
void __cdecl ApplyNpcShipArch(CContentNpcShipParams* params, NpcShipArch const* arch,
                              IDString* pilot, IDString const* job)
{
    if (arch == nullptr)
        return;

    params->Loadout = arch->Loadout;
    params->ShipArchID = arch->ShipArchetype;
    GetShipMissionProperties(arch->ShipArchetype, &params->ClassIDs);

    // An empty nickname takes the arch's (TString assign: null -> empty, else clamped to 0x2f).
    if (params->Nickname.Length == 0)
        params->Nickname = arch->Nickname.GetString();

    params->StateGraph = arch->StateGraph;

    // Each npc_class not yet in m_ClassIDs is appended.
    for (std::vector<unsigned int>::const_iterator classObject = arch->NpcClasses.begin();
         classObject != arch->NpcClasses.end(); ++classObject)
    {
        std::vector<unsigned int>::iterator found = params->ClassIDs.begin();
        while (found != params->ClassIDs.end() && *found != *classObject)
            ++found;
        if (found == params->ClassIDs.end())
            params->ClassIDs.insert(params->ClassIDs.end(), 1, *classObject);
    }

    IDString jobID;
    jobID.Clear();
    if (job != nullptr)
        jobID = *job;

    if (!arch->Pilot.IsEmpty())
    {
        params->Pilot = arch->Pilot;
        GetPilotPersonalityWithJob(&params->Pilot.ID, &jobID, &params->PilotPersonality);
    }

    params->Level = arch->Level;

    if (pilot != nullptr && !pilot->IsEmpty())
    {
        params->Pilot = *pilot;
        GetPilotPersonalityWithJob(&pilot->ID, &jobID, &params->PilotPersonality);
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
    factionProps->PickSpaceCostume(gender, &params->CommCostume);
    factionProps->PickVoice((unsigned int)((gender != GENDER_MALE) ? 1 : 0) + 1, &params->Voice);
    return true;
}

// ---------------------------------------------------------------------------------------
// The ship
// ---------------------------------------------------------------------------------------

// FUN_06f336a0.
CContentNpcShip::CContentNpcShip(CContentNpcShipParams const* params)
    : CContentShipBase(params)
    , m_CreationKind(params->CreationType)
    , m_Longevity(params->Longevity)
    , Field_0x1c0(params->Field_0x10c)
    , m_Loadout(params->Loadout)
    , m_LifeTime(params->InitialLifeTime)
    , m_ExcludeFromShipCount(params->ExcludeFromShipCount)
{
    m_PilotID.Clear();
    m_EncounterParamsID.Clear();

    // The TU20 base copied the handle raw; the NPC ship takes a reference (released by the
    // dtor). No null check.
    m_ReputationHandle->AddRef();

    pub::SpaceObj::ShipInfo info;
    info.ControllerID = 0;
    info.SystemID = 0;
    info.ShipArchID = 0;
    info.Position = {0.0f, 0.0f, 0.0f};
    info.AngularVelocity = {0.0f, 0.0f, 0.0f};
    info.Velocity = {0.0f, 0.0f, 0.0f};
    info.GroupNameID = 0;
    info.LoadoutID = 0;
    info.CostumeHead = 0;
    info.CostumeBody = 0;
    info.CostumeLeftHand = 0;
    info.CostumeRightHand = 0;
    for (int index = 0; index < 8; ++index)
        info.CostumeAccessory[index] = 0;   // retail leaves these unset (FUN_06eac5b0)
    info.CostumeAccessoryCount = 0;
    info.VibeGroupID = -1;
    info.VoiceID = 0;
    info.DockingBaseID = 0;
    info.HitPts = -1;
    info.Field_0xb4 = 0;
    info.MarkPlayerID = 0;
    info.ReputationRank = 0;
    info.Orientation = Matrix(1.0f, 0.0f, 0.0f,
                              0.0f, 1.0f, 0.0f,
                              0.0f, 0.0f, 1.0f);

    // No null check on the system.
    info.ShipArchID = GetShipArchID();
    info.LoadoutID = params->Loadout;
    info.HitPts = params->HitPoints;
    info.SystemID = params->System->GetSystemID();
    info.Position = params->Position;
    info.Orientation = params->Orientation;
    info.ControllerID = GetControllerID();

    if (params->Base != nullptr)
        info.DockingBaseID = params->Base->GetBaseID();
    else
        info.DockingBaseID = 0;

    // A new CargoDesc per cargo entry (MetaList node reuse through FreeList inlined).
    for (std::vector<pub::SpaceObj::CargoDesc>::const_iterator cargo = params->Cargo.begin();
         cargo != params->Cargo.end(); ++cargo)
    {
        pub::SpaceObj::CargoDesc* copy = new pub::SpaceObj::CargoDesc(*cargo);
        info.Cargo.Append(copy);
    }

    info.CostumeHead = params->CommCostume.PartIDs[0];
    info.CostumeBody = params->CommCostume.PartIDs[1];
    info.CostumeLeftHand = params->CommCostume.PartIDs[2];
    info.CostumeRightHand = params->CommCostume.PartIDs[3];
    info.CostumeAccessoryCount = (int)params->CommCostume.AccessoryCount;
    for (int index = 0; index < info.CostumeAccessoryCount; ++index)
        info.CostumeAccessory[index] = params->CommCostume.AccessoryIDs[index];

    // FUN_06f33f80, no null check on the handle.
    info.VibeGroupID = params->ReputationHandle->GetReputation();
    info.VoiceID = params->Voice;
    info.ReputationRank = (unsigned int)params->Level;

    m_LabelIDs = params->LabelIDs;

    m_CreationKind = params->CreationType;
    pub::SpaceObj::Create(m_SpaceObjID, info);

    pub::AI::CSetPersonalityParams personalize;
    personalize.SetPersonality = 1;
    personalize.Value = params->PilotPersonality;

    // The faction's scan_for_cargo archetypes (at most 16) go into the personality, which
    // the copy from the parameters right after overwrites again. No null check on the
    // faction properties.
    unsigned int affiliation = m_ReputationHandle->GetAffiliation();
    CFactionProps* factionProps = GetFactionProps(&affiliation);
    m_Personality.JobParams.ScanForCargoCount = 0;
    for (std::vector<FactionScanCargo>::const_iterator it = factionProps->GetScanForCargo().begin();
         it != factionProps->GetScanForCargo().end(); ++it)
    {
        if (m_Personality.JobParams.ScanForCargoCount >= 16)
            break;
        m_Personality.JobParams.ScanForCargo[m_Personality.JobParams.ScanForCargoCount] = it->Archetype;
        ++m_Personality.JobParams.ScanForCargoCount;
    }
    m_Personality = params->PilotPersonality;

    int stateGraph = params->StateGraph;
    if (stateGraph == -1)
        stateGraph = pub::StateGraph::GetStateGraph("NOTHING", pub::StateGraph::LEADER);
    personalize.StateGraphID = stateGraph;
    personalize.ContentCallbackObject = static_cast<pub::AI::CContentCallback*>(this);
    personalize.DirectiveCallbackObject = static_cast<pub::AI::CDirectiveCallback*>(this);
    pub::AI::SubmitState(m_SpaceObjID, &personalize);

    int zeroPriority = 0;
    SetPriority(&zeroPriority);
    SetDirectives(&params->Directives.Items, 0);

    CGuideDescBase* desc = params->GuideDesc;
    if (desc != nullptr)
    {
        if (desc->Type == GUIDE_TYPE_NONE)
        {
            if (m_Guide != nullptr)
            {
                m_Guide->Release();
                m_Guide = nullptr;
            }
        }
        else
        {
            desc->Ship = this;
            bool start = true;
            if (params->GuideTargetID != 0)
            {
                // The out-parameter is the stack slot that held the zero priority.
                unsigned int targetType = 0;
                pub::SpaceObj::GetType(params->GuideTargetID, targetType);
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
            if (desc->Type != GUIDE_TYPE_NONE)
            {
                CreateGuide(desc, &m_Guide.Pointer);
                if (start && GetDirectives().Items.empty())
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
    for (std::vector<FactionScanCargo>::const_iterator it = factionProps->GetScanForCargo().begin();
         it != factionProps->GetScanForCargo().end(); ++it)
    {
        if (count >= maxCount)
            break;
        out[count] = it->Archetype;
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
    if (g_NpcShipEvents.GetLastTetherStatus() == (unsigned int)status)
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
    line.Clear();
    switch ((int)status)
    {
    case TETHER_ENTER_NEAR:     // "bc_enter_near_teth" (PTR 06fce5a0)
        if (PickVoiceLine("bc_enter_near_teth", "", voice, &line) == 0)
            lineID = pub::GetNicknameID(line.Data);
        g_NpcShipEvents.StartTimer(this, 1.0f);
        break;
    case TETHER_ENTER_FAR:     // "bc_enter_far_teth" (PTR 06fce5a4)
        if (PickVoiceLine("bc_enter_far_teth", "", voice, &line) == 0)
            lineID = pub::GetNicknameID(line.Data);
        g_NpcShipEvents.StartTimer(this, 1.0f);
        break;
    case TETHER_EXIT_FAR:     // "bc_exit_far_teth" (PTR 06fce5a8)
        if (PickVoiceLine("bc_exit_far_teth", "", voice, &line) == 0)
            lineID = pub::GetNicknameID(line.Data);
        g_NpcShipEvents.SetCommLine(this, lineID);
        g_NpcShipEvents.QueueTetherEvent(this, objectID2, TETHER_EXIT_FAR, &position);
        break;
    default:
        break;
    }

    if ((lineID & ID_VALUE_MASK) != 0)
        sys->SendComm(m_SpaceObjID, objectID2, lineID, 0, 0, nullptr, 0.5f);

    pub::Controller::TetherObjectMessage msg;
    msg.ShipID = objectID1;
    msg.WatchedID = objectID2;
    msg.Field_0x08 = 0;
    msg.TetherReleased = 0;
    unsigned int controller = GetControllerID();
    pub::Controller::_SendMessage(controller, pub::Controller::Message::TETHER_OBJECT, &msg);
}

// LAB_06f34400 (jump table 06f34644). The controller message goes out on every path.
void CContentNpcShip::LeadObjectEvent(Uint objectID1, Uint objectID2, LeadProgressType progress,
                                        float value, Vector const& position)
{
    unsigned int const progressValue = (unsigned int)progress;
    if (!m_CommMuted && g_NpcShipEvents.GetLastLeadProgress() != progressValue)
    {
        CSystemInfo* sys = GetSystem();
        if (sys != nullptr)
        {
            unsigned int lineID = 0;
            unsigned int shipID = m_SpaceObjID;
            unsigned int voice = 0;
            pub::SpaceObj::GetVoiceID(shipID, voice);

            FixedString<0x40> line;
            line.Clear();
            bool sendComm = true;
            switch ((int)progressValue)
            {
            case LEAD_GOTO_POS:     // "bc_goto_pos"
                if (PickVoiceLine("bc_goto_pos", "", voice, &line) == 0)
                    lineID = pub::GetNicknameID(line.Data);
                g_NpcShipEvents.StartTimer(this, 1.0f);
                break;
            case LEAD_GOTO_FLAT:     // "bc_goto_flat"
                if (g_NpcShipEvents.GetLastLeadProgress() == LEAD_FOLLOW_FLAT)
                    break;
                if (PickVoiceLine("bc_goto_flat", "", voice, &line) == 0)
                    lineID = pub::GetNicknameID(line.Data);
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
                    lineID = pub::GetNicknameID(line.Data);
                g_NpcShipEvents.SetCommLine(this, lineID);
                g_NpcShipEvents.QueueLeadEvent(this, objectID2, progressValue, value, &position);
                break;
            }
            case LEAD_FOLLOW_FLAT:     // "bc_follow_flat"
                if (g_NpcShipEvents.GetLastLeadProgress() == LEAD_GOTO_FLAT)
                    break;
                if (PickVoiceLine("bc_follow_flat", "", voice, &line) == 0)
                    lineID = pub::GetNicknameID(line.Data);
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

    pub::Controller::LeadObjectMessage msg;
    msg.ShipID = objectID1;
    msg.WatchedID = objectID2;
    msg.Progress = progressValue;
    msg.Value = value;
    msg.Position = position;
    unsigned int controller = GetControllerID();
    pub::Controller::_SendMessage(controller, pub::Controller::Message::LEAD_OBJECT, &msg);
}

// LAB_06f34000.
void CContentNpcShip::ShipInSightsEvent(Uint objectID)
{
    pub::Controller::ObjectPairMessage msg;
    msg.ObjectID = m_SpaceObjID;
    msg.OtherID = objectID;
    msg.SystemID = GetSystem()->GetSystemID();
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
                CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
                static_cast<CObjListGotoVec*>(directive.Pointer)
                    ->SetDestination(&destination, outFloat, -1.0f, 0, false, false);
                if (m_ActiveDirective != directive.Pointer)
                {
                    if (m_ActiveDirective != nullptr)
                    {
                        m_ActiveDirective->Release();
                        m_ActiveDirective = nullptr;
                    }
                    m_ActiveDirective = directive.Pointer;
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

    pub::Controller::FleeRequestMessage msg;
    msg.ShipID = m_SpaceObjID;
    msg.Reason = (unsigned int)reason;
    msg.SystemID = GetSystem()->GetSystemID();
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
    pub::Controller::CombatStateMessage msg;
    msg.Type = (unsigned int)type;
    msg.ObjectID = param1;
    msg.TargetID = param2;
    msg.SystemID = GetSystem()->GetSystemID();
    m_InCombat = (type == CSN_ENGAGE) ? 1 : 0;
    unsigned int controller = 0;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::COMBAT_STATE, &msg);
}

// LAB_06f34050.
void CContentNpcShip::CombatDriftEvent()
{
    pub::Controller::NpcShipSystemMessage msg;
    msg.ShipID = m_SpaceObjID;
    msg.SystemID = GetSystem()->GetSystemID();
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
    return GetControllerID() == g_SpacePopControllerID;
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

// FUN_06f34100. The counter starts at 5 whenever NpcShipEventList::StartTimer mutes the ship;
// each comm line that SetCommLine registered (the tether and lead lines that call the player
// back) counts it down when it has played. At 0 the ship's controller gets GUIDE_NOT_FOLLOWED,
// which fails the mission, with the failure text of the first directive. Retail reads that
// dword at an offset chosen by the type code alone: 3, 4 and 7 are the m_FailTextID of
// GotoShip, GotoSpline and Follow; 5 is reported by GotoVec and also by Guide and GuideShip
// (shared vtable entry 06ee99a0), whose +0x17c is m_Op.GotoParams.tetherFarRange (float
// bits); no directive reports 8 or 9, so the m_FailTextID of Guide and GuideShip is never read.
void CContentNpcShip::OnCommLineDone()
{
    --m_CommLinesLeft;
    if (m_CommLinesLeft > 0)
        return;

    pub::Controller::GuideNotFollowedMessage msg;
    msg.ShipID = m_SpaceObjID;
    msg.NoFail = 0;
    msg.FailTextID = 1;
    if (!GetDirectives().Items.empty())
    {
        CObjListDirective* first = GetDirectives().Items.front();
        int directiveType = first->GetType();
        if (directiveType == OBJLIST_GOTO_SHIP)
            msg.FailTextID = (unsigned int)static_cast<CObjListGotoShip*>(first)->GetFailTextID();
        else if (directiveType == OBJLIST_GOTO_SPLINE)
            msg.FailTextID = (unsigned int)static_cast<CObjListGotoSpline*>(first)->GetFailTextID();
        else if (directiveType == OBJLIST_GOTO_VEC)
            msg.FailTextID = ReadDirectiveDword(first, 0x17c);
        else if (directiveType == OBJLIST_FOLLOW)
            msg.FailTextID = (unsigned int)static_cast<CObjListFollow*>(first)->GetFailTextID();
        else if (directiveType == OBJLIST_GUIDE)
            msg.FailTextID = (unsigned int)static_cast<CObjListGuide*>(first)->GetFailTextID();
        else if (directiveType == OBJLIST_GUIDE_SHIP)
            msg.FailTextID = (unsigned int)static_cast<CObjListGuideShip*>(first)->GetFailTextID();
    }
    unsigned int controller = GetControllerID();
    pub::Controller::_SendMessage(controller, pub::Controller::Message::GUIDE_NOT_FOLLOWED, &msg);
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
        newSystemID = newSystem->GetSystemID();
    }
    else if (m_System != nullptr)
    {
        pub::Controller::NpcShipSystemMessage msg;
        msg.ShipID = m_SpaceObjID;
        msg.SystemID = m_System->GetSystemID();
        unsigned int controller = GetControllerID();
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
    if (desc->Type == GUIDE_TYPE_NONE)
        return;
    CreateGuide(desc, &m_Guide.Pointer);
    if (start && GetDirectives().Items.empty())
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
        if (start && GetDirectives().Items.empty())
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
