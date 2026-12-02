// The Face behavior: turns the ship to point at an object, a point or an orientation, including
// the engine-kill manoeuvre tuned by the personality's m_EngineKillParams.
//
// The class is declared in common_facebehavior.h; FaceKind selects the target kind.
//
// Retail: Common.dll, class FaceBehavior.

#include "FaceBehavior.h"
#include "Common/PathfindManager.h" // PathfindManager (IBehaviorManager+0x0C)

#include "Common/SystemManager.h"  // SystemManager, ThrustManager::CheckSteeringGate (FUN_062e92e0)
#include "Common/AISteer.h"        // BearingAngleToIface, GetInterceptClearanceOfIface,
                                   // BuildPerpendicularFrame, BuildOrientationBasis
#include "Common/IObjInspectImpl.h"          // IObjInspect, ObjInspectOf
#include "Common/PubAI.h"            // pub::AI::Personality::EngineKillUseStruct
#include "AI/common_aitargetlist.h"   // SystemManagerTimerTable::FindClosestHostileTarget

#include <cstdint>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// FUN_062e74a0 is SystemManagerTimerTable::FindVerifiedObject.

// FaceBehavior, the engine-kill manoeuvre; layout notes are in common_facebehavior.h.

// FUN_062c88e0. FUN_062d2020 (Behavior's ctor), then the MoveIdea (+0x68, FUN_062d4e60),
// FaceIdea (+0xe0, FUN_062d6750) and AfterburnerIdea (+0x1a0, FUN_062da500) members, then the
// trailing own fields. Retail stores m_FaceAxisSet (+0x1b4) itself, so the AfterburnerIdea's 0x14
// bytes end there.
CFaceBehavior::CFaceBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_TargetKind2c(0)
    , m_Watcher30()
    , m_OrientMatrix38()
    , m_TargetPosition5c{}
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
    , m_Field1cc(0.0f)
    , m_Field1d0(0.9f)
    , m_ThrottleRequested(0)
    , m_AfterburnerElapsed(0.0f)
{
    // Retail's `CMP [this+0x30],0` right after the vptr store is dead (m_Watcher30 was just
    // zeroed) and is not reproduced.
}

// FUN_062c8a30 (FUN_062c8a10 is the scalar deleting destructor).
CFaceBehavior::~CFaceBehavior()
{
    // Retail's order: +0xf4 (Face), +0x7c (Move), +0x30.
    m_Face.m_Watcher.Set(nullptr);
    m_Move.m_Watcher.Set(nullptr);
    m_Watcher30.Set(nullptr);

    // FUN_062d2080 (~Behavior) runs as the base destructor.
}

// Slot 1, LAB_062c8ac0.
bool CFaceBehavior::SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3)
{
    if (!BindContext(param1, param2, param3))   // FUN_062d2090
        return false;

    // Unlike DockBehavior, retail does not call Move's slot 0 here.
    m_Face.SetContext(param1, param3, param2);

    m_Afterburner.SetContext(param1, param3, param2);

    // FUN_062e5b20.
    m_Field1cc = Behavior_GetAngularSpeedXY(m_OwnerContext, 0.0f, 1.0f);

    return true;
}

// Slot 3, FUN_062c9320.
void CFaceBehavior::OnEngage()
{
    CBehavior::OnEngage();                                              // FUN_062d20d0

    m_LockedOn = 0;
    m_EngineKillStateElapsed = 0.0f;

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                            // FUN_062d21d0

    // FUN_062e91d0.
    m_SysMgr->m_Thrust.SetEngineActive(m_KillEngine == 0);

    m_FaceAxisSet = 0;
    m_FaceAxisX = 0.0f;
    m_FaceAxisY = 0.0f;
    m_FaceAxisZ = 0.0f;
    m_AfterburnerElapsed = 0.0f;
}

// Slot 4, FUN_062c9380.
void CFaceBehavior::OnDisengage()
{
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) == 0 && m_Watcher30.Target() != nullptr)
    {
        m_Watcher30.Set(nullptr);
    }

    m_Face.Commit();

    // AfterburnerIdea::Commit: afterburner off.
    m_Afterburner.Commit();

    CBehavior::OnDisengage();                                              // FUN_062d20f0
}

// Slot 5, LAB_062c8c10.
int CFaceBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0 && m_TargetKind2c == FACE_KIND_OBJECT && GetWatchedRawBlock() != nullptr)
    {
        int const mode = m_Disabled ? 3 : 1;
        m_Readiness = mode;
        return mode;
    }

    int result = 2;
    SystemManager* const sys = m_SysMgr;
    if (!sys->m_FormationLeaders.FollowerDirectiveGateA())     // FUN_062ecb20
    {
        // A cached pathfind obstacle skips the scan. Retail also copies m_CachedObstacleID into
        // a local that nothing reads.
        PathfindManager* const pathfind = m_BehaviorMgr->m_Pathfind;
        if (!(pathfind->m_CachedObstacleID != 0 && pathfind->m_HasCachedObstacle))
        {
            IObjInspect* const closest = sys->m_Timers.FindClosestHostileTarget(sys->m_PersonalityData.m_EngineKillParams.engineKillMaxTargetDistance);
            m_Watcher30.Set(static_cast<IObjRW*>(closest));

            IObjRW* const watched = GetWatchedRawBlock();
            if (watched != nullptr)
            {
                // Ship-class objects only (0x30000).
                Uint type;
                watched->GetType(type);
                if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
                {
                    // Own speed squared on the x87 stack, strictly above 2500.0f (DAT_0639f9c8).
                    Vector const v = sys->m_SelfTarget.m_Iface->GetVelocity();
                    double const speedSq = ((double)v.z * v.z + (double)v.y * v.y) +
                                           (double)v.x * v.x;
                    if (speedSq > 2500.0)
                    {
                        result = sys->m_Timers.IsTimer3Active() ? 0 : 1;   // FUN_062e8830
                    }
                }
            }
        }
    }

    if (m_Disabled)
        result = 3;
    m_Readiness = result;
    return result;
}

// Slot 6, LAB_062c8d80.
EvaluateResult CFaceBehavior::Evaluate(unsigned int context)
{
    (void)context;
    if (!g_PlayerTrailAvailable)
        return EVAL_SKIP;

    // The owner's own target goes to the ship's TargetManager.
    IObjRW* target = nullptr;
    m_OwnerContext->GetTarget(target);
    m_SysMgr->m_Targeting.RetargetOwner(target, SUBOBJ_ID_NONE);
    return EVAL_BLOCKED;
}

// ----------------------------------------------------------------------------
// Inlined twice in FaceBehavior::Update (byte-identical); the same once-per-tick refresh
// FUN_062e6d40 performs on SystemManager's cached physical extent (latch +0x157a, set before
// the call).
static void EnsurePhysicalCacheFresh(SystemManager* sys)
{
    if (sys->m_SelfTarget.m_PosValid != 0)
        return;
    sys->m_SelfTarget.m_PosValid = 1;
    sys->m_SelfTarget.m_Iface->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius,
                                                         sys->m_SelfTarget.m_CachedPos);
}

// ----------------------------------------------------------------------------
// FaceBehavior::Update, slot 7, LAB_062c8de0 (with a four-entry jump table at 062c9308).
//
// The engine-kill manoeuvre: cut the engines, coast, and rotate to face a target. The five
// floats read at SystemManager+0x16d4..+0x16e4 are pub::AI::Personality::EngineKillUseStruct
// (Personality+0x150).
//
// .rdata constants:
//   DAT_0639e2d8  double 0x3FF921FB60000000: single-precision pi/2 widened to double, not the
//                 double nearest pi/2 (overshoots by ~4.4e-08). Same trap as DAT_0639e2d0 in
//                 LaunchBehavior::Update.
//   DAT_0639f9d0  double 0x3FC921FB60000000: the same widened constant / 8 (pi/16).
//   0x3f7fbe77    an inline float immediate, 0.998969435691833496 (cos 2.603 degrees).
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
        sys->m_PersonalityData.m_EngineKillParams;

    double const WIDE_BEARING_GATE = 1.5707963705062866;    // DAT_0639e2d8, float pi/2 widened
    double const FACE_LOCK_GATE    = 0.19634954631328583;   // DAT_0639f9d0, float pi/16 widened

    // The pending result lives in one stack slot preloaded with 3; EBX stays the literal 3
    // and is reused by two later sites.
    int result = 3;

    // A player-flown ship skips the re-validation block and goes straight to the switch.
    if (!sys->m_SelfTarget.m_Iface->IsPlayer())
    {
        // Four gates in retail's evaluation order; any failure goes to the re-validation
        // block at LAB_062c8f0a.
        IObjRW* const watchedBlock = GetWatchedRawBlock();

        bool stillTurning = false;
        if (m_Watcher30.Target() != nullptr && watchedBlock != nullptr)
        {
            // TEST AH,0x44 / JNP equality idiom: continue only when non-zero.
            if (engineKill.engineKillUseAfterburner != 0.0f)
            {
                // Strictly less (unordered fails).
                if (m_AfterburnerElapsed < engineKill.engineKillAfterburnerTime)
                {
                    // The argument order is the opposite of the second BearingAngleToIface
                    // call below: Self is the owner, Target the watched block.
                    double const bearing = BearingAngleToIface(m_OwnerContext, watchedBlock); // unrounded ST0

                    // Strictly greater: the ship has not finished rotating yet.
                    stillTurning = (bearing > WIDE_BEARING_GATE);
                }
            }
        }

        if (stillTurning)
        {
            // Keep coasting and steering; returns 0 without reaching the switch.
            m_AfterburnerElapsed += m_DeltaTime;
            // AfterburnerIdea::Update holds the afterburner on.
            m_Afterburner.Update(m_DeltaTime);

            // FaceIdea tag 5 ("face an axis") with a zero axis.
            Vector zeroAxis;
            Vec3Assign(&zeroAxis, 0.0f, 0.0f, 0.0f);
            m_Face.SetAxis(zeroAxis);
            m_Face.Update(m_DeltaTime);

            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        // LAB_062c8f0a: re-validate the watch. AfterburnerIdea::Commit, afterburner off.
        m_Afterburner.Commit();

        if (m_LockedOn != 0)
        {
            // Strictly less keeps the accumulator running.
            if (m_EngineKillStateElapsed < engineKill.engineKillFaceTime)
            {
                result = 0;
                m_EngineKillStateElapsed += m_DeltaTime;
            }
            else
            {
                // Give up on this watch entirely.
                m_EngineKillStateElapsed = 0.0f;
                if (m_Watcher30.Target() != nullptr)
                    m_Watcher30.Set(nullptr);
                result = 2;
            }
        }
        else if (m_Watcher30.Target() != nullptr && GetWatchedRawBlock() != nullptr)
        {
            // Retail re-reads the watcher here, after the Commit() above, instead of reusing
            // the earlier value.
            IObjRW* const freshBlock = GetWatchedRawBlock();
            m_TargetKind2c = FACE_KIND_OBJECT;

            // Retail expands the watcher-to-block idiom three more times and branches on
            // each; all of those branches are dead after the guards above (one would
            // reinterpret the integer Result as a float), and only the call survives.
            // Operands are reversed relative to the first call: Self is the watched block.
            double const angle = BearingAngleToIface(freshBlock, m_OwnerContext); // unrounded ST0

            // An angle within pi/16 is "locked on".
            if (angle > FACE_LOCK_GATE)
            {
                // Anything but strictly-less (unordered included) ends the attempt.
                if (!(m_EngineKillStateElapsed < engineKill.engineKillSearchTime))
                {
                    result = 3;
                }
                else
                {
                    result = 0;
                    m_EngineKillStateElapsed += m_DeltaTime;
                }
            }
            else
            {
                // LAB_062c8fec: locked on.
                m_LockedOn = 1;
                m_EngineKillStateElapsed = 0.0f;
                result = 1;

                // Sys+0x14fc is the ship's own AITarget record. The compare uses the
                // unrounded ST0 return, hence double.
                double const clearance = GetInterceptClearanceOfIface(
                    &sys->m_SelfTarget, GetWatchedRawBlock());

                // Strictly greater (unordered skips).
                if (clearance > engineKill.engineKillMaxTargetDistance)
                    result = 2;
            }
        }
        // Otherwise straight to the switch with Result still 3.
    }

    // LAB_062c9038: unsigned switch on m_TargetKind2c - 1; outside 1..4 goes to the shared tail.
    switch (m_TargetKind2c)
    {
    case FACE_KIND_OBJECT:
    {
        if (m_FaceAxisSet != 0)
        {
            // Retail calls get_transform() and discards the result; kept so the call count
            // matches.
            (void)sys->m_SelfTarget.m_Iface->GetTransform();

            // FaceIdea tag 5 on m_FaceAxisX/Y/Z (+0x1b8).
            Vector axis;
            Vec3Assign(&axis, m_FaceAxisX, m_FaceAxisY, m_FaceAxisZ);
            m_Face.SetAxis(axis);
        }
        else
        {
            // FaceIdea tag 1, "watch an object".
            m_Face.SetWatchObject(GetWatchedRawBlock());

            // The only case arm with its own RET, skipping the shared tail.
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
                sys->m_SelfTarget.m_Iface->GetTransform().rotation);
            Vector negCol2;
            negCol2 = -col2;

            // |FaceAxis|^2, not a dot product against the negated column (the x87 operands
            // all come from the same vector). Kept on the x87 stack, hence double.
            Vector axis;
            Vec3Assign(&axis, m_FaceAxisX, m_FaceAxisY, m_FaceAxisZ);
            double const magnitudeSquared = ((double)axis.x * axis.x
                                             + (double)axis.y * axis.y)
                                          + (double)axis.z * axis.z;

            // Strictly > 0 uses the explicit axis (tag 5).
            if (magnitudeSquared > 0.0)
                m_Face.SetAxis(axis);
            else
                m_Face.SetDirection(negCol2);   // FaceIdea tag 3
        }
        else
        {
            bool frameBuilt = false;
            if (!sys->m_Thrust.CheckSteeringGate())   // FUN_062e92e0
            {
                EnsurePhysicalCacheFresh(sys);

                Vector diff;
                Vec3Assign(&diff,
                           m_TargetPosition5c.x - sys->m_SelfTarget.m_CachedPos.x,
                           m_TargetPosition5c.y - sys->m_SelfTarget.m_CachedPos.y,
                           m_TargetPosition5c.z - sys->m_SelfTarget.m_CachedPos.z);

                frameBuilt = BuildPerpendicularFrame(diff, &m_OrientMatrix38, 0.999f /* 0x3f7fbe77 */, nullptr);   // FUN_062e3460
            }

            if (!frameBuilt)
            {
                // Retail recomputes the cache check and the difference here.
                EnsurePhysicalCacheFresh(sys);

                Vector diff;
                Vec3Assign(&diff,
                           m_TargetPosition5c.x - sys->m_SelfTarget.m_CachedPos.x,
                           m_TargetPosition5c.y - sys->m_SelfTarget.m_CachedPos.y,
                           m_TargetPosition5c.z - sys->m_SelfTarget.m_CachedPos.z);

                // FUN_062e1f40; retail copies its returned out-buffer into m_OrientMatrix38.
                Matrix frame;
                BuildOrientationBasis(frame,
                                      sys->m_SelfTarget.m_Iface->GetTransform().rotation,
                                      diff, nullptr);
                m_OrientMatrix38 = frame;
            }

            // FaceIdea tag 4, "face along a basis".
            m_Face.SetBasis(m_OrientMatrix38);
        }
        break;
    }
    case FACE_KIND_ORIENTATION:
        m_Face.SetBasis(m_OrientMatrix38);
        break;
    case FACE_KIND_AHEAD:
    {
        // The jump-table caseD_4 at 062c90c3, not the shared tail Ghidra gives the same name.
        Vector const col2 = MatrixColumn2(
            sys->m_SelfTarget.m_Iface->GetTransform().rotation);
        Vector negCol2;
        negCol2 = -col2;
        m_Face.SetDirection(negCol2);   // FaceIdea tag 3
        break;
    }
    default:
        // m_TargetKind2c outside 1..4, 0 included (unsigned compare on Kind - 1).
        break;
    }

    // Shared tail, LAB_062c92ae.
    sys->m_Thrust.SetEngineActive(m_KillEngine == 0);

    m_Face.Update(m_DeltaTime);

    // is_player() a second time; a player-flown ship always returns 1.
    if (sys->m_SelfTarget.m_Iface->IsPlayer())
        result = 1;

    m_UpdateResult = result;
    return result;
}

// Slot 10, LAB_062c8b30. Every failure path is the shared tail at 062c8bf2.
bool CFaceBehavior::OnApplyDirective(void* message)
{
    if (message == nullptr)
    {
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }

    pub::AI::CDirectiveFaceOp const* const op = static_cast<pub::AI::CDirectiveFaceOp const*>(message);
    m_KillEngine = op->m_KillEngine;
    int const kind = op->m_Mode;
    m_TargetKind2c = kind;

    switch (kind)
    {
    case FACE_KIND_OBJECT:
    {
        // FUN_062e74a0; then the watch must be live.
        void* const t = m_SysMgr->m_Timers.FindVerifiedObject(&op->m_TargetID);
        m_Watcher30.Set(t != nullptr ? reinterpret_cast<CWatchable const*>(static_cast<char*>(t) + 8)
                                   : nullptr);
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
        m_TargetPosition5c = op->m_FacePoint;
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    case FACE_KIND_ORIENTATION:
    {
        m_OrientMatrix38 = op->m_Orientation;
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    case FACE_KIND_AHEAD:
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_TargetKind2c = FACE_KIND_AHEAD;
        return true;
    default:
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }
}

// Slot 12, FUN_062c93c0. Constants: DAT_06399408 0.0f, DAT_06399404 -1.0f, DAT_0639a1d0 +1.0f,
// DAT_0639c430 0.0 (double).
void CFaceBehavior::SetDirection(Vector const& offset)
{
    // m_TargetKind2c 2 always sets; 1 sets only for a non-zero offset; anything else clears.
    if (m_TargetKind2c != FACE_KIND_POINT)
    {
        float const magnitudeSquared = offset.x * offset.x + offset.y * offset.y + offset.z * offset.z;
        if (m_TargetKind2c != FACE_KIND_OBJECT || !(magnitudeSquared > 0.0f))
        {
            m_FaceAxisSet = 0;
            return;
        }
    }

    m_FaceAxisSet = 1;
    m_FaceAxisX = -offset.y;
    m_FaceAxisY = -offset.x;
    m_FaceAxisZ = offset.z;

    // FUN_062d4b20. Rescale only for a strictly positive factor; the reciprocal stays on the
    // x87 stack, unrounded, for both products.
    float const turnSensitivity = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (turnSensitivity > 0.0f)
    {
        double const rescale = 1.0 / (double)turnSensitivity;
        m_FaceAxisX = (float)(rescale * m_FaceAxisX);
        m_FaceAxisY = (float)(rescale * m_FaceAxisY);
    }

    // Clamp to [-1, 1]. Retail's third FCOMP per axis re-tests the lower bound with no
    // observable effect. Unordered takes -1.0f.
    if (!(m_FaceAxisX > -1.0f))
        m_FaceAxisX = -1.0f;
    else if (!(m_FaceAxisX < 1.0f))
        m_FaceAxisX = 1.0f;

    if (!(m_FaceAxisY > -1.0f))
        m_FaceAxisY = -1.0f;
    else if (!(m_FaceAxisY < 1.0f))
        m_FaceAxisY = 1.0f;
}

// Slot 13, LAB_062c9530: any throttle request aborts the manoeuvre on the next Update.
void CFaceBehavior::SetThrottle(float throttle)
{
    (void)throttle;
    m_ThrottleRequested = 1;
}

// Slot 21, LAB_062c89c0: drop the watch when the watched object is the one leaving.
void CFaceBehavior::OnObjectLeftSystem(void* arg)
{
    IObjRW* const watched = GetWatchedRawBlock();
    if (watched == nullptr)
        return;
    if (watched->GetID() != (unsigned int)reinterpret_cast<uintptr_t>(arg))
        return;
    m_Watcher30.Set(nullptr);
}

// Slot 24, LAB_062c8a00.
IObjRW const* CFaceBehavior::GetTarget()
{
    return GetWatchedRawBlock();
}

IObjRW* CFaceBehavior::GetWatchedRawBlock() const
{
    return WatchedObject(m_Watcher30);
}
