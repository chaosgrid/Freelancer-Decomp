// CDrasticEvadeBehavior: the AI behavior that carries out a drastic evasive maneuver ordered by
// a CDirectiveDrasticEvadeOp (nudge and the other modes of DrasticEvadeMode).
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DrasticEvadeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/INIReader.h"

#include <cstddef>

// CDrasticEvadeBehavior::m_EvadeMode, copied from pub::AI::CDirectiveDrasticEvadeOp::Mode; any
// other value ends the behavior at once.
enum DrasticEvadeMode
{
    DRASTIC_EVADE_NUDGE = 0,     // SetNudgeVec along m_NudgeOffset for m_Duration seconds
    DRASTIC_EVADE_REVERSE = 1,   // full reverse throttle for m_Duration seconds
};

class CDrasticEvadeBehavior : public CBehavior  // retail: DrasticEvadeBehavior
{
public:
    // The argument is the behavior type id (BEHAVIOR_DRASTIC_EVADE), passed by the factory.
    explicit CDrasticEvadeBehavior(int inTypeID);
    ~CDrasticEvadeBehavior() override;

    // CBehavior::BindContext only.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // CBehavior::OnEngage, then m_Elapsed = 0.
    void OnEngage() override;

    // CBehavior::OnDisengage, then sets BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED.
    void OnDisengage() override;

    // Argument unread.
    // BEHAVIOR_READINESS_SELECT with BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED set, else
    // BEHAVIOR_READINESS_NOT_READY; m_Disabled forces BEHAVIOR_READINESS_DISABLED. Stored in
    // m_Readiness and returned.
    int OnEvaluateReadiness(float unused) override;

    // Switch on m_EvadeMode:
    //   DRASTIC_EVADE_NUDGE -> m_Elapsed += delta; the owner's SetNudgeVec({x, y, 0} of
    //        m_NudgeOffset) while m_Elapsed < m_Duration (running), else SetNudgeVec({0,0,0})
    //        (finished);
    //   DRASTIC_EVADE_REVERSE -> m_Elapsed += delta; engine throttle -1 or 0, running /
    //        finished the same way;
    //   other -> aborted.
    int OnUpdate() override;

    // Takes a pub::AI::CDirectiveDrasticEvadeOp: m_EvadeMode = op->Mode; for
    // DRASTIC_EVADE_NUDGE, m_NudgeOffset = op->Nudge; sets BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED;
    // m_Duration = op->Duration; returns true.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

private:
    // OnUpdate accumulates the delta; OnEngage zeroes it. The original's constructor leaves it
    // to OnEngage.
    float m_Elapsed;
    float m_Duration;        // Ctor 4.0f; OnApplyDirective copies the op's Duration.
    // Ctor zero; OnApplyDirective copies the op's Nudge for DRASTIC_EVADE_NUDGE.
    Vector m_NudgeOffset;
    // Ctor DRASTIC_EVADE_NUDGE; OnApplyDirective copies the op's Mode; OnUpdate switches on it.
    int m_EvadeMode;
};
