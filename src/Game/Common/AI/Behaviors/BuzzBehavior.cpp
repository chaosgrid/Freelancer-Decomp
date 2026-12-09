// The Buzz behavior: an NPC pilot makes head-toward and pass-by runs at a target, drawing the
// style of each run from the personality's weights.
//
// The class is declared in BuzzBehavior.h. It owns a Move, Face, Afterburner, Dodge and
// m_BreakAway idea and steps through m_BuzzState (head away, head toward, pass by).
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BuzzBehavior.

#include "BuzzBehavior.h"
#include "Common/CmnMisc.h"  // RandomVector
#include "Common/AISteer.h"  // AITarget + IsTargetCoAlignedAndAhead / GetInterceptClearance /
                              // IsWithinInterceptRange -- Update()'s three intercept probes.
#include "Common/Csys.h"   // Matrix / Transform -- FetchNavCandidateBasis's real result type
#include "Common/IObjInspectImpl.h"  // IObjInspect -- what SysMgr[+0x14fc][+0x84] actually is

#include <cstdlib>  // rand()
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// BuzzBehavior. Layout and RTTI notes are in BuzzBehavior.h;
// Update()'s notes are with its declaration there.

// ----------------------------------------------------------------------------
// FUN_062c5af0. FUN_062d2020 is Behavior's ctor; the five Ideas are constructed in
// declaration order (FUN_062d4e60 / 062d6750 / 062da500 / 062d77d0 / 062d8970).
// ----------------------------------------------------------------------------
CBuzzBehavior::CBuzzBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Move()
    , m_Face()
    , m_Afterburner()
    , m_Dodge()
    , m_BreakAway()
    , m_FastPathElapsed(0.0f)
    , m_FastPathMaxDuration(0.0f)
    , m_AlignedElapsed(0.0f)
    , m_AfterburnerDelay(1.5f)
    , m_BuzzState(BUZZ_STATE_HEAD_AWAY)
    , m_HeadTowardStyle(BUZZ_HEAD_STRAIGHT_TO)
    , m_PassByStyle(BUZZ_PASS_BREAK_AWAY)
    , m_MinDistanceToHeadToward(500.0f)
    , m_DistanceToPassBy(100.0f)
    , m_PassByTime(3.0f)
    , m_PassByElapsed(0.0f)
    , m_MaxTimeToHeadAway(6.0f)
    , m_HeadAwayElapsed(0.0f)
    , m_FastPathRange(0.0f)
    , m_PassByRollThrottle(0.0f)
    , m_HeadTowardEngineThrottle(1.0f)
    , m_HeadTowardTurnThrottle(1.0f)
{
    // Retail's explicit zeroing of the state fields is covered by the initializer list;
    // SetContext()/RecomputeApproach() re-zero most of them at runtime anyway.
}

// FUN_062c5c40 (FUN_062c5c00 is the scalar deleting destructor).
CBuzzBehavior::~CBuzzBehavior()
{
    // Retail clears the Ideas' watchers in this order: +0x280 (m_BreakAway picker), +0x1a0
    // (Dodge picker), +0xb8 (Face), +0x40 (Move). Afterburner (AfterburnerIdea) has
    // no watcher.
    m_BreakAway.ClearWatcher();
    m_Dodge.ClearWatcher();
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();

    // FUN_062d2080 (~Behavior) runs as the base destructor.
}

// ----------------------------------------------------------------------------
// Slot 1, LAB_062c5cf0.
// ----------------------------------------------------------------------------
bool CBuzzBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (!BindContext(owner, manager, sys))   // FUN_062d2090
        return false;

    // MoveIdea::SetContext (LAB_062d4f20).
    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);

    // Four ICF-folded one-store setters on Move; retail calls them by borrowed names:
    // FUN_062d88b0 (+0x44), TextRenderContext::set_origin_h (.text:063275f0, +0x38),
    // FUN_062d5980 (MoveIdea::SetMode), DeviceTRC::bind_to_dc (.text:062a66b0, +0x3c).
    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);

    m_Move.SetMaxThrustBearing(3.14159274f);  // 0x40490fdb, MoveIdea's own ctor default

    m_Move.SetMode(MOVE_MODE_ENGINE);

    m_Move.SetArrivalRange(0.0f);   // raw dword 0

    // FaceIdea slot 0 (LAB_062d6820).
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    // AfterburnerIdea, DodgeIdea and BreakAwayIdea inherit BaseIdea's slot 0 (LAB_062d7920).
    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_Dodge.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, manager);

    return true;
}

// ----------------------------------------------------------------------------
// Slot 3 (OnEngage), LAB_062c5dd0. Restarts the state machine at "head away" (state 0) and
// rerolls the approach/pass-by styles from the Personality.
// ----------------------------------------------------------------------------
void CBuzzBehavior::RecomputeApproach()
{
    CBehavior::OnEngage();   // FUN_062d20d0

    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);   // FUN_062d21d0

    m_FastPathRange = 300.0f;
    m_FastPathElapsed = 0.0f;
    RandomVector(1.0f);   // Result unused; the call draws from the random sequence.

    m_FastPathMaxDuration = 5.0f;
    m_AlignedElapsed = 0.0f;
    m_BuzzState = BUZZ_STATE_HEAD_AWAY;
    m_PassByElapsed = 0.0f;
    m_HeadAwayElapsed = 0.0f;

    // SysMgr+0x1584 is the SystemManager's pub::AI::Personality: +0x1618..+0x1677 is its
    // buzzHeadParams (Personality+0x94), +0x1678..+0x16ab its buzzPassParams (+0xF4).
    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    pub::AI::Personality::BuzzPassByUseStruct const& pass = m_SysMgr->PersonalityData.BuzzPassParams;

    // Weighted pick of m_HeadTowardStyle. The weight sum is rounded to a float local; the
    // pick R = rand() * Sum * (1/32768) (DAT_063997d0) stays on the x87 stack. Both tests
    // are strict less-than (unordered fails): R < Slide -> 1, R < Waggle + Slide -> 2, else 0.
    {
        float const sum = (float)((double)head.BuzzHeadTowardStyleWeightSlide +
                                  head.BuzzHeadTowardStyleWeightWaggle +
                                  head.BuzzHeadTowardStyleWeightStraightTo);
        double const pick = (double)std::rand() * sum * 3.0517578125e-05;
        if (pick < head.BuzzHeadTowardStyleWeightSlide)
            m_HeadTowardStyle = BUZZ_HEAD_SLIDE;
        else if (pick < (double)head.BuzzHeadTowardStyleWeightWaggle + head.BuzzHeadTowardStyleWeightSlide)
            m_HeadTowardStyle = BUZZ_HEAD_WAGGLE;
        else
            m_HeadTowardStyle = BUZZ_HEAD_STRAIGHT_TO;
    }

    // Same shape for m_PassByStyle over StraightBy / EngineKill / m_BreakAway.
    {
        float const sum = (float)((double)pass.BuzzPassByStyleWeightStraightBy +
                                  pass.BuzzPassByStyleWeightEngineKill +
                                  pass.BuzzPassByStyleWeightBreakAway);
        double const pick = (double)std::rand() * sum * 3.0517578125e-05;
        if (pick < pass.BuzzPassByStyleWeightStraightBy)
            m_PassByStyle = BUZZ_PASS_STRAIGHT_BY;
        else if (pick < (double)pass.BuzzPassByStyleWeightEngineKill + pass.BuzzPassByStyleWeightStraightBy)
            m_PassByStyle = BUZZ_PASS_ENGINE_KILL;
        else
            m_PassByStyle = BUZZ_PASS_BREAK_AWAY;
    }

    // Variance factor (2R - 1) * pct + 1 computed on the x87 stack, one float store.
    m_MinDistanceToHeadToward = head.BuzzMinDistanceToHeadToward;
    {
        double const randValue = (double)std::rand() * 3.0517578125e-05;
        m_MinDistanceToHeadToward = (float)(((randValue + randValue - 1.0) * head.BuzzMinDistanceToHeadTowardVariancePercent + 1.0) *
                           m_MinDistanceToHeadToward);
    }

    m_MaxTimeToHeadAway = head.BuzzMaxTimeToHeadAway;
    m_DistanceToPassBy = pass.BuzzDistanceToPassBy;
    m_PassByTime = pass.BuzzPassByTime;
    m_HeadTowardEngineThrottle = head.BuzzHeadTowardEngineThrottle;
    m_HeadTowardTurnThrottle = head.BuzzHeadTowardTurnThrottle;

    // Retail configures Dodge/m_BreakAway through direct calls to ICF-folded one-store setters
    // (some carry borrowed names such as DeviceTRC::bind_to_dc, CAsteroidCube::set_state,
    // CAsteroidField::set_fill_dist); each is a plain store at the offset noted. Sources are
    // copied as raw dwords, never through the x87 stack.
    m_Dodge.SetThrottle(head.BuzzHeadTowardEngineThrottle);               // [0x1630] FUN_062d9490, +0x94
    m_Dodge.SetConeAngle(head.BuzzDodgeConeAngle);                        // [0x1654] .text:062a66b0, +0x3c
    m_Dodge.SetConeAngleVariancePercent(head.BuzzDodgeConeAngleVariancePercent);  // [0x1658] .text:062a33e0, +0x40
    m_Dodge.SetWaggleAxisConeAngle(head.BuzzDodgeWaggleAxisConeAngle);    // [0x165c] FUN_062d88b0,  +0x44
    m_Dodge.SetRollAngle(head.BuzzDodgeRollAngle);                        // [0x1660] .text:062a33c0, +0x48
    m_Dodge.SetTurnThrottle(head.BuzzDodgeTurnThrottle);                  // [0x1650] FUN_062d8910, +0x90
    // FUN_062d76b0 on <Idea>+0x14 writes DirectionPicker::WeightLeft/Right/Up/Down.
    m_Dodge.SetPickerWeights(head.BuzzDodgeDirectionWeightLeft, head.BuzzDodgeDirectionWeightRight,   // [0x1640] [0x1644]
                             head.BuzzDodgeDirectionWeightUp, head.BuzzDodgeDirectionWeightDown);    // [0x1648] [0x164c]
    // FUN_062d8950 writes +0xd4, which is m_CorkscrewThrottle.z, not a field of its own.
    m_Dodge.SetCorkscrewRollThrottle(head.BuzzHeadTowardRollThrottle);              // [0x1638] FUN_062d8950, +0xd4
    // The only byte-sized copy in the chain.
    m_Dodge.SetRollFlipDirection(head.BuzzHeadTowardRollFlipDirection); // [0x163c] FUN_062d8960, +0xd8
    m_Dodge.SetSlideThrottle(head.BuzzSlideThrottle);                    // [0x166c] FUN_062d8930, +0xc8
    // The second FUN_062d76b0, on m_BreakAway's picker.
    m_BreakAway.SetPickerWeights(pass.BuzzBreakDirectionWeightLeft, pass.BuzzBreakDirectionWeightRight,   // [0x1690] [0x1694]
                                 pass.BuzzBreakDirectionWeightUp, pass.BuzzBreakDirectionWeightDown);    // [0x1698] [0x169c]

    m_PassByRollThrottle = pass.BuzzPassByRollThrottle;                             // [0x16a8]
}

// ----------------------------------------------------------------------------
// Slot 4, FUN_062c60a0.
// ----------------------------------------------------------------------------
void CBuzzBehavior::Disengage()
{
    // Retail's order: Face, A, C, D, E.
    m_Face.Commit();
    m_Move.Commit();
    m_Afterburner.Commit();
    m_Dodge.Commit();
    m_BreakAway.Commit();

    CBehavior::OnDisengage();   // FUN_062d20f0
}

// ----------------------------------------------------------------------------
// Slot 5, FUN_062c60f0.
// ----------------------------------------------------------------------------
int CBuzzBehavior::EvaluateReadiness()
{
    // Retail's JNZ is taken on less-or-unordered, so the reset runs only on a true >=.
    BehaviorReadiness mode = BEHAVIOR_READINESS_NOT_READY;
    if (m_HeadAwayElapsed >= m_MaxTimeToHeadAway)
    {
        m_HeadAwayElapsed = 0.0f;
    }
    else
    {
        // FUN_062ecb20 (gate A), then TargetManager::GetTarget (FUN_062ed5a0) and
        // GetObjectTypeOrZero (FUN_062e6200).
        if (!m_SysMgr->FormationLeaders.FollowerDirectiveGateA())
        {
            IObjRW* const target = m_SysMgr->Targeting.GetTarget();
            if (target != nullptr && (GetObjectTypeOrZero(target) & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
                mode = BEHAVIOR_READINESS_WEIGHTED;
        }
    }

    if (m_Disabled != 0)
    {
        m_Readiness = BEHAVIOR_READINESS_DISABLED;
        return BEHAVIOR_READINESS_DISABLED;
    }
    m_Readiness = mode;
    return mode;
}

// ----------------------------------------------------------------------------
// Internal helper, FUN_062c6170. Points the FaceIdea and the MoveIdea at the current target and
// ticks both; the MoveIdea flies along the own heading.
// ----------------------------------------------------------------------------
void CBuzzBehavior::AcquireLockEffects()
{
    SystemManager* const sys = m_SysMgr;

    // The target is used unchecked.
    IObjRW* const target = sys->Targeting.GetTarget();

    m_Face.PublishTargetID(target->GetID());
    m_Face.SetTurnThrottle(m_HeadTowardTurnThrottle);
    m_Face.SetWatchObject(target);
    UpdateFaceIdea();

    // Aligned outside the heading cone: afterburner and full throttle.
    float throttle;
    if (IsAlignedAndOutsideHeadingCone(&sys->SelfTarget, target, 0.0f))
    {
        m_Afterburner.Update(m_DeltaTime);
        throttle = 1.0f;
    }
    else
    {
        m_Afterburner.Commit();
        throttle = m_HeadTowardEngineThrottle;
    }
    m_Move.SetThrottle(throttle);

    // GetID is called again, not reused.
    m_Move.PublishTargetID(target->GetID());

    MoveAlongHeading();
}

// Sets the DodgeIdea's style (0 waggle, 2 slide, 3 corkscrew) and its interval pair.
void CBuzzBehavior::SetDodgeFate(int fate, float interval, float intervalVariance)
{
    m_Dodge.SetDodgeStyle(fate);
    m_Dodge.SetIntervalTime(interval);
    m_Dodge.SetIntervalTimeVariancePercent(intervalVariance);
}

// Hands the manoeuvre to the DodgeIdea with the style and interval pair, then ticks it.
void CBuzzBehavior::ApplySteeringFate(int fate, float interval, float intervalVariance)
{
    SetDodgeFate(fate, interval, intervalVariance);
    m_Dodge.Update(m_DeltaTime);
}

// Flies the MoveIdea along the own heading (the negated z column of the own orientation) and
// ticks it.
void CBuzzBehavior::MoveAlongHeading()
{
    Matrix const& basis = FetchNavCandidateBasis(m_SysMgr);
    Vector dir;
    dir.x = -basis.e[0][2];
    dir.y = -basis.e[1][2];
    dir.z = -basis.e[2][2];
    m_Move.SetDirection(dir);

    m_Move.Update(m_DeltaTime);
}

// Ticks the FaceIdea; while the roll-damage timer runs, the world z axis is its up vector.
void CBuzzBehavior::UpdateFaceIdea()
{
    if (IsRollDamageTimerActive(m_SysMgr))
    {
        Vector const worldUp{ 0.0f, 0.0f, 1.0f };
        m_Face.SetUpVector(worldUp);
    }

    m_Face.Update(m_DeltaTime);
}

// Notifies the formation leader: a break-apart with breakTime as its delay when breakApart is
// set, then a regroup when regroup is set.
void CBuzzBehavior::NotifyFormationLeader(bool breakApart, float breakTime, bool regroup)
{
    FormationLeaderState& leader = m_SysMgr->FormationLeaders;
    if (breakApart)
        leader.NotifyLeaderBreakApart(breakTime);
    if (regroup)
        leader.NotifyLeaderRegroup();
}

// ----------------------------------------------------------------------------
// Slot 7, LAB_062c62a0. FlyFastPath, FlyStages and their steps below are parts of it.
// m_BuzzState: 0 head away, 1 head toward, 2 pass by.
// ----------------------------------------------------------------------------

// Runs one tick of the buzz against the current target and keeps the result in m_UpdateResult.
// Outside the pass-by stage, a target aligned ahead within m_FastPathRange takes the fast path;
// otherwise the stages run. An active timer 0 finishes the tick.
int CBuzzBehavior::Update()
{
    IObjRW* const handle = m_SysMgr->Targeting.GetTarget();

    // A target record on the stack. Init writes its interface pointers before either is tested.
    AITarget target;
    target.Init(m_OwnerContext, handle);

    if (m_OwnerContext == nullptr || handle == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    AITarget* const self = &m_SysMgr->SelfTarget;

    // Strict less-than on the clearance.
    int result;
    if (m_BuzzState != BUZZ_STATE_PASS_BY && IsTargetCoAlignedAndAhead(self, &target, 0.0f) &&
        GetInterceptClearance(self, &target) < m_FastPathRange)
        result = FlyFastPath(target);
    else
        result = FlyStages(self, target, handle);

    if (CheckNavHelperTimeout(m_SysMgr))
        result = BEHAVIOR_UPDATE_FINISHED;

    m_UpdateResult = result;
    return result;
}

// The fast path: faces along the target's basis, fires the afterburner once aligned for longer
// than m_AfterburnerDelay and flies along the basis at full throttle. Returns BUSY once
// m_FastPathElapsed passes m_FastPathMaxDuration, otherwise resets it and returns RUNNING.
int CBuzzBehavior::FlyFastPath(AITarget& target)
{
    Matrix const& basis = FetchHandleBasis(target.Iface);
    m_Face.SetBasis(basis);

    // pi/8, wider than the FaceIdea's default of pi/32.
    m_Face.SetFacingTolerance(0.3926991f);

    m_Face.SetTurnThrottle(1.0f);

    int const faceTick = m_Face.Update(m_DeltaTime);
    if (faceTick == IDEA_RESULT_DONE)
    {
        // Strictly greater.
        if (m_AlignedElapsed > m_AfterburnerDelay)
        {
            m_Afterburner.Update(m_DeltaTime);
        }
        m_AlignedElapsed += m_DeltaTime;
    }
    else
    {
        m_AlignedElapsed = 0.0f;
    }

    m_Move.SetDirectionFrom(&basis);
    m_Move.SetThrottle(1.0f);
    m_Move.Update(m_DeltaTime);

    // The unrounded sum is compared; less-equal and unordered reset the timer.
    double const elapsed = (double)m_FastPathElapsed + (double)m_DeltaTime;
    m_FastPathElapsed = (float)elapsed;
    if (elapsed > (double)m_FastPathMaxDuration)
        return BEHAVIOR_UPDATE_BUSY;

    m_FastPathElapsed = 0.0f;
    return BEHAVIOR_UPDATE_RUNNING;
}

// The stages. Each runs when m_BuzzState names it after the stage before, so a stage that hands
// over runs the next one in the same tick. A hand-over itself leaves RUNNING.
int CBuzzBehavior::FlyStages(AITarget* self, AITarget& target, IObjRW* handle)
{
    // Init cleared the record's valid flag, so this refreshes it.
    target.RefreshPos();

    int result = BEHAVIOR_UPDATE_RUNNING;
    if (m_BuzzState == BUZZ_STATE_HEAD_AWAY)
        result = HeadAway(self, target);
    if (m_BuzzState == BUZZ_STATE_HEAD_TOWARD)
        result = HeadToward(self, target);
    if (m_BuzzState == BUZZ_STATE_PASS_BY)
        result = PassBy(target, handle);
    return result;
}

// Head-away stage. While the target is within m_MinDistanceToHeadToward, flies the style's
// away manoeuvre and runs the head-away timer: FINISHED once it reaches m_MaxTimeToHeadAway,
// otherwise RUNNING. Farther away the buzz turns to head toward the target (RUNNING).
int CBuzzBehavior::HeadAway(AITarget* self, AITarget& target)
{
    // The follower count is not used; the call is made anyway.
    (void)ObjAffectOf(m_OwnerContext)->GetFormationFollowerCount();

    if (!IsWithinInterceptRange(self, &target, m_MinDistanceToHeadToward))
    {
        StartHeadToward();
        return BEHAVIOR_UPDATE_RUNNING;
    }

    RunHeadAwayStyle(self, target);

    // The unrounded sum is compared.
    double const elapsed = (double)m_DeltaTime + (double)m_HeadAwayElapsed;
    m_HeadAwayElapsed = (float)elapsed;
    if (!(elapsed < (double)m_MaxTimeToHeadAway))
        return BEHAVIOR_UPDATE_FINISHED;
    return BEHAVIOR_UPDATE_RUNNING;
}

// The away manoeuvre of the head-toward style, each with the afterburner on. Straight-to rolls
// in a corkscrew when the personality gives a roll throttle, otherwise turns away from the
// target; slide and waggle hand the manoeuvre to the DodgeIdea.
void CBuzzBehavior::RunHeadAwayStyle(AITarget* self, AITarget& target)
{
    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    switch (m_HeadTowardStyle)
    {
    case BUZZ_HEAD_STRAIGHT_TO:
        m_Afterburner.Update(m_DeltaTime);

        // Not-equal holds for unordered too.
        if (head.BuzzHeadTowardRollThrottle != 0.0f)
        {
            ApplySteeringFate(DODGE_STYLE_CORKSCREW, head.BuzzDodgeIntervalTime,
                              head.BuzzDodgeIntervalTimeVariancePercent);
        }
        else
        {
            TurnAwayFromTarget(self, target);
        }
        break;
    case BUZZ_HEAD_SLIDE:
        m_Afterburner.Update(m_DeltaTime);
        ApplySteeringFate(DODGE_STYLE_SLIDE, head.BuzzSlideIntervalTime,
                          head.BuzzSlideIntervalTimeVariancePercent);
        break;
    case BUZZ_HEAD_WAGGLE:
        m_Afterburner.Update(m_DeltaTime);
        ApplySteeringFate(DODGE_STYLE_WAGGLE, head.BuzzDodgeIntervalTime,
                          head.BuzzDodgeIntervalTimeVariancePercent);
        break;
    default:
        break;
    }
}

// Flies along the own heading at full throttle and turns the nose away from the target.
void CBuzzBehavior::TurnAwayFromTarget(AITarget* self, AITarget& target)
{
    m_Move.SetThrottle(1.0f);
    MoveAlongHeading();

    self->RefreshPos();
    Vector const away{
        self->CachedPos.x - target.CachedPos.x,
        self->CachedPos.y - target.CachedPos.y,
        self->CachedPos.z - target.CachedPos.z };
    m_Face.SetDirection(away);

    m_Face.SetTurnThrottle(1.0f);
    UpdateFaceIdea();
}

// Leaves the head-away stage: commits the afterburner, face and move ideas in that order, enters
// the head-toward stage and notifies the formation leader as the personality asks.
void CBuzzBehavior::StartHeadToward()
{
    m_Afterburner.Commit();
    m_Face.Commit();
    m_Move.Commit();
    m_BuzzState = BUZZ_STATE_HEAD_TOWARD;

    pub::AI::Personality::FormationUseStruct const& formation = m_SysMgr->PersonalityData.FormationParams;
    NotifyFormationLeader(formation.BreakApartFormationOnBuzzHeadToward != 0,
                          formation.BreakFormationOnBuzzHeadTowardTime,
                          formation.RegroupFormationOnBuzzHeadToward != 0);
}

// Head-toward stage. Within m_DistanceToPassBy the buzz starts the pass-by (RUNNING). Otherwise,
// within m_MinDistanceToHeadToward it flies the style's head-toward manoeuvre, farther away it
// locks on at full throttle; both return BUSY.
int CBuzzBehavior::HeadToward(AITarget* self, AITarget& target)
{
    if (IsWithinInterceptRange(self, &target, m_DistanceToPassBy))
    {
        StartPassBy();
        return BEHAVIOR_UPDATE_RUNNING;
    }

    if (IsWithinInterceptRange(self, &target, m_MinDistanceToHeadToward))
        RunHeadTowardStyle(self, target);
    else
        AcquireLockAtFullThrottle();
    return BEHAVIOR_UPDATE_BUSY;
}

// Leaves the head-toward stage: commits the face and move ideas, ticks the afterburner while its
// damage timer runs (otherwise commits it), enters the pass-by stage, notifies the formation
// leader and drops all mines as the personality asks.
void CBuzzBehavior::StartPassBy()
{
    m_Face.Commit();
    m_Move.Commit();

    if (IsAfterburnerDamageTimerActive(m_SysMgr))
    {
        m_Afterburner.Update(m_DeltaTime);
    }
    else
    {
        m_Afterburner.Commit();
    }
    m_BuzzState = BUZZ_STATE_PASS_BY;

    pub::AI::Personality const& pers = m_SysMgr->PersonalityData;
    NotifyFormationLeader(pers.FormationParams.BreakApartFormationOnBuzzPassBy != 0,
                          pers.FormationParams.BreakFormationOnBuzzPassByTime,
                          pers.FormationParams.RegroupFormationOnBuzzPassBy != 0);
    if (pers.BuzzPassParams.BuzzDropBombOnPassBy != 0)
    {
        m_SysMgr->GunGroups.DropAllMines();
    }
}

// The head-toward manoeuvre of the style. While the target lies within the style's angle
// (straight-to pi/8, slide pi/16, waggle pi/2), straight-to rolls in a corkscrew when the
// personality gives a roll throttle, slide slides and waggle waggles toward the target;
// otherwise AcquireLockEffects locks on.
void CBuzzBehavior::RunHeadTowardStyle(AITarget* self, AITarget& target)
{
    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    switch (m_HeadTowardStyle)
    {
    case BUZZ_HEAD_STRAIGHT_TO:
        if (IsTargetWithinAngle(self, target, 0.3926991f) && head.BuzzHeadTowardRollThrottle != 0.0f)
        {
            ApplySteeringFate(DODGE_STYLE_CORKSCREW, head.BuzzDodgeIntervalTime,
                              head.BuzzDodgeIntervalTimeVariancePercent);
        }
        else
        {
            AcquireLockEffects();
        }
        break;
    case BUZZ_HEAD_SLIDE:
        if (IsTargetWithinAngle(self, target, 0.19634955f))
        {
            ApplySteeringFate(DODGE_STYLE_SLIDE, head.BuzzSlideIntervalTime,
                              head.BuzzSlideIntervalTimeVariancePercent);
        }
        else
        {
            AcquireLockEffects();
        }
        break;
    case BUZZ_HEAD_WAGGLE:
        if (IsTargetWithinAngle(self, target, 1.5707964f))
        {
            WaggleTowardTarget(self, target);
        }
        else
        {
            AcquireLockEffects();
        }
        break;
    default:
        break;
    }
}

// Refreshes both target records and tests the angle ReadCandidateMetric measures from the own
// orientation to the target, strictly below maxAngle.
bool CBuzzBehavior::IsTargetWithinAngle(AITarget* self, AITarget& target, float maxAngle)
{
    target.RefreshPos();
    self->RefreshPos();
    return ReadCandidateMetric(m_SysMgr, target.CachedPos) < maxAngle;
}

// The DodgeIdea waggles with the dodge interval pair, its preferred forward pointing from the
// own ship to the target.
void CBuzzBehavior::WaggleTowardTarget(AITarget* self, AITarget& target)
{
    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    SetDodgeFate(DODGE_STYLE_WAGGLE, head.BuzzDodgeIntervalTime, head.BuzzDodgeIntervalTimeVariancePercent);

    // Both records are fresh already; the refreshes change nothing.
    self->RefreshPos();
    target.RefreshPos();

    Vector guide;
    guide.x = target.CachedPos.x - self->CachedPos.x;
    guide.y = target.CachedPos.y - self->CachedPos.y;
    guide.z = target.CachedPos.z - self->CachedPos.z;
    m_Dodge.SetPreferredForward(guide);

    m_Dodge.Update(m_DeltaTime);
}

// The target is beyond m_MinDistanceToHeadToward: AcquireLockEffects at full engine and turn
// throttle, after which both return to the personality's values.
void CBuzzBehavior::AcquireLockAtFullThrottle()
{
    m_HeadTowardEngineThrottle = 1.0f;
    m_HeadTowardTurnThrottle = 1.0f;
    AcquireLockEffects();

    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    m_HeadTowardEngineThrottle = head.BuzzHeadTowardEngineThrottle;
    m_HeadTowardTurnThrottle = head.BuzzHeadTowardTurnThrottle;
}

// Pass-by stage. Runs the pass-by timer: below m_PassByTime the style's pass-by manoeuvre flies
// (BUSY); then the buzz restarts at head away (FINISHED).
int CBuzzBehavior::PassBy(AITarget& target, IObjRW* handle)
{
    // The unrounded sum is compared, strictly less.
    double const elapsed = (double)m_PassByElapsed + (double)m_DeltaTime;
    m_PassByElapsed = (float)elapsed;
    if (elapsed < (double)m_PassByTime)
    {
        RunPassByStyle(target, handle);
        return BEHAVIOR_UPDATE_BUSY;
    }

    m_PassByElapsed = 0.0f;
    m_HeadAwayElapsed = 0.0f;
    m_BuzzState = BUZZ_STATE_HEAD_AWAY;
    return BEHAVIOR_UPDATE_FINISHED;
}

// The pass-by manoeuvre of the style: break away from the target, fly straight by rolling at
// m_PassByRollThrottle, or kill the engine and keep facing the target.
void CBuzzBehavior::RunPassByStyle(AITarget& target, IObjRW* handle)
{
    switch (m_PassByStyle)
    {
    case BUZZ_PASS_BREAK_AWAY:
        m_BreakAway.SetTurnThrottle(m_SysMgr->PersonalityData.BuzzPassParams.BuzzBreakTurnThrottle);
        m_BreakAway.SetBreakStyle(BREAK_STYLE_SIDEWAYS);
        m_BreakAway.SetWatchObject(static_cast<IObjRW const*>(target.Iface));
        m_BreakAway.Update(m_DeltaTime);
        break;
    case BUZZ_PASS_STRAIGHT_BY:
    {
        m_Face.PublishTargetID(0);
        // The roll throttle goes in z.
        Vector axis;
        axis.x = 0.0f;
        axis.y = 0.0f;
        axis.z = m_PassByRollThrottle;
        m_Face.SetAxis(axis);
        m_Face.Update(m_DeltaTime);

        m_Move.PublishTargetID(0);
        m_Move.SetThrottle(1.0f);
        MoveAlongHeading();
        break;
    }
    case BUZZ_PASS_ENGINE_KILL:
        m_SysMgr->Thrust.SetEngineActive(false);
        m_Face.SetWatchObject(handle);
        m_Face.SetTurnThrottle(1.0f);
        m_Face.Update(m_DeltaTime);
        break;
    default:
        break;
    }
}

// Handle->vtbl[0xc]() (get_transform) on the stack record's Iface (Record+0x84), no null test.
Matrix const& CBuzzBehavior::FetchHandleBasis(IObjInspect const* handle)
{
    return handle->GetTransform().rotation;
}

// SysMgr[+0x14fc][+0x84]->vtbl[0xc](): the own ship's orientation; never null-tested.
Matrix const& CBuzzBehavior::FetchNavCandidateBasis(SystemManager* sysMgr)
{
    return sysMgr->SelfTarget.Iface->GetTransform().rotation;
}

// The three SysMgr+0x34 byte probes (the timer table's getters).
bool CBuzzBehavior::CheckNavHelperTimeout(SystemManager* sysMgr)
{
    return sysMgr->Timers.IsTimer0Active();   // FUN_062e8810
}

bool CBuzzBehavior::IsRollDamageTimerActive(SystemManager* sysMgr)
{
    return sysMgr->Timers.IsTimer5Active();   // FUN_062e8840
}

bool CBuzzBehavior::IsAfterburnerDamageTimerActive(SystemManager* sysMgr)
{
    return sysMgr->Timers.IsTimer4Active();   // FUN_062e8850
}

// FUN_062e1e20 = AngleToBasisZColumn3 (VectorOps.h), cdecl. The lead point is the own
// selfTarget.CachedPos itself (SysMgr+0x1508), not a copy.
double CBuzzBehavior::ReadCandidateMetric(SystemManager* sysMgr, Vector const& candidatePos)
{
    Matrix const* const basis = &FetchNavCandidateBasis(sysMgr);
    return AngleToBasisZColumn3(basis, &sysMgr->SelfTarget.CachedPos, &candidatePos);
}
