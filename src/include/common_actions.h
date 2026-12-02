// IAction and ActionDB, the registry of ship actions, and the actions themselves: LaneAction,
// CLaunchAction and CJumpInAction.
//
// Implemented in Objects/common_actiondb.cpp, common_laneaction.cpp and common_launchaction.cpp.
//
// Retail: Common.dll, classes IAction, ActionDB, LaneAction, CLaunchAction and CJumpInAction.

#pragma once

#include "common_exports.h"
#include "common_csys.h"
#include "common_physys.h" // PhySys::Controller
#include "common_pubai.h" // pub::AI::DirectiveCallback (CLaunchAction base)
#include "common_watchable.h" // BaseWatcher

#include <cstddef>
#include <vector>

struct CObject;
struct CEqObj;
struct CShip;
struct CSimple;
struct IObjRW;
struct IObjInspect;
class CEquip;

// ============================================================================
// IAction — abstract action interface (ActionDB items) (0x27720)
// ============================================================================

// Retail ??_7IAction@@6B@ (.rdata:0639bf6c): [0] get_id (.text:0629ff10), [1] update =
// MSVCRT purecall (.text:06391fb0), [2] scalar deleting dtor (.text:06287780).
struct COMMON_API IAction
{
    IAction();
    IAction(IAction const& other);
    IAction& operator=(IAction const& other);

    static void* operator new(size_t size);
    static void operator delete(void* ptr);

    // Slot 0. .text:0629ff10: returns "" (.rdata:063997b0).
    virtual char const* GetID() const;  // retail: get_id

    // Slot 1, pure. ActionDB::update() calls it every tick; false removes the action.
    // LaneAction, CLaunchAction and CJumpInAction override it.
    virtual bool Update(float dt) = 0;

    // Slot 2.
    virtual ~IAction();

    // +0x04: ActionDB's singly-linked list link (ActionDB::add 0629ff3b, remove 0629fff7 /
    // 062a0007, update 0629ff66, find 062a0048, free 062a00d2). Zeroed by the ctor, copied by
    // the copy ctor and operator=.
    IAction* m_Next;
};

static_assert(sizeof(IAction) == 0x08, "IAction sizeof 0x08");
static_assert(offsetof(IAction, m_Next) == 0x04, "IAction+0x04 Next");

// ActionDB — singly-linked list of actions attached to ships/objects (0x3ff30)
struct COMMON_API ActionDB
{
public:
    ActionDB();
    ~ActionDB();
    ActionDB& operator=(ActionDB const& other);

    void Add(IAction* action);  // retail: add
    void Update(float dt);  // retail: update
    bool Remove(IAction* action);  // retail: remove
    IAction* Find(char const* name) const;  // retail: find
    int GetActionCount() const;  // retail: get_action_count
    void Free();  // retail: free

    IAction* m_Head; // +0x00
    IAction* m_Tail; // +0x04
};

static_assert(sizeof(ActionDB) == 0x08, "ActionDB sizeof 0x08");
static_assert(offsetof(ActionDB, m_Head) == 0x00, "ActionDB+0x00 Head");
static_assert(offsetof(ActionDB, m_Tail) == 0x04, "ActionDB+0x04 Tail");

// LaneRingTransform -- the lane frame at one ring, 0x34 bytes, LaneAction+0x28 (the current
// leg's start ring) and +0x5c (its end ring). The ctor (062c1268-062c12b2) seeds an identity Orient and a zero Pos;
// LaneAction::BuildRingTransform (062c1880) fills all three fields.
struct LaneRingTransform
{
    IObjInspect const* ring;  // +0x00: the ring object
    Matrix orient;            // +0x04: the "HpRightLane" hardpoint orientation; turned 180 degrees
                              //        about Y when LaneAction::m_HPLeftLane is zero
    Vector pos;               // +0x28: the "HpRightLane" hardpoint position, or "HpLeftLane"'s
                              //        when m_HPLeftLane is zero
};
static_assert(sizeof(LaneRingTransform) == 0x34, "LaneRingTransform sizeof 0x34");
static_assert(offsetof(LaneRingTransform, orient) == 0x04, "LaneRingTransform+0x04 Orient");
static_assert(offsetof(LaneRingTransform, pos) == 0x28, "LaneRingTransform+0x28 Pos");

// LaneAction — tradelane transit action controller (0x51960 / 0x62c1220)
// Not exported by retail (no LaneAction name in its export table). The offsets below are the
// port's: its PhySys::CController base is 4 bytes smaller than retail's, so every member sits 4
// lower than in retail (retail sizeof 0xfc).
class CLaneAction : public PhySys::CController, public IAction  // retail: LaneAction
{
public:
    CLaneAction(IObjInspect const* inEntranceRing, IObjInspect const* inExitRing, IObjRW* inTradelaneObj,
               bool fastExit, float speed);
    virtual ~CLaneAction();

    // The watched tradelane traveller: Watchable is IObjRW's third base (+8), so retail's
    // `head ? head - 8 : 0` is this downcast. Retail re-derives it at every use.
    IObjRW* TradelaneObj() const;

    virtual char const* GetID() const override { return "LaneAction"; }

    // 062c13f0, IAction slot 1 (reached through the IAction sub-object at +0xc): the action
    // stays in the owner's ActionDB while m_LaneState is nonzero.
    virtual bool Update(float dt) override;

    // 062c1490: the ctor's last step -- picks the start state and ramp, takes the traveller out
    // of collisions and control, registers this controller and captures the start pose.
    void InitializeApproach();

    // 062c1880: fills OutXform from the ring's lane hardpoints.
    void BuildRingTransform(IObjInspect const* ring, LaneRingTransform& outXform);

    // 062c1660: projects the traveller onto the A.Pos -> B.Pos segment. *OutProgress is the
    // fraction along it; *OutResult gets A.Orient and the projected point. Retail returns AL = 1,
    // which its only caller (062c1c0f) ignores.
    void ProjectOntoSegment(LaneRingTransform const& a, LaneRingTransform const& b, float* outProgress, Transform* outResult);

    // 062c19d0, PhySys::Controller slot 4 (RET 0x8): the per-tick lane drive. Reads
    // EventSim->delta_time only.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    BaseWatcher m_TradelaneObjWatcher;  // +0x14  watches the tradelane object's Watchable (+8)
    IObjInspect const* m_EntranceRing;  // +0x1c
    IObjInspect const* m_ExitRing;      // +0x20
    // +0x24 / +0x58: the current leg. Built from m_EntranceRing / m_ExitRing by the ctor; at each
    // ring hop the end frame becomes the start frame and the end frame is rebuilt from the next
    // ring (m_LegEndXform.Ring is nulled when there is none).
    LaneRingTransform m_LegStartXform;  // +0x24 .. +0x57
    LaneRingTransform m_LegEndXform;    // +0x58 .. +0x8b

    // +0x8c values. 4 is entered by RequestExit, a damaged or missing next ring, the end of the
    // lane or a departed formation leader; at 5 do_simulation_controller calls stop(0) in the
    // same tick.
    enum
    {
        LANE_STOPPED = 0,
        LANE_SPIN_UP = 1,
        LANE_CRUISE = 2,
        LANE_LAST_LEG = 3,
        LANE_LEAVING = 4,
        LANE_DONE = 5,
    };
    unsigned int m_LaneState;           // +0x8c
    unsigned char m_ExitFlag;          // +0x90: set with LANE_LEAVING; turns the pose while leaving

    unsigned char m_Field95;            // +0x91: zeroed by the ctor (062c1370), no reader in
                                      // 062c1220..062c242a (LaneAction is not exported)
    // +0x92: 1 when the ring after the entrance ring (traverse_rings forward) is the exit
    // ring. It is the direction for every later traverse_rings, and BuildRingTransform takes
    // the "HpLeftLane" position and turns the frame 180 degrees when it is zero.
    unsigned char m_HPLeftLane;
    unsigned char m_RingApproachValid; // +0x93: the ctor's bool (go_tradelane's bFastExit);
                                      // InitializeApproach starts at state 2 instead of 1
    float m_Speed;                      // +0x94: the ctor's float (go_tradelane's); no reader in
                                      // 062c1220..062c242a

    // +0x98: the pose beamed onto the traveller every tick. Outside state 4 it is the
    // projection onto the current leg (ProjectOntoSegment); in state 4 the traveller's own
    // transform, turned by m_ExitFlag.
    Transform m_LanePose;

    // +0xc8 / +0xd4: the traveller's position and orientation when InitializeApproach ran; the
    // position advances with the lane every tick, and both feed the state-1 entry blend.
    Vector m_CapturedShipPos;
    Quaternion m_CapturedShipOrient;

    // +0xe4: seconds since construction. +0xe8: speed fraction (lane speed = 2500 * it).
    // +0xec: the fraction the leaving ramp ends at.
    float m_TransitElapsed;
    float m_TransitRamp;
    float m_TransitRampTarget;

    // +0xf0: m_TransitRamp at the first state-4 tick (seeded while it is still 0.0f); the leaving
    // ramp's rate is (it - m_TransitRampTarget * 0.4) per second.
    float m_ExitRampStart;

    // +0xf4: byte zeroed by the ctor (062c1376), no reader in 062c1220..062c242a;
    // +0xf5..+0xf7 are never written.
    unsigned char m_OpaqueF8[4];

    // 062c2300: state 4 with m_ExitFlag set.
    void RequestExit();

    // 062c2350: leaves the lane -- state 0, controller unregistered, the traveller's control
    // exclusion cleared and collisions enabled, IObjAffect::stop_tradelane unless
    // bSkipStopTradelane, throttle 1.0.
    void Stop(char skipStopTradelane = 0);
};

static_assert(sizeof(CLaneAction) == 0xf8, "CLaneAction sizeof 0xf8 (retail 0xfc)");
static_assert(offsetof(CLaneAction, m_LegStartXform) == 0x24, "CLaneAction+0x24 LegStartXform");
static_assert(offsetof(CLaneAction, m_LegEndXform) == 0x58, "CLaneAction+0x58 LegEndXform");
static_assert(offsetof(CLaneAction, m_LaneState) == 0x8c, "CLaneAction+0x8c LaneState");
static_assert(offsetof(CLaneAction, m_ExitFlag) == 0x90, "CLaneAction+0x90 bExitFlag");
static_assert(offsetof(CLaneAction, m_Field95) == 0x91, "CLaneAction+0x91 Field95");
static_assert(offsetof(CLaneAction, m_HPLeftLane) == 0x92, "CLaneAction+0x92 bHpLeftLane");
static_assert(offsetof(CLaneAction, m_RingApproachValid) == 0x93, "CLaneAction+0x93 bRingApproachValid");
static_assert(offsetof(CLaneAction, m_Speed) == 0x94, "CLaneAction+0x94 Speed");
static_assert(offsetof(CLaneAction, m_LanePose) == 0x98, "CLaneAction+0x98 LanePose");
static_assert(offsetof(CLaneAction, m_CapturedShipPos) == 0xc8, "CLaneAction+0xc8 CapturedShipPos");
static_assert(offsetof(CLaneAction, m_CapturedShipOrient) == 0xd4, "CLaneAction+0xd4 CapturedShipOrient");
static_assert(offsetof(CLaneAction, m_TransitElapsed) == 0xe4, "CLaneAction+0xe4 TransitElapsed");
static_assert(offsetof(CLaneAction, m_TransitRamp) == 0xe8, "CLaneAction+0xe8 TransitRamp");
static_assert(offsetof(CLaneAction, m_TransitRampTarget) == 0xec, "CLaneAction+0xec TransitRampTarget");
static_assert(offsetof(CLaneAction, m_ExitRampStart) == 0xf0, "CLaneAction+0xf0 ExitRampStart");
static_assert(offsetof(CLaneAction, m_OpaqueF8) == 0xf4, "CLaneAction+0xf4 Opaque_F8");

// Retail exports these two as namespace-scope constants (`3MB` == `float const`):
//   ?launch_coast_time@LaunchActionVars@@3MB  .rdata:0639e568  0.5f   (ordinal 3235)
//   ?launch_decel_time@LaunchActionVars@@3MB  .rdata:0639e564  2.5f   (ordinal 3236)
// CLaunchAction's Start/update/Step read them from .rdata (062b0103, 062b02b0/02b6,
// 062b05ca..062b0614).
namespace LaunchActionVars
{
    extern COMMON_API float const LAUNCH_COAST_TIME;  // retail: launch_coast_time
    extern COMMON_API float const LAUNCH_DECEL_TIME;  // retail: launch_decel_time
}

// CLaunchAction — ship launch action controller (ctor FUN_062afda0). Bases IAction (0x08) +
// PhySys::Controller (0x0c, retail 0x10) + pub::AI::DirectiveCallback (0x04) = 0x18 bytes
// (retail 0x1c); the ctor stamps DirectiveCallback's vptr at +0x14 (retail +0x18) like the
// other two. The member offsets below are the port's, 4 lower than retail's (retail sizeof
// 0x78).
// Not exported by retail; only the two LaunchActionVars constants above are.
class CLaunchAction : public IAction, public PhySys::CController, public pub::AI::CDirectiveCallback
{
public:
    CLaunchAction(IObjRW* dockObj, CEqObj* baseObj, int dockPortIndex);
    virtual ~CLaunchAction();

    virtual char const* GetID() const override { return "Launch"; }

    // Retail FUN_062aff80 -- the synchronous "Start" step run once immediately after
    // construction (CShip::launch calls it right after ActionDB::add). Either
    // performs the immediate physical launch (enables collisions/control exclusion,
    // computes m_LaunchPos/m_LaunchOrient via CEqObj::launch_pos, registers the physics
    // controller) or, when BaseObj's m_TypeBits say the dock point isn't ready for an
    // immediate launch, queues an AI DirectiveLaunchOp instead and returns.
    void Start();

    // 0x062b0270, IAction slot 1 (PTR_LAB_0639e5a4). Does work only when m_LaunchFlags & 0x20
    // (the immediate physical launch); on the AI-directive path it just returns
    // !m_UpdateComplete. See common_launchaction.cpp.
    virtual bool Update(float dt) override;

    // 0x062b01f0, DirectiveCallback slot 0 (PTR_FUN_0639e57c). Called by IBehaviorManager
    // when the DirectiveLaunchOp queued by Start() finishes: clears the docked object's
    // control exclusion, notifies the dock's IObjAffect (slot 28) with BaseObj->Id and sets
    // m_UpdateComplete -- the only way an AI-directive CLaunchAction leaves its ActionDB.
    virtual void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    // LAB_062b0560, PhySys::Controller slot 4. While m_LaunchFlags == 0x20, advances
    // m_CoastElapsed by the event's delta_time, eases the docked ship out along m_LaunchDir
    // toward m_LaunchPos and beams it there every tick (as CJumpInAction's does).
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    BaseWatcher m_DockObjWatcher;       // +0x18  watches the launching object's Watchable (+8)
    CEqObj* m_BaseObj;                  // +0x20
    unsigned int m_LaunchFlags;         // +0x24  copy of BaseObj's CSimple::m_TypeBits (ctor); tested for bits 0x20 / 0x200100 in Start()
    int m_DockPortIndex;                // +0x28  docking sphere for launch_pos and the launch op; forced to 1 by the ctor when m_LaunchFlags & 0x20
    // +0x2c: advanced by do_simulation_controller; update() compares it with
    // launch_coast_time + launch_decel_time (3.0).
    float m_CoastElapsed;               // +0x2c
    Vector m_LaunchPos;                 // +0x30  filled in by Start() via CEqObj::launch_pos plus a hardpoint offset
    Vector m_LaunchDir;                 // +0x3c  cached forward column of m_LaunchOrient after Start() runs
    bool m_NoDockingCamera;            // +0x48  Start(): true when BaseObj's archetype has no docking camera
    bool m_UpdateComplete;             // +0x49  update(): true once the coast-elapsed threshold is reached or the dock watcher is gone; update() returns !m_UpdateComplete
                                      // +0x4a .. +0x4b  alignment padding, never written
    Matrix m_LaunchOrient;              // +0x4c  identity from the ctor, refined by CEqObj::launch_pos in Start()
    float m_CoastTimer;                 // +0x70  Start(): LaunchActionVars::launch_coast_time (0.5) * 80.0
};

static_assert(sizeof(CLaunchAction) == 0x74, "CLaunchAction sizeof 0x74 (retail 0x78)");
static_assert(offsetof(CLaunchAction, m_DockObjWatcher) == 0x18, "CLaunchAction+0x18 watcher");
static_assert(offsetof(CLaunchAction, m_BaseObj) == 0x20, "CLaunchAction+0x20 BaseObj");
static_assert(offsetof(CLaunchAction, m_DockPortIndex) == 0x28, "CLaunchAction+0x28 DockPortIndex");
static_assert(offsetof(CLaunchAction, m_LaunchPos) == 0x30, "CLaunchAction+0x30 LaunchPos");
static_assert(offsetof(CLaunchAction, m_LaunchOrient) == 0x4c, "CLaunchAction+0x4c LaunchOrient");
static_assert(offsetof(CLaunchAction, m_CoastTimer) == 0x70, "CLaunchAction+0x70 CoastTimer");

// CJumpInAction — hyperspace jump-in action controller (0x52d40). Retail inlines the whole
// constructor into CShip::jump_in (no separate ctor call site).
// Its Controller vtable (PTR_core_is_going_to_be_deleted_event_0639e680) slot 4 is
// LAB_062afbe0, the do_simulation_controller override: an eased approach toward m_JumpPos
// over m_JumpDuration seconds, not an instant teleport.
// Not exported by retail (no CJumpInAction name in its export table). The member offsets
// below are the port's: its PhySys::CController base is 4 bytes smaller than retail's, so they
// are 4 lower than retail's (retail sizeof 0x68).
class CJumpInAction : public IAction, public PhySys::CController
{
public:
    CJumpInAction(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration);
    virtual ~CJumpInAction();

    virtual char const* GetID() const override { return "JumpIn"; }
    virtual bool Update(float dt) override;

    // LAB_062afbe0, PhySys::Controller slot 4; Dt is the event's delta_time.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    BaseWatcher m_JumpObjWatcher;       // +0x14  watches the jumping object's Watchable (+8)
    float m_JumpElapsed;                // +0x1c  elapsed-time accumulator for do_simulation_controller's ease-in
    float m_JumpDuration;               // +0x20  seconds of the eased approach (the ctor's float)

    float m_JumpApproachBudget;         // +0x24  m_JumpDuration * 2000.0f; ease-out distance budget
    Matrix m_JumpOrient;                // +0x28
    Vector m_JumpPos;                   // +0x4c
    float m_Field5c;                    // +0x58  retail constant 1500.0f; no reader found
    float m_Field60;                    // +0x5c  retail constant 10.0f; no reader found
    bool m_JumpComplete;               // +0x60  zeroed by the ctor, set by do_simulation_controller, polled by update(); +0x61..+0x63 padding
};

static_assert(sizeof(CJumpInAction) == 0x64, "CJumpInAction sizeof 0x64 (retail 0x68)");
static_assert(offsetof(CJumpInAction, m_JumpObjWatcher) == 0x14, "CJumpInAction+0x14 watcher");
static_assert(offsetof(CJumpInAction, m_JumpDuration) == 0x20, "CJumpInAction+0x20 JumpDuration");
static_assert(offsetof(CJumpInAction, m_JumpApproachBudget) == 0x24, "CJumpInAction+0x24 JumpApproachBudget");
static_assert(offsetof(CJumpInAction, m_JumpOrient) == 0x28, "CJumpInAction+0x28 JumpOrient");
static_assert(offsetof(CJumpInAction, m_JumpPos) == 0x4c, "CJumpInAction+0x4c JumpPos");
static_assert(offsetof(CJumpInAction, m_Field5c) == 0x58, "CJumpInAction+0x58");
static_assert(offsetof(CJumpInAction, m_Field60) == 0x5c, "CJumpInAction+0x5c");
