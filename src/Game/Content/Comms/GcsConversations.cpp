// The GCS conversations: CGcsConversation and the conversation classes QueueConversation builds,
// declared in Gcs.h and GcsInternal.h. The lines they speak are in GcsLines.cpp.
//
// Retail: Content.dll, TU25 (06ed5a70-06eeea30): the conversations 06ee1f40-06ee8a70 (the scan
// and fidget lines among them, 06ee5c20-06ee6c30, are in GcsLines.cpp).

#include "GcsInternal.h"

#include "NPCs/ContentShipBase.h"            // CContentShipBase
#include "Core/ContentInternal.h"     // game time
#include "Core/ContentPlayerState.h"  // FindContentPlayerStateByShip
#include "SpaceSupport/ShipFormations.h" // CollectFormationMembers (FUN_06f66220), FindFormationLeader
#include "Core/Sort.h"         // ContentSort (the VC6 std::sort of FUN_06f66440)
#include "Core/RandomIndex.h"
#include "Guides/Guides.h"            // CContentGuide::GetTargets (slot +0x34)
#include "Guides/GuidesInternal.h"    // CTradeGuide slots +0x4c / +0x50
#include "NPCs/ContentNpcShip.h"             // CContentNpcShip
#include "Universe/SystemInfo.h"      // CSystemInfo, GetSystemInfos
#include "Server/Pub.h"

// =======================================================================================
// Conversations
// =======================================================================================

CGcsConversation::~CGcsConversation()
{
    // FUN_06ee2b70.
    while (!m_Lines.empty())
    {
        if (m_Lines.front() != nullptr)
            delete m_Lines.front();
        m_Lines.erase(m_Lines.begin());
    }
}

void CGcsConversation::Start()
{
    // LAB_06ee1f40.
    if (!m_Lines.empty())
        m_Lines.front()->Play();
}

bool CGcsConversation::OnMessage(pub::Controller::CommCompleteMessage const* done)
{
    // FUN_06ee1f60.
    for (std::vector<CGcsLine*>::iterator it = m_Lines.begin(); it != m_Lines.end(); ++it)
    {
        if (!(*it)->IsDone(done))
            continue;
        if (*it != nullptr)
            delete *it;
        it = m_Lines.erase(it);
        if (it != m_Lines.end() && (*it)->CanPlay())
        {
            (*it)->Play();
            return true;
        }
        m_Finished = true;
        return true;
    }
    return false;
}

bool CGcsConversation::IsFinished()
{
    // LAB_06ed6da0.
    return m_Finished;
}

bool CGcsConversation::AddLine(CGcsLine* line)
{
    // The inline step of the conversation ctors (e.g. 06ee89a5).
    if (line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return true;
    }
    if (line != nullptr)
        delete line;
    return false;
}

// ---------------------------------------------------------------------------------------
// Conversation classes
// ---------------------------------------------------------------------------------------

CGcsLaunchConversation::CGcsLaunchConversation(CGcsLaunchEvent const* event)
    : m_System(event->m_System)
    , m_Speaker(event->m_Speaker)
    , m_Listener(event->m_Listener)
    , m_DockIndex(event->m_DockIndex)
    , m_TerminalType(event->m_TerminalType)
{
    // FUN_06ee8880.
    m_Lines.reserve(2);
    if (!AddLine(new CGcsLineLaunchClearance(m_System, m_Speaker, m_Listener, m_TerminalType)))
    {
        m_System = nullptr;
        return;
    }
    if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
        return;
    if (!AddLine(new CGcsLineAck(m_System, m_Listener, m_Speaker)))
        m_System = nullptr;
}

bool CGcsLaunchConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

CGcsPlayerHailConversation::CGcsPlayerHailConversation(CGcsPlayerObjectEvent const* event)
    : m_System(event->m_System)
    , m_Player(event->m_Player)
    , m_Object(event->m_Object)
{
    // FUN_06ee4cd0.
    m_Lines.reserve(2);

    // The leader is not null-tested.
    CContentShipBase* leader = static_cast<CContentShipBase*>(m_Object);
    if (leader->GetFormationID() != NO_FORMATION_ID)
        leader = FindFormationLeader(leader->GetFormationID());

    // DAT_06fb6214 (-0.6f): below, or unordered, -> no line.
    int leaderRep = leader->GetReputationHandle()->GetReputation();
    int playerRep = m_Player->GetReputation();
    float attitude = 0.0f;
    pub::Reputation::GetAttitude(leaderRep, playerRep, attitude);
    if (!(attitude >= -0.6f))
        return;
    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(leader);
    if (!ship->IsSpacePopShip())
        return;

    // The blow-off paths read the player's ship id directly; the identify path goes through
    // FUN_06f481e0 (GetShipID).
    CGcsLine* line = nullptr;
    if (leader->IsInCombat())
    {
        line = new CGcsLinePlayerHailCombatBlowOff(m_System, leader->GetSpaceObjID(),
                                                   m_Player->GetShipObject()->GetSpaceObjID());
    }
    else
    {
        // The same player again within DAT_06fce370 (15.0) s of its last hail.
        bool blowOff = false;
        if (m_Player == ship->GetLastHailPlayer())
        {
            double const now = GetContentGameTime();
            double const lastHail = ship->GetLastHailTime();
            blowOff = GetContentTimeDistance(&lastHail, &now) < 15.0;
        }
        ship->SetLastHailPlayer(m_Player);
        if (blowOff)
        {
            line = new CGcsLinePlayerHailBlowOff(m_System, leader->GetSpaceObjID(),
                                                 m_Player->GetShipObject()->GetSpaceObjID());
        }
        else
        {
            if (!AddLine(new CGcsLinePlayerHailIdentify(m_System, leader->GetSpaceObjID(),
                                                        m_Player->GetShipID())))
            {
                m_System = nullptr;
                return;
            }

            unsigned int const playerShip = m_Player->GetShipObject()->GetSpaceObjID();
            switch (ship->GetGuideType())
            {
            case GUIDE_TYPE_TRADE:
            {
                // Trade home, then what it trades; failing that (deleted, System kept) where
                // it is going.
                if (!AddLine(new CGcsLineTradeIDHome(m_System, leader->GetSpaceObjID(), playerShip)))
                {
                    m_System = nullptr;
                    return;
                }
                CGcsLine* const status =
                    new CGcsLineTradeStatus(m_System, leader->GetSpaceObjID(), playerShip);
                if (status->CanPlay())
                {
                    m_Lines.insert(m_Lines.end(), 1, status);
                    return;
                }
                delete status;
                line = new CGcsLineGoingTo(m_System, leader->GetSpaceObjID(), playerShip);
                break;
            }
            case GUIDE_TYPE_PATROL_PATH:
                if (!AddLine(new CGcsLinePatrolIDHome(m_System, leader->GetSpaceObjID(), playerShip)) ||
                    !AddLine(new CGcsLineGoingTo(m_System, leader->GetSpaceObjID(), playerShip)))
                {
                    m_System = nullptr;
                    return;
                }
                line = new CGcsLinePatrolStatus(m_System, leader->GetSpaceObjID(), playerShip);
                break;
            case GUIDE_TYPE_WANDER:
                // Wander: home only.
                line = new CGcsLinePatrolIDHome(m_System, leader->GetSpaceObjID(), playerShip);
                break;
            default:
                return;
            }
        }
    }

    if (!AddLine(line))
        m_System = nullptr;
}

bool CGcsPlayerHailConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

// Helpers local to this file.
namespace
{
    // The inline "formation has wingmen" test of the combat cases (e.g. 06ee3078).
    bool HasFormationMembers(CContentShipBase* ship)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, ship->GetFormationID());
        return members.size() > 1;
    }

    // The inline wingman test (e.g. 06ee30d6); m_FormationSlot is +0x14c.
    bool IsFormationWingman(CContentShipBase* ship)
    {
        return ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID;
    }
} // namespace

CGcsCombatConversation::CGcsCombatConversation(CGcsCombatEvent const* event)
    : m_System(event->m_System)
{
    // FUN_06ee2c20 (no room reserved). One member per long case; any type outside 6..0x10
    // adds nothing.
    unsigned int const objectA = event->m_ObjectA;
    unsigned int const objectB = event->m_ObjectB;
    switch (event->GetType())
    {
    case GCS_EVENT_DAMAGED:
        AddDamagedLines(objectA, objectB,
                        static_cast<CGcsCombatDamageEvent const*>(event)->m_Health);
        return;
    case GCS_EVENT_KILLED:
        AddKilledLines(objectA, objectB);
        return;
    case GCS_EVENT_IN_SIGHTS:
        AddInSightsLines(objectA, objectB);
        return;
    case GCS_EVENT_ENGAGE:
        AddEngageLines(objectA, objectB);
        return;
    case GCS_EVENT_COMBAT_OVER:
        AddCombatOverLines(static_cast<CGcsCombatOverEvent const*>(event), objectA);
        return;
    case GCS_EVENT_NO_ENGAGE:
        AddNoEngageLines(static_cast<CGcsCombatNoEngageEvent const*>(event), objectA);
        return;
    case GCS_EVENT_HELP:
        AddHelpLines(objectA, objectB);
        return;
    case GCS_EVENT_DRIFT:
        AddLineOrClear(new CGcsLineCombatDrift(m_System, objectA, 0));
        return;
    case GCS_EVENT_FLEE:
        AddFleeLines(static_cast<CGcsCombatFleeEvent const*>(event), objectA);
        return;
    case GCS_EVENT_FRIENDLY_FIRE:
        // Friendly fire: B speaks to A.
        if (m_System->FindSpaceObj(objectB) == nullptr)
            return;
        AddLineOrClear(new CGcsLineCombatFriendlyFire(m_System, objectB, objectA));
        return;
    case GCS_EVENT_LEADER_CHANGED:
        AddLineOrClear(new CGcsLineCombatTakingLead(m_System, objectA, 0));
        return;
    default:
        return;
    }
}

void CGcsCombatConversation::AddDamagedLines(unsigned int objectA, unsigned int objectB,
                                             float health)
{
    // Both types, 0 when GetType fails (B first).
    unsigned int typeB = 0;
    if (pub::SpaceObj::GetType(objectB, typeB) != 0)
        typeB = 0;
    unsigned int typeA = 0;
    if (pub::SpaceObj::GetType(objectA, typeA) != 0)
        typeA = 0;
    CGcsLine* line = nullptr;
    if ((typeA & OBJ_SHIP_MASK) != 0)
    {
        // A ship hit a ship: the rand pick decides who speaks.
        if ((typeB & OBJ_SHIP_MASK) == 0)
            return;
        if (RandomIndex(2) != 0)
            line = new CGcsLineCombatInflictingDamage(m_System, objectA, 0, health);
        else
            line = new CGcsLineCombatTakingDamage(m_System, objectB, 0, health);
    }
    else
    {
        // The attacker is no ship: type & 0xfdff and a ship victim.
        if ((typeA & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return;
        if ((typeB & OBJ_SHIP_MASK) == 0)
            return;
        line = new CGcsLineCombatTakingDamage(m_System, objectB, 0, health);
    }
    AddLineOrClear(line);
}

void CGcsCombatConversation::AddKilledLines(unsigned int objectA, unsigned int objectB)
{
    // The killer's and the victim's ships.
    CContentSpaceObj* const shipA = m_System->FindShip(objectA);
    CContentSpaceObj* const shipB = m_System->FindShip(objectB);
    bool brag = false;
    if (shipB == nullptr)
    {
        if (shipA == nullptr)
        {
            m_System = nullptr;
            return;
        }
        brag = true;
    }
    else if (shipA != nullptr)
    {
        int const pick = RandomIndex(2);
        if (pick == 1)
        {
            brag = true;
        }
        else if (pick != 0)
        {
            m_System = nullptr;
            return;
        }
    }
    CGcsLine* line = nullptr;
    if (brag)
    {
        line = new CGcsLineCombatBrag(m_System, objectA, 0);
    }
    else if (RandomIndex(2) != 0)
    {
        line = new CGcsLineCombatScream(m_System, objectB, 0);
    }
    else
    {
        // The victim's formation leader (FUN_06f57640) mourns it; the victim leading
        // screams itself.
        CContentShipBase* const leader =
            static_cast<CContentShipBase*>(shipB)->GetFormationLeader();
        if (leader->GetSpaceObjID() == objectB)
            line = new CGcsLineCombatScream(m_System, objectB, 0);
        else
            line = new CGcsLineCombatDeathSympathy(m_System, leader->GetSpaceObjID(), objectB);
    }
    AddLineOrClear(line);
}

void CGcsCombatConversation::AddInSightsLines(unsigned int objectA, unsigned int objectB)
{
    // Who is in whose sights.
    CContentSpaceObj* const objA = m_System->FindSpaceObj(objectA);
    CContentSpaceObj* const objB = m_System->FindSpaceObj(objectB);
    CGcsLine* line = nullptr;
    if (objA == nullptr)
        line = new CGcsLineCombatInSights(m_System, objectB, 0);
    else if (objB == nullptr)
        line = new CGcsLineCombatHasInSights(m_System, objectA, 0);
    else if (RandomIndex(2) != 0)
        line = new CGcsLineCombatHasInSights(m_System, objectA, 0);
    else
        line = new CGcsLineCombatInSights(m_System, objectB, 0);
    AddLineOrClear(line);
}

void CGcsCombatConversation::AddEngageLines(unsigned int objectA, unsigned int objectB)
{
    // A ship engages ObjectB.
    CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
    if (object == nullptr)
    {
        // No such object here (a station): its place name must not be empty.
        if (MakeObjectLocationName(objectA).length == 0)
        {
            m_System = nullptr;
            return;
        }
        AddLineOrClear(new CGcsLineStationEngage(m_System, objectA, 0));
        return;
    }
    CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
    // A lone ship says nothing.
    if (!HasFormationMembers(ship))
        return;
    if (IsFormationWingman(ship))
    {
        // A wingman engages unless its leader's id is a multiple of 5.
        if (ship->GetFormationLeader()->GetSpaceObjID() % 5 == 0)
            return;
        AddLineOrClear(new CGcsLineCombatEngaging(m_System, ship->GetSpaceObjID(), objectB));
        return;
    }
    if (ship->GetSpaceObjID() % 5 != 0)
    {
        AddLineOrClear(new CGcsLineCombatEngaging(m_System, ship->GetSpaceObjID(), objectB));
        return;
    }
    // The leader announces the enemy (or a wingman asks to engage), then the order.
    if (!AddEnemySightedLine(ship))
        return;
    if (!AddLineOrClear(new CGcsLineCombatOrderEngage(m_System, ship->GetSpaceObjID(), 0)))
        return;
    // On the rand pick the wingmen acknowledge.
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddCombatOverLines(CGcsCombatOverEvent const* event,
                                                unsigned int objectA)
{
    // The fight is over.
    CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
    if (object == nullptr)
    {
        // A station: its place name must not be empty.
        if (MakeObjectLocationName(objectA).length == 0)
        {
            m_System = nullptr;
            return;
        }
        AddLineOrClear(new CGcsLineStationAllClear(m_System, objectA, 0));
        return;
    }
    CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
    if (!HasFormationMembers(ship))
    {
        AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->GetSpaceObjID(), 0));
        return;
    }
    if (IsFormationWingman(ship))
    {
        // Unless the leader's id is a multiple of 5, reason 3 rejoins the formation, any
        // other announces all clear.
        if (ship->GetFormationLeader()->GetSpaceObjID() % 5 == 0)
            return;
        int const reason = event->m_Reason;
        if (reason == 3)
            AddLineOrClear(new CGcsLineCombatRejoiningForm(m_System, ship->GetSpaceObjID(), 0));
        else
            AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->GetSpaceObjID(), 0));
        return;
    }
    if (!static_cast<CContentNpcShip*>(object)->IsSpacePopShip() ||
        ship->GetSpaceObjID() % 5 != 0)
    {
        AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->GetSpaceObjID(), 0));
        return;
    }
    if (!AddLineOrClear(new CGcsLineCombatOrderDisengage(m_System, ship->GetSpaceObjID(), 0)))
        return;
    // Guide type 2 resumes trade, 3 and 4 patrol, the rest nothing.
    int const guideType = static_cast<CContentNpcShip*>(object)->GetGuideType();
    if (guideType == GUIDE_TYPE_TRADE)
    {
        if (!AddLineOrClear(new CGcsLineCombatResumeTrade(m_System, ship->GetSpaceObjID(), 0)))
            return;
    }
    else if (guideType > GUIDE_TYPE_TRADE && guideType <= GUIDE_TYPE_WANDER)
    {
        if (!AddLineOrClear(new CGcsLineCombatResumePatrol(m_System, ship->GetSpaceObjID(), 0)))
            return;
    }
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddNoEngageLines(CGcsCombatNoEngageEvent const* event,
                                              unsigned int objectA)
{
    // A ship does not engage.
    CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
    if (object == nullptr)
        return;
    CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
    if (!HasFormationMembers(ship))
        return;
    int const reason = event->m_Reason;
    bool orders = false;
    if (IsFormationWingman(ship))
    {
        if (ship->GetFormationLeader()->GetSpaceObjID() % 5 == 0)
            return;
    }
    else
    {
        orders = ship->GetSpaceObjID() % 5 == 0;
    }
    if (!orders)
    {
        // The enemy, then why not.
        if (!AddLineOrClear(new CGcsLineCombatEnemySighted(m_System, ship->GetSpaceObjID(), 0)))
            return;
        AddLineOrClear(new CGcsLineCombatNoEngaging(m_System, ship->GetSpaceObjID(), 0, reason));
        return;
    }
    if (!AddEnemySightedLine(ship))
        return;
    if (!AddLineOrClear(
            new CGcsLineCombatOrderNoEngage(m_System, ship->GetSpaceObjID(), 0, reason)))
    {
        return;
    }
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

void CGcsCombatConversation::AddHelpLines(unsigned int objectA, unsigned int objectB)
{
    // Two NPC ships, A no wingman.
    CContentSpaceObj* const objA = m_System->FindSpaceObj(objectA);
    if (objA == nullptr || !static_cast<CContentShipBase*>(objA)->IsNpcShip())
        return;
    if (IsFormationWingman(static_cast<CContentShipBase*>(objA)))
        return;
    CContentSpaceObj* const objB = m_System->FindSpaceObj(objectB);
    if (objB == nullptr || !static_cast<CContentShipBase*>(objB)->IsNpcShip())
        return;
    if (RandomIndex(2) != 0)
    {
        // A offers B its help.
        AddLineOrClear(new CGcsLineCombatOfferHelp(m_System, objectA, objectB));
        return;
    }
    // B asks A for help, A comes in.
    if (!AddLineOrClear(new CGcsLineCombatAskForHelp(m_System, objectB, objectA)))
        return;
    AddLineOrClear(new CGcsLineCombatComingIn(m_System, objectA, objectB));
}

void CGcsCombatConversation::AddFleeLines(CGcsCombatFleeEvent const* event,
                                          unsigned int objectA)
{
    // A ship flees (the object is not null-tested).
    CContentShipBase* const ship =
        static_cast<CContentShipBase*>(m_System->FindSpaceObj(objectA));
    int const reason = event->m_Reason;
    // Alone it announces its flight (id through FUN_06ee4cc0).
    if (!HasFormationMembers(ship))
    {
        AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->GetSpaceObjID(), 0, reason));
        return;
    }
    if (IsFormationWingman(ship))
    {
        if (IsSpaceObjIDMultipleOf5(ship->GetFormationLeader()))
            return;
        AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->GetSpaceObjID(), 0, reason));
        return;
    }
    if (!static_cast<CContentNpcShip*>(ship)->IsSpacePopShip() ||
        ship->GetSpaceObjID() % 5 != 0)
    {
        AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->GetSpaceObjID(), 0, reason));
        return;
    }
    // The leader orders the retreat.
    if (!AddLineOrClear(
            new CGcsLineCombatRetreatTowards(m_System, ship->GetSpaceObjID(), 0, reason)))
    {
        return;
    }
    if (RandomIndex(2) == 0)
        return;
    AddFormationAcks(ship);
}

bool CGcsCombatConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

bool CGcsCombatConversation::AddLineOrClear(CGcsLine* line)
{
    if (line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return true;
    }
    if (line != nullptr)
        delete line;
    m_System = nullptr;
    return false;
}

void CGcsCombatConversation::AddFormationAcks(CContentShipBase* ship)
{
    // E.g. 06ee338c: the formation is collected again; members from the second on.
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (std::size_t index = 1; index < members.size(); ++index)
    {
        unsigned int memberID = members[index]->GetSpaceObjID();
        if (FindContentPlayerStateByShip(&memberID) != nullptr)
            continue;
        if (!AddLineOrClear(new CGcsLineAck(m_System, members[index]->GetSpaceObjID(),
                                            ship->GetSpaceObjID())))
        {
            return;
        }
    }
}

bool CGcsCombatConversation::AddEnemySightedLine(CContentShipBase* ship)
{
    // E.g. 06ee3103 (case 9) / 06ee3763 (case 0xb).
    if (RandomIndex(2) == 0)
    {
        return AddLineOrClear(new CGcsLineCombatEnemySighted(m_System, ship->GetSpaceObjID(), 0));
    }
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    CContentShipBase* asker = nullptr;
    for (std::size_t index = 1; index < members.size() && asker == nullptr; ++index)
    {
        unsigned int memberID = members[index]->GetSpaceObjID();
        if (FindContentPlayerStateByShip(&memberID) == nullptr)
            asker = members[index];
    }
    CGcsLine* line = nullptr;
    if (asker != nullptr)
        line = new CGcsLineCombatAskEngage(m_System, asker->GetSpaceObjID(), 0);
    else
        line = new CGcsLineCombatEnemySighted(m_System, ship->GetSpaceObjID(), 0);
    return AddLineOrClear(line);
}

CGcsScanConversation::CGcsScanConversation(CGcsScanEvent const* event)
    : m_System(event->m_System)
    , m_Speaker(event->m_Speaker)
    , m_Listener(event->m_Listener)
{
    // FUN_06ee55f0.
    m_Lines.reserve(2);
    CGcsLine* line = nullptr;
    switch (event->GetType())
    {
    case GCS_EVENT_SCAN_ANNOUNCE:
        line = new CGcsLineScanAnnounce(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_NOTHING_FOUND:
        line = new CGcsLineScanNothingFound(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_CONTRABAND:
        line = new CGcsLineScanOrderDrop(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_JETTISONED:
    {
        // A player's ship gets the happy line only.
        if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
        {
            line = new CGcsLineScanHappy(m_System, m_Speaker, m_Listener);
            break;
        }
        // The scanned NPC complies (speaker and listener swapped); a line that cannot play
        // goes to the tail, which deletes it.
        line = new CGcsLineScanComply(m_System, m_Listener, m_Speaker);
        if (!line->CanPlay())
            break;
        m_Lines.insert(m_Lines.end(), 1, line);
        line = new CGcsLineScanHappy(m_System, m_Speaker, m_Listener);
        break;
    }
    case GCS_EVENT_SCAN_RESPONSE:
        // Only a scanned NPC refuses (speaker and listener swapped); a player one reaches the
        // tail with no line.
        if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
            break;
        line = new CGcsLineScanRefuse(m_System, m_Listener, m_Speaker);
        break;
    case GCS_EVENT_SCAN_HOSTILE:
        line = new CGcsLineScanAngry(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_LOOT_TAKEN:
        // The listener argument is the loot taker.
        line = new CGcsLineScanLootDestroyed(m_System, m_Speaker, event->m_LootTakerID);
        break;
    default:
        // Type 0x17 and anything outside 0x11..0x18.
        break;
    }

    // Retail (06ee5a61) calls CanPlay through the null line for 0x17 and for 0x15 with a player
    // listener (the scan worker never sends either); the port treats a missing line like one
    // that cannot play.
    if (line != nullptr && line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return;
    }
    if (line != nullptr)
        delete line;
    m_System = nullptr;
}

bool CGcsScanConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

// Helpers local to this file.
namespace
{
    // FUN_06f66440 (cdecl; only caller FUN_06ee7b00): FUN_06f66220 without the player walk --
    // every m_SystemInfo's space objects (+0xdc) whose formation (+0x154) matches, sorted by the
    // formation slot +0x14c (signed) with the VC6 std::sort (ContentSort).
    void CollectSystemFormationMembers(std::vector<CContentShipBase*>* out,
                                       unsigned int formationID)
    {
        if (formationID == NO_FORMATION_ID)
            return;

        std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
        for (std::map<unsigned int, CSystemInfo>::iterator systemIt = systems->begin();
             systemIt != systems->end(); ++systemIt)
        {
            std::list<CContentSpaceObj*> const& objects = systemIt->second.GetSpaceObjs();
            for (std::list<CContentSpaceObj*>::const_iterator objIt = objects.begin();
                 objIt != objects.end(); ++objIt)
            {
                CContentShipBase* const member = static_cast<CContentShipBase*>(*objIt);
                if (member->GetFormationID() == formationID)
                    out->insert(out->end(), 1, member);
            }
        }

        ContentSort(out->data(), out->data() + out->size(),
                    [](CContentShipBase* a, CContentShipBase* b)
                    {
                        return (int)a->GetFormationSlot() < (int)b->GetFormationSlot();
                    });
    }
} // namespace

CGcsFidgetConversation::CGcsFidgetConversation(CGcsFidgetEvent const* event)
    : m_System(event->m_System)
    , m_Ship(event->m_Ship)
    , m_Kind(event->m_Kind)
{
    // FUN_06ee7b00.
    m_Lines.reserve(1);

    // The guide is not null-tested; retail calls its type getter (slot +0x28) again for every
    // comparison. Any type but 2, 3, 4 queues nothing.
    int const guideType = GetShipGuide(m_Ship)->GetType();
    unsigned int const shipID = m_Ship->GetSpaceObjID();
    CGcsLine* line = nullptr;
    if (guideType == GUIDE_TYPE_TRADE)
    {
        // Trade.
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
        {
            unsigned int const good = static_cast<CTradeGuide*>(GetShipGuide(m_Ship))->GetTradeGood();
            if (good != 0 && RandomIndex(2) == 0)
                line = new CGcsLineFidgetTradeIHear(m_System, shipID, 0, good);
            else
                line = new CGcsLineFidgetTradeSimple(m_System, shipID, 0);
            break;
        }
        case GCS_FIDGET_FORMATION_STATUS:
        {
            // The members are freed after the line is appended or deleted.
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->GetFormationID());
            if (members.size() > 1)
            {
                AddStatusQuery(members);
                return;
            }
            if (!AddLine(new CGcsLineFidgetTradeSimple(m_System, shipID, 0)))
                m_System = nullptr;
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetTradeRumor(m_System, shipID, 0);
            break;
        default:
            return;
        }
    }
    else if (guideType == GUIDE_TYPE_PATROL_PATH)
    {
        // Patrol.
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
            line = new CGcsLineFidgetPatrolSimple(m_System, shipID, 0);
            break;
        case GCS_FIDGET_FORMATION_STATUS:
        {
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->GetFormationID());
            if (members.size() <= 1)
            {
                if (!AddLine(new CGcsLineFidgetPatrolSimple(m_System, shipID, 0)))
                    m_System = nullptr;
                return;
            }
            if (RandomIndex(2) != 0)
            {
                AddStatusQuery(members);
                return;
            }
            // The second member asks how many waypoints are left, the leader answers it.
            unsigned int const wingmanID = members[1]->GetSpaceObjID();
            if (!AddLine(new CGcsLineFidgetWaypointQuery(m_System, wingmanID, shipID)) ||
                !AddLine(new CGcsLineFidgetPatrolStatus(m_System, shipID, wingmanID)))
            {
                m_System = nullptr;
            }
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetPatrolRumor(m_System, shipID, 0);
            break;
        default:
            return;
        }
    }
    else if (guideType == GUIDE_TYPE_WANDER)
    {
        // Wander.
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
            line = new CGcsLineFidgetPatrolSimple(m_System, shipID, 0);
            break;
        case GCS_FIDGET_FORMATION_STATUS:
        {
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->GetFormationID());
            if (members.size() > 1)
            {
                AddStatusQuery(members);
                return;
            }
            if (!AddLine(new CGcsLineFidgetPatrolSimple(m_System, shipID, 0)))
                m_System = nullptr;
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetPatrolRumor(m_System, shipID, 0);
            break;
        default:
            return;
        }
    }
    else
    {
        return;
    }

    if (!AddLine(line))
        m_System = nullptr;
}

bool CGcsFidgetConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

bool CGcsFidgetConversation::AddStatusQuery(std::vector<CContentShipBase*> const& members)
{
    // E.g. 06ee7c72.
    unsigned int const shipID = m_Ship->GetSpaceObjID();
    if (!AddLine(new CGcsLineFidgetStatusQuery(m_System, shipID, 0)))
    {
        m_System = nullptr;
        return false;
    }
    for (std::vector<CContentShipBase*>::const_iterator it = members.begin() + 1;
         it != members.end(); ++it)
    {
        if (!AddLine(new CGcsLineFidgetStatusReport(m_System, (*it)->GetSpaceObjID(), shipID)))
        {
            m_System = nullptr;
            return false;
        }
    }
    return true;
}

CGcsDockConversation::CGcsDockConversation(CGcsDockGrantedEvent const* event)
    : m_System(event->m_System)
    , m_Speaker(event->m_Speaker)
    , m_Listener(event->m_Listener)
    , m_DockIndex(event->m_DockIndex)
    , m_DockType(event->m_DockType)
    , m_Response(event->m_Response)
    , m_WaitedInQueue(event->m_WaitedInQueue)
{
    // FUN_06ee6e60.
    m_Lines.reserve(2);
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(m_Speaker, targetType);

    if (targetType == OBJ_AIRLOCK_GATE)
        return;

    if (targetType == OBJ_JUMP_GATE || targetType == OBJ_TRADELANE_RING ||
        targetType == OBJ_JUMP_HOLE)
    {
        // Only the leader (slot +0x14c 0, or no group) of a SpacePop formation with wingmen
        // speaks.
        CContentSpaceObj* const object = m_System->FindSpaceObj(m_Listener);
        if (object == nullptr)
            return;
        CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
        if (!ship->IsSpacePopShip())
            return;
        // FUN_06eeb870 inlined: the vector is freed before any line is built.
        if (!HasFormationWingmen(object))
            return;
        if (ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
            return;

        CGcsLine* line = nullptr;
        if (targetType == OBJ_TRADELANE_RING)
        {
            line = new CGcsLineTradeLaneStart(m_System, m_Listener, 0);
        }
        else
        {
            // Response 4 (granted) opens the gate (after the delay line when the ship
            // waited), any other delays it.
            unsigned int targetSystem = 0;
            unsigned int targetObject = 0;
            pub::SpaceObj::GetJumpTarget(m_Speaker, targetSystem, targetObject);
            if (m_Response == DOCK_HOST_RESPONSE_PROCEED)
            {
                if (m_WaitedInQueue)
                {
                    if (!AddLine(new CGcsLineJumpGateOpenAfterDelay(m_System, m_Listener, 0)))
                    {
                        m_System = nullptr;
                        return;
                    }
                }
                line = new CGcsLineJumpGateOpen(m_System, m_Listener, 0, targetSystem);
            }
            else
            {
                line = new CGcsLineJumpGateDelayed(m_System, m_Listener, 0, targetSystem);
            }
        }
        if (!AddLine(line))
            m_System = nullptr;
        return;
    }

    // Any other target (a dock).
    CContentSpaceObj* const object = m_System->FindSpaceObj(m_Listener);
    if (m_WaitedInQueue)
    {
        if (!AddLine(new CGcsLineDockNowCleared(m_System, m_Speaker, m_Listener, m_DockType)))
            m_System = nullptr;
        return;
    }

    if (object != nullptr && static_cast<CContentNpcShip*>(object)->IsSpacePopShip())
    {
        // A SpacePop ship asks; a formation leader with wingmen first thanks its escort.
        CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
        bool const wingmen = HasFormationWingmen(object);
        if (wingmen &&(ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID))
        {
            if (!AddLine(new CGcsLineThisOurStop(m_System, m_Listener, 0)))
            {
                m_System = nullptr;
                return;
            }
        }
        if (!AddLine(new CGcsLineDockRequest(m_System, m_Listener, m_Speaker, m_DockType)))
        {
            m_System = nullptr;
            return;
        }
    }

    // The dock's answer; 1 and anything above 4 answer nothing.
    CGcsLine* answer = nullptr;
    switch (m_Response)
    {
    case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        answer = new CGcsLineDockHostile(m_System, m_Speaker, m_Listener);
        break;
    case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        answer = new CGcsLineDockDenied(m_System, m_Speaker, m_Listener, m_DockType);
        break;
    case DOCK_HOST_RESPONSE_BUSY:
        answer = new CGcsLineDockStandby(m_System, m_Speaker, m_Listener);
        break;
    case DOCK_HOST_RESPONSE_PROCEED:
        answer = new CGcsLineDockGranted(m_System, m_Speaker, m_Listener, m_DockType, m_DockIndex);
        break;
    default:
        return;
    }
    if (!AddLine(answer))
        m_System = nullptr;
}

CGcsDockHailConversation::CGcsDockHailConversation(CGcsObjectEvent const* event)
    : m_System(event->m_System)
    , m_Speaker(event->m_Speaker)
    , m_Listener(event->m_Listener)
{
    // FUN_06ee2000.
    m_Lines.reserve(4);

    // A station without a reputation handle (+8) gets no line; the object is not null-tested.
    int shipRep = 0;
    pub::SpaceObj::GetRep(m_Listener, shipRep);
    CContentSpaceObj* const station = m_System->FindShipOrSolar(m_Speaker);
    if (station->GetReputationHandle() == nullptr)
        return;
    int stationRep = station->GetReputationHandle()->GetReputation();       // FUN_06f33f80
    float attitude = 0.0f;
    pub::Reputation::GetAttitude(stationRep, shipRep, attitude);

    if (!AddLine(new CGcsLineDockHail(m_System, m_Speaker, m_Listener, attitude)))
    {
        m_System = nullptr;
        return;
    }

    // Only a SpacePop ship answers (the object is not null-tested).
    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(m_System->FindSpaceObj(m_Listener));
    if (!ship->IsSpacePopShip())
        return;

    // DAT_06fb6214 (-0.6f): at or below, or unordered, -> the angry answer.
    if (!(attitude > -0.6f))
    {
        if (!AddLine(new CGcsLineHaileeAngry(m_System, m_Listener, m_Speaker)))
            m_System = nullptr;
        return;
    }

    if (!AddLine(new CGcsLineHaileeDataSubmit(m_System, m_Listener, m_Speaker)))
    {
        m_System = nullptr;
        return;
    }
    if (!AddLine(new CGcsLineDockHailReceived(m_System, m_Speaker, m_Listener)))
    {
        m_System = nullptr;
        return;
    }

    switch (ship->GetGuideType())
    {
    case GUIDE_TYPE_TRADE:
    {
        // Trade: home, then what it trades (failing that, where it is going).
        if (!AddLine(new CGcsLineTradeIDHome(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
            return;
        }
        CGcsLine* const status = new CGcsLineTradeStatus(m_System, m_Listener, m_Speaker);
        if (status->CanPlay())
        {
            m_Lines.insert(m_Lines.end(), 1, status);
            return;
        }
        delete status;
        if (!AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)))
            m_System = nullptr;
        return;
    }
    case GUIDE_TYPE_PATROL_PATH:
        // Patrol: home, where it is going, its progress.
        if (!AddLine(new CGcsLinePatrolIDHome(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLinePatrolStatus(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
        }
        return;
    case GUIDE_TYPE_WANDER:
        // Wander: home, where it is going.
        if (!AddLine(new CGcsLinePatrolIDHome(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
        }
        return;
    default:
        return;
    }
}

bool CGcsDockHailConversation::IsValid()
{
    // FUN_06ee6e20.
    return m_System != nullptr && m_System->FindShip(m_Listener) != nullptr &&
           m_System->FindShipOrSolar(m_Speaker) != nullptr;
}

bool CGcsDockConversation::IsValid()
{
    // FUN_06ee6e20.
    return m_System != nullptr && m_System->FindShip(m_Listener) != nullptr &&
           m_System->FindShipOrSolar(m_Speaker) != nullptr;
}
