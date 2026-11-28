// IAction and ActionDB, the registry of ship actions, and the actions themselves: LaneAction,
// LaunchAction and JumpInAction.
//
// Implemented in Objects/common_actiondb.cpp, common_laneaction.cpp and common_launchaction.cpp.
//
// Retail: Common.dll, classes IAction, ActionDB, LaneAction, LaunchAction and JumpInAction.

#pragma once

#include "common_exports.h"
#include "common_csys.h"
#include "common_physys.h" // PhySys::Controller
#include "common_pubai.h" // pub::AI::DirectiveCallback (LaunchAction base)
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
    IAction(IAction const& Other);
    IAction& operator=(IAction const& Other);

    static void* operator new(size_t Size);
    static void operator delete(void* Ptr);

    // Slot 0. .text:0629ff10: returns "" (.rdata:063997b0).
    virtual char const* get_id() const;

    // Slot 1, pure. ActionDB::update() calls it every tick; false removes the action.
    // LaneAction, LaunchAction and JumpInAction override it.
    virtual bool update(float Dt) = 0;

    // Slot 2.
    virtual ~IAction();

    // +0x04: ActionDB's singly-linked list link (ActionDB::add 0629ff3b, remove 0629fff7 /
    // 062a0007, update 0629ff66, find 062a0048, free 062a00d2). Zeroed by the ctor, copied by
    // the copy ctor and operator=.
    IAction* Next;
};

static_assert(sizeof(IAction) == 0x08, "IAction sizeof 0x08");
static_assert(offsetof(IAction, Next) == 0x04, "IAction+0x04 Next");

// ActionDB — singly-linked list of actions attached to ships/objects (0x3ff30)
struct COMMON_API ActionDB
{
public:
    ActionDB();
    ~ActionDB();
    ActionDB& operator=(ActionDB const& Other);

    void add(IAction* Action);
    void update(float Dt);
    bool remove(IAction* Action);
    IAction* find(char const* Name) const;
    int get_action_count() const;
    void free();

    IAction* Head; // +0x00
    IAction* Tail; // +0x04
};

static_assert(sizeof(ActionDB) == 0x08, "ActionDB sizeof 0x08");
static_assert(offsetof(ActionDB, Head) == 0x00, "ActionDB+0x00 Head");
static_assert(offsetof(ActionDB, Tail) == 0x04, "ActionDB+0x04 Tail");

// LaneRingTransform -- the lane frame at one ring, 0x34 bytes, LaneAction+0x28 (the current
// leg's start ring) and +0x5c (its end ring). The ctor (062c1268-062c12b2) seeds an identity Orient and a zero Pos;
// LaneAction::BuildRingTransform (062c1880) fills all three fields.
struct LaneRingTransform
{
    IObjInspect const* Ring;  // +0x00: the ring object
    Matrix Orient;            // +0x04: the "HpRightLane" hardpoint orientation; turned 180 degrees
                              //        about Y when LaneAction::bHpLeftLane is zero
    Vector Pos;               // +0x28: the "HpRightLane" hardpoint position, or "HpLeftLane"'s
                              //        when bHpLeftLane is zero
};
static_assert(sizeof(LaneRingTransform) == 0x34, "LaneRingTransform sizeof 0x34");
static_assert(offsetof(LaneRingTransform, Orient) == 0x04, "LaneRingTransform+0x04 Orient");
static_assert(offsetof(LaneRingTransform, Pos) == 0x28, "LaneRingTransform+0x28 Pos");

// LaneAction — tradelane transit action controller (0x51960 / 0x62c1220)
// Not exported by retail (no LaneAction name in its export table).
class LaneAction : public PhySys::Controller, public IAction
{
public:
    LaneAction(IObjInspect const* InEntranceRing, IObjInspect const* InExitRing, IObjRW* InTradelaneObj,
               bool bFastExit, float Speed);
    virtual ~LaneAction();

    // The watched tradelane traveller: Watchable is IObjRW's third base (+8), so retail's
    // `head ? head - 8 : 0` is this downcast. Retail re-derives it at every use.
    IObjRW* TradelaneObj() const;

    virtual char const* get_id() const override { return "LaneAction"; }

    // 062c13f0, IAction slot 1 (reached through the IAction sub-object at +0x10): the action
    // stays in the owner's ActionDB while LaneState is nonzero.
    virtual bool update(float Dt) override;

    // 062c1490: the ctor's last step -- picks the start state and ramp, takes the traveller out
    // of collisions and control, registers this controller and captures the start pose.
    void InitializeApproach();

    // 062c1880: fills OutXform from the ring's lane hardpoints.
    void BuildRingTransform(IObjInspect const* Ring, LaneRingTransform& OutXform);

    // 062c1660: projects the traveller onto the A.Pos -> B.Pos segment. *OutProgress is the
    // fraction along it; *OutResult gets A.Orient and the projected point. Retail returns AL = 1,
    // which its only caller (062c1c0f) ignores.
    void ProjectOntoSegment(LaneRingTransform const& A, LaneRingTransform const& B, float* OutProgress, Transform* OutResult);

    // 062c19d0, PhySys::Controller slot 4 (RET 0x8): the per-tick lane drive. Reads
    // EventSim->delta_time only.
    virtual void do_simulation_controller(IVP_Event_Sim* EventSim,
                                          IVP_U_Vector<IVP_Core>* CoreList) override;

    BaseWatcher TradelaneObjWatcher;  // +0x18  watches the tradelane object's Watchable (+8)
    IObjInspect const* EntranceRing;  // +0x20
    IObjInspect const* ExitRing;      // +0x24
    // +0x28 / +0x5c: the current leg. Built from EntranceRing / ExitRing by the ctor; at each
    // ring hop the end frame becomes the start frame and the end frame is rebuilt from the next
    // ring (LegEndXform.Ring is nulled when there is none).
    LaneRingTransform LegStartXform;  // +0x28 .. +0x5b
    LaneRingTransform LegEndXform;    // +0x5c .. +0x8f

    // +0x90 values. 4 is entered by request_exit, a damaged or missing next ring, the end of the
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
    unsigned int LaneState;           // +0x90
    unsigned char bExitFlag;          // +0x94: set with LANE_LEAVING; turns the pose while leaving

    unsigned char Field95;            // +0x95: zeroed by the ctor (062c1370), no reader in
                                      // 062c1220..062c242a (LaneAction is not exported)
    // +0x96: 1 when the ring after the entrance ring (traverse_rings forward) is the exit
    // ring. It is the direction for every later traverse_rings, and BuildRingTransform takes
    // the "HpLeftLane" position and turns the frame 180 degrees when it is zero.
    unsigned char bHpLeftLane;
    unsigned char bRingApproachValid; // +0x97: the ctor's bool (go_tradelane's bFastExit);
                                      // InitializeApproach starts at state 2 instead of 1
    float Speed;                      // +0x98: the ctor's float (go_tradelane's); no reader in
                                      // 062c1220..062c242a

    // +0x9c: the pose beamed onto the traveller every tick. Outside state 4 it is the
    // projection onto the current leg (ProjectOntoSegment); in state 4 the traveller's own
    // transform, turned by bExitFlag.
    Transform LanePose;

    // +0xcc / +0xd8: the traveller's position and orientation when InitializeApproach ran; the
    // position advances with the lane every tick, and both feed the state-1 entry blend.
    Vector CapturedShipPos;
    Quaternion CapturedShipOrient;

    // +0xe8: seconds since construction. +0xec: speed fraction (lane speed = 2500 * it).
    // +0xf0: the fraction the leaving ramp ends at.
    float TransitElapsed;
    float TransitRamp;
    float TransitRampTarget;

    // +0xf4: TransitRamp at the first state-4 tick (seeded while it is still 0.0f); the leaving
    // ramp's rate is (it - TransitRampTarget * 0.4) per second.
    float ExitRampStart;

    // +0xf8: byte zeroed by the ctor (062c1376), no reader in 062c1220..062c242a;
    // +0xf9..+0xfb are never written.
    unsigned char Opaque_F8[4];

    // 062c2300: state 4 with bExitFlag set.
    void request_exit();

    // 062c2350: leaves the lane -- state 0, controller unregistered, the traveller's control
    // exclusion cleared and collisions enabled, IObjAffect::stop_tradelane unless
    // bSkipStopTradelane, throttle 1.0.
    void stop(char bSkipStopTradelane = 0);
};

static_assert(sizeof(LaneAction) == 0xfc, "LaneAction sizeof 0xfc");
static_assert(offsetof(LaneAction, LegStartXform) == 0x28, "LaneAction+0x28 LegStartXform");
static_assert(offsetof(LaneAction, LegEndXform) == 0x5c, "LaneAction+0x5c LegEndXform");
static_assert(offsetof(LaneAction, LaneState) == 0x90, "LaneAction+0x90 LaneState");
static_assert(offsetof(LaneAction, bExitFlag) == 0x94, "LaneAction+0x94 bExitFlag");
static_assert(offsetof(LaneAction, Field95) == 0x95, "LaneAction+0x95 Field95");
static_assert(offsetof(LaneAction, bHpLeftLane) == 0x96, "LaneAction+0x96 bHpLeftLane");
static_assert(offsetof(LaneAction, bRingApproachValid) == 0x97, "LaneAction+0x97 bRingApproachValid");
static_assert(offsetof(LaneAction, Speed) == 0x98, "LaneAction+0x98 Speed");
static_assert(offsetof(LaneAction, LanePose) == 0x9c, "LaneAction+0x9c LanePose");
static_assert(offsetof(LaneAction, CapturedShipPos) == 0xcc, "LaneAction+0xcc CapturedShipPos");
static_assert(offsetof(LaneAction, CapturedShipOrient) == 0xd8, "LaneAction+0xd8 CapturedShipOrient");
static_assert(offsetof(LaneAction, TransitElapsed) == 0xe8, "LaneAction+0xe8 TransitElapsed");
static_assert(offsetof(LaneAction, TransitRamp) == 0xec, "LaneAction+0xec TransitRamp");
static_assert(offsetof(LaneAction, TransitRampTarget) == 0xf0, "LaneAction+0xf0 TransitRampTarget");
static_assert(offsetof(LaneAction, ExitRampStart) == 0xf4, "LaneAction+0xf4 ExitRampStart");
static_assert(offsetof(LaneAction, Opaque_F8) == 0xf8, "LaneAction+0xf8 Opaque_F8");

// Retail exports these two as namespace-scope constants (`3MB` == `float const`):
//   ?launch_coast_time@LaunchActionVars@@3MB  .rdata:0639e568  0.5f   (ordinal 3235)
//   ?launch_decel_time@LaunchActionVars@@3MB  .rdata:0639e564  2.5f   (ordinal 3236)
// LaunchAction's Start/update/Step read them from .rdata (062b0103, 062b02b0/02b6,
// 062b05ca..062b0614).
namespace LaunchActionVars
{
    extern COMMON_API float const launch_coast_time;
    extern COMMON_API float const launch_decel_time;
}

// LaunchAction — ship launch action controller (ctor FUN_062afda0). Bases IAction (0x08) +
// PhySys::Controller (0x10) + pub::AI::DirectiveCallback (0x04) = 0x1c bytes; the ctor
// stamps DirectiveCallback's vptr at +0x18 like the other two.
// Not exported by retail; only the two LaunchActionVars constants above are.
class LaunchAction : public IAction, public PhySys::Controller, public pub::AI::DirectiveCallback
{
public:
    LaunchAction(IObjRW* DockObj, CEqObj* BaseObj, int DockPortIndex);
    virtual ~LaunchAction();

    virtual char const* get_id() const override { return "Launch"; }

    // Retail FUN_062aff80 -- the synchronous "Start" step run once immediately after
    // construction (CShip::launch calls it right after ActionDB::add). Either
    // performs the immediate physical launch (enables collisions/control exclusion,
    // computes LaunchPos/LaunchOrient via CEqObj::launch_pos, registers the physics
    // controller) or, when BaseObj's TypeBits say the dock point isn't ready for an
    // immediate launch, queues an AI DirectiveLaunchOp instead and returns.
    void Start();

    // 0x062b0270, IAction slot 1 (PTR_LAB_0639e5a4). Does work only when LaunchFlags & 0x20
    // (the immediate physical launch); on the AI-directive path it just returns
    // !bUpdateComplete. See common_launchaction.cpp.
    virtual bool update(float Dt) override;

    // 0x062b01f0, DirectiveCallback slot 0 (PTR_FUN_0639e57c). Called by IBehaviorManager
    // when the DirectiveLaunchOp queued by Start() finishes: clears the docked object's
    // control exclusion, notifies the dock's IObjAffect (slot 28) with BaseObj->Id and sets
    // bUpdateComplete -- the only way an AI-directive LaunchAction leaves its ActionDB.
    virtual void OnDirectiveComplete(int CompletedBehavior, int DirectiveResult) override;

    // LAB_062b0560, PhySys::Controller slot 4. While LaunchFlags == 0x20, advances
    // CoastElapsed by the event's delta_time, eases the docked ship out along LaunchDir
    // toward LaunchPos and beams it there every tick (as JumpInAction's does).
    virtual void do_simulation_controller(IVP_Event_Sim* EventSim,
                                          IVP_U_Vector<IVP_Core>* CoreList) override;

    BaseWatcher DockObjWatcher;       // +0x1c  watches the launching object's Watchable (+8)
    CEqObj* BaseObj;                  // +0x24
    unsigned int LaunchFlags;         // +0x28  copy of BaseObj's CSimple::TypeBits (ctor); tested for bits 0x20 / 0x200100 in Start()
    int DockPortIndex;                // +0x2c  docking sphere for launch_pos and the launch op; forced to 1 by the ctor when LaunchFlags & 0x20
    // +0x30: advanced by do_simulation_controller; update() compares it with
    // launch_coast_time + launch_decel_time (3.0).
    float CoastElapsed;               // +0x30
    Vector LaunchPos;                 // +0x34  filled in by Start() via CEqObj::launch_pos plus a hardpoint offset
    Vector LaunchDir;                 // +0x40  cached forward column of LaunchOrient after Start() runs
    bool bNoDockingCamera;            // +0x4c  Start(): true when BaseObj's archetype has no docking camera
    bool bUpdateComplete;             // +0x4d  update(): true once the coast-elapsed threshold is reached or the dock watcher is gone; update() returns !bUpdateComplete
                                      // +0x4e .. +0x4f  alignment padding, never written
    Matrix LaunchOrient;              // +0x50  identity from the ctor, refined by CEqObj::launch_pos in Start()
    float CoastTimer;                 // +0x74  Start(): LaunchActionVars::launch_coast_time (0.5) * 80.0
};

static_assert(sizeof(LaunchAction) == 0x78, "LaunchAction sizeof 0x78");
static_assert(offsetof(LaunchAction, DockObjWatcher) == 0x1c, "LaunchAction+0x1c watcher");
static_assert(offsetof(LaunchAction, BaseObj) == 0x24, "LaunchAction+0x24 BaseObj");
static_assert(offsetof(LaunchAction, DockPortIndex) == 0x2c, "LaunchAction+0x2c DockPortIndex");
static_assert(offsetof(LaunchAction, LaunchPos) == 0x34, "LaunchAction+0x34 LaunchPos");
static_assert(offsetof(LaunchAction, LaunchOrient) == 0x50, "LaunchAction+0x50 LaunchOrient");
static_assert(offsetof(LaunchAction, CoastTimer) == 0x74, "LaunchAction+0x74 CoastTimer");

// JumpInAction — hyperspace jump-in action controller (0x52d40). Retail inlines the whole
// constructor into CShip::jump_in (no separate ctor call site).
// Its Controller vtable (PTR_core_is_going_to_be_deleted_event_0639e680) slot 4 is
// LAB_062afbe0, the do_simulation_controller override: an eased approach toward JumpPos
// over JumpDuration seconds, not an instant teleport.
// Not exported by retail (no JumpInAction name in its export table).
class JumpInAction : public IAction, public PhySys::Controller
{
public:
    JumpInAction(IObjRW* JumpObj, Vector const& Pos, Matrix const& Orient, float Duration);
    virtual ~JumpInAction();

    virtual char const* get_id() const override { return "JumpIn"; }
    virtual bool update(float Dt) override;

    // LAB_062afbe0, PhySys::Controller slot 4; Dt is the event's delta_time.
    virtual void do_simulation_controller(IVP_Event_Sim* EventSim,
                                          IVP_U_Vector<IVP_Core>* CoreList) override;

    BaseWatcher JumpObjWatcher;       // +0x18  watches the jumping object's Watchable (+8)
    float JumpElapsed;                // +0x20  elapsed-time accumulator for do_simulation_controller's ease-in
    float JumpDuration;               // +0x24  seconds of the eased approach (the ctor's float)

    float JumpApproachBudget;         // +0x28  JumpDuration * 2000.0f; ease-out distance budget
    Matrix JumpOrient;                // +0x2c
    Vector JumpPos;                   // +0x50
    float Field5c;                    // +0x5c  retail constant 1500.0f; no reader found
    float Field60;                    // +0x60  retail constant 10.0f; no reader found
    bool bJumpComplete;               // +0x64  zeroed by the ctor, set by do_simulation_controller, polled by update(); +0x65..+0x67 padding
};

static_assert(sizeof(JumpInAction) == 0x68, "JumpInAction sizeof 0x68");
static_assert(offsetof(JumpInAction, JumpObjWatcher) == 0x18, "JumpInAction+0x18 watcher");
static_assert(offsetof(JumpInAction, JumpDuration) == 0x24, "JumpInAction+0x24 JumpDuration");
static_assert(offsetof(JumpInAction, JumpApproachBudget) == 0x28, "JumpInAction+0x28 JumpApproachBudget");
static_assert(offsetof(JumpInAction, JumpOrient) == 0x2c, "JumpInAction+0x2c JumpOrient");
static_assert(offsetof(JumpInAction, JumpPos) == 0x50, "JumpInAction+0x50 JumpPos");
static_assert(offsetof(JumpInAction, Field5c) == 0x5c, "JumpInAction+0x5c");
static_assert(offsetof(JumpInAction, Field60) == 0x60, "JumpInAction+0x60");
