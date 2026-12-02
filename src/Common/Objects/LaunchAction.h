// CLaunchAction and CJumpInAction, the launch from a dock and the arrival through a jump hole.
//
// Retail: Common.dll, classes CLaunchAction and CJumpInAction.

#pragma once

#include "Common/ActionDB.h"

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
