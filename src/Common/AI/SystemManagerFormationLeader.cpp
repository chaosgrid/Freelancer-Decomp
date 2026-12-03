// FormationLeaderState: the owning ship's formation and follow-leader state, kept in the
// 0xC8-byte record at SystemManager+0x1364.
//
// It tracks the current leader, the leader's dock target and exit gate, and the gates on
// follower directives, and folds the followers into the speed envelope the Goto behavior and
// SplineMoveIdea hold to. Every function here is called with the record as its receiver. The
// record is declared in common_systemmanager.h.
//
// Retail: Common.dll, class FormationLeaderState (062ebbc0..062ecd30; destructor 062d27d0).

#include "Common/SystemManager.h"
#include "Common/Object.h"  // CEqObj::get_behavior_interface (SyncFormationLeader)
#include "Common/IObjInspectImpl.h"    // IObjRW, IBehaviorManager, ObjInspectOf, ObjRwFromWatchable, ObjAffectOf
#include "BehaviorInternal.h" // CmnBehavior::OwnerIsPlayer (gates A / B)
#include "Behavior.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"

#include <cmath>

using CmnBehavior::OwnerIsPlayer;

namespace
{
    // Retail's `W != 0 && W - 8 != 0` validity test on an embedded watcher.
    bool IsWatchingObject(BaseWatcher const& watcher)
    {
        CWatchable const* const w = watcher.Target();
        return w != nullptr && w != reinterpret_cast<CWatchable const*>(8);
    }
}

// FUN_062ecaf0. +0xC5 is the gate byte (non-zero -> null); the follow-leader slot +0x14 wins
// over the formation-leader slot +0x0C unless it holds one of the sentinels 0 / 8; the raw
// Watchable value minus 8 is the IObjRW (a 0 slot stays null).
IObjRW* FormationLeaderState::GetCurrentLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    CWatchable const* slot = m_FollowLeaderWatcher.Target();
    if (slot == nullptr || slot == reinterpret_cast<CWatchable const*>(8))
        slot = m_FormationLeaderWatcher.Target();
    return ObjRwFromWatchable(slot);
}

// FUN_062ec6a0.
void FormationLeaderState::SuppressCurrentLeader()
{
    m_LeaderSuppressed = 1;
}

// FUN_062d27d0: the member destructors of m_FollowLeaderWatcher (+0x14) then
// m_FormationLeaderWatcher (+0x0C).
FormationLeaderState::~FormationLeaderState()
{
}

// FUN_062ebbc0. The two BaseWatcher members zero +0x0C..+0x1B. Owner, m_FollowerScratch and
// +0xBC are not written. Retail's two `set_pointer(nullptr)` calls here are dead for a fresh
// construction (both watchers were just zeroed) and are not reproduced.
FormationLeaderState::FormationLeaderState()
{
    m_FormationNarrowAngle = 0.1f;   // 0x3dcccccd
    m_FormationWideAngle = 0.2f;     // 0x3e4ccccd
    Field_0xA4 = 200.0f;           // 0x43480000

    m_BreakingFormation = 0;
    m_BreakFormationTimer = 0.0f;
    m_ForceAttackCycleTimer = 0.0f;
    m_OrderPending = 0;
    m_LeaderExitGateIDValid = 0;
    m_LeaderExitGateID = 0;
    m_OrderCommitDirectly = 0;

    m_LeaderDockTargetIDValid = 0;
    m_LeaderDockTargetID = 0;
    m_OrderLaneParam = 0;
    m_OrderObjectID = 0;
    m_OrderSecondObjectID = 0;
    m_LeaderIdleFormation = 0;
    m_ForceAttackFormation = 0;
    m_LeaderSuppressed = 0;
    m_BreakApartNotified = 0;
    m_ReleaseRequested = 0;
}

// FUN_062ebcb0.
void FormationLeaderState::Update(float dt)
{
    // [this+8] is the owning SystemManager (re-read at every use in retail; nothing here
    // writes it). Its +0x1429 / +0x1370 are this record's own m_LeaderSuppressed /
    // m_FormationLeaderWatcher, read through it.
    SystemManager* const sys = m_Owner;
    pub::AI::Personality::FormationUseStruct const& formation = sys->m_PersonalityData.m_FormationParams;

    // While an order is pending, a leader that is no longer using a trade lane
    // (is_using_tradelane, +0x134) clears it. A target of 0 or 8 skips the call.
    if (m_OrderPending != 0 && m_LeaderSuppressed == 0)
    {
        CWatchable const* watched = m_FollowLeaderWatcher.Target();
        if (watched == nullptr || ObjRwFromWatchable(watched) == nullptr)
            watched = m_FormationLeaderWatcher.Target();

        if (watched != nullptr)
        {
            IObjRW* const leader = ObjRwFromWatchable(watched);
            if (leader != nullptr)
            {
                bool usingFlag = false;
                (void)leader->IsUsingTradelane(&usingFlag);
                if (!usingFlag)
                    m_OrderPending = 0;
            }
        }
    }

    // Retail keeps this in a register for the next three blocks.
    unsigned char const active = m_ForceAttackFormation;
    if (active != 0)
    {
        // The unrounded sum is compared with the unrounded limit; only strictly greater
        // zeroes it.
        double const sum = (double)dt + (double)m_ForceAttackCycleTimer;
        m_ForceAttackCycleTimer = (float)sum;
        double const limit = (double)formation.forceAttackFormationUnactiveTime
                           + (double)formation.forceAttackFormationActiveTime;
        if (sum > limit)
            m_ForceAttackCycleTimer = 0.0f;

        if (sys->m_FormationLeaders.m_LeaderSuppressed == 0 &&
            IsWatchingObject(sys->m_FormationLeaders.m_FormationLeaderWatcher))
            m_BreakingFormation = 0;
    }

    // Sys+0xEC: the break-formation damage trigger (timer table slot 9).
    if (sys->m_Timers.m_Timers[9].m_Active != 0 && active != 0 &&
        sys->m_FormationLeaders.m_LeaderSuppressed == 0)
    {
        if (IsWatchingObject(sys->m_FormationLeaders.m_FormationLeaderWatcher))
            m_BreakingFormation = 1;
    }

    // Sys+0x128: the timer table's m_BestValueSoFar, against the missile-reaction times.
    float const missileValue = sys->m_Timers.m_BestValueSoFar;
    if (missileValue > 0.0f)
    {
        float const threshold = sys->m_Timers.m_Owner->m_PersonalityData.m_FormationParams.breakFormationMissileReactionTime;
        if (missileValue <= threshold && active != 0 && sys->m_FormationLeaders.m_LeaderSuppressed == 0)
        {
            if (IsWatchingObject(sys->m_FormationLeaders.m_FormationLeaderWatcher))
                m_BreakingFormation = 1;
        }
    }

    // Sys+0xFC: the break-apart damage trigger (timer table slot 10).
    if (sys->m_Timers.m_Timers[10].m_Active == 0)
    {
        // Missile reaction: [[Sys+0x38]+0x17e8]; unordered fails. A failed test clears
        // m_BreakApartNotified.
        bool doPulse = false;
        if (missileValue > 0.0f)
        {
            float const threshold =
                sys->m_Timers.m_Owner->m_PersonalityData.m_FormationParams.breakApartFormationMissileReactionTime;
            doPulse = missileValue <= threshold;
        }

        if (!doPulse)
        {
            m_BreakApartNotified = 0;
        }
        else if (m_BreakApartNotified == 0)
        {
            // Duration is Sys's own +0x17e8, not the [Sys+0x38] copy compared above.
            // get_formation_leader (+0xB0) on the object behind Sys's Watcher, no null test.
            m_BreakApartNotified = 1;
            float const duration = formation.breakApartFormationMissileReactionTime;
            IObjRW* leader = nullptr;
            IObjRW* const own = WatchedObject(sys->m_Watcher);
            (void)own->GetFormationLeader(leader);
            if (leader != nullptr)
            {
                // Receiver is Sys->Owner, the IBehaviorManager.
                sys->m_Owner->QueueNotification(leader, 1, 0.0f);
                // Only strictly greater makes the second call.
                if (duration > 0.0f)
                    sys->m_Owner->QueueNotification(leader, 2, duration);
            }
        }
    }
    else if (m_BreakApartNotified == 0)
    {
        // Duration is Sys+0x17d8; same leader query and the same gate on the second call.
        m_BreakApartNotified = 1;
        float const duration = formation.breakFormationDamageTriggerTime;
        IObjRW* leader = nullptr;
        IObjRW* const own = WatchedObject(sys->m_Watcher);
        (void)own->GetFormationLeader(leader);
        if (leader != nullptr)
        {
            sys->m_Owner->QueueNotification(leader, 1, 0.0f);
            if (duration > 0.0f)
                sys->m_Owner->QueueNotification(leader, 2, duration);
        }
    }

    if (m_BreakingFormation != 0)
        m_BreakFormationTimer = (float)((double)dt + (double)m_BreakFormationTimer);
    else
        m_BreakFormationTimer = 0.0f;
}

// ============================================================================
// FUN_062ebf50 -- ComputeFormationFollowerEnvelope. Translated from the raw listing; the
// Ghidra decompile is unusable here (MSVC reuses several frame slots). See
// Common/SystemManager.h for the call shape and the out-struct field table.
//
// x87 compares are written as plain `<` / `>`: false on NaN, the same branch retail takes.
//
// Retail constants (.rdata):
//   DAT_0639fe30 = 0x43960000 = 300.0f   non-cruise projection divisor
//   DAT_063a0608 = 0x447a0000 = 1000.0f  cruise projection divisor
//   DAT_063a0800 = 0xc1a00000 = -20.0f   "formation has any cohesion" gate
//   DAT_0639b21c = 0x41a00000 = 20.0f    squared-blend / tightness threshold
//   DAT_0639e6b8 = 0x3c23d70a = 0.01f    blend floor-to-zero epsilon
//   DAT_06399408 = 0x00000000 = 0.0f     the family's null-receiver fallback
//   DAT_0639df88 = 0x3fe0000000000000 = 0.5  (double) speed/angular floor
//   DAT_0639fa50 = 0x3fc999999999999a = 0.2  (double) wide-angle scale
//   DAT_063a07f8 = 0x3fefd70a3d70a3d7 = 0.99 (double) alignment threshold
// The three doubles are kept as double literals rather than float ones: retail
// really does widen the float operand and compare/multiply in the wider type,
// and 0.2 and 0.99 are not representable in float.
// ============================================================================

namespace
{
    // The SystemManager's Watcher (+0x08) target, `-8` downcast. Retail re-walks this chain at
    // all seven sites that need the owner, hence a function rather than a hoisted local.
    IObjRW* OwnerObjOf(SystemManager* sys)
    {
        return WatchedObject(sys->m_Watcher);
    }

    // Once-per-tick physical-bounds cache (latch +0x157a), inlined twice (062ec05c,
    // 062ec154). Retail sets the latch first and does not null-test the interface.
    void RefreshCachedPhysicalExtents(SystemManager* sys)
    {
        if (sys->m_SelfTarget.m_PosValid != 0)
            return;
        sys->m_SelfTarget.m_PosValid = 1;
        sys->m_SelfTarget.m_Iface
            ->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius, sys->m_SelfTarget.m_CachedPos);
    }
}

bool FormationLeaderState::ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out)
{
    SystemManager* const sys = m_Owner;
    if (OwnerObjOf(sys) == nullptr)
        return false;

    // The one-argument is_cruise_active overload (+0x60), not the (bool&, bool&) one at +0x5c.
    bool cruise = false;
    OwnerObjOf(sys)->IsCruiseActive(cruise);

    // FLT_MAX sentinel for the per-follower minimum (an immediate store, not .rdata).
    float minFollowerAngularSpeed = 3.402823466e+38f; // 0x7f7fffff

    ThrustEquipType const thrustType = cruise ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    float minFollowerSpeed =
        Behavior_GetSpeed(OwnerObjOf(sys), 1.0f, thrustType); // FUN_062e5af0

    // Four of the five out fields are written before the follower-count early-out, so a
    // `false` return still leaves this partial result for the caller.
    out->speed = minFollowerSpeed;
    out->throttle = 1.0f;
    out->angularThrottle = 1.0f;
    out->cruiseAllowed = 1;

    // 0x503 is the "is a CShip" mask. Retail calls CShip::get_formation_followers
    // non-virtually even when the mask misses (this == 0, a fault at 062b4ac0; 062ec04d); the
    // port counts no followers for a non-ship owner.
    CObject const* const obj = OwnerObjOf(sys)->Cobject();
    CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);

    // The receiver's embedded 32-entry scratch array (+0x1c..+0x9c).
    IObjRW** const followers = m_FollowerScratch;
    unsigned const count =
        ship != nullptr ? (unsigned)ship->GetFormationFollowers(followers, 0x20) : 0;

    // Retail's `TEST; JBE` rejects only an exactly-zero count, hence unsigned.
    if (count == 0)
        return false;

    RefreshCachedPhysicalExtents(sys);

    // Retail calls get_transform once and reads through the pointer for the whole loop.
    IObjInspect const* const ext = sys->m_SelfTarget.m_Iface;
    Transform const* const hoistedXform = &ext->GetTransform();

    Vector ownerFacing = { 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&ownerFacing, OwnerObjOf(sys));

    float maxProjection = -10000.0f;
    float maxDistance = -10000.0f;
    float minAlignCos = 1.0f;

    for (unsigned index = 0; index < count; ++index)
    {
        IObjRW* const follower = followers[index];
        if (follower == nullptr)
            continue;

        // Running minimum seeded from the owner's own speed.
        float const followerSpeed = follower->GetSpeed(1.0f, thrustType);
        if (followerSpeed < minFollowerSpeed)
            minFollowerSpeed = followerSpeed;

        // Called directly rather than through FUN_062e5b20 (no null case in the loop).
        float const followerAngularSpeed = follower->GetAngularSpeedXY(1.0f, 0.0f);
        if (followerAngularSpeed < minFollowerAngularSpeed)
            minFollowerAngularSpeed = followerAngularSpeed;

        // The follower's own station, in the leader's local frame.
        Vector formationOffset = { 0.0f, 0.0f, 0.0f };
        follower->GetFormationOffset(formationOffset);

        RefreshCachedPhysicalExtents(sys);

        // Retail passes the Transform where an Matrix is expected: rotate only.
        Vector rotatedOffset;
        Acquire3DMathEngine()->TransformMatrix(rotatedOffset, hoistedXform->rotation, formationOffset);

        Vector const desiredPos = { rotatedOffset.x + sys->m_SelfTarget.m_CachedPos.x,
                                    rotatedOffset.y + sys->m_SelfTarget.m_CachedPos.y,
                                    rotatedOffset.z + sys->m_SelfTarget.m_CachedPos.z };

        Vector followerPos = { 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&followerPos, follower);
        Vector const delta = { desiredPos.x - followerPos.x,
                               desiredPos.y - followerPos.y,
                               desiredPos.z - followerPos.z };

        // A second, fresh get_transform() call (the hoisted pointer is not reused here);
        // the owner's backward axis.
        Matrix const& r = ext->GetTransform().rotation;
        Vector const ownerBack = { -r.e[0][2], -r.e[1][2], -r.e[2][2] };

        // FUN_062e1680 / FUN_062e1630. VecNormalize3's port takes (Src, Out); retail pushes
        // (Out, Src).
        Vector deltaDir;
        VecNormalize3(&delta, &deltaDir);
        double const cosine = ClampedDot3(deltaDir, ownerBack);

        // The distance is stored rounded; the projection uses the unrounded one.
        double const distance = std::sqrt(((double)delta.z * delta.z +
                                           (double)delta.y * delta.y) +
                                          (double)delta.x * delta.x);
        float const distanceRounded = (float)distance;
        double const projection = cosine * distance;

        // Running maximum of the signed longitudinal offset (positive == the follower is
        // behind its station).
        if (projection > (double)maxProjection)
            maxProjection = (float)projection;

        if (distanceRounded > maxDistance)
            maxDistance = distanceRounded;

        // Running minimum of how well the formation is aligned (compared unrounded).
        Vector followerFacing;
        GetNegatedIfaceDirection(&followerFacing, follower);
        double const alignCos = ClampedDot3(ownerFacing, followerFacing);
        if (alignCos < (double)minAlignCos)
            minAlignCos = (float)alignCos;
    }

    // Retail computes the widest follower distance and never reads it.
    (void)maxDistance;

    // Uses the cruise flag sampled at the top, not re-queried.
    float const projectionDivisor = cruise ? 1000.0f : 300.0f; // DAT_063a0608 / DAT_0639fe30

    // <= -20.0f (or unordered): every follower is already well ahead of its station and
    // there is nothing for the leader to wait for.
    if (maxProjection > -20.0f)
    {
        // The blend stays on the x87 stack throughout.
        double blend = (double)maxProjection / projectionDivisor;
        // Squared only below 20.0f; at or above it the linear ratio is used as-is.
        if (maxProjection < 20.0f)
        {
            blend = blend * blend;
            if (blend < (double)0.01f)
                blend = 0.0;
        }

        // Speed - Blend*Speed, rounded, then floored at half the speed (rounded target
        // against the unrounded floor).
        float targetSpeed = (float)((double)minFollowerSpeed -
                                               blend * minFollowerSpeed);
        double const speedFloor = (double)minFollowerSpeed * 0.5;
        if ((double)targetSpeed < speedFloor)
            targetSpeed = (float)speedFloor;
        out->speed = targetSpeed;

        // FUN_062e5b70.
        out->throttle =
            Behavior_GetProjectedThrottle(OwnerObjOf(sys), targetSpeed, thrustType);

        // The first compare uses the unrounded angle, the second the rounded copy.
        double const angleExact = std::acos((double)minAlignCos);
        float const angle = (float)angleExact;

        // +0x9c / +0xa0; the ctor seeds them with 0.1f and 0.2f radians.
        float const narrowAngle = m_FormationNarrowAngle;
        float const wideAngle = m_FormationWideAngle;

        float angularTarget;
        if (angleExact < (double)narrowAngle)
        {
            // The FLT_MAX sentinel: the clamp below turns it into "no angular limit".
            angularTarget = 3.402823466e+38f;
        }
        else if (angle < wideAngle)
        {
            // Floored at half the minimum angular speed. With retail's 0.1/0.2 seeds the ramp
            // peaks at exactly that half, so the whole band collapses to the floor; other
            // seeds make the ramp live.
            angularTarget = (float)(
                ((double)wideAngle - angle) *
                ((double)minFollowerAngularSpeed / wideAngle));
            double const angularFloor = (double)minFollowerAngularSpeed * 0.5;
            if ((double)angularTarget < angularFloor)
                angularTarget = (float)angularFloor;
        }
        else
        {
            // DAT_0639fa50 = 0.2 (double).
            angularTarget = (float)((double)minFollowerAngularSpeed * 0.2);
        }

        // Clamp down to the slowest follower's turn rate.
        if (angularTarget > minFollowerAngularSpeed)
            angularTarget = minFollowerAngularSpeed;
        out->angularSpeed = angularTarget;

        // FUN_062e5ba0.
        out->angularThrottle = Behavior_GetProjectedAxisThrottleXY(OwnerObjOf(sys), angularTarget);
    }
    else
    {
        // Nothing to hold back for: the owner's own full speed and turn rate.
        out->speed = Behavior_GetSpeed(OwnerObjOf(sys), 1.0f, thrustType);
        out->throttle = 1.0f;
        // FUN_062e5b20 with both arguments 1.0f, unlike the in-loop (1.0f, 0.0f).
        out->angularSpeed = Behavior_GetAngularSpeedXY(OwnerObjOf(sys), 1.0f, 1.0f);
        out->angularThrottle = 1.0f;
    }

    // While cruising the flag keeps the 1 stored above. Otherwise it means "the formation
    // is tight"; NaN in either test writes 0.
    if (!cruise)
        out->cruiseAllowed = (maxProjection < 20.0f && (double)minAlignCos > 0.99) ? 1 : 0;

    return true;
}

// ----------------------------------------------------------------------------
// The two leader watchers. +0x0C watches the FORMATION leader, +0x14 the FOLLOW leader;
// the bytes +0xBC..+0xC5 are per-leader state dropped whenever the watched leader changes
// identity.
// ----------------------------------------------------------------------------

// Nine byte stores of 0 to +0xBC..+0xC4, inlined in both callers.
static void ClearLeaderStateBytes(FormationLeaderState& b)
{
    b.Field_0xBC = 0;
    b.m_OrderPending = 0;
    b.m_LeaderExitGateIDValid = 0;
    b.m_LeaderDockTargetIDValid = 0;
    b.m_BreakingFormation = 0;
    b.m_LeaderIdleFormation = 0;
    b.m_OrderCommitDirectly = 0;
    b.m_ForceAttackFormation = 0;
    b.m_BreakApartNotified = 0;
}

// FUN_062ec870. The get_id call orders below are retail's.
void FormationLeaderState::SetFormationLeader(IObjRW* target)
{
    if (target != nullptr)
    {
        // Our own ship's id first, then Target's.
        unsigned int const selfID = m_Owner->m_SelfTarget.m_Iface->GetID();
        if (target->GetID() == selfID)
            return;

        // Target's id first, then the watched leader's.
        if (IsWatchingObject(m_FormationLeaderWatcher))
        {
            unsigned int const targetID = target->GetID();
            if (WatchedObject(m_FormationLeaderWatcher)->GetID() != targetID)
                m_LeaderSuppressed = 0;
        }

        // The watched leader's id first, then Target's.
        bool sameLeader = false;
        if (IsWatchingObject(m_FormationLeaderWatcher))
        {
            unsigned int const watchedID = WatchedObject(m_FormationLeaderWatcher)->GetID();
            sameLeader = target->GetID() == watchedID;
        }

        if (!sameLeader)
        {
            ClearLeaderStateBytes(*this);
            m_LeaderSuppressed = 0;
        }
    }
    else
    {
        m_LeaderSuppressed = 0;
    }

    m_FormationLeaderWatcher.Set(target);
}

// FUN_062ec970.
void FormationLeaderState::SetFollowLeader(IObjRW* target)
{
    if (target != nullptr)
    {
        // Target is our own ship: stop following.
        unsigned int const selfID = m_Owner->m_SelfTarget.m_Iface->GetID();
        if (target->GetID() == selfID)
        {
            m_FollowLeaderWatcher.Set(nullptr);
        }
        else
        {
            // The watched leader's id first, then Target's (both tests).
            if (IsWatchingObject(m_FollowLeaderWatcher))
            {
                unsigned int const watchedID = WatchedObject(m_FollowLeaderWatcher)->GetID();
                if (watchedID != target->GetID())
                    m_LeaderSuppressed = 0;
            }

            bool sameLeader = false;
            if (IsWatchingObject(m_FollowLeaderWatcher))
            {
                unsigned int const watchedID = WatchedObject(m_FollowLeaderWatcher)->GetID();
                sameLeader = target->GetID() == watchedID;
            }

            if (!sameLeader)
            {
                ClearLeaderStateBytes(*this);
                m_LeaderSuppressed = 0;
            }

            m_FollowLeaderWatcher.Set(target);
        }
    }
    else
    {
        m_LeaderSuppressed = 0;
        m_FollowLeaderWatcher.Set(nullptr);
    }

    // Tail JMP to the owning ship's IObjAffect slot 9 (+0x24), `[[this+8]+8] - 8 + 4`. The
    // owning ship is not null-tested; retail's null arm reads [4].
    IObjRW* const followLeader = WatchedObject(m_FollowLeaderWatcher);
    IObjRW* const ownerObj = WatchedObject(m_Owner->m_Watcher);
    static_cast<IObjAffect*>(ownerObj)->SetFollowLeader(followLeader);
}

// FUN_062ec6b0.
void FormationLeaderState::SyncFormationLeader()
{
    if (m_Owner != nullptr && IsWatchingObject(m_Owner->m_Watcher))
    {
        IObjRW* const ownerObj = WatchedObject(m_Owner->m_Watcher);

        IObjRW* formationLeader = nullptr;
        ownerObj->GetFormationLeader(formationLeader); // +0xB0

        if (formationLeader != nullptr)
        {
            // Our own ship's id first, then the leader's.
            unsigned int const selfID = m_Owner->m_SelfTarget.m_Iface->GetID();
            bool const leaderIsSelf = formationLeader->GetID() == selfID;

            if (!leaderIsSelf && !formationLeader->IsDying()) // +0x38
            {
                SetFormationLeader(formationLeader);
                m_LeaderIdleFormation = 0;

                // The CEqObj cast (null when the class mask misses) feeds
                // get_behavior_interface with no null test -- it reads [this+0x194].
                CObject const* const leaderObj = formationLeader->Cobject(); // +0x150
                CEqObj* const leaderEq = ObjectCast<CEqObj>(const_cast<CObject*>(leaderObj), CObject::CLASS_EQ_OBJ);

                IBehaviorManager* const leaderMgr = leaderEq->GetBehaviorInterface();
                if (leaderMgr == nullptr)
                {
                    m_ReleaseRequested = 0;
                    return;
                }

                int const* const directive = reinterpret_cast<int const*>(leaderMgr->GetCurrentDirective());
                bool const idleFormation = directive[0] == 1 && directive[1] == 0;
                m_ReleaseRequested = 0;
                m_LeaderIdleFormation = idleFormation ? 1 : 0;
                return;
            }

            // is_dying is asked again (a second call on the dying path).
            if (formationLeader->IsDying())
            {
                IObjRW* const ship = WatchedObject(m_Owner->m_Watcher);
                static_cast<IObjAffect*>(ship)->Slot6C(SHIP_VOICE_FORMATION_LOST, 0); // +0x6C
                SetFormationLeader(nullptr);
                m_ReleaseRequested = 0;
                return;
            }
        }
    }

    // The owning ship is re-read without a null test (retail's null arm reads [4]).
    if (m_ReleaseRequested == 0 && m_LeaderSuppressed == 0 && IsWatchingObject(m_FormationLeaderWatcher) &&
        m_LeaderExitGateIDValid == 0)
    {
        IObjRW* const ship = WatchedObject(m_Owner->m_Watcher);
        static_cast<IObjAffect*>(ship)->Slot6C(SHIP_VOICE_FORMATION_LOST, 0);
    }

    SetFormationLeader(nullptr);
    m_ReleaseRequested = 0;
}

// ----------------------------------------------------------------------------
// FormationLeaderState accessors; every retail call site passes
// ECX = SystemManager + 0x1364.
// ----------------------------------------------------------------------------

// FUN_062ec590, RET 8. The flag is stored as given, not derived from the value. Sole caller:
// IBehaviorManager::OnEvent case 5.
void FormationLeaderState::SetLeaderDockTargetID(unsigned int value, unsigned char flag)
{
    m_LeaderDockTargetID = value;
    m_LeaderDockTargetIDValid = flag;
}

// FUN_062ec5b0. Single call site: BaseFollowerBehavior::OnUpdate (0x062cb8ec).
unsigned char FormationLeaderState::TryGetLeaderDockTargetID(unsigned int* out) const
{
    unsigned char const valid = m_LeaderDockTargetIDValid;
    if (valid)
        *out = m_LeaderDockTargetID;
    return valid;
}

// FUN_062ec5d0, RET 0x14. Sole call site: IBehaviorManager::OnEvent case 4.
void FormationLeaderState::SetDirectiveOrder(unsigned char p1, unsigned int p2, unsigned int p3,
                                                  unsigned char p4, unsigned int p5)
{
    m_OrderPending = p1;
    m_OrderObjectID = p2;
    m_OrderSecondObjectID = p3;
    m_OrderCommitDirectly = p4;
    m_OrderLaneParam = p5;
}

// FUN_062ec610: packs the order into the caller's 0x10-byte block. Sole call site:
// BaseFollowerBehavior::OnUpdate (0x062cbac4, its FollowerDirectiveOrder block).
void FormationLeaderState::GetDirectiveOrder(FollowerDirectiveOrder* out) const
{
    out->dockObjectID = m_OrderObjectID;
    out->secondaryObjectID = m_OrderSecondObjectID;
    out->orderPending = m_OrderPending;
    out->midLane = m_OrderCommitDirectly;
    *reinterpret_cast<unsigned int*>(&out->maxRange) = m_OrderLaneParam;
}

// FUN_062ec650, RET 4. Callers: IBehaviorManager::OnEvent case 3 and
// BaseFollowerBehavior::OnUpdate (.text:062cbb18).
void FormationLeaderState::SetLeaderExitGateID(unsigned int value)
{
    if (value == 0)
    {
        m_LeaderExitGateID = 0;
        m_LeaderExitGateIDValid = 0;
        return;
    }
    m_LeaderExitGateID = value;
    m_LeaderExitGateIDValid = 1;
}

// FUN_062ec680, RET 4. The getter half of FUN_062ec650; BaseFollowerBehavior::OnUpdate is its
// only caller.
bool FormationLeaderState::TryGetLeaderExitGateID(unsigned int* out) const
{
    if (m_LeaderExitGateIDValid != 0)
        *out = m_LeaderExitGateID;
    return m_LeaderExitGateIDValid != 0;
}

// FUN_062ecc00, RET 0. Gate B.
bool FormationLeaderState::FollowerDirectiveGateB() const
{
    SystemManager* const sys = m_Owner;
    if (OwnerIsPlayer(sys))
        return false;
    if (m_BreakingFormation == 0)
        return false;
    // Sys+0x181c; strictly less (unordered is false).
    return m_BreakFormationTimer < sys->m_PersonalityData.m_FormationParams.formationExitMaxTime;
}

// FUN_062ecb20, RET 0. Gate A. Callers: BuzzBehavior::EvaluateReadiness (.text:062c6121),
// EvadeBehavior (062c7b36), FaceBehavior (062c8c6a), StrafeBehavior (062c9735), TrailBehavior
// (062ca834) and BaseFollowerBehavior::OnUpdate (062cbc64), all on m_SysMgr+0x1364.
bool FormationLeaderState::FollowerDirectiveGateA() const
{
    SystemManager* const sys = m_Owner;   // [ESI+8], no null test
    if (OwnerIsPlayer(sys))
        return false;
    // Sys+0x1958: m_JobParams.bForceAttackFormation.
    if (sys->m_PersonalityData.m_JobParams.forceAttackFormation == 0)
        return false;
    // Sys+0x1429 is this record's +0xc5 (0x1364 + 0xc5 == 0x1429) -- the same gate byte
    // FUN_062ecaf0 reads.
    if (m_LeaderSuppressed != 0)
        return false;
    // Sys+0x1370 is +0xc: the formation-leader watcher, downcast to the whole IObjRW by -8.
    IObjRW* const watched = WatchedObject(m_FormationLeaderWatcher);
    if (watched == nullptr)
        return false;

    if (m_BreakingFormation == 0 && m_ForceAttackFormation != 0)
    {
        IBehaviorManager* const mgr = GetBehaviorManager(watched);
        // The leader's current behavior.
        if (mgr != nullptr && mgr->m_CurrentBehaviorIndex == BEHAVIOR_FACE)
            return false;
        // Sys+0x17cc; strictly greater or unordered is false.
        return m_ForceAttackCycleTimer <= sys->m_PersonalityData.m_FormationParams.forceAttackFormationActiveTime;
    }

    // Sys->Owner (the IBehaviorManager), no null test.
    if (sys->m_Owner->m_CurrentBehaviorIndex != BEHAVIOR_FORMATION)
        return false;
    if (OwnerIsPlayer(sys))
        return false;
    if (m_BreakingFormation == 0)
        return false;
    // Same test as gate B.
    return m_BreakFormationTimer < sys->m_PersonalityData.m_FormationParams.formationExitMaxTime;
}

// The formation leader of the ship the record belongs to: SystemManager::Watcher's object
// (-8), get_formation_leader (+0xb0) into a zeroed local. Retail dispatches through the
// downcast without testing it.
static IObjRW* FormationLeaderOfRecordOwner(SystemManager* sys)
{
    IObjRW* const self = WatchedObject(sys->m_Watcher);
    IObjRW* leader = nullptr;
    self->GetFormationLeader(leader);
    return leader;
}

// FUN_062ecc60, RET 4.
void FormationLeaderState::NotifyFormationLeader1(float delay)
{
    IObjRW* const leader = FormationLeaderOfRecordOwner(m_Owner);
    if (leader == nullptr)
        return;
    m_Owner->m_Owner->QueueNotification(leader, 1, 0.0f);
    // The second notification needs Delay > 0 (unordered skips).
    if (delay > 0.0f)
        m_Owner->m_Owner->QueueNotification(leader, 2, delay);
}

// FUN_062ecce0, RET 0.
void FormationLeaderState::NotifyFormationLeader2()
{
    IObjRW* const leader = FormationLeaderOfRecordOwner(m_Owner);
    if (leader == nullptr)
        return;
    m_Owner->m_Owner->QueueNotification(leader, 2, 0.0f);
}

// FUN_062ecc50, RET 4.
void FormationLeaderState::SetFlagC3(unsigned char value)
{
    m_ForceAttackFormation = value;   // +0xc3
}

// FUN_062ecad0: the follow leader as an IObjRW, or null when the +0xc5 gate byte is set.
IObjRW* FormationLeaderState::GetFollowLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    return WatchedObject(m_FollowLeaderWatcher);
}

// FUN_062ecd30, RET 0: the record owner's ship gets IObjAffect slot 0x60 (1, &own id, -1).
// With no watched ship retail dispatches through address 4 and faults; the port dispatches
// through the same null-derived pointer, with no guard.
int FormationLeaderState::RequestRelease()
{
    SystemManager* const sys = m_Owner;
    m_ReleaseRequested = 1;
    unsigned int const id = sys->m_SelfTarget.m_Iface->GetID();
    IObjRW* const self = WatchedObject(sys->m_Watcher);
    return ObjAffectOf(self)->RequestCancel(REQUEST_EVENT_FORMATION, &id, -1);
}

// FUN_062ecab0 (3 call sites): the formation leader, or null when the +0xc5 gate byte is set.
IObjRW* FormationLeaderState::GetFormationLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    return WatchedObject(m_FormationLeaderWatcher);
}

// FUN_062ec520, RET 4. Callers: GotoBehavior::Update and GuideBehavior::Update (m_SysMgr +
// 0x1364).
//
// The owning SystemManager is dereferenced with no test; only its watched object is tested.
// get_formation_followers (+0x14C) fills m_FollowerScratch (MaxCount 0x20).
//
// Retail quirk: the count guard (`TEST EBX,EBX / JBE`) rejects only an exactly-zero count and
// the loop compares unsigned, so the count is modelled as unsigned.
bool FormationLeaderState::IsIDAmongOwnerFormationFollowers(unsigned wantedID)
{
    IObjRW* const ownerObj = WatchedObject(m_Owner->m_Watcher);
    if (ownerObj == nullptr)
        return false;

    unsigned const count = (unsigned)ownerObj->GetFormationFollowers(m_FollowerScratch, 0x20);
    if (count == 0)
        return false;

    for (unsigned index = 0; index < count; ++index)
    {
        if (m_FollowerScratch[index] != nullptr && m_FollowerScratch[index]->GetID() == wantedID)
            return true;
    }
    return false;
}
