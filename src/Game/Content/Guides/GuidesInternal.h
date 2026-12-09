// The concrete guide classes CreateGuide builds (Guides.h has the base, the descriptions and
// CreateGuide).
//
// Private to the guide sources (Guides.cpp, GotoGuides.cpp, PatrolGuides.cpp); the rest of
// Content only sees CContentGuide.
//
// Retail: Content.dll, TU37.

#pragma once

// No RTTI in Content: the names come from what the classes do. Retail vtables:
//   06fb81d8 CTargetGuide  (intermediate, never created on its own)
//   06fb8188 CNothingGuide (type 1, 0x28)      06fb8330 CTradeGuide (type 2, 0x34)
//   06fb84d0 CPatrolGuide  (type 3, 0x34)
//   06fb8138 CWanderGuide  (type 4, 0x3c)
//   06fb827c CFLineGuide    (intermediate)      06fb8404 CGotoGuide (type 5, 0x1b0)
//   06fb8490 CDockGuide    (type 6, 0x1b8)
//   06fb839c CGuideRoute   (abstract route)    06fb8384 CTradeRoute (0x20)
//   06fb854c CPatrolRoute  (0x1c)              06fb8520 CCargoScanRoute (0x64)
//   06fb857c CGcsScanEvent (Gcs.h; the scanner's GCS events 0x11..0x18)

#include "Guides.h"
#include "Comms/Gcs.h"                  // CGcsScanEvent
#include "Missions/MissionObject.h"        // NNPathLeg
#include "Missions/ObjListDirective.h"     // MissionDirectiveList

#include <list>
#include <vector>

class CObjListDirective;
struct EquipDesc;                 // EquipDesc.h
struct PatrolPath;               // PatrolPath.h

// TU37 globals (Guides.cpp): DAT_06fd0648 (10000 squared; trade and patrol route flee),
// DAT_06fd0640 / DAT_06fd063c (the patrol scanner's attitude window).
extern float g_GuideLaneEntryRangeSquared;
extern float g_PatrolScanMinAttitude;
extern float g_PatrolScanMaxAttitude;
// DAT_06fd0644: the id of the "LARGE_SHIPS" ship class (goto guide state 3).
extern unsigned int g_GuideLargeShipsClass;

// Guides.cpp: the ship's position (FUN_06eb70f0), as the guide bodies fetch it.
Vector GetShipPosition(CContentNpcShip* ship);

// ---------------------------------------------------------------------------------------
// Target guide (retail vtable 06fb81d8): the two targets of the description.
// ---------------------------------------------------------------------------------------

class CTargetGuide : public CContentGuide
{
public:
    // The shared ctor prefix, inlined in CreateGuide (06f05f52 / 06f06051) and the trade ctor
    // FUN_06f06fe0: base FUN_06f06560, vtable 06fb81d8, Desc->GetTargets (FUN_06f062d0) into
    // +0x14..+0x20.
    explicit CTargetGuide(CGuideDesc const* desc);
    CTargetGuide(CTargetGuide const& other) = default;

    // +0x14, 06ebf720: nothing.
    void Reset() override;
    // +0x30, LAB_06f06b20 (RET 0x10).
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;
    // +0x34, LAB_06f068f0 (RET 0x10): both ids; the bases as the base's rule (+0x1c only
    // when OutBase1 is given, +0x20 only when both are).
    void GetTargets(unsigned int* outID1, unsigned int* outID2, CContentBase** outBase1,
                    CContentBase** outBase2) override;

    // +0x3c, LAB_06f068d0: swaps +0x14 / +0x18 and +0x1c / +0x20.
    virtual void SwapTargets();
    // +0x40, FUN_06f06a50: a Delay directive of 20..30 s (rand) as the ship's only directive.
    virtual void IssueDelayDirective();
    // +0x44, FUN_06f069c0: a Launch directive (no setter) as the ship's only directive.
    virtual void IssueLaunchDirective();
    // +0x48, FUN_06f06920: a Dock directive at m_DestinationID as the ship's only directive.
    virtual void IssueDockDirective();

private:
    unsigned int m_OriginID = 0;                  // +0x14
protected:
    unsigned int m_DestinationID = 0;                  // +0x18
private:
    CContentBase* m_OriginBase = nullptr;         // +0x1c
    CContentBase* m_DestinationBase = nullptr;         // +0x20
};

// ---------------------------------------------------------------------------------------
// Type 1 "nothing" (retail vtable 06fb8188, 0x28).
// ---------------------------------------------------------------------------------------

class CNothingGuide final : public CTargetGuide
{
public:
    // CreateGuide case 1 (06f05f32).
    explicit CNothingGuide(CGuideDesc const* desc);
    // Clone body (FUN_06f06ed0).
    CNothingGuide(CNothingGuide const& other);
    // FUN_06f06e00 (sdd 06f06de0): releases the directive.
    ~CNothingGuide() override;

    CContentGuide* Clone() override;                                   // FUN_06f06ed0
    void Start() override;                                             // FUN_06f06fa0
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;   // LAB_06f0af30

private:
    RefHandle<CObjListDirective> m_DelayDirective;   // +0x24 ref-holding member
};

// ---------------------------------------------------------------------------------------
// Routes (retail abstract vtable 06fb839c; no destructor slot: the trade and patrol guides
// free their route with operator delete, FUN_06f07160 / 06f0ad2f). The patrol guide's scan
// worker (06fb8520) derives from the same base (its ctors store 06fb839c first, 06f0ab35 /
// 06f0c2ef) and adds a deleting dtor as its slot 6.
// ---------------------------------------------------------------------------------------

// CGuideRoute::GetType (slot 1).
enum GuideRouteType
{
    GUIDE_ROUTE_TRADE = 1,        // CTradeRoute (06ee9e10)
    GUIDE_ROUTE_PATROL = 2,       // CPatrolRoute (06ee9660)
    GUIDE_ROUTE_CARGO_SCAN = 3     // CCargoScanRoute (06f5e540)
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
    // Slot 0 (purecall): a heap copy.
    virtual CGuideRoute* Clone() = 0;
    // Slot 1 (purecall). Trade route 1 (06ee9e10), patrol route 2 (06ee9660), scan worker 3
    // (06f5e540).
    virtual int GetType() = 0;
    // Slot 2 (purecall): the route's state for its guide (trade route 06f07110: 3 finished,
    // 1 running; patrol route 06f0bc00; scan worker 06f0abe0).
    virtual int GetStatus() = 0;
    // Slot 3, LAB_06f070f0 (RET 8): GetStatus(). Name from the override: the patrol guide's
    // HandleEvent (06f0aefd) forwards its message id and parms to the scan worker's slot 3
    // (06f0cbc0), which switches on the message id.
    virtual int HandleEvent(pub::Controller::Message msgID, void const* parms);
    // Slot 4 (purecall): the next directives into *Out; returns GetStatus().
    virtual int Update(std::list<CObjListDirective*>* out) = 0;
    // Slot 5, LAB_06f07100 (RET 4).
    virtual void SetShip(CContentNpcShip* inShip);

protected:
    CContentNpcShip* m_Ship = nullptr;             // +0x04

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

// The trade guide's route (retail 0x20, vtable 06fb8384): the way to Center (the trade
// target's GetRadius centre / GetLocation position) within Range.
class CTradeRoute final : public CGuideRoute
{
public:
    CTradeRoute() = default;
    CTradeRoute(CTradeRoute const& other) = default;
    ~CTradeRoute() = default;

    CGuideRoute* Clone() override;                                     // LAB_06f07750
    int GetType() override;                                            // 06ee9e10
    int GetStatus() override;                                          // LAB_06f07110
    int Update(std::list<CObjListDirective*>* out) override;           // LAB_06f077b0

    // FUN_06f07950 (RET 4): a 1 s Delay directive appended to Out when another member of the
    // ship's formation group (+0x154) is in a trade lane.
    bool AddFormationWaitDirective(std::list<CObjListDirective*>* out);

private:
    // The trade guide builds and re-aims its route (ctor, Start).
    friend class CTradeGuide;

    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    int m_State = 0;                             // +0x08 0..4
    Vector m_Center = {};                          // +0x0c
    float m_Range = 0.0f;                          // +0x18 radius + 3000
    // The original has a dword here (+0x1c) that the trade guide's constructor and copy and the
    // route's Clone set to 0; nothing reads it.
};

// ---------------------------------------------------------------------------------------
// Type 2 "trade" (retail vtable 06fb8330, 0x34).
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
    // FUN_06f06fe0 (RET 4).
    explicit CTradeGuide(CGuideDesc const* desc);
    // Clone body (FUN_06f07180).
    CTradeGuide(CTradeGuide const& other);
    // FUN_06f07160 (sdd 06f06fc0): the route freed (operator delete, no dtor call).
    ~CTradeGuide() override;

    CContentGuide* Clone() override;                                   // FUN_06f07180
    void Start() override;                                             // FUN_06f07240
    void Reset() override;                                             // LAB_06f061a0
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;   // LAB_06f0af30
    void SetShip(CContentNpcShip* inShip) override;                    // LAB_06f07120
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;             // FUN_06f07470
    void SwapTargets() override;                                       // LAB_06f076c0

    // +0x4c, LAB_06f07140.
    virtual unsigned int GetTradeGood();
    // +0x50, LAB_06f07150.
    virtual unsigned int GetReturnGood();

private:
    int m_State = 0;                               // +0x24 0..3
    CTradeRoute* m_Route = nullptr;                // +0x28
    unsigned int m_TradeGood = 0;                  // +0x2c desc +0x4c
    unsigned int m_ReturnGood = 0;                 // +0x30 desc +0x50
};

// ---------------------------------------------------------------------------------------
// Type 3 "patrol_path" (retail vtable 06fb84d0, 0x34): the ship flies its encounter's zone
// path (SpawnPlan::Path) point by point between the two targets (CPatrolRoute, 06fb854c) and
// meanwhile scans the cargo of the ships it passes (CCargoScanRoute, 06fb8520).
// ---------------------------------------------------------------------------------------

// CPatrolRoute::State, the steps of CPatrolRoute::Update.
enum PatrolRouteState
{
    PATROL_ROUTE_START = 1,       // the GotoVec to the next point is handed out
    PATROL_ROUTE_GOTO = 2,        // flying; reaching the point advances it
    PATROL_ROUTE_FLEE = 3,        // RequestFleeDestination answered; flying on resumes as PATROL_ROUTE_GOTO
    PATROL_ROUTE_DONE = 4         // the end point was reached
};

// The patrol guide's route (retail 0x1c, vtable 06fb854c = the route base slots + two).
class CPatrolRoute final : public CGuideRoute
{
public:
    CPatrolRoute() = default;
    CPatrolRoute(CPatrolRoute const& other) = default;
    ~CPatrolRoute() = default;

    CGuideRoute* Clone() override;                                     // LAB_06f0bbb0
    int GetType() override;                                            // 06ee9660: 2
    int GetStatus() override;                                          // LAB_06f0bc00
    int Update(std::list<CObjListDirective*>* out) override;           // LAB_06f0bfe0
    // Slot 6, LAB_06f0bc40 (RET 0x10): the patrol guide's request_flee_destination (06f0b261).
    virtual bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                        Vector& outPosition, unsigned int& outParam,
                                        float& outFloat);
    // Slot 7, 06ebf6f0: nothing. No caller known; name unknown.
    virtual void Slot1c(unsigned int unused);

    // FUN_06f0bf10: m_NextPoint one step on (turning at the path's ends, wrapping on a loop).
    void AdvancePoint();
    // FUN_06f0be60: the points left from m_NextPoint to m_EndPoint (0 unless State is 1 or 2).
    int GetPointsToGo() const;

private:
    // The patrol guide builds its route from the guide description and turns it at a
    // destination (ctor, the destination step).
    friend class CPatrolGuide;

    PatrolPath* m_Path = nullptr;                // +0x08 desc Plan.Path
    int m_Direction = 0;                           // +0x0c desc Plan.pathDirection (+1 / -1)
    int m_NextPoint = -1;                          // +0x10 desc Plan.pathTargetPoint
    int m_EndPoint = -1;                           // +0x14 desc Plan.pathPoint
    int m_State = 1;                               // +0x18 0..4
};

// The patrol guide's cargo scanner (retail 0x64, vtable 06fb8520): picks a ship near the
// patrol (FindScanTarget), trails it, scans its cargo (ActivateEquipment type 1) and asks for
// the faction's scan_for_cargo goods, then tractors / collects the jettisoned loot or turns
// hostile. Its conversations are GCS events of the types 0x11..0x18 (CGcsScanEvent).
// States (+0x14): 0 off, 1 idle, 2 closing in, 3 in range, 4 closing in after the "stand by"
// line, 5 waiting for that line, 6 scanning, 7 waiting for the demand line, 8 waiting for the
// player's answer, 0xa jettisoned, 0xb tractoring, 0xc collecting, 0xd hostile.
// CCargoScanRoute::State (see above). 9 is never used.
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
    // The patrol guide ctor's inline part (06f0ab23): Ship = Desc->Ship, the members
    // below, then SetShip(Ship) (FUN_06f0c3f0, called directly).
    explicit CCargoScanRoute(CContentNpcShip* inShip);
    // FUN_06f0c2c0 (RET 4; Clone 06f0c500).
    CCargoScanRoute(CCargoScanRoute const& other);
    // Slot 6: scalar deleting dtor FUN_06f0acd0, body FUN_06f0c560.
    virtual ~CCargoScanRoute();

    CGuideRoute* Clone() override;                                     // FUN_06f0c500
    int GetType() override;                                            // 06f5e540: 3
    int GetStatus() override;                                          // LAB_06f0abe0
    int HandleEvent(pub::Controller::Message msgID, void const* parms) override;            // LAB_06f0cbc0
    // LAB_06f0dbd0 (RET 4): Out's directives released, Out = the scanner's directives (each
    // AddRef'ed), the scanner's own released and erased; returns GetStatus().
    int Update(std::list<CObjListDirective*>* out) override;
    void SetShip(CContentNpcShip* inShip) override;                    // FUN_06f0c3f0

    // Slot 7, LAB_06f0ac00 (RET 4): +0x60.
    virtual void SetScanEnabled(bool enabled);
    // Slot 8, FUN_06f0ac10.
    virtual void Reset();
    // Slot 9, FUN_06f0ca10 (RET 8): a TractorBeam directive (0x19) at TargetId appended to
    // List (priority 0).
    virtual void AddTractorBeamDirective(unsigned int targetID, std::list<CObjListDirective*>* list);
    // Slot 10, FUN_06f0cad0 (RET 8): a GotoShip directive (3) at TargetId (range 50) appended
    // to List (priority 0), then pub::AI::submit_forced_target(ship, TargetId).
    virtual void AddGotoShipDirective(unsigned int targetID, std::list<CObjListDirective*>* list);

    // FUN_06f0c6b0: picks TargetId among the ships within 2500 of the scanner (see the .cpp).
    bool FindScanTarget();
    // The message 0x20 (Heartbeat) part of LAB_06f0cbc0 (06f0cc88).
    void HandleTimer(float const* deltaSeconds);
    // A GCS scan event (CGcsScanEvent, vtable 06fb857c) of Type from the ship to TargetId,
    // m_CommSpeakerID = the ship's id, then g_GcsConversations.QueueConversation (FUN_06ee8d70;
    // the float result is dropped). E.g. 06f0d4a2.
    void QueueScanEvent(int type, unsigned int lootTakerID, unsigned int goodID,
                        unsigned int response);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    MissionDirectiveList m_Directives;            // +0x08 the directives Update hands out
    int m_State = SCAN_OFF;                         // +0x14 CargoScanState
    // +0x18: SetShip: the scanner's cargo scan range (pub::SpaceObj::GetScannerRange's second
    // value), 500 once scanning is possible.
    int m_ScanRange = -1;
    int m_CargoCount = -1;                         // +0x1c the found cargo's count (EquipDesc +0x14)
    unsigned int m_TargetID = 0;                   // +0x20 the scanned ship
    unsigned int m_CommSpeakerID = 0;              // +0x24 the speaker of the last queued event
    unsigned int m_CargoGoodID = 0;                // +0x28 the found cargo's good
    // +0x2c: the found cargo in the scan's local EquipDescVector (freed at the end of state 6;
    // not read afterwards).
    EquipDesc const* m_Cargo = nullptr;
    std::vector<unsigned int> m_ScannedIDs;        // +0x30 (allocator byte; +0x34..+0x3c)
    std::vector<unsigned int> m_LootIDs;           // +0x40 the jettisoned cargo (+0x44..+0x4c)
    float m_AnswerTimer = 0.0f;                    // +0x50 state 8
    // The original has a dword here (+0x54) that the constructor zeroes and the copy constructor
    // copies; nothing reads it.
    float m_ScanChance = 0.0f;                     // +0x58 SetShip: personality or faction scan_chance
    float m_LootTimer = -1.0f;                     // +0x5c 3.1 s before the loot is collected; -1 off
    bool m_ScanEnabled = true;                    // +0x60 SetScanEnabled
    bool m_ScanAnnounce = true;                   // +0x61 the faction's scan_announce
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
    // FUN_06f0aa40 (RET 4).
    explicit CPatrolGuide(CGuideDesc const* desc);
    // Clone body (FUN_06f0adb0).
    CPatrolGuide(CPatrolGuide const& other);
    // FUN_06f0acf0 (sdd 06f0aa20).
    ~CPatrolGuide() override;

    CContentGuide* Clone() override;                                   // FUN_06f0adb0
    void Start() override;                                             // LAB_06f0af40
    void Reset() override;                                             // LAB_06f0aa10
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;   // LAB_06f0af30
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;           // FUN_06f0aee0
    void SetShip(CContentNpcShip* inShip) override;                    // FUN_06f0ad60
    void OnScanStateChange(bool scanning) override;                   // LAB_06f0aeb0
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;             // FUN_06f0b1e0

    // +0x4c, LAB_06f0b2d0. GCS FUN_06edae70 (the patrol status line) reads it.
    virtual int GetPathPointsToGo();

private:
    bool m_Undocked = true;                       // +0x24 0 from the dock directive to the launch
    bool m_ScanState = true;                      // +0x25 the ship's scan_state_change
    int m_State = 0;                               // +0x28 0..5
    CPatrolRoute* m_Route = nullptr;               // +0x2c
    CCargoScanRoute* m_Scanner = nullptr;          // +0x30
};

// ---------------------------------------------------------------------------------------
// Type 4 "wander" (retail vtable 06fb8138, 0x3c).
// ---------------------------------------------------------------------------------------

class CWanderGuide final : public CTargetGuide
{
public:
    // CreateGuide case 4 (06f06035).
    explicit CWanderGuide(CGuideDesc const* desc);
    // Clone body (FUN_06f0b350).
    CWanderGuide(CWanderGuide const& other);
    // FUN_06f0b300 (sdd 06f0b2e0): releases the directive.
    ~CWanderGuide() override;

    CContentGuide* Clone() override;                                   // FUN_06f0b350
    void Start() override;                                             // LAB_06f0b410
    void Reset() override;                                             // LAB_06f061a0
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;   // LAB_06f0af30

private:
    int m_State = 0;                               // +0x24 set to 1 by Start
    // +0x28: the directive Start hands out (ref-holding member).
    RefHandle<CObjListDirective> m_Directive;
    unsigned int const* m_Zone = nullptr;          // +0x2c desc +0x48; *Zone = the zone id
    float m_MinRange = 1500.0f;                    // +0x30 DAT_06fb8114
    float m_MaxRange = 3000.0f;                    // +0x34 DAT_06fb8118
    float m_Height = 500.0f;                       // +0x38 DAT_06fb811c: y of the search centre
};

// ---------------------------------------------------------------------------------------
// [MetaBehavior] guides (retail intermediate vtable 06fb827c = the base slots).
// ---------------------------------------------------------------------------------------

class CFLineGuide : public CContentGuide
{
public:
    // Inlined in FUN_06f07ef0: base FUN_06f06560, Line = the description's line
    // (0x41 dwords), vtable 06fb827c.
    explicit CFLineGuide(CMetaBehavior const* desc);
    CFLineGuide(CFLineGuide const& other) = default;

    FixedString<0x100> const& GetLine() const { return m_Line; }

private:
    FixedString<0x100> m_Line;                         // +0x14
};

// CGotoGuide::State (the dock guide adds 12 and 13): what the guide has handed the ship.
enum GotoGuideState
{
    GOTO_START = 1,              // initial; the next heartbeat -> GOTO_APPROACH
    GOTO_APPROACH = 2,           // a Guide directive to the first leg's start point
    GOTO_WAIT_FOR_TARGET = 3,      // the ship stands by and nags the target ("get going")
    GOTO_COMBAT = 4,             // combat near the target: comms muted, m_CombatIDs tracked
    GOTO_LEAD_TO_WAYPOINT = 5,     // a Guide directive to the lane entry Waypoint
    GOTO_LEAD_TO_LEG_END = 6,       // a Guide directive to the leg's end point
    GOTO_TRADE_LANE = 7,          // a Dock directive into the trade lane
    GOTO_FOLLOW_PATH = 8,         // path directives to the Waypoint
    GOTO_LEG_DONE = 9,            // the leg's end reached: next leg, or the end
    GOTO_DESTINATION = 10,       // a Guide directive to Destination; the heartbeat then sets m_Done
    GOTO_DOCK_GUIDE_DOCKING = 12,      // CDockGuide: the Dock directive at DockTargetId
    GOTO_DOCK_GUIDE_DOCKED = 13        // CDockGuide: arrived / docked; the heartbeat sets m_Done
};

// Type 5 "goto_guide" (retail vtable 06fb8404, 0x1b0).
class CGotoGuide : public CFLineGuide
{
public:
    // FUN_06f07ef0 (RET 4).
    explicit CGotoGuide(CMbGotoGuide const* desc);
    // Clone body (FUN_06f08140).
    CGotoGuide(CGotoGuide const& other);
    // FUN_06f08390 (sdd 06f08120).
    ~CGotoGuide() override;

    CContentGuide* Clone() override;                                   // FUN_06f08140
    void Start() override;                                             // FUN_06f099f0
    void Reset() override;                                             // LAB_06f087e0
    void OnDirectivesDone(int completedBehavior, int directiveResult) override;   // 06ea1490
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;           // FUN_06f08c70
    void SetShip(CContentNpcShip* inShip) override;                    // LAB_06f07de0
    bool RequestFleeDestination(pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, unsigned int& outParam,
                                float& outFloat) override;             // LAB_06f084d0
    void RefreshTarget() override;                                     // FUN_06f07ec0

    // State change used by every handler: State = NewState (the old one kept in m_PrevState)
    // and a restart requested, unless State already is NewState.
    void SetState(int newState);
    // The 0x20 (Heartbeat) part of FUN_06f08c70 (06f09168).
    void HandleTimer(float deltaSeconds, NNPathLeg const& leg, double approachSquared);
    // The common exit of FUN_06f08c70 (06f0998e): Start() when a restart was requested.
    void FinishEvent();
    // FUN_06f08800 (RET 8).
    bool IsTargetOnPath(int kind, unsigned int objectID);
    // FUN_06f08930.
    bool FindLaneEntryNearTarget();
    // FUN_06f08a80.
    bool FindLegPointNearTarget();
    // The first leg of Path (retail copies the head's first node unconditionally; an empty
    // Path yields the zeroed leg here, see the .cpp).
    NNPathLeg GetFirstLeg() const;

protected:
    // m_Directive takes NewObject (AssignDirective), then List takes one more reference.
    void KeepAndQueue(CObjListDirective* newObject, MissionDirectiveList* list);

    Vector m_FirstPosition = {};                   // +0x118 desc +0x124 (SetGuide follow offset)
    Vector m_Destination = {};                     // +0x124 desc +0x130
    float m_Range = 0.0f;                          // +0x130 desc +0x13c
    FixedString<0x30> m_TargetName;                    // +0x134 desc +0x140
    unsigned int m_TargetID = 0;                   // +0x168 FindObjectIDByName(m_TargetName)
    unsigned char m_Cruise = 0;                   // +0x16c desc +0x174 -> SetGuide m_Cruise
    unsigned char m_NoCruise = 0;                 // +0x16d desc +0x175 -> SetGuide m_NoCruise
    unsigned char m_StartFollowing = 1;               // +0x16e desc +0x176 -> SetGuide m_StartFollowing
    // +0x170: the last directive handed out; a ref-holding member, released after +0x180 and
    // +0x1a0 (member order).
    RefHandle<CObjListDirective> m_Directive;
    int m_State = 1;                               // +0x174 1..10 (dock guide also 12, 13)
    int m_PrevState = 0;                           // +0x178
    int m_Priority = 0;                            // +0x17c desc +0x114 -> Op.Priority
    std::list<NNPathLeg> m_Path;                  // +0x180
    Vector m_Waypoint = {};                        // +0x18c (not set by the ctor in retail)
    float m_Timer = 0.0f;                          // +0x198 state 3 nag timer
    int m_NagCount = 0;                            // +0x19c state 3 "get going" count
    // +0x1a0: the first ids of the 0x1001 (combat state) messages of type 0 that name the
    // target or the ship; types 3 / 4 and message 0x39 remove them again.
    std::list<unsigned int> m_CombatIDs;
    bool m_Restart = false;                       // +0x1ac Start acts only when set
    bool m_NodeEndSent = false;                   // +0x1ad "at node end" line sent
};

// Type 6 "dock_guide" (retail vtable 06fb8490, 0x1b8).
class CDockGuide final : public CGotoGuide
{
public:
    // FUN_06f0a270 (RET 4).
    explicit CDockGuide(CMbDockGuide const* desc);
    // Clone body (FUN_06f0a3b0).
    CDockGuide(CDockGuide const& other);
    // FUN_06f0a140 (sdd 06f0a120): the goto guide's dtor body, repeated.
    ~CDockGuide() override = default;

    CContentGuide* Clone() override;                                   // FUN_06f0a3b0
    void Start() override;                                             // LAB_06f0a830
    void HandleEvent(pub::Controller::Message msgID, void const* parms) override;           // LAB_06f0a620
    void RefreshTarget() override;                                     // LAB_06f0a5d0

private:
    unsigned int m_DockTargetID = 0;               // +0x1b0 desc +0x178
    bool m_DockRestart = false;                   // +0x1b4 Start issues the dock directive
    bool m_Docking = false;                       // +0x1b5 the goto part is finished
};

// Directive helpers shared by the guide sources.

// FUN_06f0de80 (RET 4): smart-pointer assignment: when Slot differs from New, Slot is
// released and set to New, which is AddRef'ed.
void AssignDirective(CObjListDirective** slot, CObjListDirective* newObject);
// The inlined "only directive" tail (06f06978 and siblings).
void IssueOnlyDirective(CContentNpcShip* ship, CObjListDirective* directive);
