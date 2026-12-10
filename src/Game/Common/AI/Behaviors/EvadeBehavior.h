// CEvadeBehavior: the AI behavior (type 5, "Evade") that evades incoming fire with dodge,
// break-away and missile-dodge maneuvers.
//
// It owns a CDodgeIdea, a CBreakAwayIdea, a CDodgeMissileIdea, a CFaceIdea and a
// CAfterburnerIdea.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class EvadeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/DodgeIdea.h"
#include "AI/Ideas/BreakAwayIdea.h"
#include "AI/Ideas/DodgeMissileIdea.h"

#include <cstddef>

struct IObjRW;

// CEvadeBehavior::m_EvadeMode, the maneuver OnUpdate picks each tick (0 = none yet; the
// constructor and OnEngage zero it).
enum EvadeMode
{
    EVADE_MODE_DODGE = 1,          // the CDodgeIdea (formation notified for EvadeDodge)
    EVADE_MODE_BREAK = 2,          // the CBreakAwayIdea with the drawn break style (EvadeBreak)
    EVADE_MODE_BREAK_REVERSE = 3,   // the CBreakAwayIdea forced to BREAK_STYLE_REVERSE
    EVADE_MODE_MISSILE = 4,        // the CDodgeMissileIdea against an incoming missile
};

class CEvadeBehavior : public CBehavior  // retail: EvadeBehavior
{
public:
    explicit CEvadeBehavior(int inTypeID);
    ~CEvadeBehavior() override;

    CEvadeBehavior(CEvadeBehavior const&) = delete;
    CEvadeBehavior& operator=(CEvadeBehavior const&) = delete;

    // Binds the context; on success binds each idea in member order, seeds m_Dodge with a
    // pi/2 cone angle, a 50.0f dodge distance and a 6.0f interval right after its own
    // SetContext, then sets m_DodgeTime to 10.0f and m_Elapsed to 0. Returns the binder's result.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Re-arms the evade from the personality's EvadeDodge /
    // EvadeBreak blocks (see the .cpp).
    void OnEngage() override;

    // m_DodgeMore = 0, Commit on m_Dodge, m_BreakAway, m_DodgeMissile and m_Afterburner
    // (not m_Face), then CBehavior::OnDisengage.
    void OnDisengage() override;

    // The argument is unread. The result is also stored in m_Readiness.
    int OnEvaluateReadiness(float unused) override;

    // The result is also stored in m_UpdateResult.
    int OnUpdate() override;

    void PostUpdate() override;

    // Watches the op's threat or, with no op, the closest hostile; sets
    // BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED and returns true.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    // Drop the watched object when its id is leftID.
    void OnObjectLeftSystem(unsigned int leftID) override;

    // The watched object or null.
    IObjRW const* GetTarget() override;

    // A rand()-weighted pick of the dodge style over the personality's EvadeDodge style
    // weights.
    int PickDodgeStyle();

private:
    // ---- CEvadeBehavior's own fields ----
    int m_EvadeMode;                  // An EvadeMode; the constructor and OnEngage zero it.
    CDodgeIdea m_Dodge;
    CBreakAwayIdea m_BreakAway;
    CDodgeMissileIdea m_DodgeMissile;
    CFaceIdea m_Face;
    CAfterburnerIdea m_Afterburner;
    BaseWatcher m_EvadedWatcher;      // The object being evaded.
    float m_DodgeTime;          // SetContext 10.0f; OnEngage: EvadeDodgeTime.
    float m_BreakTime;          // Ctor 3.0f; OnEngage: EvadeBreakTime.
    // OnUpdate accumulates m_DeltaTime; SetContext/OnEngage zero it; OnEvaluateReadiness and
    // PostUpdate set it to m_DodgeTime.
    float m_Elapsed;
    // Timers[0] (EvadeBreakDamageTrigger) active: m_Elapsed jumps to m_DodgeTime (skip the
    // dodge).
    unsigned char m_BreakDamageTriggered;
    // Timers[1] (EvadeDodgeMoreDamageTrigger) latch: dodge with 3x cone and shorter interval.
    unsigned char m_DodgeMore;
    // Ctor 0 and nothing sets it; OnUpdate skips the dodge mode while set.
    unsigned char m_SkipDodge;
    // Ctor 0 and nothing sets it; OnUpdate finishes instead of entering the break mode while
    // set.
    unsigned char m_SkipBreak;
    float m_DodgeConeCos;            // Ctor 0; OnEngage -cos(pi/3) for DODGE_STYLE_SLIDE.
    float m_EvadeConeCos;            // Ctor 0.707f.
};
