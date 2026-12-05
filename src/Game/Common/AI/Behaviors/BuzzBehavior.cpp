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
    , m_Field2f4{}
    , m_Field300(0.0f)
    , m_Field304(0)
    , m_FastPathElapsed(0.0f)
    , m_FastPathMaxDuration(0.0f)
    , m_AlignedElapsed(0.0f)
    , m_AfterburnerDelay(1.5f)
    , m_BuzzState(BUZZ_STATE_HEAD_AWAY)
    , m_HeadTowardStyle(BUZZ_HEAD_STRAIGHT_TO)
    , m_PassByStyle(BUZZ_PASS_BREAK_AWAY)
    , m_MinDistanceToHeadToward(500.0f)
    , m_Field328(1.5f)
    , m_DistanceToPassBy(100.0f)
    , m_Field330(5.0f)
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
    m_BreakAway.m_Picker.m_Watcher.Set(nullptr);
    m_Dodge.m_Picker.m_Watcher.Set(nullptr);
    m_Face.m_Watcher.Set(nullptr);
    m_Move.m_Watcher.Set(nullptr);

    // FUN_062d2080 (~Behavior) runs as the base destructor.
}

// ----------------------------------------------------------------------------
// Slot 1, LAB_062c5cf0.
// ----------------------------------------------------------------------------
bool CBuzzBehavior::SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3)
{
    if (!BindContext(param1, param2, param3))   // FUN_062d2090
        return false;

    m_Field300 = 300.0f;
    m_Field304 = 0;

    // MoveIdea::SetContext (LAB_062d4f20).
    m_Move.SetContext(m_OwnerContext, m_SysMgr, param2);

    // Four ICF-folded one-store setters on Move; retail calls them by borrowed names:
    // FUN_062d88b0 (+0x44), TextRenderContext::set_origin_h (.text:063275f0, +0x38),
    // FUN_062d5980 (MoveIdea::SetMode), DeviceTRC::bind_to_dc (.text:062a66b0, +0x3c).
    m_Move.SetField44(MOVE_STOP_FLY_THROUGH);

    m_Move.SetAngle38(3.14159274f);  // 0x40490fdb, MoveIdea's own ctor default

    m_Move.SetMode(MOVE_MODE_ENGINE);

    m_Move.SetRange3c(0.0f);   // raw dword 0

    // FaceIdea slot 0 (LAB_062d6820).
    m_Face.SetContext(m_OwnerContext, m_SysMgr, param2);

    // AfterburnerIdea, DodgeIdea and BreakAwayIdea inherit BaseIdea's slot 0 (LAB_062d7920).
    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, param2);

    m_Dodge.SetContext(m_OwnerContext, m_SysMgr, param2);
    m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, param2);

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
    m_Field304 = 0;
    m_Field2f4 = RandomVector(1.0f);

    m_FastPathMaxDuration = 5.0f;
    m_AlignedElapsed = 0.0f;
    m_BuzzState = BUZZ_STATE_HEAD_AWAY;
    m_PassByElapsed = 0.0f;
    m_HeadAwayElapsed = 0.0f;

    // SysMgr+0x1584 is the SystemManager's pub::AI::Personality: +0x1618..+0x1677 is its
    // m_BuzzHeadParams (Personality+0x94), +0x1678..+0x16ab its m_BuzzPassParams (+0xF4).
    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->m_PersonalityData.m_BuzzHeadParams;
    pub::AI::Personality::BuzzPassByUseStruct const& pass = m_SysMgr->m_PersonalityData.m_BuzzPassParams;

    // Weighted pick of m_HeadTowardStyle. The weight sum is rounded to a float local; the
    // pick R = rand() * Sum * (1/32768) (DAT_063997d0) stays on the x87 stack. Both tests
    // are strict less-than (unordered fails): R < Slide -> 1, R < Waggle + Slide -> 2, else 0.
    {
        float const sum = (float)((double)head.buzzHeadTowardStyleWeightSlide +
                                  head.buzzHeadTowardStyleWeightWaggle +
                                  head.buzzHeadTowardStyleWeightStraightTo);
        double const pick = (double)std::rand() * sum * 3.0517578125e-05;
        if (pick < head.buzzHeadTowardStyleWeightSlide)
            m_HeadTowardStyle = BUZZ_HEAD_SLIDE;
        else if (pick < (double)head.buzzHeadTowardStyleWeightWaggle + head.buzzHeadTowardStyleWeightSlide)
            m_HeadTowardStyle = BUZZ_HEAD_WAGGLE;
        else
            m_HeadTowardStyle = BUZZ_HEAD_STRAIGHT_TO;
    }

    // Same shape for m_PassByStyle over StraightBy / EngineKill / m_BreakAway.
    {
        float const sum = (float)((double)pass.buzzPassByStyleWeightStraightBy +
                                  pass.buzzPassByStyleWeightEngineKill +
                                  pass.buzzPassByStyleWeightBreakAway);
        double const pick = (double)std::rand() * sum * 3.0517578125e-05;
        if (pick < pass.buzzPassByStyleWeightStraightBy)
            m_PassByStyle = BUZZ_PASS_STRAIGHT_BY;
        else if (pick < (double)pass.buzzPassByStyleWeightEngineKill + pass.buzzPassByStyleWeightStraightBy)
            m_PassByStyle = BUZZ_PASS_ENGINE_KILL;
        else
            m_PassByStyle = BUZZ_PASS_BREAK_AWAY;
    }

    // Variance factor (2R - 1) * pct + 1 computed on the x87 stack, one float store.
    m_MinDistanceToHeadToward = head.buzzMinDistanceToHeadToward;
    {
        double const randValue = (double)std::rand() * 3.0517578125e-05;
        m_MinDistanceToHeadToward = (float)(((randValue + randValue - 1.0) * head.buzzMinDistanceToHeadTowardVariancePercent + 1.0) *
                           m_MinDistanceToHeadToward);
    }

    m_MaxTimeToHeadAway = head.buzzMaxTimeToHeadAway;
    m_DistanceToPassBy = pass.buzzDistanceToPassBy;
    m_PassByTime = pass.buzzPassByTime;
    m_HeadTowardEngineThrottle = head.buzzHeadTowardEngineThrottle;
    m_HeadTowardTurnThrottle = head.buzzHeadTowardTurnThrottle;

    // Retail configures Dodge/m_BreakAway through direct calls to ICF-folded one-store setters
    // (some carry borrowed names such as DeviceTRC::bind_to_dc, CAsteroidCube::set_state,
    // CAsteroidField::set_fill_dist); each is a plain store at the offset noted. Sources are
    // copied as raw dwords, never through the x87 stack.
    m_Dodge.m_Throttle = head.buzzHeadTowardEngineThrottle;               // [0x1630] FUN_062d9490, +0x94
    m_Dodge.m_ConeAngle = head.buzzDodgeConeAngle;                        // [0x1654] .text:062a66b0, +0x3c
    m_Dodge.m_ConeAngleVariancePercent = head.buzzDodgeConeAngleVariancePercent;  // [0x1658] .text:062a33e0, +0x40
    m_Dodge.m_WaggleAxisConeAngle = head.buzzDodgeWaggleAxisConeAngle;    // [0x165c] FUN_062d88b0,  +0x44
    m_Dodge.m_RollAngle = head.buzzDodgeRollAngle;                        // [0x1660] .text:062a33c0, +0x48
    m_Dodge.m_TurnThrottle = head.buzzDodgeTurnThrottle;                  // [0x1650] FUN_062d8910, +0x90
    // FUN_062d76b0 on <Idea>+0x14 writes DirectionPicker::m_WeightLeft/Right/Up/Down.
    m_Dodge.m_Picker.m_WeightLeft = head.buzzDodgeDirectionWeightLeft;     // [0x1640]
    m_Dodge.m_Picker.m_WeightRight = head.buzzDodgeDirectionWeightRight;   // [0x1644]
    m_Dodge.m_Picker.m_WeightUp = head.buzzDodgeDirectionWeightUp;         // [0x1648]
    m_Dodge.m_Picker.m_WeightDown = head.buzzDodgeDirectionWeightDown;     // [0x164c]
    // FUN_062d8950 writes +0xd4, which is m_VectorCc.z, not a field of its own.
    m_Dodge.m_VectorCc.z = head.buzzHeadTowardRollThrottle;              // [0x1638] FUN_062d8950, +0xd4
    // The only byte-sized copy in the chain.
    m_Dodge.m_RollFlipDirection = head.buzzHeadTowardRollFlipDirection; // [0x163c] FUN_062d8960, +0xd8
    m_Dodge.m_SlideThrottle = head.buzzSlideThrottle;                    // [0x166c] FUN_062d8930, +0xc8
    // The second FUN_062d76b0, on m_BreakAway's picker.
    m_BreakAway.m_Picker.m_WeightLeft = pass.buzzBreakDirectionWeightLeft;     // [0x1690]
    m_BreakAway.m_Picker.m_WeightRight = pass.buzzBreakDirectionWeightRight;   // [0x1694]
    m_BreakAway.m_Picker.m_WeightUp = pass.buzzBreakDirectionWeightUp;         // [0x1698]
    m_BreakAway.m_Picker.m_WeightDown = pass.buzzBreakDirectionWeightDown;     // [0x169c]

    m_PassByRollThrottle = pass.buzzPassByRollThrottle;                             // [0x16a8]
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
        if (!m_SysMgr->m_FormationLeaders.FollowerDirectiveGateA())
        {
            IObjRW* const target = m_SysMgr->m_Targeting.GetTarget();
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
// Internal helper, FUN_062c6170; called twice from Update().
// ----------------------------------------------------------------------------
void CBuzzBehavior::AcquireLockEffects()
{
    SystemManager* const sys = m_SysMgr;

    // FUN_062ed5a0; retail uses the result unchecked.
    IObjRW* const target = sys->m_Targeting.GetTarget();

    m_Face.PublishTargetID(target->GetID());   // FUN_062d4e50
    m_Face.SetScale94(m_HeadTowardTurnThrottle);   // FUN_062d9490
    m_Face.SetWatchObject(target);   // FUN_062d7510

    // FUN_062e8840 gates FUN_062d7640.
    if (CheckNavHelperFlagA(m_SysMgr))
    {
        Vector const worldUp{ 0.0f, 0.0f, 1.0f };
        m_Face.SetUpVector(worldUp);
    }

    m_Face.Update(m_DeltaTime);

    // FUN_062e5190. MoveIdea::SetScale40 is the .text:062a33e0 fold.
    float scale40;
    if (IsAlignedAndOutsideHeadingCone(&sys->m_SelfTarget, target, 0.0f))
    {
        m_Afterburner.Update(m_DeltaTime);
        scale40 = 1.0f;
    }
    else
    {
        m_Afterburner.Commit();
        scale40 = m_HeadTowardEngineThrottle;
    }
    m_Move.SetScale40(scale40);

    // get_id() is re-read, not reused.
    m_Move.PublishTargetID(target->GetID());

    // Negated z column of the own ship's transform; FUN_062d5890 = MoveIdea::SetDirection.
    Matrix const& rotation = sys->m_SelfTarget.m_Iface->GetTransform().rotation;
    Vector dir;
    dir.x = -rotation.e[0][2];
    dir.y = -rotation.e[1][2];
    dir.z = -rotation.e[2][2];
    m_Move.SetDirection(dir);

    m_Move.Update(m_DeltaTime);
}

// ----------------------------------------------------------------------------
// LAB_062c66cb + LAB_062c66f2: retail's shared "commit a fate to Dodge" epilogue, reached
// from five sites across both m_HeadTowardStyle switches. Per site only the fate and the
// interval pair differ (BuzzDodgeInterval* for fates 0 and 3, BuzzSlideInterval* for fate 2).
// The fate is the DodgeIdea style: 0 Waggle, 2 Slide, 3 Corkscrew. The three stores are ICF
// folds called by borrowed names (CSimple::SetOwnerPlayer, CAttachedEquip::SetFate,
// TextRenderContext::set_origin_h).
// ----------------------------------------------------------------------------
void CBuzzBehavior::ApplySteeringFate(int fate, float interval, float intervalVariance)
{
    m_Dodge.m_DodgeStyle = fate;                                           // .text:062d8920, +0xb4
    m_Dodge.m_IntervalTime = interval;                                     // .text:063275d0, +0x34
    m_Dodge.m_IntervalTimeVariancePercent = intervalVariance;              // .text:063275f0, +0x38

    m_Dodge.Update(m_DeltaTime);   // DodgeIdea::Update, LAB_062d7950
}

// ----------------------------------------------------------------------------
// Slot 7, LAB_062c62a0. m_BuzzState: 0 head away,
// 1 head toward, 2 pass by.
// ----------------------------------------------------------------------------
int CBuzzBehavior::Update()
{
    IObjRW* const handle = m_SysMgr->m_Targeting.GetTarget();   // FUN_062ed5a0

    // Retail inlines FUN_062d09b0 (AITarget::Init) into a stack AITarget, the same 0x88-byte
    // record LargeShipBehavior::Update builds. Only Init's stores happen; every other slice is
    // behind a cache guard Init clears.
    AITarget record;
    record.Init(m_OwnerContext, handle);

    // Retail writes the record's interface pointers before testing either.
    if (m_OwnerContext == nullptr || handle == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    // SysMgr+0x14fc, the first argument to all four intercept probes.
    AITarget* const navRecord = &m_SysMgr->m_SelfTarget;

    // SysMgr+0x1584, the personality: m_BuzzHeadParams at +0x1618, m_BuzzPassParams at
    // +0x1678, m_FormationParams at +0x17cc.
    pub::AI::Personality const& pers = m_SysMgr->m_PersonalityData;

    int result = BEHAVIOR_UPDATE_RUNNING;  // EDI throughout retail; becomes m_UpdateResult.

    Vector& candidatePos = record.m_CachedPos;

    // ------------------------------------------------------------------
    // "Immediate direction" fast path, only when m_BuzzState != 2. Both exits go to the shared
    // tail (LAB_062c6cda), so the timeout check below still runs.
    // ------------------------------------------------------------------
    bool fastPathTaken = false;
    if (m_BuzzState != BUZZ_STATE_PASS_BY)
    {
        // FUN_062e4f60 / FUN_062e4d00, arguments in retail's push order. Strict less-than.
        if (IsTargetCoAlignedAndAhead(navRecord, &record, 0.0f) &&
            GetInterceptClearance(navRecord, &record) < m_FastPathRange)
        {
            // Handle->vtbl[0xc]() returns the 3x3 basis.
            Matrix const& basis = FetchHandleBasis(record.m_Iface);
            {
                m_Face.SetBasis(basis);   // FUN_062d75c0

                // FUN_062d93c0; pi/8, wider than the pi/32 ctor default.
                m_Face.SetAngleWeight8c(0.3926991f);  // 0x3ec90fdb

                m_Face.SetScale94(1.0f);   // FUN_062d9490

                // The return value is used here (CMP EAX,1).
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

                m_Move.SetDirectionFrom(&basis);   // FUN_062d58f0

                // CAsteroidCube::set_state, the .text:062a33e0 fold.
                m_Move.SetScale40(1.0f);

                m_Move.Update(m_DeltaTime);
            }

            // Retail compares the unrounded x87 sum (FST, not FSTP); less-equal and unordered
            // take the reset-and-1 arm.
            double const sum308 = (double)(m_FastPathElapsed) + (double)(m_DeltaTime);
            m_FastPathElapsed = (float)(sum308);
            if (sum308 > (double)(m_FastPathMaxDuration))
            {
                result = BEHAVIOR_UPDATE_BUSY;
            }
            else
            {
                m_FastPathElapsed = 0.0f;
                result = BEHAVIOR_UPDATE_RUNNING;
            }
            fastPathTaken = true;
        }
    }

    if (!fastPathTaken)
    {
        // Shared landing pad: the m_BuzzState == 2 entry skips the m_PosValid test, but there the
        // flag is still Init's 0, so the guarded RefreshPos covers both entries.
        record.RefreshPos();

        // ------------------------------------------------------------------
        // m_BuzzState == 0, the head-away stage.
        // ------------------------------------------------------------------
        if (m_BuzzState == BUZZ_STATE_HEAD_AWAY)
        {
            // IObjAffect slot 8 (named from Server.dll's Ship forwarder .text:06d02a70);
            // retail discards the result.
            (void)ObjAffectOf(m_OwnerContext)->GetFormationFollowerCount();

            // FUN_062e4350. True enters the m_HeadTowardStyle switch; false moves to head-toward.
            if (IsWithinInterceptRange(navRecord, &record, m_MinDistanceToHeadToward))
            {
                // Any other style goes straight to the timer. No own field is written here.
                switch (m_HeadTowardStyle)
                {
                case BUZZ_HEAD_STRAIGHT_TO:
                {
                    // Retail pushes the argument before the branch and both arms tick Afterburner,
                    // so the tick is hoisted.
                    m_Afterburner.Update(m_DeltaTime);

                    // TEST AH,0x44 / JP is MSVC's equality idiom: taken on not-equal or
                    // unordered. The second switch gates the same field with JNP.
                    if (pers.m_BuzzHeadParams.buzzHeadTowardRollThrottle != 0.0f)   // [0x1638]
                    {
                        ApplySteeringFate(DODGE_STYLE_CORKSCREW, pers.m_BuzzHeadParams.buzzDodgeIntervalTime,
                                          pers.m_BuzzHeadParams.buzzDodgeIntervalTimeVariancePercent);
                    }
                    else
                    {
                        m_Move.SetScale40(1.0f);

                        // SysMgr[+0x14fc][+0x84]->vtbl[0xc](); retail inlines the negated
                        // z column instead of calling MoveIdea::SetDirectionFrom.
                        Matrix const& basis = FetchNavCandidateBasis(m_SysMgr);
                        {
                            Vector dir;
                            dir.x = -basis.e[0][2];
                            dir.y = -basis.e[1][2];
                            dir.z = -basis.e[2][2];
                            m_Move.SetDirection(dir);
                        }

                        // retail 062c6612-062c661a: `Move->vtbl[4](dt)`.
                        m_Move.Update(m_DeltaTime);

                        // AITarget::RefreshPos inlined on SysMgr+0x14fc (guard +0x157a).
                        navRecord->RefreshPos();

                        // FUN_062d7590 = FaceIdea::SetDirection.
                        Vector const leadMinusCandidate{
                            navRecord->m_CachedPos.x - candidatePos.x,
                            navRecord->m_CachedPos.y - candidatePos.y,
                            navRecord->m_CachedPos.z - candidatePos.z };
                        m_Face.SetDirection(leadMinusCandidate);

                        m_Face.SetScale94(1.0f);   // FUN_062d9490

                        // FUN_062e8840 gates FUN_062d7640 (FaceIdea::SetUpVector).
                        if (CheckNavHelperFlagA(m_SysMgr))
                        {
                            Vector const worldUp{ 0.0f, 0.0f, 1.0f };
                            m_Face.SetUpVector(worldUp);
                        }

                        m_Face.Update(m_DeltaTime);
                    }
                    break;
                }
                case BUZZ_HEAD_SLIDE:
                    // Retail enters the epilogue at LAB_062c66f2, past the push sequence, but
                    // performs the same three stores.
                    m_Afterburner.Update(m_DeltaTime);
                    ApplySteeringFate(DODGE_STYLE_SLIDE, pers.m_BuzzHeadParams.buzzSlideIntervalTime,
                                      pers.m_BuzzHeadParams.buzzSlideIntervalTimeVariancePercent);
                    break;
                case BUZZ_HEAD_WAGGLE:
                    m_Afterburner.Update(m_DeltaTime);
                    ApplySteeringFate(DODGE_STYLE_WAGGLE, pers.m_BuzzHeadParams.buzzDodgeIntervalTime,
                                      pers.m_BuzzHeadParams.buzzDodgeIntervalTimeVariancePercent);
                    break;
                default:
                    break;
                }

                // Timer, LAB_062c6705: reached only by falling out of the switch; the
                // m_BuzzState != 0 and head-toward-commit paths jump past it. Retail re-seeds
                // Result (EDI was scratch in the cases) and compares the unrounded sum.
                result = BEHAVIOR_UPDATE_RUNNING;
                double const sum340 = (double)(m_DeltaTime) + (double)(m_HeadAwayElapsed);
                m_HeadAwayElapsed = (float)(sum340);
                if (!(sum340 < (double)(m_MaxTimeToHeadAway)))
                {
                    result = BEHAVIOR_UPDATE_FINISHED;
                }
            }
            else
            {
                // Head-toward commit, in retail's order C, B, A.
                m_Afterburner.Commit();
                m_Face.Commit();
                m_Move.Commit();
                m_BuzzState = BUZZ_STATE_HEAD_TOWARD;

                // FUN_062ecc60 / FUN_062ecce0 on the SysMgr+0x1364 record.
                FormationLeaderState& leaderRec = m_SysMgr->m_FormationLeaders;
                if (pers.m_FormationParams.breakApartFormationOnBuzzHeadToward != 0)     // [0x17ec]
                {
                    leaderRec.NotifyFormationLeader1(pers.m_FormationParams.breakFormationOnBuzzHeadTowardTime);
                }
                if (pers.m_FormationParams.regroupFormationOnBuzzHeadToward != 0)        // [0x17f4]
                {
                    leaderRec.NotifyFormationLeader2();
                }
            }
        }

        // ------------------------------------------------------------------
        // LAB_062c672b: m_BuzzState == 1, the head-toward stage. Runs in the same tick as the
        // head-toward commit above.
        // ------------------------------------------------------------------
        if (m_BuzzState == BUZZ_STATE_HEAD_TOWARD)
        {
            if (IsWithinInterceptRange(navRecord, &record, m_DistanceToPassBy))
            {
                // Transition to pass-by. This path skips the shared `Result = 0` merge, so
                // Result keeps its entry seed of 1.
                m_Face.Commit();
                m_Move.Commit();

                // FUN_062e8850.
                if (CheckNavHelperFlagB(m_SysMgr))
                {
                    m_Afterburner.Update(m_DeltaTime);
                }
                else
                {
                    m_Afterburner.Commit();
                }
                m_BuzzState = BUZZ_STATE_PASS_BY;

                if (pers.m_FormationParams.breakApartFormationOnBuzzPassBy != 0)
                {
                    m_SysMgr->m_FormationLeaders.NotifyFormationLeader1(
                        pers.m_FormationParams.breakFormationOnBuzzPassByTime);
                }
                if (pers.m_FormationParams.regroupFormationOnBuzzPassBy != 0)
                {
                    m_SysMgr->m_FormationLeaders.NotifyFormationLeader2();
                }
                if (pers.m_BuzzPassParams.buzzDropBombOnPassBy != 0)
                {
                    m_SysMgr->m_GunGroups.DropAllMines();   // FUN_062eb550
                }
            }
            else
            {
                if (IsWithinInterceptRange(navRecord, &record, m_MinDistanceToHeadToward))
                {
                    // A second, independent m_HeadTowardStyle switch. Each case refreshes both
                    // records, then compares the candidate angle strictly below its threshold:
                    // DAT_0639f5d0 pi/8, DAT_0639f534 pi/16, DAT_0639f5d4 pi/2.
                    switch (m_HeadTowardStyle)
                    {
                    case BUZZ_HEAD_STRAIGHT_TO:
                    {
                        record.RefreshPos();
                        navRecord->RefreshPos();

                        // The second gate tests the same [0x1638] as the first switch, with JNP:
                        // equal goes to AcquireLockEffects().
                        bool const withinAngle =
                            ReadCandidateMetric(m_SysMgr, candidatePos) < 0.3926991f;  // DAT_0639f5d0
                        if (withinAngle && pers.m_BuzzHeadParams.buzzHeadTowardRollThrottle != 0.0f)
                        {
                            ApplySteeringFate(DODGE_STYLE_CORKSCREW, pers.m_BuzzHeadParams.buzzDodgeIntervalTime,
                                              pers.m_BuzzHeadParams.buzzDodgeIntervalTimeVariancePercent);
                        }
                        else
                        {
                            AcquireLockEffects();  // LAB_062c6b47
                        }
                        break;
                    }
                    case BUZZ_HEAD_SLIDE:
                        record.RefreshPos();
                        navRecord->RefreshPos();
                        if (ReadCandidateMetric(m_SysMgr, candidatePos) < 0.19634955f)  // DAT_0639f534
                        {
                            ApplySteeringFate(DODGE_STYLE_SLIDE, pers.m_BuzzHeadParams.buzzSlideIntervalTime,
                                              pers.m_BuzzHeadParams.buzzSlideIntervalTimeVariancePercent);
                        }
                        else
                        {
                            AcquireLockEffects();
                        }
                        break;
                    case BUZZ_HEAD_WAGGLE:
                    {
                        // Not the shared epilogue: a guide-vector write sits between the fate
                        // stores and the Dodge tick.
                        record.RefreshPos();
                        navRecord->RefreshPos();
                        if (ReadCandidateMetric(m_SysMgr, candidatePos) < 1.5707964f)  // DAT_0639f5d4
                        {
                            m_Dodge.m_DodgeStyle = DODGE_STYLE_WAGGLE;                                 // .text:062d8920
                            m_Dodge.m_IntervalTime = pers.m_BuzzHeadParams.buzzDodgeIntervalTime;                // [0x1664] .text:063275d0
                            m_Dodge.m_IntervalTimeVariancePercent = pers.m_BuzzHeadParams.buzzDodgeIntervalTimeVariancePercent; // [0x1668] .text:063275f0

                            // Retail repeats both flag-gated refreshes; they are no-ops by now.
                            navRecord->RefreshPos();
                            record.RefreshPos();

                            // Operand order is reversed relative to the first switch's case 0
                            // (candidate minus lead), as in retail.
                            Vector guide;
                            guide.x = candidatePos.x - navRecord->m_CachedPos.x;
                            guide.y = candidatePos.y - navRecord->m_CachedPos.y;
                            guide.z = candidatePos.z - navRecord->m_CachedPos.z;
                            m_Dodge.SetPreferredForward(guide);   // FUN_062d88c0

                            m_Dodge.Update(m_DeltaTime);
                        }
                        else
                        {
                            AcquireLockEffects();
                        }
                        break;
                    }
                    default:
                        // Calls nothing, unlike the cases' own fallback.
                        break;
                    }
                }
                else
                {
                    // Lost lock: run AcquireLockEffects() at full intensity, then restore the
                    // Personality values.
                    m_HeadTowardEngineThrottle = 1.0f;
                    m_HeadTowardTurnThrottle = 1.0f;
                    AcquireLockEffects();
                    m_HeadTowardEngineThrottle = pers.m_BuzzHeadParams.buzzHeadTowardEngineThrottle;   // [0x1630]
                    m_HeadTowardTurnThrottle = pers.m_BuzzHeadParams.buzzHeadTowardTurnThrottle;     // [0x1634]
                }

                // LAB_062c6b4e: merge point for the second switch and the lost-lock path,
                // not the pass-by transition.
                result = BEHAVIOR_UPDATE_BUSY;
            }
        }

        // ------------------------------------------------------------------
        // LAB_062c6b50: m_BuzzState == 2, the pass-by stage. Also runs in the same tick as the
        // transition above.
        // ------------------------------------------------------------------
        if (m_BuzzState == BUZZ_STATE_PASS_BY)
        {
            // Compare on the unrounded sum, strictly less.
            double const sum338 = (double)(m_PassByElapsed) + (double)(m_DeltaTime);
            m_PassByElapsed = (float)(sum338);
            if (sum338 < (double)(m_PassByTime))
            {
                switch (m_PassByStyle)
                {
                case BUZZ_PASS_BREAK_AWAY:
                    // All four on m_BreakAway (BreakAwayIdea).
                    m_BreakAway.m_TurnThrottle = pers.m_BuzzPassParams.buzzBreakTurnThrottle;   // FUN_062d9490, +0x94
                    m_BreakAway.m_BreakStyle = BREAK_STYLE_SIDEWAYS;   // .text:063275d0 fold, +0x34
                    m_BreakAway.SetWatchObject(static_cast<IObjRW const*>(record.m_Iface));   // FUN_062d9450
                    m_BreakAway.Update(m_DeltaTime);   // LAB_062d8a50
                    break;
                case BUZZ_PASS_STRAIGHT_BY:
                    m_Face.PublishTargetID(0);   // FUN_062d4e50
                    // FUN_062d75e0 (FaceIdea::SetAxis); the roll throttle goes in .z.
                    {
                        Vector axis;
                        axis.x = 0.0f;
                        axis.y = 0.0f;
                        axis.z = m_PassByRollThrottle;
                        m_Face.SetAxis(axis);
                    }
                    m_Face.Update(m_DeltaTime);

                    m_Move.PublishTargetID(0);   // FUN_062d4e50
                    m_Move.SetScale40(1.0f);
                    {
                        // Same inlined negated-z-column sequence as the first switch's case 0.
                        Matrix const& basis = FetchNavCandidateBasis(m_SysMgr);
                        Vector dir;
                        dir.x = -basis.e[0][2];
                        dir.y = -basis.e[1][2];
                        dir.z = -basis.e[2][2];
                        m_Move.SetDirection(dir);
                    }
                    m_Move.Update(m_DeltaTime);
                    break;
                default:
                    // m_PassByStyle == 2 only; other values just zero Result (LAB_062c6cbf).
                    if (m_PassByStyle == BUZZ_PASS_ENGINE_KILL)
                    {
                        m_SysMgr->m_Thrust.SetEngineActive(false);   // FUN_062e91d0

                        m_Face.SetWatchObject(handle);   // FUN_062d7510; Handle is non-null here

                        m_Face.SetScale94(1.0f);
                        m_Face.Update(m_DeltaTime);
                    }
                    break;
                }
                result = BEHAVIOR_UPDATE_BUSY;
            }
            else
            {
                // Give up the maneuver and restart at head away.
                m_PassByElapsed = 0.0f;
                m_HeadAwayElapsed = 0.0f;
                m_BuzzState = BUZZ_STATE_HEAD_AWAY;
                result = BEHAVIOR_UPDATE_FINISHED;
            }
        }
    }

    // ------------------------------------------------------------------
    // LAB_062c6cda, the shared tail of every path including the fast path.
    // FUN_062e8810 reads SysMgr's byte at +0x5c.
    // ------------------------------------------------------------------
    if (CheckNavHelperTimeout(m_SysMgr))
    {
        result = BEHAVIOR_UPDATE_FINISHED;
    }

    m_UpdateResult = result;
    return result;
}

// Handle->vtbl[0xc]() (get_transform) on the stack record's Iface (Record+0x84), no null test.
Matrix const& CBuzzBehavior::FetchHandleBasis(IObjInspect const* handle)
{
    return handle->GetTransform().rotation;
}

// SysMgr[+0x14fc][+0x84]->vtbl[0xc](): the own ship's orientation; never null-tested.
Matrix const& CBuzzBehavior::FetchNavCandidateBasis(SystemManager* sysMgr)
{
    return sysMgr->m_SelfTarget.m_Iface->GetTransform().rotation;
}

// The three SysMgr+0x34 byte probes (the timer table's getters).
bool CBuzzBehavior::CheckNavHelperTimeout(SystemManager* sysMgr)
{
    return sysMgr->m_Timers.IsTimer0Active();   // FUN_062e8810
}

bool CBuzzBehavior::CheckNavHelperFlagA(SystemManager* sysMgr)
{
    return sysMgr->m_Timers.IsTimer5Active();   // FUN_062e8840
}

bool CBuzzBehavior::CheckNavHelperFlagB(SystemManager* sysMgr)
{
    return sysMgr->m_Timers.IsTimer4Active();   // FUN_062e8850
}

// FUN_062e1e20 = AngleToBasisZColumn3 (VectorOps.h), cdecl. The lead point is the own
// m_SelfTarget.m_CachedPos itself (SysMgr+0x1508), not a copy.
double CBuzzBehavior::ReadCandidateMetric(SystemManager* sysMgr, Vector const& candidatePos)
{
    Matrix const* const basis = &FetchNavCandidateBasis(sysMgr);
    return AngleToBasisZColumn3(basis, &sysMgr->m_SelfTarget.m_CachedPos, &candidatePos);
}
