// CGotoBehavior: the AI behavior that flies to a point, and the base of CFreeFlightBehavior.
//
// Holds a CMoveIdea, a CFaceIdea, a CSplineMoveIdea, a ProximityWatcher and a
// CDirectiveGotoOp.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class GotoBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/PubAI.h"
#include "Common/AISteer.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/SplineMoveIdea.h"
#include "ProximityWatcher.h"

#include <cstddef>

class CGotoBehavior : public CBehavior  // retail: GotoBehavior
{
public:
    // The argument is the behavior type id (2, "Goto").
    explicit CGotoBehavior(int inTypeID);
    ~CGotoBehavior() override;

public:
    void SetWaitForFace(unsigned char value) { m_WaitForFace = value; }

protected:
    struct LayoutCheck;

    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CSplineMoveIdea m_SplineMove;

    // The steering triple SetDirection writes: -dir.y and -dir.x scaled by 1/turn sensitivity
    // and clamped to [-1, 1], then -dir.z. Zeroed by ctor.
    Vector m_SteerAxis;
    // A throttle. SetThrottle stores its argument here and SetCruise / OnEngage copy
    // m_MaxThrottle into it. Zeroed by ctor.
    float m_UserThrottle;
    // SetCruise() state (CFreeFlightBehavior::OnEngage: the owner's IsCruiseActive); the player
    // cruises only while set.
    unsigned char m_UserCruise;
    // Ctor 1. EngageEngine() state; a player goto with it clear switches the engine off.
    unsigned char m_UserEngineOn;
    // SetDirection() set path: Update faces m_SteerAxis and moves along the own heading.
    unsigned char m_SteerAxisSet;
    // Ctor 0, SetThrottle() and CFreeFlightBehavior's constructor set 1; nothing reads it.
    unsigned char m_Flag2eb;
    // BrakeReverse() state (CFreeFlightBehavior::OnEngage: owner throttle < 0); a player goto
    // then reverses.
    unsigned char m_BrakeReverse;
    // The original has a float here that the constructor sets to 1.5f; nothing reads it.
    // GOTO_KIND_NONE from the ctor; OnApplyDirective mirrors m_GotoOp.GotoKind into it.
    int m_GotoKind;
    // Lead point. OnApplyDirective's spline case copies m_Spline.P2 here; Update mirrors other
    // points into it.
    Vector m_ActiveTargetPos;
    // The goto destination point. OnApplyDirective's GOTO_KIND_POINT case copies
    // m_GotoOp.Destination here; CFreeFlightBehavior::OnEngage sets all three to 1e6f.
    // The ctor zeroes them.
    Vector m_Destination;
    BaseWatcher m_DestinationWatcher;      // Zeroed by ctor; the destructor unwatches it.
    ICRSplineSegment m_Spline;    // The curve GOTO_KIND_SPLINE flies.
    float m_ArrivalRange;             // Ctor 200.0f.
    float m_MaxSpeed;               // Ctor -1.0f; OnApplyDirective: m_GotoOp.MaxSpeed.
    float m_MaxThrottle;                // Ctor 1.0f.
    // Update: (clearance > 1750.0f), taken once per goto; the cruise wish when not forced.
    unsigned char m_FarEnoughToCruise;
    // Ctor/OnEngage 1: Update takes the 1750.0f cruise-range test once, then clears it.
    unsigned char m_CruiseRangePending;
    unsigned char m_FlyThrough;          // Zeroed by ctor. OnApplyDirective: m_GotoOp.FlyThrough.
    // The original has a byte here that SetContext sets to 1 and OnApplyDirective to the
    // goto op's Field59; nothing reads it.
    // m_Move runs in cruise mode; Update switches the CMoveIdea mode when the cruise wish
    // differs.
    unsigned char m_Cruising;
    unsigned char m_Flag369;          // Zeroed by ctor and OnEngage; nothing reads it.
    unsigned char m_GotoCruise;     // Zeroed by ctor; m_GotoOp.GotoCruise, forces cruise on.
    unsigned char m_GotoNoCruise;   // Zeroed by ctor; m_GotoOp.GotoNoCruise, forces cruise off.
    // Ctor/OnEngage 1; CDockBehavior clears it on its pilot. While clear the face counts as
    // done.
    unsigned char m_WaitForFace;

    // The same proximity watcher CDockBehavior embeds. Its zone flags gate arrival
    // (PROX_ZONE_NEAR).
    ProximityWatcher m_ProxWatcher;
    pub::AI::CDirectiveGotoOp m_GotoOp;

public:
    // ------------------------------------------------------------------
    // Methods
    // ------------------------------------------------------------------

    // Returns the update result (BEHAVIOR_UPDATE_RUNNING, _FINISHED or _ABORTED), also stored
    // in m_UpdateResult. See GotoBehavior.cpp.
    int Update();

    // IBehaviorManager::UpdateBehaviorTick calls this each tick.
    int OnUpdate() override { return Update(); }

    // ---- Overrides (bodies in GotoBehavior.cpp).
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    void OnEngage() override;
    void OnDisengage() override;
    int OnEvaluateReadiness(float value) override;
    EvaluateResult Evaluate(unsigned int context) override;
    // Applies a pub::AI::CDirectiveGotoOp (copied into m_GotoOp) and dispatches on its
    // GotoKind.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    // Not virtual: copies m_GotoOp to *out and returns whether
    // BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED is set. Only CFleeBehavior::Perform calls it.
    bool CopyGotoOp(pub::AI::CDirectiveGotoOp* out) const;
    bool AllowUserSteering() override { return true; }
    void SetDirection(Vector const& dir) override;
    void SetThrottle(float throttle) override;
    void SetCruise(bool on) override;
    void BrakeReverse(bool on) override;
    void OnObjectLeftSystem(unsigned int leftID) override;
    IObjRW const* GetTarget() override;

private:
    // ---- The steps of Update (GotoBehavior.cpp).
    int RunTick();
    float ChooseThrottle(AITarget* self) const;
    int EndGoto(int result);
    bool SteerTowardPoint(AITarget* self, float clearance);
    int EndWithLostDestination(AITarget* self);
    bool IsDestinationMoving() const;
    bool SteerTowardObject(AITarget* self, float clearance);
    int FlySpline(float throttle);
    int FlyWithIdeas(AITarget* self, float throttle, float clearance);
    unsigned char ChooseCruise(AITarget* self, float clearance);
    void ApplyFormationEnvelope(float& throttle, unsigned char& cruise);
    bool IsTetherCruising() const;
    void SwitchCruiseMode(unsigned char cruise);
    float CapThrottleForTether(float throttle, bool tetherCruise);
    int RunMoveIdea(AITarget* self, float throttle);
    bool WaitsForTether() const;
};

struct CGotoBehavior::LayoutCheck
{
    static_assert(offsetof(CGotoBehavior, m_Move) == 0x2c, "CGotoBehavior::Move offset");
    static_assert(offsetof(CGotoBehavior, m_Face) == 0xa4, "CGotoBehavior::Face offset");
};
