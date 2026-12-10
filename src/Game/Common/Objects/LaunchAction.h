// CLaunchAction and CJumpInAction, the launch from a dock and the arrival through a jump hole.
//
// Retail: Common.dll, classes CLaunchAction and CJumpInAction.

#pragma once

#include "Common/ActionDB.h"

// The ship launch controller: takes a ship out of a dock, either by moving it out from the
// launch point (a docking ring) or through an AI launch directive. Not exported by the
// original; only the two LaunchActionVars constants are.
class CLaunchAction : public IAction, public PhySys::CController, public pub::AI::CDirectiveCallback
{
public:
    CLaunchAction(IObjRW* dockObj, CEqObj* baseObj, int dockPortIndex);
    virtual ~CLaunchAction();

    virtual char const* GetID() const override { return "Launch"; }

    // The synchronous "Start" step run once immediately after
    // construction (CShip::Launch calls it right after adding the action to the ActionDB).
    // Either performs the immediate physical launch (enables collisions/control exclusion,
    // computes m_LaunchPos/m_LaunchOrient via CEqObj::LaunchPos, registers the physics
    // controller) or, when m_BaseObj's type says the dock point isn't ready for an
    // immediate launch, queues an AI CDirectiveLaunchOp instead and returns.
    void Start();

    // Does work only when m_LaunchFlags has OBJ_DOCKING_RING (the immediate physical
    // launch); on the AI-directive path it just returns !m_UpdateComplete. See
    // LaunchAction.cpp.
    virtual bool Update(float dt) override;

    // Called by IBehaviorManager when the CDirectiveLaunchOp queued by Start() finishes:
    // clears the docked object's control exclusion, calls the dock's
    // IObjAffect::LaunchComplete with m_BaseObj's ID and sets m_UpdateComplete -- the only way
    // an AI-directive CLaunchAction leaves its ActionDB.
    virtual void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    // The PhySys controller's per-tick drive. While m_LaunchFlags == OBJ_DOCKING_RING,
    // advances m_CoastElapsed by the event's delta_time, eases the docked ship out along
    // m_LaunchDir toward m_LaunchPos and beams it there every tick (as CJumpInAction's does).
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

private:
    BaseWatcher m_DockObjWatcher;       // watches the launching object's CWatchable
    CEqObj* m_BaseObj;
    // A copy of m_BaseObj's type (constructor); Start() tests it for OBJ_DOCKING_RING and
    // OBJ_STATION | OBJ_CAPITAL.
    unsigned int m_LaunchFlags;
    // The docking sphere for LaunchPos and the launch op; forced to 1 by the constructor for a
    // docking ring.
    int m_DockPortIndex;
    // Advanced by do_simulation_controller; Update() compares it with
    // LAUNCH_COAST_TIME + LAUNCH_DECEL_TIME (3.0).
    float m_CoastElapsed;
    Vector m_LaunchPos;                 // filled in by Start() via CEqObj::LaunchPos plus a hardpoint offset
    Vector m_LaunchDir;                 // cached forward column of m_LaunchOrient after Start() runs
    bool m_NoDockingCamera;            // Start(): true when m_BaseObj's archetype has no docking camera
    // Update(): true once the coast-elapsed threshold is reached or the dock watcher is gone;
    // Update() returns !m_UpdateComplete.
    bool m_UpdateComplete;
    Matrix m_LaunchOrient;              // identity from the constructor, refined by CEqObj::LaunchPos in Start()
    float m_CoastTimer;                 // Start(): LAUNCH_COAST_TIME (0.5) * LAUNCH_SPEED (80)
};

// The hyperspace jump-in controller: an eased approach toward m_JumpPos over m_JumpDuration
// seconds, not an instant teleport. The original inlines the whole constructor into
// CShip::JumpIn. Not exported by the original.
class CJumpInAction : public IAction, public PhySys::CController
{
public:
    CJumpInAction(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration);
    virtual ~CJumpInAction();

    virtual char const* GetID() const override { return "JumpIn"; }
    virtual bool Update(float dt) override;

    // The PhySys controller's per-tick drive; dt is the event's delta_time.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

private:
    // The unused members of the original are left out, as noted below.
    BaseWatcher m_JumpObjWatcher;       // watches the jumping object's CWatchable
    float m_JumpElapsed;                // elapsed-time accumulator for do_simulation_controller's ease-in
    float m_JumpDuration;               // seconds of the eased approach (the constructor's duration)

    float m_JumpApproachBudget;         // m_JumpDuration * 2000.0f; ease-out distance budget
    Matrix m_JumpOrient;
    Vector m_JumpPos;
    // The original has a float here that the constructor sets to 1500.0f; nothing reads it.
    // The original has a float here that the constructor sets to 10.0f; nothing reads it.
    bool m_JumpComplete;               // zeroed by the constructor, set by do_simulation_controller, polled by Update()
};
