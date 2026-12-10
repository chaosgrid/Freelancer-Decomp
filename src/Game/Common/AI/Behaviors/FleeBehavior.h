// CFleeBehavior: the AI behavior that breaks off an engagement and runs.
//
// Holds a CDirectiveGotoOp and a CDirectiveDockOp to restore its delegates' directives. The
// original's debug strings name three of its methods (Perform, deactivate, event_handler).
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FleeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/PubAI.h"

#include <cstddef>

class CFleeBehavior : public CBehavior  // retail: FleeBehavior
{
public:
    // The argument is the behavior type id (4, "Flee").
    explicit CFleeBehavior(int inTypeID);
    ~CFleeBehavior() override;

    // Only binds the context.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Re-reads the three delegates out
    // of the manager's dispatch table; if a flee is running (m_FleeActive), re-arms whichever
    // delegate it drives through that delegate's OnEngage.
    void OnEngage() override;

    // Same delegate refresh; with m_FollowFleeingTarget set, m_FormationDelegate's OnDisengage;
    // otherwise the mode-selected delegate's OnDisengage and, if the manager's current
    // directive is the delegate's own kind and m_HasSavedDirective says Perform took a copy of
    // it, the copied op is handed back through the delegate's OnApplyDirective.
    void OnDisengage() override;

    // The argument is unread.
    // The flee evaluation: hull+shield ratio against the personality's flee threshold,
    // the target manager's hostile power ratio against a per-level table, and the "flee
    // when no ready weapon" switch. Returns BEHAVIOR_READINESS_SELECT (flee) or
    // BEHAVIOR_READINESS_NOT_READY, or BEHAVIOR_READINESS_DISABLED when m_Disabled is set; the
    // value is also stored in m_Readiness.
    int OnEvaluateReadiness(float unused) override;

    // The original's "FleeBehavior::Perform()".
    int Perform();
    int OnUpdate() override { return Perform(); }

    // The original's "FleeBehavior::event_handler()". Same delegate refresh, then passes the
    // event to the active delegate's OnEvent.
    void OnEvent(BehaviorManagerEvent const* event) override;

private:
    // The delegate refresh OnEngage, OnDisengage, OnEvaluateReadiness and OnEvent begin with:
    // m_GotoDelegate is the manager's dispatch table entry 2 (Goto), m_DockDelegate entry 7
    // (Dock), m_FormationDelegate entry 10 (Formation).
    void RefreshDelegates();

public:

private:
    // "A flee is running": Perform latches it on the first tick and clears it when the
    // delegate finishes; OnEvaluateReadiness sets it when the leader's own manager is fleeing.
    unsigned char m_FleeActive;
    // The FleeReason handed to the content callback: ctor FLEE_REASON_OTHER;
    // OnEvaluateReadiness writes FLEE_REASON_LEADER_FLEEING, FLEE_REASON_DAMAGED,
    // FLEE_REASON_TOUGH or FLEE_REASON_NO_WEAPONS.
    int m_FleeReason;
    // The FleeDestinationType Perform got back: FLEE_DEST_OBJECT and FLEE_DEST_POINT drive the
    // goto delegate, FLEE_DEST_DOCK the dock delegate.
    int m_FleeDestType;
    // OnEvaluateReadiness sets it when the leader is itself fleeing; then m_FormationDelegate
    // is the delegate.
    unsigned char m_FollowFleeingTarget;
    CBehavior* m_GotoDelegate;         // The manager's dispatch table entry 2, a CGotoBehavior.
    CBehavior* m_DockDelegate;         // The manager's dispatch table entry 7, a CDockBehavior.
    CBehavior* m_FormationDelegate;         // Dispatch table entry 10, a CFormationBehavior.
    // Perform sets it when the current directive is the delegate's own kind and it copied that
    // directive's op.
    unsigned char m_HasSavedDirective;

    pub::AI::CDirectiveGotoOp m_GotoOp;
    pub::AI::CDirectiveDockOp m_DockOp;
};
