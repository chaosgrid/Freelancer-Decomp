// CBaseFollowerBehavior: the shared base of CFormationBehavior and CFollowBehavior, which keeps
// the ship in station on a watched leader with five ideas.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BaseFollowerBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/MatchThrottle2Idea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/BreakAwayIdea.h"

#include <cstddef>

// The shared base of CFormationBehavior and CFollowBehavior. Its OnUpdate is the per-tick body of
// the whole subtree; the subclasses supply the steering and the leader-relative offset through
// the pure virtuals, all of which both of them override.
class CBaseFollowerBehavior : public CBehavior  // retail: BaseFollowerBehavior
{
public:
    explicit CBaseFollowerBehavior(int inTypeID);
    ~CBaseFollowerBehavior() override;

    CBaseFollowerBehavior(CBaseFollowerBehavior const&) = delete;
    CBaseFollowerBehavior& operator=(CBaseFollowerBehavior const&) = delete;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    void OnEngage() override;
    void OnDisengage() override;
    // Pure in this class, also where CBehavior has a body; both subclasses override them.
    int OnEvaluateReadiness(float value) override = 0;
    EvaluateResult Evaluate(unsigned int context) override = 0;
    // The per-tick body of the whole subtree; no subclass overrides it.
    int OnUpdate() override;
    void PostUpdate() override;
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override = 0;
    // Does nothing.
    void SetAfterburner(bool on) override { (void)on; }
    void SlideStrafeBurst(StrafeDir dir) override;
    bool AllowHeadTracking() override { return false; }
    // The argument is the id of the object that left the system.
    void OnObjectLeftSystem(unsigned int leftID) override;
    // The argument is the manager's BehaviorManagerEvent.
    void OnEvent(BehaviorManagerEvent const* event) override;
    // Added by this class and pure here; OnUpdate is their only caller.
    virtual void UpdateFollowerSteering() = 0;
    virtual Vector GetRotatedOffset() = 0;

    // Keep the throttle on commit (here and in m_MatchThrottle), then m_Move's fly-through stop.
    void KeepThrottleAndFlyThrough();

protected:
    // OnUpdate's formation-exit manoeuvre, run with m_DeltaTime. Switches on the personality's
    // FormationExitMode; any other value does nothing.
    void UpdateTickPayload(float delta);

    // The ship being followed. OnUpdate re-points it every tick from the formation-leader state;
    // CFormationBehavior also sets it in OnEvaluateReadiness and UpdateFollowerSteering,
    // CFollowBehavior in OnApplyDirective from the directive op.
    BaseWatcher m_LeadWatcher;
    CMatchThrottle2Idea m_MatchThrottle;
    CFaceIdea m_Face;
    CMoveIdea m_Move;
    CBreakAwayIdea m_BreakAway;
    CAfterburnerIdea m_Afterburner;
    // The manager's own Dock (m_BehaviorDispatchTable[7]) and Goto (m_BehaviorDispatchTable[2])
    // behaviors, captured by OnEngage. OnUpdate drives them as child behaviors the way the
    // manager does: it hands down its m_DeltaTime and calls their OnEngage, OnDisengage,
    // OnUpdate and OnApplyDirective.
    CBehavior* m_DockDelegate;
    CBehavior* m_GotoDelegate;
    unsigned char m_LeftTradeLane;      // OnEvent sets it when the owner left a trade lane
    unsigned char m_InTradeLane;        // GoTradelane accepted the leader's lane order (returned 0)
    unsigned char m_DockDelegateActive; // m_DockDelegate is running
    // OnEngage sets it for a player owner; OnUpdate's one catch-up goto to a distant, slow
    // leader runs while it is set and clears it.
    unsigned char m_PlayerCatchUp;
    unsigned char m_GotoDelegateActive; // m_GotoDelegate is running
    // The leader left through a gate (its exit gate id consumed); OnUpdate then returns busy.
    unsigned char m_LeaderLeftSystem;
    // The original has an int here that OnEngage() zeroes; nothing reads it.
    // Restored into m_MatchThrottle's m_KeepThrottleOnCommit after CFollowBehavior's forced Commit.
    unsigned char m_KeepThrottleOnCommit;
    // CFormationBehavior: the owner's GetFormationOffset (OnEngage, UpdateFollowerSteering);
    // CFollowBehavior: the follow offset its OnApplyDirective copies from the directive op.
    Vector m_FollowOffset;
    // The original has an int here that OnDisengage() zeroes; nothing reads it.
};
