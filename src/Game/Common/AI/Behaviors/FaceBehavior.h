// CFaceBehavior: the AI behavior that points the ship at its target, the engine-kill and
// coast-and-face maneuver tuned by the personality's EngineKillParams.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FaceBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

#include <cstddef>

#include "Common/DirectiveOps.h"

class SystemManager;

class CFaceBehavior : public CBehavior  // retail: FaceBehavior
{
public:
    // The argument is the behavior type id (15, "Face").
    explicit CFaceBehavior(int inTypeID);

    // Clears the watchers of m_Face, m_Move and m_TargetWatcher.
    ~CFaceBehavior() override;

    // Binds the context; on success binds m_Face and m_Afterburner (not m_Move), then
    // queries the owner's turn rate through Behavior_GetAngularSpeedXY and drops the result.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // CBehavior::OnEngage, zeroes m_LockedOn, m_EngineKillStateElapsed, m_FaceAxisSet,
    // m_FaceAxisX/Y/Z and m_AfterburnerElapsed, disallows avoidance and switches the engine on
    // unless m_KillEngine is set.
    void OnEngage() override;

    // Clears m_TargetWatcher unless BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED is set; Commit() on m_Face
    // and m_Afterburner (afterburner off); then CBehavior::OnDisengage.
    void OnDisengage() override;

    // The argument is unread. Fast path: BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED, FACE_KIND_OBJECT
    // and a live m_TargetWatcher give BEHAVIOR_READINESS_WEIGHTED (or DISABLED). Otherwise
    // watches the closest hostile and runs the gate checks; see the .cpp.
    int OnEvaluateReadiness(float unused) override;

    // EVAL_SKIP when g_PlayerTrailAvailable is false; otherwise hands the owner's GetTarget()
    // to the ship's target manager (RetargetOwner) and returns EVAL_BLOCKED.
    EvaluateResult Evaluate(unsigned int context) override;

    // The engine-kill manoeuvre; see the .cpp.
    int Update();

    // IBehaviorManager::UpdateBehaviorTick calls this each tick.
    int OnUpdate() override { return Update(); }

    // Reads the CDirectiveFaceOp's KillEngine and Mode into m_KillEngine and m_TargetKind:
    // FACE_KIND_OBJECT watches the op's target; FACE_KIND_POINT copies the face point into
    // m_TargetPosition; FACE_KIND_ORIENTATION copies the orientation into m_Orientation;
    // FACE_KIND_AHEAD only sets the flag. Accepted kinds set BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED
    // and return true; a null directiveOp, an unknown kind or a dead watch clears it and
    // returns false.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    // For FACE_KIND_OBJECT the gate is |offset|^2 > 0.0f, strictly greater. On the set path
    // m_FaceAxisSet = 1, m_FaceAxisX = -offset.y, m_FaceAxisY = -offset.x,
    // m_FaceAxisZ = offset.z; then, when IBehaviorManager::GetTurnSensitivityFactor() is
    // strictly greater than 0, m_FaceAxisX and m_FaceAxisY are divided by it, and each is
    // clamped to [-1, 1].
    void SetDirection(Vector const& offset) override;

    // An abort request Update()'s
    // entry guard consumes; the throttle argument is unread.
    void SetThrottle(float throttle) override;

    // Ignores the afterburner request.
    void SetAfterburner(bool on) override { (void)on; }

    // Clears m_TargetWatcher when its object's GetID() is leftID.
    void OnObjectLeftSystem(unsigned int leftID) override;

    // m_TargetWatcher's object, or null.
    IObjRW const* GetTarget() override;

    // m_TargetWatcher's object, or null; the non-virtual helper Update() uses.
    IObjRW* GetWatchedRawBlock() const;

public:

private:
    // Zeroed by ctor; written by OnApplyDirective() from the op's Mode.
    FaceKind m_TargetKind;
    BaseWatcher m_TargetWatcher;        // Zeroed by ctor; the dtor clears it.
    Matrix m_Orientation;        // OnApplyDirective copies it for FACE_KIND_ORIENTATION.
    Vector m_TargetPosition;      // OnApplyDirective copies it for FACE_KIND_POINT.

    // Unlike the sibling behaviors, SetContext/OnDisengage never call it; only the dtor
    // clears its watcher.
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    // Bound in SetContext; committed in OnDisengage and Update, updated in Update.
    CAfterburnerIdea m_Afterburner;
    // SetDirection() set path: Update faces m_FaceAxisX/Y/Z instead of the target; OnEngage
    // clears it.
    unsigned char m_FaceAxisSet;
    // Zeroed by ctor/OnEngage(). SetDirection() writes -offset.y (pre-clamp) on the set path.
    float m_FaceAxisX;
    // Zeroed by ctor/OnEngage(). SetDirection() writes -offset.x (pre-clamp) on the set path.
    float m_FaceAxisY;
    // Zeroed by ctor/OnEngage(). SetDirection() writes offset.z (unclamped, unnegated) on the
    // set path.
    float m_FaceAxisZ;
    // Set to 1 by ctor. OnApplyDirective() overwrites it from the op's KillEngine; OnEngage()
    // and Update switch the engine on only while it is clear.
    unsigned char m_KillEngine;
    // Zeroed by ctor/OnEngage(). Set when the target is within pi/16; then EngineKillFaceTime
    // runs.
    unsigned char m_LockedOn;
    // Seconds the current engine-kill state has been held, compared against EngineKillParams'
    // EngineKillSearchTime / EngineKillFaceTime. Zeroed by ctor/OnEngage().
    float m_EngineKillStateElapsed;
    // The original has a float here that SetContext() sets to the owner's turn rate; nothing reads it.
    // The original has a float here that the constructor sets to 0.9f; nothing reads it.
    // Set by SetThrottle(); Update consumes it and finishes with BEHAVIOR_UPDATE_FINISHED.
    unsigned char m_ThrottleRequested;
    // Seconds spent turning toward the target while the bearing is still wide, capped by
    // EngineKillParams.EngineKillAfterburnerTime. Zeroed by ctor/OnEngage().
    float m_AfterburnerElapsed;
};
