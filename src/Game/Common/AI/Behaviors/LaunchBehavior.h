// CLaunchBehavior: the AI launch (catapult) behavior, never issued as a named directive.
//
// Holds a CMoveIdea and a CFaceIdea. The behavior descriptor table row for launches has an
// empty name, so no named directive can ask for it.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LaunchBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

#include <cstddef>

// CLaunchBehavior::m_LaunchState, the state Update steps through.
enum LaunchState
{
    LAUNCH_STATE_NONE = 0,           // the ctor value, until Engage
    LAUNCH_STATE_DWELL = 1,          // waits m_LaunchDwellDuration in the bay
    LAUNCH_STATE_PLAN_APPROACH = 2,   // ComputeLaunchApproachTransform (the dock hardpoints)
    LAUNCH_STATE_AWAIT_PORT = 3,      // m_DockPortIndex >= 0 starts the launch sequence, -1 retries, -2 gives up
    LAUNCH_STATE_EXIT_BAY = 4,        // flies out through m_DockPoint1
    LAUNCH_STATE_FLY_OUT = 5,         // flies to m_DockPoint2; leaves, or turns around when m_FlipHeadingOnExit
    LAUNCH_STATE_TURN_AROUND = 6,     // faces m_LaunchBasis, then leaves
};

class CLaunchBehavior : public CBehavior  // retail: LaunchBehavior
{
public:
    // inTypeID is the behavior type id (BEHAVIOR_LAUNCH), forwarded to CBehavior's constructor.
    explicit CLaunchBehavior(int inTypeID);
    ~CLaunchBehavior() override;

    // BindContext; false returns false. Otherwise binds m_Move (and sets its mode to
    // MOVE_MODE_ENGINE) and m_Face to the owner, m_SysMgr and the manager, and sets
    // m_LaunchTimeout to 15 seconds for a player ship, 60 for an NPC.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // CBehavior::OnEngage; records m_SystemID and the launch target's m_TargetType, drops the
    // shield, m_LaunchState = LAUNCH_STATE_DWELL, clears m_StraightLaunch and both elapsed
    // times, avoidance off.
    void Engage();

    // m_Move.Commit(), m_Face.Commit(), CBehavior::OnDisengage, shield back on, avoidance on,
    // BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED cleared and BEHAVIOR_FLAG_DISENGAGE_REQUESTED set, then
    // SetDirectiveResult(BEHAVIOR_LAUNCH, DIRECTIVE_RESULT_COMPLETED) on m_BehaviorMgr.
    void Disengage();

    // BEHAVIOR_READINESS_SELECT while BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED is set and the last
    // update neither finished nor aborted, BEHAVIOR_READINESS_DISABLED when m_Disabled is set,
    // else BEHAVIOR_READINESS_NOT_READY. Stored in m_Readiness and returned.
    int SetModeFromFlags();

    // Looks up the op's LaunchObjectID through m_SysMgr's timer table and re-points
    // m_TargetWatcher when the object differs; copies the op's DockPortIndex. With a launch
    // target, sets BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED and BEHAVIOR_UPDATE_RUNNING and returns
    // true; otherwise clears the flag and returns false.
    bool ApplyDirective(pub::AI::CDirectiveLaunchOp const* op);

    // Guards (a system change finishes, m_TotalLaunchElapsed > m_LaunchTimeout aborts), time
    // accumulation and the m_LaunchState dispatch, whose work is in the helpers below.
    // LAUNCH_STATE_FLY_OUT rotates m_LaunchBasis by pi in the (x, z) plane behind a
    // dot-vs-zero gate. See the .cpp.
    int Update();

    // Called by IBehaviorManager::UpdateBehaviorTick.
    int OnUpdate() override { return Update(); }

    // The readiness argument is unused.
    void OnEngage() override { Engage(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override
    { return ApplyDirective(static_cast<pub::AI::CDirectiveLaunchOp const*>(directiveOp)); }

private:
    // The current system's id: m_ObjectDB->GetZoneDB()->GetID().
    unsigned FetchSystemID() const;
    static IObjRW* FindLaunchObject(SystemManager* sysMgr, pub::AI::CDirectiveLaunchOp const* op); // ApplyDirective()'s own lookup

    // ---- Update() helpers. ----

    // IsPlayer() on the self target.
    bool IsSelfPlayer();

    // LAUNCH_STATE_PLAN_APPROACH: reads the launch target's dock hardpoints (GetDockHardpoints)
    // into m_DockMount/m_DockMountBasis (xformA), m_DockPoint1/m_DockPoint1Basis (xformB) and
    // m_DockPoint2/m_LaunchBasis (xformC). When m_OwnerContext->GetHardpoint("hpmount", ...)
    // succeeds, m_LaunchOffset is the hardpoint offset rotated into the owner's frame
    // (TransposeTransform) and becomes m_Move's offset.
    void ComputeLaunchApproachTransform();
    // LAUNCH_STATE_AWAIT_PORT: re-reads the dock hardpoints, sets m_StraightLaunch from three
    // alignment dot products and special-cases the terminal type (m_HalfThrottleOnExit,
    // m_FlipHeadingOnExit, pi rotation of the three bases). Returns false only when the
    // watcher target is gone; the only caller ignores it.
    bool StartLaunchSequence();
    // CMoveIdea::SetArrivalRange on m_Move.
    void SetApproachSpeedParam(float value);
    // CMoveIdea::SetMode on m_Move.
    void ReleaseApproachStep(int flag);
    // CMoveIdea::SetPosition on m_Move.
    void SetApproachOffset(Vector const* offsetVector);
    // CFaceIdea::CopyBasisFrom on m_Face: the 3x3 basis is copied in from the caller.
    // LAUNCH_STATE_EXIT_BAY, LAUNCH_STATE_FLY_OUT and LAUNCH_STATE_TURN_AROUND.
    void PushApproachBasisToSubObjectB(void const* srcVectorBlock);
    // CMoveIdea::SetThrottleScale on m_Move.
    void SetApproachThrottleScale(float scale);
    // CMoveIdea::SetStopStyle on m_Move.
    void SetApproachMode(int mode);

    // CBaseIdea::Update / CBaseIdea::Commit on either idea.
    int TickSubObject(CBaseIdea* subObject, float deltaTime);
    void ReleaseSubObject(CBaseIdea* subObject);
    // CFaceIdea::SetFacingTolerance on m_Face; LAUNCH_STATE_TURN_AROUND passes pi/8.
    void SetHardpointCone(float angle);
    // The engine throttle through m_SysMgr->Thrust; LAUNCH_STATE_FLY_OUT, when
    // m_HalfThrottleOnExit is set.
    void AdjustNavHelperThrottle(float value);


public:
private:
    CMoveIdea m_Move;
    CFaceIdea m_Face;

    LaunchState m_LaunchState;
    // The launch target. Cleared by the destructor.
    BaseWatcher m_TargetWatcher;
    // Engage(): the current system's id; Update() finishes when it changes.
    unsigned m_SystemID;
    // Engage(): GetObjectTypeOrZero of the launch target.
    unsigned m_TargetType;
    // Copied from the CDirectiveLaunchOp's DockPortIndex.
    int m_DockPortIndex;
    unsigned char m_StraightLaunch;      // Cleared by Engage().
    // 3.5 seconds; LAUNCH_STATE_DWELL ends once m_LaunchDwellElapsed exceeds it.
    float m_LaunchDwellDuration;
    // The dwell time so far. Cleared by Engage().
    float m_LaunchDwellElapsed;
    // The whole launch's elapsed time; Update() aborts once it exceeds m_LaunchTimeout.
    float m_TotalLaunchElapsed;
    // 15 or 60 seconds, set by every successful SetContext(). The original leaves it unset
    // until then; here it starts at zero.
    float m_LaunchTimeout;
    // ------------------------------------------------------------------
    // The approach workspace, filled by ComputeLaunchApproachTransform() and
    // StartLaunchSequence().
    // ------------------------------------------------------------------
    Vector m_LaunchOffset;             // The TransposeTransform result.
    Vector m_DockPoint2;             // From xformC.
    // xformC's basis; LAUNCH_STATE_FLY_OUT rotates it by pi in the (x, z) plane.
    Vector m_LaunchBasis[3];
    Vector m_DockPoint1;             // From xformB.
    Vector m_DockPoint1Basis[3];    // xformB's basis.
    Vector m_DockMount;             // From xformA.
    Vector m_DockMountBasis[3];    // xformA's basis.
    // 15 at first; LAUNCH_STATE_EXIT_BAY passes it to SetApproachThrottleScale().
    float m_LaunchThrottleScale;
    unsigned char m_HalfThrottleOnExit;
    unsigned char m_FlipHeadingOnExit;
};
