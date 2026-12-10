// The Face behavior: turns the ship to point at an object, a point or an orientation, including
// the engine-kill manoeuvre tuned by the personality's EngineKillParams.
//
// The class is declared in FaceBehavior.h; FaceKind (DirectiveOps.h) selects the target kind.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FaceBehavior.

#include "FaceBehavior.h"
#include "Common/PathfindManager.h"

#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PubAI.h"
#include "AI/AITargetList.h"

#include <cstdint>
#include "AI/AISteerInternal.h"

// Retail: 0x062c88e0
CFaceBehavior::CFaceBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_TargetKind(FACE_KIND_NONE)
    , m_TargetWatcher()
    , m_Orientation()
    , m_TargetPosition{}
    , m_Move()
    , m_Face()
    , m_Afterburner()
    , m_FaceAxisSet(0)
    , m_FaceAxisX(0.0f)
    , m_FaceAxisY(0.0f)
    , m_FaceAxisZ(0.0f)
    , m_KillEngine(1)
    , m_LockedOn(0)
    , m_EngineKillStateElapsed(0.0f)
    , m_ThrottleRequested(0)
    , m_AfterburnerElapsed(0.0f)
{
}

// Retail: 0x062c8a30
CFaceBehavior::~CFaceBehavior()
{
    // The original's order: m_Face, m_Move, m_TargetWatcher.
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
    m_TargetWatcher.Set(nullptr);
}

// Retail: 0x062c8ac0
bool CFaceBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (!BindContext(owner, manager, sys))
        return false;

    // Unlike CDockBehavior, the original does not bind m_Move here.
    m_Face.SetContext(owner, sys, manager);

    m_Afterburner.SetContext(owner, sys, manager);

    // The result is unused; the call queries the owner's turn rate through a virtual call.
    Behavior_GetAngularSpeedXY(m_OwnerContext, 0.0f, 1.0f);

    return true;
}

// Retail: 0x062c9320
void CFaceBehavior::OnEngage()
{
    CBehavior::OnEngage();

    m_LockedOn = 0;
    m_EngineKillStateElapsed = 0.0f;

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    m_SysMgr->Thrust.SetEngineActive(m_KillEngine == 0);

    m_FaceAxisSet = 0;
    m_FaceAxisX = 0.0f;
    m_FaceAxisY = 0.0f;
    m_FaceAxisZ = 0.0f;
    m_AfterburnerElapsed = 0.0f;
}

// Retail: 0x062c9380
void CFaceBehavior::OnDisengage()
{
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) == 0 && m_TargetWatcher.Target() != nullptr)
    {
        m_TargetWatcher.Set(nullptr);
    }

    m_Face.Commit();

    // CAfterburnerIdea::Commit: afterburner off.
    m_Afterburner.Commit();

    CBehavior::OnDisengage();
}

// Retail: 0x062c8c10
int CFaceBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0 && m_TargetKind == FACE_KIND_OBJECT && GetWatchedRawBlock() != nullptr)
    {
        BehaviorReadiness const mode = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
        m_Readiness = mode;
        return mode;
    }

    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;
    SystemManager* const sys = m_SysMgr;
    if (!sys->FormationLeaders.FollowerDirectiveGateA())
    {
        // A cached pathfind obstacle skips the scan. Retail also copies m_CachedObstacleID into
        // a local that nothing reads.
        PathfindManager* const pathfind = m_BehaviorMgr->GetPathfind();
        if (!(pathfind->GetCachedObstacleID() != 0 && pathfind->HasCachedObstacle()))
        {
            IObjInspect* const closest = sys->Timers.FindClosestHostileTarget(sys->PersonalityData.EngineKillParams.EngineKillMaxTargetDistance);
            m_TargetWatcher.Set(static_cast<IObjRW*>(closest));

            IObjRW* const watched = GetWatchedRawBlock();
            if (watched != nullptr)
            {
                // Fighters and freighters only.
                Uint type;
                watched->GetType(type);
                if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
                {
                    // Own speed squared on the x87 stack, strictly above 2500.0f.
                    Vector const v = sys->SelfTarget.Iface->GetVelocity();
                    double const speedSq = ((double)v.z * v.z + (double)v.y * v.y) +
                                           (double)v.x * v.x;
                    if (speedSq > 2500.0)
                    {
                        result = sys->Timers.IsTimer3Active() ? BEHAVIOR_READINESS_SELECT : BEHAVIOR_READINESS_WEIGHTED;
                    }
                }
            }
        }
    }

    if (m_Disabled)
        result = BEHAVIOR_READINESS_DISABLED;
    m_Readiness = result;
    return result;
}

// Retail: 0x062c8d80
EvaluateResult CFaceBehavior::Evaluate(unsigned int context)
{
    (void)context;
    if (!g_PlayerTrailAvailable)
        return EVAL_SKIP;

    // The owner's own target goes to the ship's TargetManager.
    IObjRW* target = nullptr;
    m_OwnerContext->GetTarget(target);
    m_SysMgr->Targeting.RetargetOwner(target, SUBOBJ_ID_NONE);
    return EVAL_BLOCKED;
}

// ----------------------------------------------------------------------------
// The engine-kill manoeuvre: cut the engines, coast, and rotate to face a target, tuned by the
// personality's EngineKillUseStruct.
//
// The pi/2 and pi/16 gates are the float constants widened to double, so they lie slightly
// above the doubles nearest pi/2 and pi/16.
// Retail: 0x062c8de0
int CFaceBehavior::Update()
{
    // Abort request, consumed here.
    if (m_ThrottleRequested != 0)
    {
        m_ThrottleRequested = 0;
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return m_UpdateResult;
    }

    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::EngineKillUseStruct const& engineKill =
        sys->PersonalityData.EngineKillParams;

    double const WIDE_BEARING_GATE = 1.5707963705062866;    // float pi/2 widened to double
    double const FACE_LOCK_GATE    = 0.19634954631328583;   // float pi/16 widened to double

    // The pending result starts as BEHAVIOR_UPDATE_ABORTED.
    int result = BEHAVIOR_UPDATE_ABORTED;

    // A player-flown ship skips the re-validation block and goes straight to the switch.
    if (!sys->SelfTarget.Iface->IsPlayer())
    {
        // Four gates in the original's evaluation order; any failure goes to the
        // re-validation block below.
        IObjRW* const watchedBlock = GetWatchedRawBlock();

        bool stillTurning = false;
        if (m_TargetWatcher.Target() != nullptr && watchedBlock != nullptr)
        {
            // Continue only when non-zero.
            if (engineKill.EngineKillUseAfterburner != 0.0f)
            {
                // Strictly less (unordered fails).
                if (m_AfterburnerElapsed < engineKill.EngineKillAfterburnerTime)
                {
                    // The argument order is the opposite of the second BearingAngleToIface
                    // call below: Self is the owner, Target the watched block.
                    double const bearing = BearingAngleToIface(m_OwnerContext, watchedBlock); // kept unrounded

                    // Strictly greater: the ship has not finished rotating yet.
                    stillTurning = (bearing > WIDE_BEARING_GATE);
                }
            }
        }

        if (stillTurning)
        {
            // Keep coasting and steering; returns 0 without reaching the switch.
            m_AfterburnerElapsed += m_DeltaTime;
            // CAfterburnerIdea::Update holds the afterburner on.
            m_Afterburner.Update(m_DeltaTime);

            // Face a zero axis.
            Vector zeroAxis;
            Vec3Assign(&zeroAxis, 0.0f, 0.0f, 0.0f);
            m_Face.SetAxis(zeroAxis);
            m_Face.Update(m_DeltaTime);

            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        // Re-validate the watch. CAfterburnerIdea::Commit turns the afterburner off.
        m_Afterburner.Commit();

        if (m_LockedOn != 0)
        {
            // Strictly less keeps the accumulator running.
            if (m_EngineKillStateElapsed < engineKill.EngineKillFaceTime)
            {
                result = BEHAVIOR_UPDATE_BUSY;
                m_EngineKillStateElapsed += m_DeltaTime;
            }
            else
            {
                // Give up on this watch entirely.
                m_EngineKillStateElapsed = 0.0f;
                if (m_TargetWatcher.Target() != nullptr)
                    m_TargetWatcher.Set(nullptr);
                result = BEHAVIOR_UPDATE_FINISHED;
            }
        }
        else if (m_TargetWatcher.Target() != nullptr && GetWatchedRawBlock() != nullptr)
        {
            // Retail re-reads the watcher here, after the Commit() above, instead of reusing
            // the earlier value.
            IObjRW* const freshBlock = GetWatchedRawBlock();
            m_TargetKind = FACE_KIND_OBJECT;

            // The original tests the watcher three more times here; those branches are dead
            // after the guards above, and only the call remains.
            // Operands are reversed relative to the first call: Self is the watched block.
            double const angle = BearingAngleToIface(freshBlock, m_OwnerContext); // kept unrounded

            // An angle within pi/16 is "locked on".
            if (angle > FACE_LOCK_GATE)
            {
                // Anything but strictly-less (unordered included) ends the attempt.
                if (!(m_EngineKillStateElapsed < engineKill.EngineKillSearchTime))
                {
                    result = BEHAVIOR_UPDATE_ABORTED;
                }
                else
                {
                    result = BEHAVIOR_UPDATE_BUSY;
                    m_EngineKillStateElapsed += m_DeltaTime;
                }
            }
            else
            {
                // Locked on.
                m_LockedOn = 1;
                m_EngineKillStateElapsed = 0.0f;
                result = BEHAVIOR_UPDATE_RUNNING;

                // SelfTarget is the ship's own AITarget record. The compare uses the
                // unrounded return, hence double.
                double const clearance = GetInterceptClearanceOfIface(
                    &sys->SelfTarget, GetWatchedRawBlock());

                // Strictly greater (unordered skips).
                if (clearance > engineKill.EngineKillMaxTargetDistance)
                    result = BEHAVIOR_UPDATE_FINISHED;
            }
        }
        // Otherwise straight to the switch with result still BEHAVIOR_UPDATE_ABORTED.
    }

    // Any other m_TargetKind goes to the shared tail.
    switch (m_TargetKind)
    {
    case FACE_KIND_OBJECT:
    {
        if (m_FaceAxisSet != 0)
        {
            // GetTransform() is called and the result discarded, as in the original.
            (void)sys->SelfTarget.Iface->GetTransform();

            // Face the axis m_FaceAxisX/Y/Z.
            Vector axis;
            Vec3Assign(&axis, m_FaceAxisX, m_FaceAxisY, m_FaceAxisZ);
            m_Face.SetAxis(axis);
        }
        else
        {
            // Watch the object.
            m_Face.SetWatchObject(GetWatchedRawBlock());

            // The only arm that returns early, skipping the shared tail.
            if (GetWatchedRawBlock() == nullptr)
            {
                m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
                return BEHAVIOR_UPDATE_ABORTED;
            }
        }
        break;
    }
    case FACE_KIND_POINT:
    {
        if (m_FaceAxisSet != 0)
        {
            Vector const col2 = MatrixColumn2(
                sys->SelfTarget.Iface->GetTransform().rotation);
            Vector negCol2;
            negCol2 = -col2;

            // |FaceAxis|^2, kept on the x87 stack, hence double.
            Vector axis;
            Vec3Assign(&axis, m_FaceAxisX, m_FaceAxisY, m_FaceAxisZ);
            double const magnitudeSquared = ((double)axis.x * axis.x
                                             + (double)axis.y * axis.y)
                                          + (double)axis.z * axis.z;

            // Strictly > 0 uses the explicit axis (tag 5).
            if (magnitudeSquared > 0.0)
                m_Face.SetAxis(axis);
            else
                m_Face.SetDirection(negCol2);
        }
        else
        {
            bool frameBuilt = false;
            if (!sys->Thrust.CheckSteeringGate())
            {
                sys->SelfTarget.RefreshPos();

                Vector diff;
                Vec3Assign(&diff,
                           m_TargetPosition.x - sys->SelfTarget.CachedPos.x,
                           m_TargetPosition.y - sys->SelfTarget.CachedPos.y,
                           m_TargetPosition.z - sys->SelfTarget.CachedPos.z);

                frameBuilt = BuildPerpendicularFrame(diff, &m_Orientation, 0.999f /* cos 2.56 degrees */, nullptr);
            }

            if (!frameBuilt)
            {
                // Retail recomputes the cache check and the difference here.
                sys->SelfTarget.RefreshPos();

                Vector diff;
                Vec3Assign(&diff,
                           m_TargetPosition.x - sys->SelfTarget.CachedPos.x,
                           m_TargetPosition.y - sys->SelfTarget.CachedPos.y,
                           m_TargetPosition.z - sys->SelfTarget.CachedPos.z);

                // The original copies the returned frame into m_Orientation.
                Matrix frame;
                BuildOrientationBasis(frame,
                                      sys->SelfTarget.Iface->GetTransform().rotation,
                                      diff, nullptr);
                m_Orientation = frame;
            }

            // Face along the basis.
            m_Face.SetBasis(m_Orientation);
        }
        break;
    }
    case FACE_KIND_ORIENTATION:
        m_Face.SetBasis(m_Orientation);
        break;
    case FACE_KIND_AHEAD:
    {
        Vector const col2 = MatrixColumn2(
            sys->SelfTarget.Iface->GetTransform().rotation);
        Vector negCol2;
        negCol2 = -col2;
        m_Face.SetDirection(negCol2);
        break;
    }
    default:
        // Any other m_TargetKind, FACE_KIND_NONE included.
        break;
    }

    // Shared tail.
    sys->Thrust.SetEngineActive(m_KillEngine == 0);

    m_Face.Update(m_DeltaTime);

    // IsPlayer() a second time; a player-flown ship always returns BEHAVIOR_UPDATE_RUNNING.
    if (sys->SelfTarget.Iface->IsPlayer())
        result = BEHAVIOR_UPDATE_RUNNING;

    m_UpdateResult = result;
    return result;
}

// Every failure path clears BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED and returns false.
// Retail: 0x062c8b30
bool CFaceBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    if (directiveOp == nullptr)
    {
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }

    pub::AI::CDirectiveFaceOp const* const op = static_cast<pub::AI::CDirectiveFaceOp const*>(directiveOp);
    m_KillEngine = op->KillEngine;
    int const kind = op->Mode;
    m_TargetKind = (FaceKind)kind;

    switch (kind)
    {
    case FACE_KIND_OBJECT:
    {
        // The watch must be live.
        IObjRW* const t = m_SysMgr->Timers.FindVerifiedObject(&op->TargetID);
        m_TargetWatcher.Set(t);
        if (GetWatchedRawBlock() == nullptr)
        {
            m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            return false;
        }
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    case FACE_KIND_POINT:
    {
        m_TargetPosition = op->FacePoint;
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    case FACE_KIND_ORIENTATION:
    {
        m_Orientation = op->Orientation;
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    case FACE_KIND_AHEAD:
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_TargetKind = FACE_KIND_AHEAD;
        return true;
    default:
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }
}

// Retail: 0x062c93c0
void CFaceBehavior::SetDirection(Vector const& offset)
{
    // FACE_KIND_POINT always sets; FACE_KIND_OBJECT sets only for a non-zero offset; any other
    // kind clears.
    if (m_TargetKind != FACE_KIND_POINT)
    {
        float const magnitudeSquared = offset.x * offset.x + offset.y * offset.y + offset.z * offset.z;
        if (m_TargetKind != FACE_KIND_OBJECT || !(magnitudeSquared > 0.0f))
        {
            m_FaceAxisSet = 0;
            return;
        }
    }

    m_FaceAxisSet = 1;
    m_FaceAxisX = -offset.y;
    m_FaceAxisY = -offset.x;
    m_FaceAxisZ = offset.z;

    // Rescale only for a strictly positive factor; the reciprocal stays on the x87 stack,
    // unrounded, for both products.
    float const turnSensitivity = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (turnSensitivity > 0.0f)
    {
        double const rescale = 1.0 / (double)turnSensitivity;
        m_FaceAxisX = (float)(rescale * m_FaceAxisX);
        m_FaceAxisY = (float)(rescale * m_FaceAxisY);
    }

    // Clamp to [-1, 1]. Unordered takes -1.0f.
    if (!(m_FaceAxisX > -1.0f))
        m_FaceAxisX = -1.0f;
    else if (!(m_FaceAxisX < 1.0f))
        m_FaceAxisX = 1.0f;

    if (!(m_FaceAxisY > -1.0f))
        m_FaceAxisY = -1.0f;
    else if (!(m_FaceAxisY < 1.0f))
        m_FaceAxisY = 1.0f;
}

// Any throttle request aborts the manoeuvre on the next Update.
// Retail: 0x062c9530
void CFaceBehavior::SetThrottle(float throttle)
{
    (void)throttle;
    m_ThrottleRequested = 1;
}

// Drop the watch when the watched object is the one leaving.
// Retail: 0x062c89c0
void CFaceBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const watched = GetWatchedRawBlock();
    if (watched == nullptr)
        return;
    if (watched->GetID() != leftID)
        return;
    m_TargetWatcher.Set(nullptr);
}

// Retail: 0x062c8a00
IObjRW const* CFaceBehavior::GetTarget()
{
    return GetWatchedRawBlock();
}

IObjRW* CFaceBehavior::GetWatchedRawBlock() const
{
    return WatchedObject(m_TargetWatcher);
}
