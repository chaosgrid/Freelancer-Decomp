// CTrailBehavior: the AI behavior (BEHAVIOR_TRAIL) that trails a target ship.
//
// Built from a CMatchThrottle2Idea, a CFaceIdea, a CMoveIdea and a CAfterburnerIdea.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class TrailBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/MatchThrottle2Idea.h"
#include "AI/Ideas/FaceIdea.h"

#include <cstddef>

class IBehaviorManager;
class SystemManager;
struct IObjRW;

class CTrailBehavior : public CBehavior  // retail: TrailBehavior
{
public:
    explicit CTrailBehavior(int inTypeID);
    // The members' own destructors release m_DirectiveTarget's, m_Move's, m_Face's and
    // m_MatchThrottle's watchers in reverse order, then ~CBehavior runs.
    ~CTrailBehavior() override;

    CTrailBehavior(CTrailBehavior const&) = delete;
    CTrailBehavior& operator=(CTrailBehavior const&) = delete;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    // Re-arm from the personality's TrailUseStruct.
    void OnEngage() override;
    // Release everything, then CBehavior::OnDisengage.
    void OnDisengage() override;
    // The argument is unused. The result is stored in m_Readiness.
    int OnEvaluateReadiness(float unused) override;
    // The argument is unused. Retargets the owner's target for the player trail.
    EvaluateResult Evaluate(unsigned int context) override;
    // The result is stored in m_UpdateResult.
    int OnUpdate() override;
    // m_MatchThrottle.SyncCruise(m_DeltaTime) while it drives.
    void PostUpdate() override;
    // Take the CDirectiveTrailOp's target and distance.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void SetDirection(Vector const& dir) override;
    // CMatchThrottle2Idea::SetMatchCruise on m_MatchThrottle.
    void SetCruise(bool on) override;

private:
    // The original's unused members are noted below.
    // ---- CTrailBehavior's own fields ----
    CMatchThrottle2Idea m_MatchThrottle;
    CFaceIdea m_Face;
    CMoveIdea m_Move;
    CAfterburnerIdea m_Afterburner;
    BaseWatcher m_DirectiveTarget;    // OnApplyDirective's CDirectiveTrailOp target
    unsigned m_LeaderID;           // id of the ship last trailed (OnEngage / OnUpdate)
    unsigned char m_HasDirectiveTarget; // OnApplyDirective sets, SetContext / OnDisengage clear
    float m_TrailOffset;           // 0 at first; OnUpdate: leader extent + m_TrailDistance
    // 50 at first; set from the op's TrailDistance, SetDirection's z and TrailParams.TrailDistance.
    float m_TrailDistance;
    unsigned char m_Lagging;      // OnEngage clears
    float m_FacingCos;             // cos(pi/6) at first; OnEngage: cos(TrailParams.TrailLockConeAngle)
    float m_LagTimer;              // OnEngage clears
    float m_AxisTimer;             // OnEngage clears
    float m_LagTime;               // 2.5 at first; TrailParams.TrailBreakTime
    float m_AxisPause;             // 5.0; never reloaded
    float m_AxisTime;              // 3.0 at first; TrailParams.TrailMinNoLockTime
    float m_BreakRollThrottle;                 // 0 at first; TrailParams.TrailBreakRollThrottle
    unsigned char m_BreakAfterburner;  // 0 at first; TrailParams.TrailBreakAfterburner
    // 1.0 at first; TrailParams.TrailMaxTurnThrottle (also m_Face's turn throttle).
    float m_MaxTurnThrottle;
    unsigned char m_AxisArmed;    // 0 at first
    float m_SightTimer;            // OnEngage clears
    float m_SightTime;             // 4.0
    float m_TrailExtent;           // OnUpdate writes it
    // The original has a float here that the constructor sets to about 0.0386; nothing reads it.
    // The original has a float here that the constructor sets to 400.0f; nothing reads it.
    unsigned char m_DirectionSet; // SetDirection sets, the constructor / OnEngage clear
    float m_DirectionX;            // SetDirection: -dir.y rescaled, clamped [-1,1]
    float m_DirectionY;            // SetDirection: -dir.x rescaled, clamped [-1,1]
    float m_DirectionZ;            // SetDirection: 0
    unsigned char m_MatchThrottleDriving; // OnUpdate: m_MatchThrottle is driving
    // The original has a float here that the constructor sets to 20.0f; nothing reads it.
    float m_CatchUpRange;          // 1500 at first; handed to m_MatchThrottle
};
