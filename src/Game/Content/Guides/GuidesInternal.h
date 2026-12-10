// The concrete guide classes CreateGuide builds (Guides.h has the base, the descriptions and
// CreateGuide).
//
// Private to the guide sources (Guides.cpp, GotoGuides.cpp, PatrolGuides.cpp); the rest of
// Content only sees CContentGuide.
//
// Retail: Content.dll.

#pragma once

#include "Guides.h"
#include "Comms/Gcs.h"
#include "Missions/MissionObject.h"
#include "Missions/ObjListDirective.h"

#include <list>
#include <vector>

class CObjListDirective;
struct EquipDesc;                 // EquipDesc.h
struct PatrolPath;               // PatrolPath.h

// Guides.cpp globals: the squared lane entry range of the trade and patrol route flee
// (10000 squared) and the attitude window of the patrol scanner's targets.
extern float g_GuideLaneEntryRangeSquared;
extern float g_PatrolScanMinAttitude;
extern float g_PatrolScanMaxAttitude;
// The id of the "LARGE_SHIPS" ship class (GOTO_WAIT_FOR_TARGET).
extern unsigned int g_GuideLargeShipsClass;

// The ship's position, as the guide bodies fetch it.
Vector GetShipPosition(CContentNpcShip* ship);

// ---------------------------------------------------------------------------------------
// Target guide: the two targets of the description.
// ---------------------------------------------------------------------------------------

class CTargetGuide : public CContentGuide
{
public:
    // The shared constructor part of the guides of the types 1-4: the base, then the
    // description's targets.
    explicit CTargetGuide(CGuideDesc const* desc);
    CTargetGuide(CTargetGuide const& other) = default;

    // Nothing.
    void Reset() override;
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;
    // Both ids; m_OriginBase only when outBase1 is given, m_DestinationBase only when both
    // are.
    void GetTargets(unsigned int* outID1, unsigned int* outID2, CContentBase** outBase1,
                    CContentBase** outBase2) override;

    // Swaps the origin and destination ids and bases.
    virtual void SwapTargets();
    // A Delay directive of 20..30 s (rand) as the ship's only directive.
    virtual void IssueDelayDirective();
    // A Launch directive (no target setter) as the ship's only directive.
    virtual void IssueLaunchDirective();
    // A Dock directive at m_DestinationID as the ship's only directive.
    virtual void IssueDockDirective();

private:
    unsigned int m_OriginID = 0;
protected:
    unsigned int m_DestinationID = 0;
private:
    CContentBase* m_OriginBase = nullptr;
    CContentBase* m_DestinationBase = nullptr;
};

// ---------------------------------------------------------------------------------------
// Type 1 "nothing".
// ---------------------------------------------------------------------------------------

class CNothingGuide final : public CTargetGuide
{
public:
    // CreateGuide case 1.
    explicit CNothingGuide(CGuideDesc const* desc);
    // The copy that Clone makes.
    CNothingGuide(CNothingGuide const& other);
    // Releases the directive.
    ~CNothingGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;

private:
    RefHandle<CObjListDirective> m_DelayDirective;   // ref-holding member
};

// ---------------------------------------------------------------------------------------
// Routes. The base has no virtual destructor: the trade and patrol guides free their route
// with delete. The patrol guide's cargo scanner derives from the same base and adds a virtual
// destructor.
// ---------------------------------------------------------------------------------------

// CGuideRoute::GetType.
enum GuideRouteType
{
    GUIDE_ROUTE_TRADE = 1,        // CTradeRoute
    GUIDE_ROUTE_PATROL = 2,       // CPatrolRoute
    GUIDE_ROUTE_CARGO_SCAN = 3     // CCargoScanRoute
};

// CGuideRoute::GetStatus / Update result, as the guides test it (CTradeGuide::Start and
// CPatrolGuide::Start go on after a finished route; CPatrolGuide::HandleEvent follows the
// scan worker's busy / not busy changes).
enum GuideRouteStatus
{
    GUIDE_ROUTE_IDLE = 0,         // the scan worker is on but has no target
    GUIDE_ROUTE_BUSY = 1,         // the route is running (directives handed out)
    GUIDE_ROUTE_INACTIVE = 2,     // the scan worker is off; a patrol route not under way
    GUIDE_ROUTE_FINISHED = 3      // the route reached its end
};

class CGuideRoute
{
public:
    // A heap copy.
    virtual CGuideRoute* Clone() = 0;
    // GuideRouteType.
    virtual int GetType() = 0;
    // The route's GuideRouteStatus for its guide.
    virtual int GetStatus() = 0;
    // Returns GetStatus(). The patrol guide's HandleEvent forwards its message id and parms
    // to the cargo scanner's override, which switches on the message id.
    virtual int HandleEvent(pub::Controller::Message msgID, void const* parms);
    // The next directives into *out; returns GetStatus().
    virtual int Update(std::list<CObjListDirective*>* out) = 0;
    virtual void SetShip(CContentNpcShip* inShip);

protected:
    CContentNpcShip* m_Ship = nullptr;

protected:
    CGuideRoute() = default;
    CGuideRoute(CGuideRoute const& other) = default;
    ~CGuideRoute() = default;
};

// CTradeRoute::State, the steps of CTradeRoute::Update.
enum TradeRouteState
{
    TRADE_ROUTE_START = 0,          // the path from the ship's position
    TRADE_ROUTE_GOTO = 1,           // a GotoVec was handed out; the path is rebuilt from its end
    TRADE_ROUTE_DOCK = 2,           // a Dock directive was handed out (the trade lane)
    TRADE_ROUTE_FORMATION_WAIT = 3,  // waits while a formation member is in a lane
    TRADE_ROUTE_DONE = 4            // no directives left: the route is finished
};

// The trade guide's route: the way to m_Center (the trade target's GetRadius centre or
// GetLocation position) within m_Range.
class CTradeRoute final : public CGuideRoute
{
public:
    CTradeRoute() = default;
    CTradeRoute(CTradeRoute const& other) = default;
    ~CTradeRoute() = default;

    CGuideRoute* Clone() override;
    int GetType() override;
    int GetStatus() override;
    int Update(std::list<CObjListDirective*>* out) override;

    // A 1 s Delay directive appended to out when another member of the
    // ship's formation group is in a trade lane.
    bool AddFormationWaitDirective(std::list<CObjListDirective*>* out);

private:
    // The trade guide builds and re-aims its route (constructor, Start).
    friend class CTradeGuide;

    int m_State = 0;
    Vector m_Center = {};
    float m_Range = 0.0f;                          // radius + 3000
    // The original has a dword here that the trade guide's constructor and copy and the
    // route's Clone set to 0; nothing reads it.
};

// ---------------------------------------------------------------------------------------
// Type 2 "trade".
// ---------------------------------------------------------------------------------------

// CTradeGuide::State, the steps of CTradeGuide::Start.
enum TradeGuideState
{
    TRADE_GUIDE_ROUTE = 0,        // fly the route; finished -> TRADE_GUIDE_DOCK
    TRADE_GUIDE_DOCK = 1,         // the Dock directive at m_DestinationID is handed out
    TRADE_GUIDE_DOCKING = 2,      // docked -> the delay directive, else back to the route
    TRADE_GUIDE_LAUNCH = 3        // the delay is over: launch, swap the targets, fly on
};

class CTradeGuide final : public CTargetGuide
{
public:
    explicit CTradeGuide(CGuideDesc const* desc);
    // The copy that Clone makes.
    CTradeGuide(CTradeGuide const& other);
    // Frees the route.
    ~CTradeGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void Reset() override;
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;
    void SetShip(CContentNpcShip* inShip) override;
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;
    void SwapTargets() override;

    virtual unsigned int GetTradeGood();
    virtual unsigned int GetReturnGood();

private:
    int m_State = 0;
    CTradeRoute* m_Route = nullptr;
    unsigned int m_TradeGood = 0;                  // desc TradeGood
    unsigned int m_ReturnGood = 0;                 // desc ReturnGood
};

// ---------------------------------------------------------------------------------------
// Type 3 "patrol_path": the ship flies its encounter's zone path (SpawnPlan::Path) point by
// point between the two targets (CPatrolRoute) and meanwhile scans the cargo of the ships it
// passes (CCargoScanRoute).
// ---------------------------------------------------------------------------------------

// CPatrolRoute::State, the steps of CPatrolRoute::Update.
enum PatrolRouteState
{
    PATROL_ROUTE_START = 1,       // the GotoVec to the next point is handed out
    PATROL_ROUTE_GOTO = 2,        // flying; reaching the point advances it
    PATROL_ROUTE_FLEE = 3,        // RequestFleeDestination answered; flying on resumes as PATROL_ROUTE_GOTO
    PATROL_ROUTE_DONE = 4         // the end point was reached
};

// The patrol guide's route along the zone path.
class CPatrolRoute final : public CGuideRoute
{
public:
    CPatrolRoute() = default;
    CPatrolRoute(CPatrolRoute const& other) = default;
    ~CPatrolRoute() = default;

    CGuideRoute* Clone() override;
    int GetType() override;
    int GetStatus() override;
    int Update(std::list<CObjListDirective*>* out) override;
    // Answers the patrol guide's RequestFleeDestination.
    virtual bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                        Vector& outPosition, unsigned int& outParam,
                                        float& outFloat);
    // Nothing. Nothing calls it; its purpose is not known.
    virtual void Slot1c(unsigned int unused);

    // m_NextPoint one step on (turning at the path's ends, wrapping on a loop).
    void AdvancePoint();
    // The points left from m_NextPoint to m_EndPoint (0 unless State is 1 or 2).
    int GetPointsToGo() const;

private:
    // The patrol guide builds its route from the guide description and turns it at a
    // destination (ctor, the destination step).
    friend class CPatrolGuide;

    PatrolPath* m_Path = nullptr;                // desc Plan.Path
    int m_Direction = 0;                           // desc Plan.PathDirection (+1 / -1)
    int m_NextPoint = -1;                          // desc Plan.PathTargetPoint
    int m_EndPoint = -1;                           // desc Plan.PathPoint
    int m_State = 1;
};

// The patrol guide's cargo scanner: picks a ship near the patrol (FindScanTarget), trails it,
// scans its cargo (ActivateEquipment, EQINFO_TYPE_SCAN_CARGO) and asks for the faction's
// scan_for_cargo goods, then tractors / collects the jettisoned loot or turns hostile. Its
// conversations are GCS scan events (CGcsScanEvent).
// CCargoScanRoute::m_State. 9 is never used.
enum CargoScanState
{
    SCAN_OFF = 0x0,
    SCAN_IDLE = 0x1,
    SCAN_CLOSING_IN = 0x2,
    SCAN_IN_RANGE = 0x3,
    SCAN_CLOSING_IN_AGAIN = 0x4,     // closing in after the "stand by" line
    SCAN_WAIT_STAND_BY = 0x5,        // waiting for that line to end
    SCAN_SCANNING = 0x6,
    SCAN_WAIT_DEMAND = 0x7,         // waiting for the demand line to end
    SCAN_WAIT_ANSWER = 0x8,         // waiting for the player's answer (m_AnswerTimer)
    SCAN_JETTISONED = 0xa,
    SCAN_TRACTORING = 0xb,
    SCAN_COLLECTING = 0xc,
    SCAN_HOSTILE = 0xd,
};

class CCargoScanRoute final : public CGuideRoute
{
public:
    // Part of the patrol guide's constructor: m_Ship, the members below, then
    // SetShip(inShip).
    explicit CCargoScanRoute(CContentNpcShip* inShip);
    CCargoScanRoute(CCargoScanRoute const& other);
    virtual ~CCargoScanRoute();

    CGuideRoute* Clone() override;
    int GetType() override;
    int GetStatus() override;
    int HandleEvent(pub::Controller::Message msgID, void const* parms) override;
    // out's directives released, out = the scanner's directives (each
    // AddRef'ed), the scanner's own released and erased; returns GetStatus().
    int Update(std::list<CObjListDirective*>* out) override;
    void SetShip(CContentNpcShip* inShip) override;

    virtual void SetScanEnabled(bool enabled);
    virtual void Reset();
    // An OBJLIST_TRACTOR_BEAM directive at targetID appended to list (priority 0).
    virtual void AddTractorBeamDirective(unsigned int targetID, std::list<CObjListDirective*>* list);
    // An OBJLIST_GOTO_SHIP directive at targetID (range 50) appended to list (priority 0),
    // then pub::AI::SubmitForcedTarget(ship, targetID).
    virtual void AddGotoShipDirective(unsigned int targetID, std::list<CObjListDirective*>* list);

    // Picks m_TargetID among the ships within 2500 of the scanner (see the .cpp).
    bool FindScanTarget();
    // The HEARTBEAT part of HandleEvent.
    void HandleTimer(float const* deltaSeconds);
    // A GCS scan event (CGcsScanEvent) of type from the ship to m_TargetID, m_CommSpeakerID =
    // the ship's id, then g_GcsConversations.QueueConversation (its float result is dropped).
    void QueueScanEvent(int type, unsigned int lootTakerID, unsigned int goodID,
                        unsigned int response);

private:
    MissionDirectiveList m_Directives;            // the directives Update hands out
    int m_State = SCAN_OFF;                         // CargoScanState
    // Set by SetShip: the scanner's cargo scan range (pub::SpaceObj::GetScannerRange's second
    // value), 500 once scanning is possible.
    int m_ScanRange = -1;
    int m_CargoCount = -1;                         // the found cargo's count (EquipDesc Count)
    unsigned int m_TargetID = 0;                   // the scanned ship
    unsigned int m_CommSpeakerID = 0;              // the speaker of the last queued event
    unsigned int m_CargoGoodID = 0;                // the found cargo's good
    // The found cargo in the scan's local EquipDescVector (freed at the end of SCAN_SCANNING;
    // not read afterwards).
    EquipDesc const* m_Cargo = nullptr;
    std::vector<unsigned int> m_ScannedIDs;
    std::vector<unsigned int> m_LootIDs;           // the jettisoned cargo
    float m_AnswerTimer = 0.0f;                    // SCAN_WAIT_ANSWER
    // The original has a dword here that the constructor zeroes and the copy constructor
    // copies; nothing reads it.
    float m_ScanChance = 0.0f;                     // SetShip: personality or faction scan_chance
    float m_LootTimer = -1.0f;                     // 3.1 s before the loot is collected; -1 off
    bool m_ScanEnabled = true;                    // SetScanEnabled
    bool m_ScanAnnounce = true;                   // the faction's scan_announce
};

// CPatrolGuide::State, the steps of CPatrolGuide::Start.
enum PatrolGuideState
{
    PATROL_GUIDE_BEGIN = 0,       // -> PATROL_GUIDE_ROUTE
    PATROL_GUIDE_ROUTE = 1,       // fly the route; finished -> PATROL_GUIDE_DOCK
    PATROL_GUIDE_DOCK = 2,        // dock at m_DestinationID, scanning off
    PATROL_GUIDE_DOCKED = 3,      // docked -> the delay, else the targets swap and the route goes on
    PATROL_GUIDE_LAUNCH = 4,      // launch, swap the targets, pick the route's end point
    PATROL_GUIDE_SCAN = 5         // the cargo scanner's directives
};

// Type 3 "patrol_path" guide.
class CPatrolGuide final : public CTargetGuide
{
public:
    explicit CPatrolGuide(CGuideDesc const* desc);
    // The copy that Clone makes.
    CPatrolGuide(CPatrolGuide const& other);
    ~CPatrolGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void Reset() override;
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;
    void SetShip(CContentNpcShip* inShip) override;
    void OnScanStateChange(bool scanning) override;
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;

    // The GCS patrol status line reads it.
    virtual int GetPathPointsToGo();

private:
    bool m_Undocked = true;                       // false from the dock directive to the launch
    bool m_ScanState = true;                      // the ship's ScanStateChange
    int m_State = 0;
    CPatrolRoute* m_Route = nullptr;
    CCargoScanRoute* m_Scanner = nullptr;
};

// ---------------------------------------------------------------------------------------
// Type 4 "wander".
// ---------------------------------------------------------------------------------------

class CWanderGuide final : public CTargetGuide
{
public:
    // CreateGuide case 4.
    explicit CWanderGuide(CGuideDesc const* desc);
    // The copy that Clone makes.
    CWanderGuide(CWanderGuide const& other);
    // Releases the directive.
    ~CWanderGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void Reset() override;
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;

private:
    int m_State = 0;                               // set to 1 by Start
    // The directive Start hands out (ref-holding member).
    RefHandle<CObjListDirective> m_Directive;
    unsigned int const* m_Zone = nullptr;          // desc WanderZone; *m_Zone = the zone id
    float m_MinRange = 1500.0f;
    float m_MaxRange = 3000.0f;
    float m_Height = 500.0f;                       // y of the search centre
};

// ---------------------------------------------------------------------------------------
// [MetaBehavior] guides.
// ---------------------------------------------------------------------------------------

class CFLineGuide : public CContentGuide
{
public:
    // The base, then m_Line = the description's line.
    explicit CFLineGuide(CMetaBehavior const* desc);
    CFLineGuide(CFLineGuide const& other) = default;

    FixedString<0x100> const& GetLine() const { return m_Line; }

private:
    FixedString<0x100> m_Line;
};

// CGotoGuide::m_State (the dock guide adds GOTO_DOCK_GUIDE_DOCKING and GOTO_DOCK_GUIDE_DOCKED):
// what the guide has handed the ship.
enum GotoGuideState
{
    GOTO_START = 1,              // initial; the next heartbeat -> GOTO_APPROACH
    GOTO_APPROACH = 2,           // a Guide directive to the first leg's start point
    GOTO_WAIT_FOR_TARGET = 3,      // the ship stands by and nags the target ("get going")
    GOTO_COMBAT = 4,             // combat near the target: comms muted, m_CombatIDs tracked
    GOTO_LEAD_TO_WAYPOINT = 5,     // a Guide directive to the lane entry m_Waypoint
    GOTO_LEAD_TO_LEG_END = 6,       // a Guide directive to the leg's end point
    GOTO_TRADE_LANE = 7,          // a Dock directive into the trade lane
    GOTO_FOLLOW_PATH = 8,         // path directives to m_Waypoint
    GOTO_LEG_DONE = 9,            // the leg's end reached: next leg, or the end
    // A Guide directive to m_Destination; the heartbeat then sets m_Done.
    GOTO_DESTINATION = 10,
    GOTO_DOCK_GUIDE_DOCKING = 12,      // CDockGuide: the Dock directive at m_DockTargetID
    GOTO_DOCK_GUIDE_DOCKED = 13        // CDockGuide: arrived / docked; the heartbeat sets m_Done
};

// Type 5 "goto_guide".
class CGotoGuide : public CFLineGuide
{
public:
    explicit CGotoGuide(CMbGotoGuide const* desc);
    // The copy that Clone makes.
    CGotoGuide(CGotoGuide const& other);
    ~CGotoGuide() override;

    CContentGuide* Clone() override;
    void Start() override;
    void Reset() override;
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;
    void SetShip(CContentNpcShip* inShip) override;
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;
    void RefreshTarget() override;

    // State change used by every handler: m_State = newState (the old one kept in
    // m_PrevState) and a restart requested, unless m_State already is newState.
    void SetState(int newState);
    // The HEARTBEAT part of HandleEvent.
    void HandleTimer(float deltaSeconds, NNPathLeg const& leg, double approachSquared);
    // The common exit of HandleEvent: Start() when a restart was requested.
    void FinishEvent();
    bool IsTargetOnPath(int kind, unsigned int objectID);
    bool FindLaneEntryNearTarget();
    bool FindLegPointNearTarget();
    // The first leg of m_Path; an empty m_Path gives a zeroed leg (the original reads the list
    // head's node unconditionally).
    NNPathLeg GetFirstLeg() const;

protected:
    // m_Directive takes newObject (AssignDirective), then list takes one more reference.
    void KeepAndQueue(CObjListDirective* newObject, MissionDirectiveList* list);

    Vector m_FirstPosition = {};                   // desc FirstPosition (SetGuide follow offset)
    Vector m_Destination = {};                     // desc Destination
    float m_Range = 0.0f;                          // desc Range
    FixedString<0x30> m_TargetName;                    // desc TargetName
    unsigned int m_TargetID = 0;                   // FindObjectIDByName(m_TargetName)
    unsigned char m_Cruise = 0;                   // desc Cruise -> SetGuide
    unsigned char m_NoCruise = 0;                 // desc NoCruise -> SetGuide
    unsigned char m_StartFollowing = 1;               // desc StartFollowing -> SetGuide
    // The last directive handed out; a ref-holding member, released after m_Path and
    // m_CombatIDs (member order).
    RefHandle<CObjListDirective> m_Directive;
    int m_State = 1;                               // GotoGuideState
    int m_PrevState = 0;
    int m_Priority = 0;                            // desc Priority -> Op.Priority
    std::list<NNPathLeg> m_Path;
    // The original's constructor leaves it unset; here it starts at zero.
    Vector m_Waypoint = {};
    float m_Timer = 0.0f;                          // GOTO_WAIT_FOR_TARGET nag timer
    int m_NagCount = 0;                            // GOTO_WAIT_FOR_TARGET "get going" count
    // The first ids of the COMBAT_STATE messages of type 0 that name the target or the ship;
    // type 3, CSN_COMBAT_OVER and OBJECT_DESTROYED remove them again.
    std::list<unsigned int> m_CombatIDs;
    bool m_Restart = false;                       // Start acts only when set
    bool m_NodeEndSent = false;                   // "at node end" line sent
};

// Type 6 "dock_guide".
class CDockGuide final : public CGotoGuide
{
public:
    explicit CDockGuide(CMbDockGuide const* desc);
    // The copy that Clone makes.
    CDockGuide(CDockGuide const& other);
    // Nothing beyond the goto guide's destructor.
    ~CDockGuide() override = default;

    CContentGuide* Clone() override;
    void Start() override;
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;
    void RefreshTarget() override;

private:
    unsigned int m_DockTargetID = 0;               // desc DockTargetID
    bool m_DockRestart = false;                   // Start issues the dock directive
    bool m_Docking = false;                       // the goto part is finished
};

// Directive helpers shared by the guide sources.

// Smart-pointer assignment: when *slot differs from newObject, *slot is
// released and set to newObject, which is AddRef'ed.
void AssignDirective(CObjListDirective** slot, CObjListDirective* newObject);
// Cancels the ship's directives, adds this one as the only one and restarts them.
void IssueOnlyDirective(CContentNpcShip* ship, CObjListDirective* directive);
