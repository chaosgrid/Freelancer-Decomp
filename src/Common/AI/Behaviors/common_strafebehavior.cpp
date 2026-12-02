// The Strafe behavior: attack runs at a target, flying at it and then veering off to the side to
// a strafe point, over and over.
//
// The class is declared in common_strafebehavior.h. SelectStrafePoint picks the point;
// m_StrafeMode48 says whether the ship is running at the target or away from it.
//
// Retail: Common.dll, class StrafeBehavior.

#include "AI/Behaviors/common_strafebehavior.h"

#include "common_csys.h"           // Transform, Matrix, Acquire3DMathEngine
#include "common_iface.h"          // IObjInspect, IObjRW, ObjRwFromWatchable, ObjInspectOf
#include "common_systemmanager.h"  // SystemManager -- what m_SysMgr actually points at
#include "common_misc.h"           // random_sphere_constrained_2
#include "AI/common_behavior.h"       // Behavior_GetIfaceMaxScalarAttribute and friends
#include "common_aisteer.h"        // GetIfacePositionOrZero, GetObjectTypeOrZero, AITarget,
                                   // BearingAngleToIface
#include "common_cobjdb.h"         // IObjDB::GetZoneDB
#include "common_universe.h"       // Universe::ISystem::GetId
#include "common_physys.h"         // PhySys::FindRayCollisions
#include "x86math.h"               // CI3DMathEngine::TransformXform
#include "AI/common_aisteer_internal.h" // CmnAiSteer::InlineFastLength

#include <cmath>

namespace
{
    // SelectStrafePoint's inline normalize (062c991d, 062c9c16): (z*z + y*y) + x*x, the
    // reciprocal kept unrounded, each component rounded once. No zero-length guard, as retail.
    void NormalizeInlineX87(Vector& v)
    {
        double const inv = 1.0 / std::sqrt(((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x);
        v.x = (float)(v.x * inv);
        v.y = (float)(v.y * inv);
        v.z = (float)(v.z * inv);
    }

    // The other normalize shape (062c9a0f, 062c9a61): FUN_06347e60's unrounded
    // sqrt((x*x + y*y) + z*z), then the same per-component rounding.
    void NormalizeByVectorLengthX87(Vector& v)
    {
        double const inv = 1.0 / std::sqrt(((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z);
        v.x = (float)(v.x * inv);
        v.y = (float)(v.y * inv);
        v.z = (float)(v.z * inv);
    }

    // The SystemManager's own watched object (SystemManager::Watcher, +0x08), minus 8, or a
    // null receiver -- retail dispatches through it either way.
    IObjInspect const* WatchedSelf(SystemManager* sys)
    {
        return WatchedObject(sys->m_Watcher);
    }

    // The SystemManager+0x14fc self record (an AITarget, see common_aitargetlist.cpp).
    AITarget* SelfRecord(SystemManager* sys)
    {
        return &sys->m_SelfTarget;
    }
}

// ----------------------------------------------------------------------------
// FUN_062c9540 (vtable 0639f9dc). MoveIdea +0x70, FaceIdea +0xe8, AfterburnerIdea +0x1a8
// (EH states 0/1/2 follow the member order). The port zeroes the fields retail leaves to
// SetContext/OnEngage (+0x2c..+0x6c); every one is written there before a reader runs.
// ----------------------------------------------------------------------------
CStrafeBehavior::CStrafeBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_TriggerRange2c(0.0f)
    , m_Opaque30{}
    , m_StrafeDistance34(0.0f)
    , m_StrafeDir38{}
    , m_ForwardExtent44(0.0f)
    , m_StrafeMode48(STRAFE_MODE_START)
    , m_StrafePoint4c{}
    , m_ScaleNear58(0.0f)
    , m_ScaleFar5c(0.0f)
    , m_Field60(2)
    , m_Field64(0)
    , Pad65{}
    , m_Field68(0)
    , m_Field6c(0)
    , m_Move()
    , m_Face()
    , m_Afterburner()
{
}

// FUN_062c95e0: the FaceIdea (+0xfc) and MoveIdea (+0x84) watcher releases are their member
// destructors; ~Behavior (FUN_062d2080) chains after.
CStrafeBehavior::~CStrafeBehavior()
{
}

// ----------------------------------------------------------------------------
// Slot 1, LAB_062c9660. The ideas get the raw Owner/Sys arguments, FaceIdea first.
// ----------------------------------------------------------------------------
bool CStrafeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (!ok)
        return false;
    m_Face.SetContext(owner, sys, manager);
    m_Move.SetContext(owner, sys, manager);
    m_Afterburner.SetContext(owner, sys, manager);
    m_Field60 = 2;
    m_StrafeMode48 = STRAFE_MODE_START;
    m_Field64 = 0;
    m_Field6c = 0;
    m_Field68 = 999;
    return ok;
}

// ----------------------------------------------------------------------------
// Slot 10, LAB_062c96e0.
// ----------------------------------------------------------------------------
bool CStrafeBehavior::OnApplyDirective(void* directiveOp)
{
    if (directiveOp != nullptr)
    {
        unsigned const* const opTarget = &static_cast<pub::AI::CDirectiveStrafeOp const*>(directiveOp)->m_TargetID;
        if (m_SysMgr->m_Timers.FindVerifiedObject(opTarget) != nullptr)
        {
            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            return true;
        }
    }
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return false;
}

// ----------------------------------------------------------------------------
// Slot 5, LAB_062c9720.
// ----------------------------------------------------------------------------
int CStrafeBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    SystemManager* const sys = m_SysMgr;
    int result = 2;
    if (!sys->m_FormationLeaders.FollowerDirectiveGateA())   // FUN_062ecb20
    {
        IObjRW* const target = sys->m_Targeting.GetTarget();         // FUN_062ed5a0
        if (target != nullptr &&
            (GetObjectTypeOrZero(target) & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT)) == 0)
        {
            // FUN_062ca1b0 (AITarget::GetFlags, latch +0x7d).
            if ((SelfRecord(sys)->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT)) != 0)
            {
                // DAT_0639fa48 = 400.0f; unordered takes it too.
                Vector const velocity = target->GetVelocity();
                double const speedSq =
                    ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
                    (double)velocity.z * velocity.z;
                if (!(speedSq > 400.0))
                {
                    result = 1;
                    m_Field60 = 1;
                }
            }
        }
    }
    if (m_Disabled != 0)
    {
        m_Readiness = 3;
        return 3;
    }
    m_Readiness = result;
    return result;
}

// ----------------------------------------------------------------------------
// Slot 3, LAB_062ca1e0.
// ----------------------------------------------------------------------------
void CStrafeBehavior::OnEngage()
{
    CBehavior::OnEngage();
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                            // FUN_062d21d0

    IObjInspect const* const owner = m_OwnerContext;
    SystemManager* const sys = m_SysMgr;

    // Step starts at 0.1f and grows by 0.1f (DAT_0639d20c) after each call; the 10.0 bound
    // is tested before the result against pi/2.
    float step = 0.1f;
    float angular = 0.0f;
    for (;;)
    {
        angular = Behavior_GetAngularDistanceTravelled(owner, 1.0f, 0.0f, 0.0f, step);
        double const next = (double)step + (double)0.1f;
        step = (float)next;
        if (next > 10.0)
            break;
        if (!((double)angular < 1.5707963705062866 ||
              (double)angular == 1.5707963705062866))
            break;
    }

    // FUN_062e5af0 (engine speed), times (Step + 1.0).
    float const speed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
    m_TriggerRange2c = (float)((double)speed *
                                        ((double)step + 1.0));

    Vector extentMin{ 0.0f, 0.0f, 0.0f };
    Vector extentMax{ 0.0f, 0.0f, 0.0f };
    (void)WatchedSelf(sys)->GetArchetypeExtents(extentMin, extentMax);
    m_ForwardExtent44 = extentMin.z;

    Transform const& xform = sys->m_SelfTarget.m_Iface->GetTransform();
    Vector const column2 = MatrixColumn2(xform.rotation);
    m_Field64 = 0;
    m_StrafeDir38 = Vector{ -column2.x, -column2.y, -column2.z };

    // Personality.m_StrafeParams (Sys+0x16c8/+0x16cc/+0x16d0).
    pub::AI::Personality::StrafeUseStruct const& params = sys->m_PersonalityData.m_StrafeParams;
    m_StrafeDistance34 = params.strafeRunAwayDistance;
    m_ScaleNear58 = params.strafeAttackThrottle;
    m_ScaleFar5c = params.strafeTurnThrottle;
    m_StrafeMode48 = STRAFE_MODE_START;
}

// ----------------------------------------------------------------------------
// Slot 4, FUN_062ca310.
// ----------------------------------------------------------------------------
void CStrafeBehavior::OnDisengage()
{
    m_Move.PublishTargetID(0);                                  // FUN_062d4e50
    m_Move.Commit();
    m_Face.Commit();
    m_Afterburner.Commit();
    CBehavior::OnDisengage();
}

// ----------------------------------------------------------------------------
// Slot 7, LAB_062c9d20.
// ----------------------------------------------------------------------------
int CStrafeBehavior::OnUpdate()
{
    SystemManager* const sys = m_SysMgr;

    IObjRW* const target = sys->m_Targeting.GetTarget();
    if (target == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    m_Move.PublishTargetID(target->GetID());

    // Needs type bits 0x70000 clear on the target and set on the self record, and target
    // speed squared <= 400 (unordered continues); otherwise 3.
    if ((GetObjectTypeOrZero(target) & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT)) != 0 ||
        (SelfRecord(sys)->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT)) == 0)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    {
        Vector const velocity = target->GetVelocity();
        double const speedSq =
            ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
            (double)velocity.z * velocity.z;
        if (speedSq > 400.0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }
    }

    AITarget* const self = SelfRecord(sys);
    int result = 1;
    self->RefreshPos();                                             // FUN_062c47c0
    Vector const& selfPos = self->m_CachedPos;

    if (m_StrafeMode48 == STRAFE_MODE_ATTACK)
    {
        // MoveIdea scale by the unrounded bearing to the target, split at pi/8 (>= and
        // unordered take the far value).
        double const bearing = BearingAngleToIface(m_OwnerContext, target);
        if (bearing < 0.39269909262657166)
            m_Move.SetScale40(m_ScaleNear58);
        else
            m_Move.SetScale40(m_ScaleFar5c);

        // Ahead = Transform * (0, 0, m_ForwardExtent44 * 1.2). Retail fetches the transform
        // through slot 4 (get_orientation), ICF-folded with slot 3 get_transform, and
        // TransformXform reads its translation at +0x24; the port asks slot 3 explicitly.
        Vector const local{ 0.0f, 0.0f,
                            (float)((double)m_ForwardExtent44 * 1.2) };
        Transform const& xform = sys->m_SelfTarget.m_Iface->GetTransform();
        Vector ahead{ 0.0f, 0.0f, 0.0f };
        Acquire3DMathEngine()->TransformXform(ahead, xform, local);

        // DAT_0639f7a4 = 10000.0f.
        Matrix const& orientation = sys->m_SelfTarget.m_Iface->GetOrientation();
        Vector const column2 = MatrixColumn2(orientation);
        Vector const backward{ -column2.x, -column2.y, -column2.z };
        Vector const reach{ backward.x * 10000.0f, backward.y * 10000.0f, backward.z * 10000.0f };
        Vector const rayEnd{ ahead.x + reach.x, ahead.y + reach.y, ahead.z + reach.z };

        // The PhySys system id via the manager's object database; one hit at most.
        IBehaviorManager* const manager = sys->m_Owner;
        Universe::ISystem const* const system = manager->m_ObjectDB->GetZoneDB();
        PhySys::RayHit hit;
        int const hitCount = PhySys::FindRayCollisions(system->GetID(), ahead, rayEnd, &hit, 1);

        Vector gap{ 0.0f, 0.0f, 0.0f };
        if (hitCount > 0)
        {
            gap = Vector{ ahead.x - hit.point.x, ahead.y - hit.point.y, ahead.z - hit.point.z };
        }
        else
        {
            Vector const& targetPos = target->GetPosition();
            gap = Vector{ selfPos.x - targetPos.x, selfPos.y - targetPos.y, selfPos.z - targetPos.z };
        }

        // The inlined 0x5f3759df fast length on the unrounded squared length; >= skips.
        double const gapSq = ((double)gap.z * gap.z + (double)gap.y * gap.y)
                           + (double)gap.x * gap.x;
        double const gapLength = CmnAiSteer::InlineFastLength(gapSq);
        if (gapLength < m_TriggerRange2c)
            SelectStrafePoint(STRAFE_MODE_RUN_AWAY, target);
        result = 0;
    }
    else if (m_StrafeMode48 == STRAFE_MODE_RUN_AWAY)
    {
        // Toward = (TargetPos - SelfPos) / fast length; only the length is stored to float.
        Vector const& targetPos = target->GetPosition();
        Vector toward{ targetPos.x - selfPos.x, targetPos.y - selfPos.y, targetPos.z - selfPos.z };
        double const towardSq = ((double)toward.z * toward.z
                                 + (double)toward.y * toward.y)
                              + (double)toward.x * toward.x;
        float const length = (float)CmnAiSteer::InlineFastLength(towardSq);
        double const inv = 1.0 / (double)length;
        toward.x = (float)(toward.x * inv);
        toward.y = (float)(toward.y * inv);
        toward.z = (float)(toward.z * inv);

        // Only a strictly negative facing dot continues (DAT_0639c430 = 0.0 double).
        Matrix const& orientation = sys->m_SelfTarget.m_Iface->GetOrientation();
        Vector const column2 = MatrixColumn2(orientation);
        Vector const backward{ -column2.x, -column2.y, -column2.z };
        double const facing = ((double)backward.z * toward.z
                               + (double)backward.y * toward.y)
                            + (double)backward.x * toward.x;
        if (facing < 0.0)
        {
            // FUN_062e6010(Target) + m_StrafeDistance34, strictly less than Length.
            double const reach = (double)Behavior_GetIfaceMaxScalarAttribute(target) +
                                 (double)m_StrafeDistance34;
            if (reach < (double)length)
                SelectStrafePoint(STRAFE_MODE_ATTACK, target);
        }
    }
    else if (m_StrafeMode48 == STRAFE_MODE_START)
    {
        SelectStrafePoint(STRAFE_MODE_ATTACK, target);
    }

    (void)m_Move.Update(m_DeltaTime);
    (void)m_Face.Update(m_DeltaTime);
    m_UpdateResult = result;
    return result;
}

// ----------------------------------------------------------------------------
// FUN_062c9810. Retail null-tests neither m_SysMgr, the watched object nor the sub-object
// centre receiver.
// ----------------------------------------------------------------------------
void CStrafeBehavior::SelectStrafePoint(int mode, IObjInspect const* target)
{
    SystemManager* const sys = m_SysMgr;

    if (mode == STRAFE_MODE_RUN_AWAY)
    {
        // This ship (SystemManager::Watcher's object).
        Vector const selfPos = WatchedSelf(sys)->GetPosition();

        Vector const targetPos = target->GetPosition();

        // FUN_062e6010: max(physical radius, atmosphere range).
        float const targetExtent = Behavior_GetIfaceMaxScalarAttribute(target);

        Vector const delta{ selfPos.x - targetPos.x, selfPos.y - targetPos.y, selfPos.z - targetPos.z };

        // Summed in double and rounded once; the float copy seeds the 0x5f3759df guess.
        float const deltaLenSq =
            (float)(((double)delta.z * delta.z + (double)delta.y * delta.y) + (double)delta.x * delta.x);

        Vector toTarget{ targetPos.x - selfPos.x, targetPos.y - selfPos.y, targetPos.z - selfPos.z };
        NormalizeInlineX87(toTarget);

        // Fast length, compared unrounded.
        double const distance = CmnAiSteer::InlineFastLength(deltaLenSq);

        // >= and unordered take the else arm.
        if (distance < targetExtent)
        {
            m_StrafeDir38 = RandomSphereConstrained2(toTarget, 0.0f, 0.15707964f);   // 0x3e20d97c
        }
        else
        {
            // cross(ToTarget, (0,1,0)) with the multiplications by 1 folded and the ones by
            // 0.0f (DAT_06399408) kept.
            m_StrafeDir38 = Vector{ toTarget.y * 0.0f - toTarget.z,
                                  toTarget.z * 0.0f - toTarget.x * 0.0f,
                                  toTarget.x - toTarget.y * 0.0f };
            NormalizeByVectorLengthX87(m_StrafeDir38);
            m_StrafeDir38 = RandomSphereConstrained2(m_StrafeDir38, 0.0f, 0.34906587f);  // 0x3eb2b8c3
        }

        // Flatten to the horizontal plane and renormalise.
        m_StrafeDir38.y = 0.0f;
        NormalizeByVectorLengthX87(m_StrafeDir38);

        m_StrafePoint4c = Vector{ selfPos.x + m_StrafeDir38.x * m_StrafeDistance34,
                                selfPos.y + m_StrafeDir38.y * m_StrafeDistance34,
                                selfPos.z + m_StrafeDir38.z * m_StrafeDistance34 };

        m_Move.SetPosition(m_StrafePoint4c);   // FUN_062d5840
        m_Face.SetPosition(m_StrafePoint4c);   // FUN_062d7560

        if (sys->m_SelfTarget.m_PosValid == 0)
        {
            sys->m_SelfTarget.m_PosValid = 1;
            sys->m_SelfTarget.m_Iface
                ->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius, sys->m_SelfTarget.m_CachedPos);
        }

        // Radius times the double 5.0 (DAT_0639fa58).
        m_Move.SetRange3c((float)((double)sys->m_SelfTarget.m_CachedRadius * 5.0));

        m_StrafeMode48 = mode;
        return;
    }

    if (mode == STRAFE_MODE_ATTACK)
    {
        Vector targetPos{ 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&targetPos, const_cast<IObjInspect*>(target));
        m_StrafePoint4c = targetPos;

        // This ship's own interface (Sys+0x1580).
        IObjInspect const* const selfExternal = sys->m_SelfTarget.m_Iface;
        unsigned short subtargetID = 0;
        selfExternal->GetSubtarget(subtargetID);

        if (subtargetID != SUBOBJ_ID_NONE)
        {
            // Retail asks a second time and uses the second answer.
            unsigned short subtargetIDAgain = 0;
            selfExternal->GetSubtarget(subtargetIDAgain);

            // Non-zero skips.
            Vector subCenter{ 0.0f, 0.0f, 0.0f };
            int const subCenterFailed =
                WatchedSelf(sys)->GetSubObjCenterOfMass(subtargetIDAgain, subCenter);

            if (subCenterFailed == 0)
            {
                // From the subtarget centre to the target's centre of mass.
                Vector const targetCoM = target->GetCenterOfMass();
                Vector toward{ targetCoM.x - subCenter.x, targetCoM.y - subCenter.y, targetCoM.z - subCenter.z };
                NormalizeInlineX87(toward);

                Transform const& selfXform = selfExternal->GetTransform();
                Vector const column2 = MatrixColumn2(selfXform.rotation);
                Vector backward{ 0.0f, 0.0f, 0.0f };
                backward = -column2;

                // Summed in double against 0.2 (DAT_0639fa50); only strictly greater aims at
                // the subtarget.
                double const facing =
                    ((double)backward.z * toward.z + (double)backward.y * toward.y) + (double)backward.x * toward.x;
                if (facing > 0.2)
                    m_StrafePoint4c = subCenter;
            }
        }

        m_Move.SetField44(MOVE_STOP_FLY_THROUGH);                // FUN_062d88b0
        m_Move.SetRange3c(1.0f);             // ICF fold 062a66b0
        m_Move.SetPosition(m_StrafePoint4c);
        m_Face.SetPosition(m_StrafePoint4c);
    }

    m_StrafeMode48 = mode;
}
