// The [MetaBehavior] guides goto_guide (type 5) and dock_guide (type 6). See
// GuidesInternal.h.
//
// Retail: Content.dll, TU37 (06f07de0-06f0aa00).

#include "GuidesInternal.h"
#include "Core/ContentPlayerState.h"   // FindContentPlayerStateByShip, GetManeuverBehaviorID / GetManeuverTargetID
#include "Comms/Gcs.h"                  // PickVoiceLine
#include "Missions/MissionObject.h"        // NNPathLeg, MissionDirectiveList
#include "Missions/MissionObjList.h"       // the directive setters
#include "NPCs/ContentNpcShip.h"              // CContentNpcShip
#include "SpaceSupport/SpacePaths.h"           // BuildNNPath, BuildPathDirectives, FindEntryRing, FastLength
#include "SpaceSupport/SpaceSupport.h"         // RegisterGuidedShip, UnregisterGuidedShip
#include "Universe/SystemInfo.h"
#include "Common/IObjInspectImpl.h"         // BEHAVIOR_DOCK
#include "Server/Pub.h"        // pub::SpaceObj,pub::AI::lock_maneuvers, pub::GetNicknameId
#include "Core/ContentInternal.h"      // SubtractVectors (FUN_06eeaee0)
#include "Server/GameObjectEvents.h"   // ObjectDestroyedMessage

#include <cstdint>
#include <vector>

// Helpers local to this file.
namespace
{
    // (z*z + y*y) + x*x of A - B, the order of most TU37 distance checks.
    double DistanceSquaredZyx(Vector const& a, Vector const& b)
    {
        float const x = a.x - b.x;
        float const y = a.y - b.y;
        float const z = a.z - b.z;
        return ((double)z * z + (double)y * y) +
               (double)x * x;
    }

    // The voice line pattern of the goto guide (06f09243-06f092c2, 06f09460-06f094e2,
    // 06f098fc-06f09983): GetVoiceID of the ship, then, in a system, PickVoiceLine(Name, "-")
    // (DAT_06fb6064) and on success (0) a comm line to the target, duration 0.5.
    void SendGuideComm(CContentNpcShip* ship, unsigned int targetID, char const* name)
    {
        unsigned int voiceID = 0;
        unsigned int const shipID = ship->m_SpaceObjID;
        pub::SpaceObj::GetVoiceID(shipID, voiceID);
        CSystemInfo* system = ship->GetSystem();
        if (system == nullptr)
            return;
        FixedString<0x40> line;
        line.Clear();
        if (PickVoiceLine(name, "-", voiceID, &line) != 0)
            return;
        system->SendComm(ship->m_SpaceObjID, targetID, pub::GetNicknameID(line.data), 0, 0,
                         nullptr, 0.5f);                                // FUN_06f72930
    }

    // The +0x154 formation-group test of 06f088c9-06f088f5 / 06f0931f-06f0934b /
    // 06f09529-06f0954f: the target is a ship of the system in the ship's group.
    bool IsTargetInShipGroup(CContentNpcShip* ship, unsigned int targetID)
    {
        unsigned int const group = ship->m_FormationID;
        CSystemInfo* system = ship->GetSystem();
        if (system == nullptr)
            return false;
        CContentSpaceObj* target = system->FindShip(targetID);          // FUN_06f73930
        if (target == nullptr)
            return false;
        return static_cast<CContentShipBase*>(target)->m_FormationID == group;
    }

    // The smart replacement of the guide's +0x170 member (FUN_06f0de80), then the list takes
    // one reference (FUN_06f1e390 + AddRef). The caller's ref-holding local (FuncInfo
    // 06fc1efc states 1..3, 5, 6: FUN_06f28e10) releases the creation reference.
    void KeepAndQueue(CGotoGuide* guide, CObjListDirective* newObject, MissionDirectiveList* list)
    {
        AssignDirective(&guide->m_Directive.pointer, newObject);
        list->m_Items.push_back(guide->m_Directive);
        guide->m_Directive->AddRef();
    }
} // namespace

// ---------------------------------------------------------------------------------------
// CFLineGuide (06fb827c)
// ---------------------------------------------------------------------------------------

CFLineGuide::CFLineGuide(CMetaBehavior const* desc)
    : CContentGuide(desc)
    , m_Line(desc->m_Line)
{
}

// ---------------------------------------------------------------------------------------
// Goto guide (06fb8404)
// ---------------------------------------------------------------------------------------

// FUN_06f07ef0. m_TargetName = the description's (FUN_06ea9f40 clamp 0x30),
// Path = its legs (FUN_06f0ddb0), m_Restart / m_NodeEndSent 0, State 1. With a ship: TargetId =
// FindObjectIDByName on the ship's system (the first call does not test the system), again on
// a non-null system, whose path is then built (range 1000, flags 0x19) when Path is empty;
// Timer / m_NagCount 0 and the ship joins GSpaceSupportGuidedShips.
CGotoGuide::CGotoGuide(CMbGotoGuide const* desc)
    : CFLineGuide(desc)
    , m_FirstPosition(desc->m_FirstPosition)
    , m_Destination(desc->m_Destination)
    , m_Range(desc->m_Range)
    , m_Cruise(desc->m_Cruise)
    , m_NoCruise(desc->m_NoCruise)
    , m_StartFollowing(desc->m_StartFollowing)
    , m_Priority(desc->m_Priority)
    , m_Path(desc->m_Legs)
{
    m_TargetName = desc->m_TargetName.data;
    if (m_Ship == nullptr)
        return;
    m_TargetID = m_Ship->GetSystem()->FindObjectIDByName(&m_TargetName, m_Ship->m_ControllerID);
    CSystemInfo* system = m_Ship->GetSystem();
    if (system != nullptr)
    {
        m_TargetID = system->FindObjectIDByName(&m_TargetName, m_Ship->m_ControllerID);
        if (m_Path.empty())
        {
            float const pathRange = 1000.0f;
            Vector const shipPosition = GetShipPosition(m_Ship);
            BuildNNPath(system, &shipPosition, &m_Destination, &m_Path, 0x19, &pathRange, 0);
        }
    }
    m_Timer = 0.0f;
    m_NagCount = 0;
    RegisterGuidedShip(m_Ship);                                           // FUN_06f60d60
}

// FUN_06f08140 body: member-wise, the directive AddRef'ed, the lists copied.
CGotoGuide::CGotoGuide(CGotoGuide const& other)
    : CFLineGuide(other)
    , m_FirstPosition(other.m_FirstPosition)
    , m_Destination(other.m_Destination)
    , m_Range(other.m_Range)
    , m_TargetName(other.m_TargetName)
    , m_TargetID(other.m_TargetID)
    , m_Cruise(other.m_Cruise)
    , m_NoCruise(other.m_NoCruise)
    , m_StartFollowing(other.m_StartFollowing)
    , m_Directive(other.m_Directive)
    , m_State(other.m_State)
    , m_PrevState(other.m_PrevState)
    , m_Priority(other.m_Priority)
    , m_Path(other.m_Path)
    , m_Waypoint(other.m_Waypoint)
    , m_Timer(other.m_Timer)
    , m_NagCount(other.m_NagCount)
    , m_CombatIDs(other.m_CombatIDs)
    , m_Restart(other.m_Restart)
    , m_NodeEndSent(other.m_NodeEndSent)
{
}

// FUN_06f08390: lock_maneuvers(TargetId, false), the ship leaves
// GSpaceSupportGuidedShips (FUN_06f60da0); then the members as the unwind map FuncInfo
// 06fc1e58 orders them: m_CombatIDs (+0x1a0), Path (+0x180), the +0x170 directive handle
// (FUN_06f28e10), the base.
CGotoGuide::~CGotoGuide()
{
    pub::AI::LockManeuvers(m_TargetID, false);
    UnregisterGuidedShip(m_Ship);
}

// FUN_06f08140.
CContentGuide* CGotoGuide::Clone()
{
    return new CGotoGuide(*this);
}

void CGotoGuide::SetState(int newState)
{
    if (m_State == newState)
        return;
    m_PrevState = m_State;
    m_State = newState;
    m_Restart = true;
}

NNPathLeg CGotoGuide::GetFirstLeg() const
{
    if (m_Path.empty())
    {
        NNPathLeg empty = {};
        return empty;
    }
    return m_Path.front();
}

// LAB_06f087e0.
void CGotoGuide::Reset()
{
    m_State = GOTO_START;
    m_PrevState = 0;
}

// 06ea1490 (RET 8): nothing.
void CGotoGuide::OnDirectivesDone(int completedBehavior, int directiveResult)
{
    (void)completedBehavior;
    (void)directiveResult;
}

// LAB_06f07de0.
void CGotoGuide::SetShip(CContentNpcShip* inShip)
{
    bool wasNull = false;
    if (m_Ship != nullptr)
        UnregisterGuidedShip(m_Ship);
    else
        wasNull = true;
    m_Ship = inShip;
    if (inShip == nullptr)
        return;
    if (wasNull)
        RefreshTarget();
    CSystemInfo* system = m_Ship->GetSystem();
    if (system != nullptr)
    {
        m_Path.clear();
        float const pathRange = 1000.0f;
        Vector const shipPosition = GetShipPosition(m_Ship);
        BuildNNPath(system, &shipPosition, &m_Destination, &m_Path, 0x19, &pathRange, 0);
    }
    RegisterGuidedShip(m_Ship);
}

// FUN_06f07ec0.
void CGotoGuide::RefreshTarget()
{
    if (m_Ship == nullptr)
        return;
    m_TargetID = m_Ship->GetSystem()->FindObjectIDByName(&m_TargetName, m_Ship->m_ControllerID);
}

// LAB_06f084d0. The first leg is copied once; the loop runs on m_PrevState
// while Path is not empty and nothing was found (states other than 2, 3, 5, 6, 9 fall
// through with nothing found; a state that does not change repeats, as retail).
bool CGotoGuide::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                        Vector& outPosition, unsigned int& outParam,
                                        float& outFloat)
{
    (void)outParam;
    bool found = false;
    if (m_Path.empty())
        return found;
    NNPathLeg const leg = m_Path.front();
    do
    {
        if (found)
            break;
        switch (m_PrevState)
        {
        case GOTO_APPROACH:
        {
            // The leg start is the destination when the length is 1500 or more, or NaN.
            Vector const shipPosition = GetShipPosition(m_Ship);
            if (!(FastLength(DistanceSquaredZyx(shipPosition, leg.pointA)) < 1500.0f))
            {
                outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
                outPosition = leg.pointA;
                outFloat = 1500.0f;                                     // DAT_06fb8108
                found = true;
            }
            else
            {
                SetState(GOTO_LEAD_TO_LEG_END);
            }
            break;
        }
        case GOTO_WAIT_FOR_TARGET:
        case GOTO_LEAD_TO_WAYPOINT:
            outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
            outPosition = leg.pointB;
            outFloat = 1500.0f;
            found = true;
            break;
        case GOTO_LEAD_TO_LEG_END:
        {
            Vector const shipPosition = GetShipPosition(m_Ship);
            if (!(FastLength(DistanceSquaredZyx(shipPosition, leg.pointB)) < 1500.0f))
            {
                outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
                outPosition = leg.pointB;
                outFloat = 1500.0f;
                found = true;
            }
            else
            {
                SetState(GOTO_LEG_DONE);
            }
            break;
        }
        case GOTO_LEG_DONE:
            m_Path.pop_front();                                           // FUN_06ecfe80
            if (!m_Path.empty())
                SetState(GOTO_APPROACH);
            else
                SetState(GOTO_DESTINATION);
            break;
        default:
            found = false;
            break;
        }
    } while (!m_Path.empty());
    return found;
}

// FUN_06f08800 (RET 8).
bool CGotoGuide::IsTargetOnPath(int kind, unsigned int objectID)
{
    if (kind != BEHAVIOR_DOCK)
        return IsTargetInShipGroup(m_Ship, m_TargetID);

    NNPathLeg const leg = GetFirstLeg();
    if (leg.kind != NN_PATH_LEG_TRADE_LANE)
        return false;
    CSystemInfo* system = m_Ship->GetSystem();
    if (system == nullptr)
        return false;
    std::vector<TradeLaneRing> rings;
    if (!system->GetTradeLaneRingsByRing(&objectID, &rings))            // FUN_06f77bd0
        return false;
    for (std::vector<TradeLaneRing>::iterator ring = rings.begin(); ring != rings.end(); ++ring)
    {
        if (ring->m_ObjectID == leg.objectA || ring->m_ObjectID == leg.objectB)
            return true;
    }
    return false;
}

// FUN_06f08930: for a lane first leg, the entry ring of that lane nearest the target
// (FindEntryRing, no side test); within 3000 of the target (squared compare, false on NaN)
// it becomes the Waypoint.
bool CGotoGuide::FindLaneEntryNearTarget()
{
    NNPathLeg const leg = GetFirstLeg();
    if (leg.kind != NN_PATH_LEG_TRADE_LANE)
        return false;
    Vector targetPosition;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_TargetID, targetPosition, orientation);
    CSystemInfo* system = m_Ship->GetSystem();
    if (system == nullptr)
        return false;
    std::vector<TradeLaneRing> rings;
    if (!system->GetTradeLaneRingsByRing(&leg.objectA, &rings))
        return false;
    TradeLaneRing entry;
    FindEntryRing(&entry, &targetPosition, &rings, nullptr);            // FUN_06f62440
    float const dx = targetPosition.x - entry.m_Position.x;
    float const dy = targetPosition.y - entry.m_Position.y;
    float const dz = targetPosition.z - entry.m_Position.z;
    double const lengthSquared =
        ((double)dz * dz + (double)dy * dy) + (double)dx * dx;
    if (!(3000.0 * 3000.0 > lengthSquared))
        return false;
    m_Waypoint = entry.m_Position;
    return true;
}

// FUN_06f08a80: the first leg point (A of every leg but the first, then B) within 1500 of
// the target becomes the Waypoint. The second test (the ship-target distance squared not
// below 0) only fails for NaN.
bool CGotoGuide::FindLegPointNearTarget()
{
    if (m_Path.empty())
        return false;
    Vector targetPosition;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_TargetID, targetPosition, orientation);
    double const limit = 1500.0 * 1500.0;                               // DAT_06fb810c squared
    for (std::list<NNPathLeg>::iterator leg = m_Path.begin(); leg != m_Path.end(); ++leg)
    {
        if (leg != m_Path.begin() && limit > DistanceSquaredZyx(targetPosition, leg->pointA))
        {
            Vector const shipPosition = GetShipPosition(m_Ship);
            if (DistanceSquaredZyx(shipPosition, targetPosition) >= 0.0)
            {
                m_Waypoint = leg->pointA;
                return true;
            }
        }
        if (!(limit > DistanceSquaredZyx(targetPosition, leg->pointB)))
            continue;

        Vector const shipPosition = GetShipPosition(m_Ship);
        if (DistanceSquaredZyx(shipPosition, targetPosition) >= 0.0)
        {
            m_Waypoint = leg->pointB;
            return true;
        }
    }
    return false;
}

// FUN_06f08c70 (RET 8). The approach tests use the larger of Range and 1500 (1500 when Range
// is NaN). Every path ends with Start() when a state change asked for a restart
// (FinishEvent).
void CGotoGuide::HandleEvent(pub::Controller::Message msgID, void const* parms)
{
    using pub::Controller::Message;
    float const approachRange = 1500.0f < m_Range ? m_Range : 1500.0f;
    if (m_Ship == nullptr)
        return;

    NNPathLeg leg = {};
    leg.kind = NN_PATH_LEG_FLIGHT;
    if (!m_Path.empty())
        leg = m_Path.front();
    else
        SetState(GOTO_DESTINATION);

    double const approachSquared = (double)approachRange * approachRange;

    switch (msgID)
    {
    case Message::TRADELANE_EXIT:
    {
        pub::Controller::TradelaneMessage const* const lane =
            static_cast<pub::Controller::TradelaneMessage const*>(parms);
        if (lane->shipID == m_TargetID)
            pub::AI::LockManeuvers(m_TargetID, false);
        // Skipped when r^2 >= distance or NaN.
        if (lane->shipID == m_Ship->m_SpaceObjID && m_State == GOTO_TRADE_LANE &&
            approachSquared < DistanceSquaredZyx(GetShipPosition(m_Ship), leg.pointB))
            SetState(GOTO_WAIT_FOR_TARGET);
        break;
    }
    case Message::TRADELANE_ENTER:
    {
        pub::Controller::TradelaneMessage const* const lane =
            static_cast<pub::Controller::TradelaneMessage const*>(parms);
        if (lane->shipID == m_TargetID && IsTargetOnPath(BEHAVIOR_DOCK, lane->entranceRingID))
            pub::AI::LockManeuvers(m_TargetID, true);
        break;
    }
    case Message::TRADELANE_REQUEST:
    {
        pub::Controller::TradelaneRequestMessage const* const request =
            static_cast<pub::Controller::TradelaneRequestMessage const*>(parms);
        if (m_State >= GOTO_APPROACH && m_State <= GOTO_LEAD_TO_WAYPOINT &&
            request->shipID == m_TargetID && IsTargetOnPath(BEHAVIOR_DOCK, request->ringID))
            SetState(GOTO_TRADE_LANE);
        break;
    }
    case Message::FORMATION_REQUEST:
    {
        pub::Controller::ShipRequestMessage const* const request =
            static_cast<pub::Controller::ShipRequestMessage const*>(parms);
        if (m_State == GOTO_WAIT_FOR_TARGET && m_TargetID == request->shipID &&
            m_Ship->m_SpaceObjID == request->targetID)
        {
            m_PrevState = GOTO_WAIT_FOR_TARGET;
            m_State = GOTO_TRADE_LANE;
            m_Restart = true;
        }
        break;
    }
    case Message::OBJECT_DESTROYED:
    {
        if (m_State != GOTO_COMBAT)
            break;
        ObjectDestroyedMessage const* const destroyed =
            static_cast<ObjectDestroyedMessage const*>(parms);
        for (std::list<unsigned int>::iterator it = m_CombatIDs.begin(); it != m_CombatIDs.end(); ++it)
        {
            if (*it == destroyed->objID)
            {
                m_CombatIDs.erase(it);
                break;
            }
        }
        if (m_CombatIDs.empty())
        {
            m_Ship->SetCommMuted(false);                                   // FUN_06f33fd0
            if (m_PrevState != m_State)
            {
                int const old = m_State;
                m_State = m_PrevState;
                m_PrevState = old;
                m_Restart = true;
            }
        }
        break;
    }
    case Message::COMBAT_STATE:
    {
        pub::Controller::CombatStateMessage const* const msg =
            static_cast<pub::Controller::CombatStateMessage const*>(parms);
        int const type = (int)msg->type;
        unsigned int const a = msg->objectID;
        unsigned int const b = msg->targetID;
        if (m_State == GOTO_COMBAT)
        {
            if (type == pub::AI::CContentCallback::CSN_COMBAT_OVER || type == 3)
            {
                for (std::list<unsigned int>::iterator it = m_CombatIDs.begin();
                     it != m_CombatIDs.end(); ++it)
                {
                    if (*it == a)
                    {
                        m_CombatIDs.erase(it);
                        break;
                    }
                }
                if (!m_CombatIDs.empty())
                    break;

                m_Ship->SetCommMuted(false);
                if (m_PrevState == m_State)
                    break;

                int const old = m_State;
                m_State = m_PrevState;
                m_PrevState = old;
                m_Restart = true;
                break;
            }
            if (type != 0)
                break;
            if (a != m_TargetID && a != m_Ship->m_SpaceObjID && b != m_TargetID && b != m_Ship->m_SpaceObjID)
                break;
            bool knownID = false;
            for (std::list<unsigned int>::iterator it = m_CombatIDs.begin(); it != m_CombatIDs.end(); ++it)
            {
                if (*it == a)
                {
                    knownID = true;
                    break;
                }
            }
            if (!knownID)
                m_CombatIDs.push_back(a);                                 // FUN_06eb6740
            break;
        }
        if (m_State != GOTO_APPROACH && m_State != GOTO_WAIT_FOR_TARGET && m_State != GOTO_LEAD_TO_WAYPOINT && m_State != GOTO_TRADE_LANE)
            break;
        if (type != 0)
            break;
        if (a != m_TargetID && a != m_Ship->m_SpaceObjID && b != m_TargetID && b != m_Ship->m_SpaceObjID)
            break;
        bool known = false;
        for (std::list<unsigned int>::iterator it = m_CombatIDs.begin(); it != m_CombatIDs.end(); ++it)
        {
            if (*it == a)
            {
                known = true;
                break;
            }
        }
        if (!known)
            m_CombatIDs.push_back(a);
        if (m_State == GOTO_TRADE_LANE)
            m_State = GOTO_WAIT_FOR_TARGET;
        m_Ship->SetCommMuted(true);
        SetState(GOTO_COMBAT);
        break;
    }
    case Message::HEARTBEAT:
        HandleTimer(*static_cast<float const*>(parms), leg, approachSquared);
        break;
    default:
        break;
    }
    FinishEvent();
}

void CGotoGuide::FinishEvent()
{
    if (m_Restart)
        Start();
}

// 06f09168 (inlined in HandleEvent): the Heartbeat switch on State 1..10.
void CGotoGuide::HandleTimer(float deltaSeconds, NNPathLeg const& leg, double approachSquared)
{
    switch (m_State)
    {
    case GOTO_START:
        SetState(GOTO_APPROACH);
        break;
    case GOTO_APPROACH:
    {
        // Retail sums (x*x + z*z) + y*y here, unlike DistanceSquaredZyx; not within reach
        // when r^2 <= distance or NaN.
        Vector const shipPosition = GetShipPosition(m_Ship);
        Vector const delta = SubtractVectors(shipPosition, leg.pointA);   // 06f091c0
        double const distanceSquared =
            ((double)delta.x * delta.x + (double)delta.z * delta.z) +
            (double)delta.y * delta.y;
        if (!(approachSquared > distanceSquared))
        {
            if (FindLegPointNearTarget())
                SetState(GOTO_FOLLOW_PATH);
            break;
        }
        if (leg.kind == NN_PATH_LEG_TRADE_LANE)
        {
            CContentPlayerState* player = FindContentPlayerStateByShip(&m_TargetID);   // FUN_06f49bc0
            if (player == nullptr)
                break;
            if (IsTargetOnPath((int)player->GetManeuverBehaviorID(), player->GetManeuverTargetID()))
            {
                SetState(GOTO_TRADE_LANE);
                break;
            }
            SendGuideComm(m_Ship, m_TargetID, "mb_gg_cmd_enter_tl");
            SetState(GOTO_WAIT_FOR_TARGET);
        }
        else if (leg.kind == NN_PATH_LEG_FLIGHT)
        {
            SetState(GOTO_LEAD_TO_LEG_END);
        }
        break;
    }
    case GOTO_WAIT_FOR_TARGET:
    {
        bool nearFlag = FindLaneEntryNearTarget() || IsTargetInShipGroup(m_Ship, m_TargetID);
        if (nearFlag && !m_Ship->IsInShipClass(&g_GuideLargeShipsClass))      // FUN_06f575d0
        {
            m_Timer = 0.0f;
            m_NagCount = 0;
            SetState(GOTO_LEAD_TO_WAYPOINT);
        }
        else if (FindLegPointNearTarget())
        {
            m_Timer = 0.0f;
            m_NagCount = 0;
            SetState(GOTO_FOLLOW_PATH);
        }
        else if (!(m_Timer < 30.0f))                                      // DAT_06fb8104
        {
            if (m_NagCount >= 5)
            {
                if (leg.kind == NN_PATH_LEG_TRADE_LANE)
                    SetState(GOTO_TRADE_LANE);
                else if (leg.kind == NN_PATH_LEG_FLIGHT)
                    SetState(GOTO_LEAD_TO_LEG_END);
            }
            else
            {
                SendGuideComm(m_Ship, m_TargetID, "mb_gg_cmd_get_going");
                ++m_NagCount;
            }
            m_Timer = 0.0f;
        }
        m_Timer = (float)((double)m_Timer + deltaSeconds);
        break;
    }
    case GOTO_LEAD_TO_WAYPOINT:
    {
        CContentPlayerState* player = FindContentPlayerStateByShip(&m_TargetID);
        if (!FindLaneEntryNearTarget() && !IsTargetInShipGroup(m_Ship, m_TargetID))
        {
            SetState(GOTO_WAIT_FOR_TARGET);
            break;
        }
        if (player != nullptr &&
            IsTargetOnPath((int)player->GetManeuverBehaviorID(), player->GetManeuverTargetID()))
        {
            SetState(GOTO_TRADE_LANE);
            break;
        }
        if (approachSquared > DistanceSquaredZyx(GetShipPosition(m_Ship), leg.pointB))
            SetState(GOTO_LEG_DONE);
        break;
    }
    case GOTO_LEAD_TO_LEG_END:
    case GOTO_TRADE_LANE:
        if (approachSquared > DistanceSquaredZyx(GetShipPosition(m_Ship), leg.pointB))
            SetState(GOTO_LEG_DONE);
        break;
    case GOTO_FOLLOW_PATH:
        if (approachSquared > DistanceSquaredZyx(GetShipPosition(m_Ship), m_Waypoint))
        {
            CSystemInfo* system = m_Ship->GetSystem();
            if (system != nullptr)
            {
                m_Path.clear();                                           // FUN_06fa8370
                float const pathRange = 1000.0f;
                Vector const shipPosition = GetShipPosition(m_Ship);
                BuildNNPath(system, &shipPosition, &m_Destination, &m_Path, 0x19, &pathRange, 0);
            }
            SetState(GOTO_APPROACH);
        }
        break;
    case GOTO_LEG_DONE:
    {
        CSystemInfo* system = m_Ship->GetSystem();
        CContentSpaceObj* target = system != nullptr ? system->FindShip(m_TargetID) : nullptr;
        if (FindLegPointNearTarget())
        {
            m_NodeEndSent = false;
            SetState(GOTO_FOLLOW_PATH);
            break;
        }
        if (target != nullptr)
        {
            Vector shipPosition;
            m_Ship->GetPosition(&shipPosition);
            Vector targetPosition;
            target->GetPosition(&targetPosition);
            // Retail quirk: the node is passed only when the distance is below 0 (never for a
            // real distance), else the "at node end" line below.
            if (DistanceSquaredZyx(targetPosition, shipPosition) < 0.0)
            {
                m_NodeEndSent = false;
                m_Path.pop_front();                                       // FUN_06ecfe80
                if (!m_Path.empty())
                    SetState(GOTO_APPROACH);
                else
                    SetState(GOTO_DESTINATION);
                break;
            }
        }
        if (m_NodeEndSent)
            break;
        m_NodeEndSent = true;
        SendGuideComm(m_Ship, m_TargetID, "mb_gg_cmd_at_node_end");
        break;
    }
    case GOTO_DESTINATION:
        m_Done = true;
        break;
    default:
        break;
    }
}

// FUN_06f099f0. The first leg is read before the tests (retail reads the head's first node
// even when Path is empty; GetFirstLeg gives the zeroed leg then).
// Only runs when a restart was requested and the ship is not in a trade lane; the
// directives built for the state (possibly none) replace the ship's list with priority 0.
void CGotoGuide::Start()
{
    NNPathLeg const leg = GetFirstLeg();
    if (!m_Restart)
        return;
    if (m_Ship->IsInTradeLane())                                            // FUN_06f57710
        return;
    m_Restart = false;

    MissionDirectiveList directives;                                   // FUN_06f93460
    switch (m_State)
    {
    case GOTO_APPROACH:
    {
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_GUIDE, &newObject.pointer);
        CObjListGuide* guide = static_cast<CObjListGuide*>(newObject.pointer);
        guide->SetGuide(&m_TargetID, &m_FirstPosition, &leg.pointA, 500.0f, m_NoCruise != 0,
                        m_Cruise != 0, m_StartFollowing != 0, false);         // FUN_06f26770
        guide->m_Op.m_Priority = (uint32_t)m_Priority;
        KeepAndQueue(this, newObject, &directives);
        break;
    }
    case GOTO_WAIT_FOR_TARGET:
        m_Ship->CancelDirectives();                                       // FUN_06f57740
        break;
    case GOTO_LEAD_TO_WAYPOINT:
    {
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_GUIDE, &newObject.pointer);
        CObjListGuide* guide = static_cast<CObjListGuide*>(newObject.pointer);
        guide->SetGuide(&m_TargetID, &m_FirstPosition, &m_Waypoint, 500.0f, m_NoCruise != 0,
                        m_Cruise != 0, m_StartFollowing != 0, false);
        KeepAndQueue(this, newObject, &directives);
        break;
    }
    case GOTO_LEAD_TO_LEG_END:
    {
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_GUIDE, &newObject.pointer);
        CObjListGuide* guide = static_cast<CObjListGuide*>(newObject.pointer);
        guide->SetGuide(&m_TargetID, &m_FirstPosition, &leg.pointB, 500.0f, m_NoCruise != 0,
                        m_Cruise != 0, m_StartFollowing != 0, true);
        guide->m_Op.m_Priority = (uint32_t)m_Priority;
        KeepAndQueue(this, newObject, &directives);
        break;
    }
    case GOTO_TRADE_LANE:
    {
        CSystemInfo* system = m_Ship->GetSystem();
        if (system == nullptr)
            break;
        std::vector<TradeLaneRing> rings;
        system->GetTradeLaneRingsByRing(&leg.objectB, &rings);         // result not tested
        Vector const shipPosition = GetShipPosition(m_Ship);
        TradeLaneRing entry;
        FindEntryRing(&entry, &shipPosition, &rings, nullptr);
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_DOCK, &newObject.pointer);
        static_cast<CObjListDock*>(newObject.pointer)->SetTarget(&entry.m_ObjectID, &leg.objectB);   // FUN_06f276f0
        KeepAndQueue(this, newObject, &directives);
        break;
    }
    case GOTO_FOLLOW_PATH:
    {
        CSystemInfo* system = m_Ship->GetSystem();
        if (system == nullptr)
            break;
        Vector const shipPosition = GetShipPosition(m_Ship);
        BuildPathDirectives(system, &shipPosition, &m_Waypoint, &directives.m_Items, 0x19, &m_Range);
        break;
    }
    case GOTO_DESTINATION:
    {
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_GUIDE, &newObject.pointer);
        CObjListGuide* guide = static_cast<CObjListGuide*>(newObject.pointer);
        guide->SetGuide(&m_TargetID, &m_FirstPosition, &m_Destination, m_Range, m_NoCruise != 0,
                        m_Cruise != 0, m_StartFollowing != 0, false);
        guide->m_Op.m_Priority = (uint32_t)m_Priority;
        KeepAndQueue(this, newObject, &directives);
        break;
    }
    default:
        break;
    }
    m_Ship->SetDirectives(&directives.m_Items, 0);                          // FUN_06f57840
}

// ---------------------------------------------------------------------------------------
// Dock guide (06fb8490)
// ---------------------------------------------------------------------------------------

// FUN_06f0a270: the goto guide, then DockTargetId, the two flags 0; the
// target id refreshed with a ship; Destination = the dock target's position; with a ship in a
// system the path is rebuilt to it (range 1000, flags 0x19).
CDockGuide::CDockGuide(CMbDockGuide const* desc)
    : CGotoGuide(desc)
    , m_DockTargetID(desc->m_DockTargetID)
{
    if (m_Ship != nullptr)
        m_TargetID = m_Ship->GetSystem()->FindObjectIDByName(&m_TargetName, m_Ship->m_ControllerID);
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DockTargetID, m_Destination, orientation);
    if (m_Ship == nullptr)
        return;
    CSystemInfo* system = m_Ship->GetSystem();
    if (system == nullptr)
        return;
    m_Path.clear();
    float const pathRange = 1000.0f;
    Vector const shipPosition = GetShipPosition(m_Ship);
    BuildNNPath(system, &shipPosition, &m_Destination, &m_Path, 0x19, &pathRange, 0);
}

// FUN_06f0a3b0 body: the goto part copied, DockTargetId and m_DockRestart copied, m_Docking 0;
// the target id refreshed with a ship, Destination = the dock target's position.
CDockGuide::CDockGuide(CDockGuide const& other)
    : CGotoGuide(other)
    , m_DockTargetID(other.m_DockTargetID)
    , m_DockRestart(other.m_DockRestart)
    , m_Docking(false)
{
    if (m_Ship != nullptr)
        m_TargetID = m_Ship->GetSystem()->FindObjectIDByName(&m_TargetName, m_Ship->m_ControllerID);
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DockTargetID, m_Destination, orientation);
}

// FUN_06f0a3b0.
CContentGuide* CDockGuide::Clone()
{
    return new CDockGuide(*this);
}

// LAB_06f0a5d0.
void CDockGuide::RefreshTarget()
{
    if (m_Ship != nullptr)
        m_TargetID = m_Ship->GetSystem()->FindObjectIDByName(&m_TargetName, m_Ship->m_ControllerID);
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DockTargetID, m_Destination, orientation);
}

// LAB_06f0a620 (RET 8). Messages 0x11 / 0x16 / 0x20 / 0x27 (byte table 06f0a810); the
// others, and those four when their state test fails, go to the goto guide's
// handler unless the docking part has started. Ends with Start() when m_DockRestart is set.
void CDockGuide::HandleEvent(pub::Controller::Message msgID, void const* parms)
{
    using pub::Controller::Message;
    bool forward = false;
    switch (msgID)
    {
    case Message::HEARTBEAT:
        if (m_State == GOTO_DESTINATION)
        {
            m_Docking = true;
            m_Done = false;
            m_PrevState = GOTO_DESTINATION;
            m_State = GOTO_DOCK_GUIDE_DOCKING;
            m_DockRestart = true;
        }
        else if (m_State == GOTO_DOCK_GUIDE_DOCKED)
        {
            m_Done = true;
        }
        else
        {
            forward = true;
        }
        break;
    case Message::Msg0x27:
    {
        if (m_State != GOTO_DOCK_GUIDE_DOCKING)
        {
            forward = true;
            break;
        }
        pub::Controller::DockEventMessage const* const dock =
            static_cast<pub::Controller::DockEventMessage const*>(parms);
        if (dock->shipID != m_Ship->m_SpaceObjID)
            break;
        unsigned int type;
        if (pub::SpaceObj::GetType(m_DockTargetID, type) != 0)
            break;
        unsigned int dockingTarget = 0;
        pub::SpaceObj::GetDockingTarget(m_DockTargetID, dockingTarget);
        bool arrived = false;
        if ((type & OBJ_STATION) != 0 && (dock->baseID & ID_VALUE_MASK) != 0 && dockingTarget == dock->baseID)
            arrived = true;
        else if ((type & OBJ_DOCKING_RING) != 0 && m_DockTargetID == dock->targetID)
            arrived = true;
        if (arrived && m_State != GOTO_DOCK_GUIDE_DOCKED)
        {
            m_PrevState = m_State;
            m_State = GOTO_DOCK_GUIDE_DOCKED;
            m_DockRestart = true;
        }
        break;
    }
    case Message::DOCK_COMPLETE:
    {
        if (m_State != GOTO_DOCK_GUIDE_DOCKING)
        {
            forward = true;
            break;
        }
        pub::Controller::DockCompleteMessage const* const docked =
            static_cast<pub::Controller::DockCompleteMessage const*>(parms);
        if (docked->shipID != m_Ship->m_SpaceObjID)
            break;
        unsigned int type;
        if (pub::SpaceObj::GetType(m_DockTargetID, type) != 0)
            break;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
            break;
        if (m_DockTargetID != docked->dockID)
            break;
        if (m_State != GOTO_DOCK_GUIDE_DOCKED)
        {
            m_PrevState = m_State;
            m_State = GOTO_DOCK_GUIDE_DOCKED;
            m_DockRestart = true;
        }
        break;
    }
    case Message::TRADELANE_ENTER:
    {
        if (m_State != GOTO_DOCK_GUIDE_DOCKING)
        {
            forward = true;
            break;
        }
        pub::Controller::TradelaneMessage const* const lane =
            static_cast<pub::Controller::TradelaneMessage const*>(parms);
        if (lane->shipID == m_Ship->m_SpaceObjID && lane->entranceRingID == m_DockTargetID)
        {
            m_PrevState = GOTO_DOCK_GUIDE_DOCKING;
            m_State = GOTO_DOCK_GUIDE_DOCKED;
            m_DockRestart = true;
        }
        break;
    }
    default:
        forward = true;
        break;
    }

    if (forward && !m_Docking)
        CGotoGuide::HandleEvent(msgID, parms);                          // FUN_06f08c70
    if (m_DockRestart)
        Start();
}

// LAB_06f0a830. Before docking the goto guide's Start runs first (FUN_06f099f0); then, when
// a dock restart is pending and the ship is not in a trade lane, state 12 hands the ship one Dock directive at DockTargetId (FUN_06f276f0 with
// DAT_06fb80e4 = 0), and the pending flag is cleared.
void CDockGuide::Start()
{
    if (!m_Docking)
        CGotoGuide::Start();
    if (!m_DockRestart)
        return;
    if (m_Ship->IsInTradeLane())
        return;
    if (m_State == GOTO_DOCK_GUIDE_DOCKING)
    {
        MissionDirectiveList directives;                               // FUN_06f93790 head
        RefHandle<CObjListDirective> newObject;
        CreateObjListDirective(OBJLIST_DOCK, &newObject.pointer);
        unsigned int const zero = 0;
        static_cast<CObjListDock*>(newObject.pointer)->SetTarget(&m_DockTargetID, &zero);
        KeepAndQueue(this, newObject, &directives);
        m_Ship->SetDirectives(&directives.m_Items, 0);
    }
    m_DockRestart = false;
}
