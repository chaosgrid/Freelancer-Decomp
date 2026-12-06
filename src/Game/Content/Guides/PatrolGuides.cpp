// The "patrol_path" guide (type 3), its route along the encounter's zone path and its cargo
// scanner (GuidesInternal.h).
//
// Retail: Content.dll, TU37 (06f0aa10-06f0dd07).

#include "GuidesInternal.h"
#include "NPCs/ContentShipBase.h"         // CContentShipBase
#include "Core/ContentInternal.h"     // ObjectType
#include "Core/ContentPlayerState.h"   // FindContentPlayerState(ByShip)
#include "Core/IDLists.h"              // Contains, AppendUnique
#include "Core/RandomIndex.h"
#include "SpaceSupport/DockQueues.h"           // GetShipDockingTarget, CollectFormationMembers
#include "NPCs/FactionProps.h"         // GetFactionProps
#include "Comms/Gcs.h"                  // CGcsScanEvent, g_GcsConversations
#include "Missions/MissionObjList.h"       // CreateObjListDirective and the directive setters
#include "Missions/MissionScript.h"        // g_MissionScanClamp
#include "NPCs/ContentNpcShip.h"              // CContentNpcShip
#include "Encounters/PatrolPath.h"          // PatrolPath
#include "SpaceSupport/SpacePaths.h"           // IsSameShipOrFormation, ...
#include "SpaceSupport/SpaceSupport.h"         // RegisterGuidedShip, UnregisterGuidedShip
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"       // pub::SpaceObj::EQInfo, ActivateEquipment
#include "Server/GameObjectEvents.h"   // the records of controller messages 0x18, 0x39

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
    // The space object of Id in Ship's system (FUN_06eea860 + FUN_06f73930) as the ship base
    // retail reads it as (+0x11d, +0x154, FUN_06f57710).
    CContentShipBase* FindSystemShip(CContentShipBase* ship, unsigned int id)
    {
        return static_cast<CContentShipBase*>(ship->GetSystem()->FindShip(id));
    }

    // Every member's id not yet in Ids appended (FUN_06eb5770); retail then looks the id up
    // again and builds a {iterator, inserted} pair it never reads (FUN_06fa6e80).
    void AddMemberIDs(std::vector<unsigned int>* ids, std::vector<CContentShipBase*> const& members)
    {
        for (std::vector<CContentShipBase*>::const_iterator member = members.begin();
             member != members.end(); ++member)
        {
            unsigned int const memberID = (*member)->GetSpaceObjID();
            AppendUnique(ids, memberID);
        }
    }

    // The scan request of state 6 (06f0cfbe): EQInfo type 1 on the stack (+0x00 = 1, byte
    // +0x04 = 1, +0x0c = the scanned ship; retail leaves +0x08 unset, the port 0) whose +0x10
    // is a local EquipDescVector the server fills with the scanned cargo. The vector's buffer
    // is freed at the end of the state (06f0d376).
    struct CargoScanRequest
    {
        pub::SpaceObj::EQInfo info = {};
        EquipDescVector* result = nullptr;

        explicit CargoScanRequest(unsigned int targetID)
        {
            info.type = pub::SpaceObj::EQINFO_TYPE_SCAN_CARGO;
            info.equipID = 1;
            info.targetObjID = targetID;
            result = new (info.cargoOut) EquipDescVector();
        }
        CargoScanRequest(CargoScanRequest const&) = delete;
        CargoScanRequest& operator=(CargoScanRequest const&) = delete;
        ~CargoScanRequest()
        {
            result->~EquipDescVector();
        }
    };
} // namespace

// ---------------------------------------------------------------------------------------
// Patrol route (06fb854c)
// ---------------------------------------------------------------------------------------

// LAB_06f0bbb0.
CGuideRoute* CPatrolRoute::Clone()
{
    return new CPatrolRoute(*this);
}

// 06ee9660.
int CPatrolRoute::GetType()
{
    return GUIDE_ROUTE_PATROL;
}

// LAB_06f0bc00.
int CPatrolRoute::GetStatus()
{
    switch (m_State)
    {
    case PATROL_ROUTE_START:
    case PATROL_ROUTE_GOTO:
        return GUIDE_ROUTE_BUSY;
    case PATROL_ROUTE_DONE:
        return GUIDE_ROUTE_FINISHED;
    default:
        return GUIDE_ROUTE_INACTIVE;
    }
}

// LAB_06f0bfe0 (RET 4). GotoVec range 500 (DAT_06fb8120). State 2 counts a point as reached
// when the active GotoVec's destination is within 1 (DAT_06fb5810) of it on every axis
// (squared per axis; NaN is not reached).
int CPatrolRoute::Update(std::list<CObjListDirective*>* out)
{
    if (m_State == PATROL_ROUTE_START)
    {
        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.pointer);                 // FUN_06f24870
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.pointer);
        objListGotoVec->SetDestination(&m_Path->m_Points[m_NextPoint], 500.0f, -1.0f, 0, false, false);
        objListGotoVec->m_Op.m_FlyThrough = 1;                                          // [dir+0x164]
        objListGotoVec->m_Op.m_Priority = 1;
        out->push_back(directive.pointer);                              // FUN_06f1e390
        directive->AddRef();
        m_State = PATROL_ROUTE_GOTO;
    }
    else if (m_State == PATROL_ROUTE_GOTO)
    {
        CObjListDirective** active = m_Ship->GetActiveDirectiveSlot();   // slot 3
        if ((*active)->GetType() == OBJLIST_GOTO_VEC)
        {
            Vector const destination =
                static_cast<CObjListGotoVec*>(*m_Ship->GetActiveDirectiveSlot())->m_Op.m_Destination;
            Vector const& point = m_Path->m_Points[m_NextPoint];
            double const dx = (double)destination.x - point.x;
            double const dy = (double)destination.y - point.y;
            double const dz = (double)destination.z - point.z;
            bool const reached = dx * dx <= 1.0 && dy * dy <= 1.0 && dz * dz <= 1.0;
            if (reached)
            {
                if (m_NextPoint == m_EndPoint)
                    m_State = PATROL_ROUTE_DONE;
                else
                    AdvancePoint();                                     // FUN_06f0bf10
            }
        }
        if (m_State != PATROL_ROUTE_DONE)
        {
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.pointer);
            CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.pointer);
            objListGotoVec->SetDestination(&m_Path->m_Points[m_NextPoint], 500.0f, -1.0f, 0, false, false);
            objListGotoVec->m_Op.m_FlyThrough = 1;
            objListGotoVec->m_Op.m_Priority = 1;
            out->push_back(directive.pointer);
            directive->AddRef();
        }
    }
    else if (m_State == PATROL_ROUTE_FLEE)
    {
        m_State = PATROL_ROUTE_GOTO;
        Update(out);
    }
    return GetStatus();
}

// LAB_06f0bc40 (RET 0x10). *OutFloat = 500 first (also when refusing).
// State 1..3: State 3, type 3 (a point) towards Points[m_NextPoint]: the point itself when
// within 10000 of the ship (g_GuideLaneEntryRangeSquared; NaN counts as within), else 10000
// from the ship in its direction (each product rounded to float as retail stores it).
// Retail then builds a GotoVec to that position and releases it unused (06f0bdf3); the port
// does the same.
bool CPatrolRoute::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                          Vector& outPosition, unsigned int& outParam,
                                          float& outFloat)
{
    (void)outParam;
    outFloat = 500.0f;                                                  // DAT_06fb8120
    if (m_State != PATROL_ROUTE_START && m_State != PATROL_ROUTE_GOTO && m_State != PATROL_ROUTE_FLEE)
        return false;

    m_State = PATROL_ROUTE_FLEE;
    outType = pub::AI::CContentCallback::FLEE_DEST_POINT;
    Vector const point = m_Path->m_Points[m_NextPoint];
    Vector const shipPosition = GetShipPosition(m_Ship);
    Vector delta;                                                       // FUN_06eb7810
    delta.x = (float)((double)point.x - shipPosition.x);
    delta.y = (float)((double)point.y - shipPosition.y);
    delta.z = (float)((double)point.z - shipPosition.z);
    double const lengthSquared =
        ((double)delta.y * delta.y + (double)delta.z * delta.z) +
        (double)delta.x * delta.x;
    if (!(lengthSquared > g_GuideLaneEntryRangeSquared))
    {
        outPosition = point;
    }
    else
    {
        double const inverse = 1.0 / std::sqrt(lengthSquared);         // DAT_06fb5810
        float const nx = (float)(delta.x * inverse);
        float const ny = (float)(delta.y * inverse);
        float const nz = (float)(delta.z * inverse);
        float const sz = (float)((double)nz * 10000.0);   // DAT_06fb8100
        float const sy = (float)((double)ny * 10000.0);
        float const sx = (float)(10000.0 * nx);
        Vector const from = GetShipPosition(m_Ship);
        outPosition.x = (float)((double)sx + from.x);
        outPosition.y = (float)((double)sy + from.y);
        outPosition.z = (float)((double)sz + from.z);
    }

    RefHandle<CObjListDirective> unused;
    CreateObjListDirective(OBJLIST_GOTO_VEC, &unused.pointer);
    static_cast<CObjListGotoVec*>(unused.pointer)
        ->SetDestination(&outPosition, 500.0f, -1.0f, 0, false, false);
    return true;
}

// 06ebf6f0: nothing.
void CPatrolRoute::Slot1c(unsigned int unused)
{
    (void)unused;
}

// FUN_06f0bf10. Count = the path's point count (0 without a buffer).
void CPatrolRoute::AdvancePoint()
{
    if (m_NextPoint == m_EndPoint)
        return;
    int const count = (int)m_Path->m_Points.size();
    if (m_Direction == -1 && m_NextPoint == 0)
    {
        if (m_Path->m_Loop)
        {
            m_NextPoint = count - 2;
            return;
        }
        m_Direction = 1;
        m_NextPoint = 1;
        return;
    }
    if (m_Direction == 1 && m_NextPoint == count - 1)
    {
        if (m_Path->m_Loop)
        {
            m_NextPoint = 1;
            return;
        }
        m_NextPoint = m_NextPoint - 1;
        m_Direction = -1;
        return;
    }
    m_NextPoint = m_Direction + m_NextPoint;
}

// FUN_06f0be60. Going up (Direction > 0): End - Next, or across the end
// (Next beyond End) End - Next + Count + 1; going down the same with Next - End.
int CPatrolRoute::GetPointsToGo() const
{
    if (m_State != PATROL_ROUTE_GOTO && m_State != PATROL_ROUTE_START)
        return 0;
    int const count = (int)m_Path->m_Points.size();
    if (m_Direction > 0)
    {
        if (m_NextPoint <= m_EndPoint)
            return m_EndPoint - m_NextPoint;
        return (m_EndPoint - m_NextPoint) + count + 1;
    }
    if (m_NextPoint >= m_EndPoint)
        return m_NextPoint - m_EndPoint;
    return (m_NextPoint - m_EndPoint) + count + 1;
}

// ---------------------------------------------------------------------------------------
// Cargo scanner (06fb8520)
// ---------------------------------------------------------------------------------------

// 06f0ab23 (inlined in FUN_06f0aa40): route base (06fb839c), Ship, the directive list
// empty, +0x14 0, +0x18 / +0x1c -1, +0x20..+0x2c 0, both vectors empty, +0x50 / +0x54 0,
// +0x5c -1.0f, +0x60 / +0x61 1, vtable 06fb8520; then FUN_06f0c3f0(Ship) called directly.
// +0x58 is not written (SetShip sets it before any reader when scanning is possible); the
// port starts it at 0.
CCargoScanRoute::CCargoScanRoute(CContentNpcShip* inShip)
{
    m_Ship = inShip;
    CCargoScanRoute::SetShip(inShip);
}

// FUN_06f0c2c0: Ship; the directives copied and each AddRef'ed; +0x14..+0x2c; the two
// vectors are NOT copied (empty); +0x50..+0x58; +0x60 / +0x61. +0x5c is not written (retail
// heap garbage; the port starts it at -1.0f, "off").
CCargoScanRoute::CCargoScanRoute(CCargoScanRoute const& other)
    : CGuideRoute(other)
    , m_Directives(other.m_Directives)
    , m_State(other.m_State)
    , m_ScanRange(other.m_ScanRange)
    , m_CargoCount(other.m_CargoCount)
    , m_TargetID(other.m_TargetID)
    , m_CommSpeakerID(other.m_CommSpeakerID)
    , m_CargoGoodID(other.m_CargoGoodID)
    , m_Cargo(other.m_Cargo)
    , m_AnswerTimer(other.m_AnswerTimer)
    , Field_0x54(other.Field_0x54)
    , m_ScanChance(other.m_ScanChance)
    , m_ScanEnabled(other.m_ScanEnabled)
    , m_ScanAnnounce(other.m_ScanAnnounce)
{
}

// FUN_06f0c560 (sdd FUN_06f0acd0): the scanned ship's +0x11d cleared
// (when it is still known), then m_LootIDs, m_ScannedIDs and the directives (each Released) freed
// by the members' destructors in that order.
CCargoScanRoute::~CCargoScanRoute()
{
    if (m_TargetID == 0)
        return;

    CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
    if (target != nullptr)
        target->ClearScanTarget();
    m_TargetID = 0;
}

// FUN_06f0c500.
CGuideRoute* CCargoScanRoute::Clone()
{
    return new CCargoScanRoute(*this);
}

// 06f5e540.
int CCargoScanRoute::GetType()
{
    return GUIDE_ROUTE_CARGO_SCAN;
}

// LAB_06f0abe0. Anything but off / idle is busy (1).
int CCargoScanRoute::GetStatus()
{
    if (m_State == SCAN_OFF)
        return GUIDE_ROUTE_INACTIVE;
    if (m_State == SCAN_IDLE)
        return GUIDE_ROUTE_IDLE;
    return GUIDE_ROUTE_BUSY;
}

// LAB_06f0ac00.
void CCargoScanRoute::SetScanEnabled(bool enabled)
{
    m_ScanEnabled = enabled;
}

// FUN_06f0ac10.
void CCargoScanRoute::Reset()
{
    if (m_TargetID != 0)
    {
        CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
        if (target != nullptr)
            target->ClearScanTarget();
        m_TargetID = 0;
    }
    m_LootIDs.clear();
    m_Directives.Clear();                                                 // Release + erase each
    m_LootTimer = -1.0f;
    if (m_State != SCAN_OFF)
        m_State = SCAN_IDLE;
}

// FUN_06f0c3f0. A null ship resets first and switches the scanner off.
// Scanning needs a faction (the ship's reputation affiliation) with scan_for_cargo goods and a
// working scanner whose cargo scan range (pub::SpaceObj::GetScannerRange, second value) is
// above 500; the range is then clamped to 500, scan_announce taken from the faction and the
// scan chance from the pilot's job (m_JobParams +0x130 at personality +0x3d0) unless that is
// SCAN_CHANCE_DEFAULT, else from the faction. A scanner that
// cannot scan is reset (when on) and switched off.
void CCargoScanRoute::SetShip(CContentNpcShip* inShip)
{
    if (inShip == nullptr)
        Reset();                                                        // slot 8
    m_Ship = inShip;
    if (inShip == nullptr)
    {
        m_State = SCAN_OFF;
        return;
    }

    unsigned int affiliation = inShip->GetReputationHandle()->GetAffiliation();   // FUN_06eb6bb0
    CFactionProps* props = GetFactionProps(&affiliation);              // FUN_06f50650
    if (props->GetScanForCargo().empty())
    {
        if (m_State != SCAN_OFF)
            Reset();
        m_State = SCAN_OFF;
        return;
    }

    int radarRange;
    if (pub::SpaceObj::GetScannerRange(m_Ship->GetSpaceObjID(), radarRange, m_ScanRange) != 0 ||
        m_ScanRange <= 500)
    {
        if (m_State != SCAN_OFF)
            Reset();
        m_State = SCAN_OFF;
        return;
    }
    m_ScanRange = 500;
    m_ScanAnnounce = props->GetScanAnnounce();                               // +0x70
    pub::AI::Personality* personality = inShip->GetPersonality();      // slot 5
    if (personality->m_JobParams.scanChance != pub::AI::Personality::SCAN_CHANCE_DEFAULT)
        m_ScanChance = personality->m_JobParams.scanChance;
    else
        m_ScanChance = props->GetScanChance();                                 // +0x6c
    if (m_State == SCAN_OFF)
        m_State = SCAN_IDLE;
}

// FUN_06f0ca10 (RET 8).
void CCargoScanRoute::AddTractorBeamDirective(unsigned int inTargetID,
                                              std::list<CObjListDirective*>* list)
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_TRACTOR_BEAM, &directive.pointer);
    CObjListTractorBeam* tractor = static_cast<CObjListTractorBeam*>(directive.pointer);
    tractor->SetTarget(inTargetID, false);                             // FUN_06f28df0
    tractor->SetOpPriority(0);
    list->push_back(directive.pointer);
    directive->AddRef();
}

// FUN_06f0cad0 (RET 8). -1.0f is DAT_06fb80fc; the holder is released after
// submit_forced_target.
void CCargoScanRoute::AddGotoShipDirective(unsigned int inTargetID,
                                           std::list<CObjListDirective*>* list)
{
    RefHandle<CObjListDirective> directive;
    CreateObjListDirective(OBJLIST_GOTO_SHIP, &directive.pointer);
    CObjListGotoShip* objListGotoShip = static_cast<CObjListGotoShip*>(directive.pointer);
    objListGotoShip->SetTarget(&inTargetID, 50.0f, -1.0f);                         // FUN_06f26150
    objListGotoShip->SetOpPriority(0);
    list->push_back(directive.pointer);
    directive->AddRef();
    pub::AI::SubmitForcedTarget(m_Ship->GetSpaceObjID(), inTargetID);
}

// LAB_06f0dbd0 (RET 4).
int CCargoScanRoute::Update(std::list<CObjListDirective*>* out)
{
    for (std::list<CObjListDirective*>::iterator it = out->begin(); it != out->end(); ++it)
        (*it)->Release();
    out->clear();                                                       // FUN_06ecfec0
    if (out != &m_Directives.m_Items)
        *out = m_Directives.m_Items;                                        // FUN_06fa8370 / 06ed0230
    for (std::list<CObjListDirective*>::iterator it = out->begin(); it != out->end(); ++it)
        (*it)->AddRef();
    for (std::list<CObjListDirective*>::iterator it = m_Directives.m_Items.begin();
         it != m_Directives.m_Items.end(); ++it)
        (*it)->Release();
    m_Directives.m_Items.clear();                                           // FUN_06ecfe80 per node
    return GetStatus();
}

// FUN_06f0c6b0. Off while the mission clamps scans (DAT_06fd1c79). The
// candidates are the ships within 2500 of the scanner (pub::System::ScanObjects, 16 at most,
// type mask 0x7f0000) in scan order: one already in m_ScannedIDs, the scanner itself or an
// unknown one is skipped. A candidate's formation (FUN_06f66220; the ship alone outside one)
// is judged by its first member: skipped when that one is being scanned (+0x11d) or in a
// trade lane (FUN_06f57710); else every member goes into m_ScannedIDs. The first member is taken when its
// reputation is known, the scanner's attitude towards it lies in [-0.6, Max] (Max 0.2 for a
// player when the scanner's faction is unlawful, 1.0 for another player, 0.6 for an NPC) and
// rand() / 32768 is below ScanChance: it is marked (+0x11d = 1) and becomes TargetId.
// Returns TargetId != 0 (a target kept from before counts).
bool CCargoScanRoute::FindScanTarget()
{
    if (g_MissionScanClamp != 0)
        return false;

    CSystemInfo* system = m_Ship->GetSystem();
    unsigned int const systemID = system->GetSystemID();                     // +0x48
    unsigned int count = 0;
    unsigned int objects[16];
    Vector const position = GetShipPosition(m_Ship);
    pub::System::ScanObjects(systemID, objects, 0x10, position, 2500.0f, OBJ_SHIP_MASK, count);

    for (unsigned int index = 0; index < count; ++index)
    {
        unsigned int const objectID = objects[index];
        if (Contains(m_ScannedIDs, objectID))
            continue;
        if (m_Ship->GetSpaceObjID() == objectID)
            continue;

        std::vector<CContentShipBase*> members;
        CContentShipBase* object = static_cast<CContentShipBase*>(system->FindShip(objectID));
        if (object == nullptr)
            continue;
        CollectFormationMembers(&members, object->GetFormationID());         // FUN_06f66220
        if (members.empty())
            members.push_back(object);                                  // FUN_06f937c0
        CContentShipBase* first = members[0];
        if (first->IsScanTarget())
            continue;
        if (first->IsInTradeLane())
            continue;
        unsigned int firstID = first->GetSpaceObjID();
        AddMemberIDs(&m_ScannedIDs, members);

        int reputation;
        if (pub::SpaceObj::GetRep(firstID, reputation) != 0)
            continue;
        int const ownReputation = m_Ship->GetReputationHandle()->GetReputation(); // FUN_06f33f80
        // GetAttitude's result is not checked (retail reads the unset local on a failure).
        float attitude = 0.0f;
        pub::Reputation::GetAttitude(ownReputation, reputation, attitude);
        float const minAttitude = g_PatrolScanMinAttitude;                // DAT_06fd0640
        float maxAttitude = g_PatrolScanMaxAttitude;                      // DAT_06fd063c
        if (FindContentPlayerStateByShip(&firstID) != nullptr)          // FUN_06f49bc0
        {
            unsigned int affiliation = m_Ship->GetReputationHandle()->GetAffiliation();
            CFactionProps* props = GetFactionProps(&affiliation);
            maxAttitude = props->GetLegality() == FACTION_LEGALITY_UNLAWFUL ? 0.2f : 1.0f;   // DAT_06fb80f0 / 80f8
        }
        // NaN fails both tests.
        if (!(attitude >= minAttitude))
            continue;
        if (!(attitude <= maxAttitude))
            continue;
        // DAT_06fb4448 = 1/32768.
        double const roll = (double)std::rand() * (1.0 / 32768.0);
        if (!(roll < m_ScanChance))
            continue;

        first->MarkScanTarget();
        m_TargetID = first->GetSpaceObjID();
        break;
    }
    return m_TargetID != 0;
}

void CCargoScanRoute::QueueScanEvent(int type, unsigned int lootTakerID, unsigned int goodID,
                                     unsigned int response)
{
    CGcsScanEvent event;
    event.m_System = m_Ship->GetSystem();                                   // FUN_06eea860
    event.m_Type = type;
    event.m_Speaker = m_Ship->GetSpaceObjID();
    event.m_Listener = m_TargetID;
    event.m_LootTakerID = lootTakerID;
    event.m_CargoGoodID = goodID;
    event.m_ScanResponse = response;
    m_CommSpeakerID = m_Ship->GetSpaceObjID();
    g_GcsConversations.QueueConversation(&event);                        // FUN_06ee8d70
}

// LAB_06f0cbc0 (RET 8). Messages:
//   0x0b (CommCompleteMessage, a line was spoken): state 5 -> 4, state 7 -> 8 (after
//        pub::AI::get_scan_response, result unused) when it is this scan's line.
//   0x18 (LootAcquiredMessage) in states 0xb / 0xc for known loot: taken by the scanner itself in
//        state 0xb -> 0xc once the hold is full (occupied / hold, integer DIV, above 0.7);
//        taken by a ship outside the scanner's formation -> event 0x18 and hostility.
//   0x20 (timer): HandleTimer.
//   0x23 (CargoJettisonedMessage): the scanned player's answer: jettisoned the demanded cargo
//        -> state 0xa, then the timer step once with null parms.
//   0x2b (LootSpawnedMessage) in states 0xb / 0xc: the scanned ship's jettisoned cargo is
//        recorded; the loot timer (3.1 s DAT_06fb8128) starts.
//   0x39 (ObjectDestroyedMessage): loot gone: the target itself -> Reset; a recorded loot
//        is dropped (none left -> Reset), then a taker outside the formation -> event 0x18
//        (reason 0..2) and hostility.
//   0x3a (SystemExitMessage): the player's ship is the target -> Reset.
//   0x1001 (CombatStateMessage, type 0): the scanner's combat state in states 2..7 -> Reset.
int CCargoScanRoute::HandleEvent(pub::Controller::Message msgID, void const* parms)
{
    using pub::Controller::Message;
    switch (msgID)
    {
    case Message::COMM_COMPLETE:
    {
        // 06f0cc0e.
        pub::Controller::CommCompleteMessage const* const done =
            static_cast<pub::Controller::CommCompleteMessage const*>(parms);
        if (m_State == SCAN_WAIT_STAND_BY)
        {
            if (done->speakerID == m_CommSpeakerID && done->listenerID == m_TargetID)
                m_State = SCAN_CLOSING_IN_AGAIN;
        }
        else if (m_State == SCAN_WAIT_DEMAND)
        {
            if (done->speakerID == m_CommSpeakerID && done->listenerID == m_TargetID)
            {
                pub::AI::GetScanResponse(m_Ship->GetSpaceObjID(), m_TargetID, m_CargoGoodID);
                m_State = SCAN_WAIT_ANSWER;
            }
        }
        break;
    }

    case Message::LOOT_ACQUIRED:
    {
        // 06f0d6c6, 06f0db02.
        if (m_State != SCAN_TRACTORING && m_State != SCAN_COLLECTING)
            break;
        LootAcquiredMessage const* const acquired = static_cast<LootAcquiredMessage const*>(parms);
        if (!Contains(m_LootIDs, acquired->lootID))
            break;
        if (acquired->shipID == m_Ship->GetSpaceObjID())
        {
            if (m_State != SCAN_TRACTORING)
                break;
            unsigned int const occupied = m_Ship->GetCargoSpaceOccupied();    // FUN_06f57170
            unsigned int const hold = m_Ship->GetCargoHoldSize();             // FUN_06f57150
            // Retail divides as integers, so only a full hold passes 0.7f (DAT_06fb8134).
            unsigned int const ratio = occupied / hold;
            if ((double)ratio > 0.7f)
                m_State = SCAN_COLLECTING;
            break;
        }
        if (IsSameShipOrFormation(m_Ship, acquired->shipID))              // FUN_06f68270
            break;
        QueueScanEvent(GCS_EVENT_SCAN_LOOT_TAKEN, acquired->shipID, 0, 1);
        SetFormationAttitudes(m_Ship->GetSystem(), m_Ship->GetSpaceObjID(), acquired->shipID, true,
                              true, -1.0f);                             // FUN_06f67d80
        break;
    }

    case Message::HEARTBEAT:
        HandleTimer(static_cast<float const*>(parms));
        break;

    case Message::CARGO_JETTISONED:
    {
        // 06f0d62c.
        if (m_State == SCAN_IDLE || m_State == SCAN_OFF)
            break;
        CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
        if (target == nullptr || target->IsInTradeLane())
        {
            Reset();
            break;
        }
        if (m_TargetID == 0)
            break;
        pub::Controller::CargoJettisonedMessage const* const jettisoned =
            static_cast<pub::Controller::CargoJettisonedMessage const*>(parms);
        if (jettisoned->shipID != m_TargetID)
            break;
        if (FindContentPlayerStateByShip(&m_TargetID) == nullptr)
            break;
        if (m_CargoGoodID != jettisoned->goodID)
            break;
        if (jettisoned->count != (unsigned int)m_CargoCount)
            break;
        m_State = SCAN_JETTISONED;
        HandleEvent(Message::HEARTBEAT, nullptr);                      // slot 3
        break;
    }

    case Message::LOOT_SPAWNED:
    {
        // 06f0d7b9.
        if (m_State != SCAN_TRACTORING && m_State != SCAN_COLLECTING)
            break;
        pub::Controller::LootSpawnedMessage const* const spawned =
            static_cast<pub::Controller::LootSpawnedMessage const*>(parms);
        if (spawned->sourceObjID != m_TargetID)
            break;
        if (spawned->goodID != m_CargoGoodID)
            break;
        AppendUnique(&m_LootIDs, spawned->lootID);                        // FUN_06f937c0
        if (m_State != SCAN_TRACTORING)
            break;
        // Here the occupied space is rounded to float first and divided in floating point,
        // unlike LOOT_ACQUIRED.
        float const occupied = (float)m_Ship->GetCargoSpaceOccupied();
        double const fill = (double)occupied / (double)m_Ship->GetCargoHoldSize();
        if (fill > 0.7f)
        {
            m_State = SCAN_COLLECTING;
            if (m_LootTimer < 0.0f)
                m_LootTimer = 3.1f;                                       // DAT_06fb8128
            break;
        }
        if (m_LootIDs.size() != 1)
            break;
        if (m_LootTimer < 0.0f)
            m_LootTimer = 3.1f;
        break;
    }

    case Message::OBJECT_DESTROYED:
    {
        // 06f0d987.
        if (m_State == SCAN_IDLE || m_State == SCAN_OFF)
            break;
        ObjectDestroyedMessage const* const destroyed =
            static_cast<ObjectDestroyedMessage const*>(parms);
        if (destroyed->objID == m_TargetID)
        {
            Reset();
            break;
        }
        if (m_LootIDs.empty())
            break;
        std::vector<unsigned int>::iterator loot =
            std::find(m_LootIDs.begin(), m_LootIDs.end(), destroyed->objID);
        if (loot == m_LootIDs.end())
            break;
        m_LootIDs.erase(loot);
        if (!m_LootIDs.empty())
        {
            if (m_State == SCAN_TRACTORING || m_State == SCAN_COLLECTING)
            {
                if (m_LootTimer < 0.0f)
                    m_LootTimer = 3.1f;
            }
        }
        else
        {
            Reset();
        }
        unsigned int const taker = destroyed->killerID;
        if (taker == 0)
            break;
        if (IsSameShipOrFormation(m_Ship, taker))
            break;
        int const reason = destroyed->kind;
        if (reason >= 0 && reason <= 2)
            QueueScanEvent(GCS_EVENT_SCAN_LOOT_TAKEN, taker, 0, 1);
        SetFormationAttitudes(m_Ship->GetSystem(), m_Ship->GetSpaceObjID(), taker, true, true, -1.0f);
        break;
    }

    case Message::SYSTEM_EXIT:
    {
        // 06f0d931.
        if (m_State == SCAN_IDLE || m_State == SCAN_OFF)
            break;
        CContentPlayerState* player = FindContentPlayerState(               // FUN_06f49b00
            static_cast<pub::Controller::SystemExitMessage const*>(parms)->playerID);
        if (player == nullptr)
            break;
        if (player->GetShipObject() == nullptr)                              // +0x10
            break;
        if (player->GetShipID() != m_TargetID)                            // FUN_06f481e0
            break;
        Reset();
        break;
    }

    case Message::COMBAT_STATE:
    {
        // 06f0d8f1.
        pub::Controller::CombatStateMessage const* const msg =
            static_cast<pub::Controller::CombatStateMessage const*>(parms);
        if (msg->objectID != m_Ship->GetSpaceObjID())
            break;
        if (msg->type != 0)
            break;
        if (m_State >= SCAN_CLOSING_IN && m_State <= SCAN_WAIT_DEMAND)
            Reset();
        break;
    }

    default:
        break;
    }
    return GetStatus();
}

// The message 0x20 loop (06f0cc88). bStop starts set; a state that moves on clears it and
// the loop runs the new state at once; the loop ends at the first state that leaves bStop
// set, or when a state returns directly.
//   1  (scanning on) m_ScannedIDs empty -> the scanner's own formation first; a target found
//      (FindScanTarget) -> Trail directive at it (distance m_ScanRange) queued; -> 2.
//   2 / 4  within m_ScanRange (unrounded distance against the int range) -> 3 / 6.
//   3  scan_announce -> event 0x11, -> 5 (the line's end, message 0xb, gives 4); else -> 4.
//   6  scan (see there).
//   8  m_AnswerTimer += dt; its integer part (ftol) at 20 or more -> 0xd.
//   0xa target still there -> event 0x14, -> 0xb.
//   0xb / 0xc  the loot timer runs out -> a TractorBeam (0xb, slot 9) / GotoShip (0xc, slot
//      10) directive at the first loot.
//   0xd target still there -> event 0x16, hostility (FUN_06f67d80), Reset.
// A target that vanished or is in a trade lane (FUN_06f57710) in states 6 / 0xa / 0xd ->
// Reset.
void CCargoScanRoute::HandleTimer(float const* deltaSeconds)
{
    bool stop = true;
    for (;;)
    {
        switch (m_State)
        {
        case SCAN_IDLE:
        {
            // 06f0cca8.
            if (!m_ScanEnabled)
                break;
            if (m_ScannedIDs.empty())
            {
                std::vector<CContentShipBase*> members;
                CollectFormationMembers(&members, m_Ship->GetFormationID());
                AddMemberIDs(&m_ScannedIDs, members);
            }
            if (!FindScanTarget())                                      // FUN_06f0c6b0
                return;
            m_State = SCAN_CLOSING_IN;
            stop = false;
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_TRAIL, &directive.pointer);
            CObjListTrail* trail = static_cast<CObjListTrail*>(directive.pointer);
            trail->SetTarget(&m_TargetID, (float)m_ScanRange);  // FUN_06f275b0
            trail->SetOpPriority(1);
            m_Directives.m_Items.push_back(directive.pointer);              // FUN_06f1e390
            directive->AddRef();
            continue;
        }
        case SCAN_CLOSING_IN:
        case SCAN_CLOSING_IN_AGAIN:
        {
            // 06f0ce6f / 06f0cf0e. Retail sums (x*x + z*z) + y*y.
            Vector targetPosition;
            Matrix orientation;
            pub::SpaceObj::GetLocation(m_TargetID, targetPosition, orientation);
            Vector const shipPosition = GetShipPosition(m_Ship);
            double const dx = (double)shipPosition.x - targetPosition.x;
            double const dy = (double)shipPosition.y - targetPosition.y;
            double const dz = (double)shipPosition.z - targetPosition.z;
            double const distance = std::sqrt((dx * dx + dz * dz) + dy * dy);
            if (!((double)m_ScanRange > distance))
                return;
            m_State = m_State == SCAN_CLOSING_IN ? SCAN_IN_RANGE : SCAN_SCANNING;
            stop = false;
            continue;
        }
        case SCAN_IN_RANGE:
            // 06f0cef2, 06f0d4a2.
            if (m_ScanAnnounce)
            {
                QueueScanEvent(GCS_EVENT_SCAN_ANNOUNCE, 0, 0, 1);
                m_State = SCAN_WAIT_STAND_BY;
                return;
            }
            m_State = SCAN_CLOSING_IN_AGAIN;
            stop = false;
            continue;
        case SCAN_SCANNING:
        {
            // 06f0cf91.
            CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
            if (target == nullptr || target->IsInTradeLane())
            {
                Reset();
                return;
            }
            CargoScanRequest scan(m_TargetID);
            unsigned int const shipID = m_Ship->GetSpaceObjID();
            pub::SpaceObj::ActivateEquipment(shipID, &scan.info);
            unsigned int affiliation = m_Ship->GetReputationHandle()->GetAffiliation();
            CFactionProps* props = GetFactionProps(&affiliation);
            // The wanted good of the highest level found in the cargo; on equal levels the one
            // taking more cargo space (a tie keeps the old one).
            m_Cargo = nullptr;
            int bestLevel = 0;
            float bestSpace = -1.0f;
            for (std::vector<FactionScanCargo>::const_iterator wanted = props->GetScanForCargo().begin();
                 wanted != props->GetScanForCargo().end(); ++wanted)
            {
                EquipDesc* found = scan.result->TraverseEquipmentType(wanted->archetype, nullptr);
                if (found == nullptr)
                    continue;
                float const space = (float)found->GetCargoSpaceOccupied();
                if (wanted->level > bestLevel ||
                    (wanted->level == bestLevel && space > bestSpace))
                {
                    bestSpace = space;
                    bestLevel = wanted->level;
                    m_Cargo = found;
                }
            }

            if (m_Cargo == nullptr)
            {
                // 06f0d2fb.
                if (m_ScanAnnounce)
                    QueueScanEvent(GCS_EVENT_SCAN_NOTHING_FOUND, 0, 0, 1);
                Reset();
                stop = true;
                break;
            }

            unsigned int const archID = m_Cargo->m_ArchID;
            pub::TranslateArchToGood(archID, m_CargoGoodID);
            m_CargoCount = m_Cargo->m_Count;
            if (FindContentPlayerStateByShip(&m_TargetID) == nullptr)
            {
                // 06f0d111: an NPC answers through its AI. Mission cargo answers 3,
                // which changes nothing: bStop is cleared and state 6 runs again at once
                // (retail spins there).
                int response = 3;
                if (!m_Cargo->m_Mission)
                {
                    QueueScanEvent(GCS_EVENT_SCAN_CONTRABAND, 0, m_CargoGoodID, 1);
                    response = pub::AI::GetScanResponse(shipID, m_TargetID, m_CargoGoodID);
                }
                stop = false;
                if (response == 0)
                {
                    unsigned short const equipID = m_Cargo->m_ID;           // word +0x02
                    pub::SpaceObj::JettisonEquipment(m_TargetID, equipID, m_CargoCount);
                    m_State = SCAN_JETTISONED;
                }
                else if (response >= 1 && response <= 2)
                {
                    QueueScanEvent(GCS_EVENT_SCAN_RESPONSE, 0, 0, (unsigned int)response);
                    m_State = SCAN_HOSTILE;
                }
            }
            else if (m_Cargo->m_Mission)
            {
                // 06f0d27e: a player's mission cargo -> hostile (bStop unchanged).
                m_State = SCAN_HOSTILE;
            }
            else
            {
                // 06f0d28a: a player is asked to jettison it.
                m_AnswerTimer = 0.0f;
                QueueScanEvent(GCS_EVENT_SCAN_CONTRABAND, 0, m_CargoGoodID, 1);
                m_State = SCAN_WAIT_DEMAND;
                stop = true;
            }
            break;
        }
        case SCAN_WAIT_ANSWER:
        {
            // 06f0d3a1. Retail truncates the unrounded sum (ftol) before the compare.
            double const sum = (double)m_AnswerTimer + *deltaSeconds;
            m_AnswerTimer = (float)sum;
            int const whole = (int)sum;
            if ((double)whole < 20.0)
                return;
            m_State = SCAN_HOSTILE;
            stop = false;
            continue;
        }
        case SCAN_JETTISONED:
        {
            // 06f0d4fe.
            CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
            if (target == nullptr || target->IsInTradeLane())
            {
                Reset();
                return;
            }
            QueueScanEvent(GCS_EVENT_SCAN_JETTISONED, 0, 0, 1);
            m_State = SCAN_TRACTORING;
            return;
        }
        case SCAN_TRACTORING:
        case SCAN_COLLECTING:
        {
            // 06f0d3df / 06f0d43d. The expiry test uses the unrounded difference.
            if (!(m_LootTimer > 0.0f))
                break;
            double const left = (double)m_LootTimer - *deltaSeconds;
            m_LootTimer = (float)left;
            if (!(left <= 0.0))
                break;
            m_LootTimer = -1.0f;
            if (m_LootIDs.empty())
                break;
            if (m_State == SCAN_TRACTORING)
                AddTractorBeamDirective(m_LootIDs[0], &m_Directives.m_Items);  // slot 9
            else
                AddGotoShipDirective(m_LootIDs[0], &m_Directives.m_Items);     // slot 10
            break;
        }
        case SCAN_HOSTILE:
        {
            // 06f0d584.
            CContentShipBase* target = FindSystemShip(m_Ship, m_TargetID);
            if (target == nullptr || target->IsInTradeLane())
            {
                Reset();
                return;
            }
            QueueScanEvent(GCS_EVENT_SCAN_HOSTILE, 0, 0, 1);
            SetFormationAttitudes(m_Ship->GetSystem(), m_Ship->GetSpaceObjID(), m_TargetID, true, true,
                                  -1.0f);                               // DAT_06fb80e8
            Reset();
            return;
        }
        default:
            // 0, 5, 7, 9 and above 0xd.
            break;
        }
        if (stop)
            return;
    }
}

// ---------------------------------------------------------------------------------------
// Type 3: patrol_path (06fb84d0)
// ---------------------------------------------------------------------------------------

// FUN_06f0aa40: the target guide part inline (base FUN_06f06560 fields,
// vtable 06fb81d8, the description's targets), +0x24 / +0x25 = 1, +0x28 = 0, vtable 06fb84d0;
// the route (0x1c: Ship, Plan.Path, Plan.pathDirection, Plan.pathTargetPoint, Plan.pathPoint,
// State 1) and the scanner (0x64); then RegisterGuidedShip(Ship) (FUN_06f60d60).
CPatrolGuide::CPatrolGuide(CGuideDesc const* desc)
    : CTargetGuide(desc)
{
    CPatrolRoute* newRoute = new CPatrolRoute();
    newRoute->m_Ship = desc->m_Ship;
    newRoute->m_Path = desc->m_Plan.path;                                   // desc +0x38
    newRoute->m_Direction = desc->m_Plan.pathDirection;                     // desc +0x44
    newRoute->m_NextPoint = desc->m_Plan.pathTargetPoint;                   // desc +0x40
    newRoute->m_EndPoint = desc->m_Plan.pathPoint;                          // desc +0x3c
    newRoute->m_State = PATROL_ROUTE_START;
    m_Route = newRoute;
    m_Scanner = new CCargoScanRoute(desc->m_Ship);
    RegisterGuidedShip(m_Ship);
}

// Clone body (FUN_06f0adb0): the base and target fields, +0x24, +0x25,
// +0x28, then Route->Clone() / Scanner->Clone() (slot 0) when set. No registration.
CPatrolGuide::CPatrolGuide(CPatrolGuide const& other)
    : CTargetGuide(other)
    , m_Undocked(other.m_Undocked)
    , m_ScanState(other.m_ScanState)
    , m_State(other.m_State)
{
    m_Route = other.m_Route != nullptr ? static_cast<CPatrolRoute*>(other.m_Route->Clone()) : nullptr;
    m_Scanner = other.m_Scanner != nullptr ? static_cast<CCargoScanRoute*>(other.m_Scanner->Clone())
                                       : nullptr;
}

// FUN_06f0acf0: UnregisterGuidedShip (FUN_06f60da0) when Ship is set, the
// route freed with operator delete (no dtor slot), the scanner through its deleting dtor
// (slot 6) when set.
CPatrolGuide::~CPatrolGuide()
{
    if (m_Ship != nullptr)
        UnregisterGuidedShip(m_Ship);
    delete m_Route;                                                       // FUN_06fa8fe0
    delete m_Scanner;
}

// FUN_06f0adb0.
CContentGuide* CPatrolGuide::Clone()
{
    return new CPatrolGuide(*this);
}

// LAB_06f0af40. The state loop (a State above 5 spins, as retail):
//   0 -> 1.
//   1  the route's next directives (local list, released afterwards): route finished (3) ->
//      2; else the ship takes them (SetDirectives, priority 0).
//   2  docking: m_Undocked 0, scanning off (slot 7), dock at m_DestinationID (slot +0x48); -> 3.
//   3  docked (GetShipDockingTarget) -> 20..30 s delay (slot +0x40), -> 4; else swap the
//      targets (slot +0x3c) -> 1.
//   4  launch (slot +0x44), swap the targets; the route's end point = a random path point of
//      the new m_DestinationID (PatrolPath::GetObjectPointIndices; (rand() * count) / 32768, the
//      list not checked for emptiness), route State 1, direction reversed on an open path;
//      -> 1, m_Undocked 1, scanning = m_ScanState.
//   5  the scanner's directives (slot 4): busy (1) -> the ship takes them when there are
//      any; else -> 1.
void CPatrolGuide::Start()
{
    for (;;)
    {
        switch (m_State)
        {
        case PATROL_GUIDE_BEGIN:
            m_State = PATROL_GUIDE_ROUTE;
            continue;
        case PATROL_GUIDE_ROUTE:
        {
            MissionDirectiveList next;                                 // FUN_06f93790
            if (m_Route->Update(&next.m_Items) == GUIDE_ROUTE_FINISHED)                        // slot 4
            {
                m_State = PATROL_GUIDE_DOCK;
                continue;
            }
            m_Ship->SetDirectives(&next.m_Items, 0);                        // FUN_06f57840
            return;
        }
        case PATROL_GUIDE_DOCK:
            m_Undocked = false;
            m_Scanner->SetScanEnabled(false);
            IssueDockDirective();
            m_State = PATROL_GUIDE_DOCKED;
            return;
        case PATROL_GUIDE_DOCKED:
        {
            unsigned int const shipID = m_Ship->GetSpaceObjID();
            unsigned int dockTarget;
            int dockIndex;
            if (GetShipDockingTarget(&shipID, &dockTarget, &dockIndex, nullptr))   // FUN_06f6eca0
            {
                IssueDelayDirective();
                m_State = PATROL_GUIDE_LAUNCH;
                return;
            }
            SwapTargets();
            m_State = PATROL_GUIDE_ROUTE;
            continue;
        }
        case PATROL_GUIDE_LAUNCH:
        {
            IssueLaunchDirective();
            SwapTargets();
            std::vector<int> points;
            m_Route->m_Path->GetObjectPointIndices(&m_DestinationID, &points);   // FUN_06f37d30
            int const count = (int)points.size();
            m_Route->m_EndPoint = points[RandomIndex(count)];
            m_Route->m_State = PATROL_ROUTE_START;
            if (!m_Route->m_Path->m_Loop)
                m_Route->m_Direction = -m_Route->m_Direction;
            m_State = PATROL_GUIDE_ROUTE;
            m_Undocked = true;
            m_Scanner->SetScanEnabled(m_ScanState);
            return;
        }
        case PATROL_GUIDE_SCAN:
        {
            MissionDirectiveList next;
            if (m_Scanner->Update(&next.m_Items) == GUIDE_ROUTE_BUSY)                      // slot 4
            {
                if (!next.m_Items.empty())
                    m_Ship->SetDirectives(&next.m_Items, 0);
                return;
            }
            m_State = PATROL_GUIDE_ROUTE;
            continue;
        }
        default:
            continue;
        }
    }
}

// LAB_06f0aa10: +0x28 = 0.
void CPatrolGuide::Reset()
{
    m_State = PATROL_GUIDE_BEGIN;
}

// LAB_06f0af30.
void CPatrolGuide::OnDirectivesDone(int completedBehavior, int directiveResult)
{
    (void)completedBehavior;
    (void)directiveResult;
    Start();
}

// FUN_06f0aee0 (RET 8). Both calls go to the SCANNER (+0x30, 06f0aee3 / 06f0aeec), not the
// route: its status before the message (slot 2), then its answer (slot 3). Busy (1) -> State
// 5 and Start; else a changed status -> State 1 and Start. Using the route's status would
// restart the patrol on every message, and message 0x10 (DockBehavior::Disengage's dock
// cancel) would then re-issue the dock directive recursively without end.
void CPatrolGuide::HandleEvent(pub::Controller::Message msgID, void const* parms)
{
    int const statusBefore = m_Scanner->GetStatus();
    int const scanStatus = m_Scanner->HandleEvent(msgID, parms);
    if (scanStatus == GUIDE_ROUTE_BUSY)
    {
        m_State = PATROL_GUIDE_SCAN;
        Start();
        return;
    }
    if (statusBefore != scanStatus)
    {
        m_State = PATROL_GUIDE_ROUTE;
        Start();
    }
}

// FUN_06f0ad60 (RET 4).
void CPatrolGuide::SetShip(CContentNpcShip* inShip)
{
    if (m_Ship != nullptr)
        UnregisterGuidedShip(m_Ship);
    m_Ship = inShip;
    m_Route->SetShip(inShip);                                             // slot 5
    m_Scanner->SetShip(inShip);                                           // slot 5
    if (m_Ship != nullptr)
        RegisterGuidedShip(m_Ship);
}

// LAB_06f0aeb0.
void CPatrolGuide::OnScanStateChange(bool scanning)
{
    m_ScanState = scanning;
    m_Scanner->SetScanEnabled(scanning && m_Undocked);
}

// FUN_06f0b1e0 (RET 0x10). Retail first makes an empty local leg list, the ship's position
// and m_DestinationID's location, none of which it reads; the port keeps them. The route's slot 6
// answers; when it refuses: type 2 (dock) at m_DestinationID. Always true.
bool CPatrolGuide::RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                          Vector& outPosition, unsigned int& outParam,
                                          float& outFloat)
{
    std::list<NNPathLeg> unusedLegs;
    Vector const shipPosition = GetShipPosition(m_Ship);
    (void)shipPosition;
    Vector targetPosition;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_DestinationID, targetPosition, orientation);
    if (!m_Route->RequestFleeDestination(outType, outPosition, outParam, outFloat))
    {
        outType = pub::AI::CContentCallback::FLEE_DEST_DOCK;
        outParam = m_DestinationID;
    }
    return true;
}

// LAB_06f0b2d0.
int CPatrolGuide::GetPathPointsToGo()
{
    return m_Route->GetPointsToGo();
}
