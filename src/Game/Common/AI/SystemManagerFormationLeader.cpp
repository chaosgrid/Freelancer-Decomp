// FormationLeaderState: the owning ship's formation and follow-leader state, kept in the
// 0xC8-byte record at SystemManager+0x1364.
//
// It tracks the current leader, the leader's dock target and exit gate, and the gates on
// follower directives, and folds the followers into the speed envelope the Goto behavior and
// SplineMoveIdea hold to. Every function here is called with the record as its receiver. The
// record is declared in SystemManager.h.
//
// Retail: Common.dll, class FormationLeaderState (062ebbc0..062ecd30; destructor 062d27d0).

#include "Common/SystemManager.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"    // IObjRW, IBehaviorManager, ObjInspectOf, ObjRwFromWatchable, ObjAffectOf
#include "Behavior.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"

#include <cmath>

// FUN_062ecaf0. +0xC5 is the gate byte (non-zero -> null); the follow-leader slot +0x14 wins
// over the formation-leader slot +0x0C unless it holds one of the sentinels 0 / 8; the raw
// Watchable value minus 8 is the IObjRW (a 0 slot stays null).
IObjRW* FormationLeaderState::GetCurrentLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    CWatchable const* slot = m_FollowLeaderWatcher.Target();
    if (!IsLiveWatchable(slot))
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

// FUN_062ebbc0. The two BaseWatcher members zero +0x0C..+0x1B. Owner and m_FollowerScratch
// are not written. Retail's two `set_pointer(nullptr)` calls here are dead for a fresh
// construction (both watchers were just zeroed) and are not reproduced.
FormationLeaderState::FormationLeaderState()
{
    m_FormationNarrowAngle = 0.1f;   // 0x3dcccccd
    m_FormationWideAngle = 0.2f;     // 0x3e4ccccd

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
    pub::AI::Personality::FormationUseStruct const& formation = sys->PersonalityData.FormationParams;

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
        double const limit = (double)formation.ForceAttackFormationUnactiveTime
                           + (double)formation.ForceAttackFormationActiveTime;
        if (sum > limit)
            m_ForceAttackCycleTimer = 0.0f;

        if (sys->FormationLeaders.m_LeaderSuppressed == 0 &&
            IsWatcherLive(sys->FormationLeaders.m_FormationLeaderWatcher))
            m_BreakingFormation = 0;
    }

    // Sys+0xEC: the break-formation damage trigger (timer table slot 9).
    if (sys->Timers.GetTimers()[9].Active != 0 && active != 0 &&
        sys->FormationLeaders.m_LeaderSuppressed == 0)
    {
        if (IsWatcherLive(sys->FormationLeaders.m_FormationLeaderWatcher))
            m_BreakingFormation = 1;
    }

    // Sys+0x128: the timer table's m_BestValueSoFar, against the missile-reaction times.
    float const missileValue = sys->Timers.GetBestValueSoFar();
    if (missileValue > 0.0f)
    {
        float const threshold = sys->Timers.GetOwner()->PersonalityData.FormationParams.BreakFormationMissileReactionTime;
        if (missileValue <= threshold && active != 0 && sys->FormationLeaders.m_LeaderSuppressed == 0)
        {
            if (IsWatcherLive(sys->FormationLeaders.m_FormationLeaderWatcher))
                m_BreakingFormation = 1;
        }
    }

    // Sys+0xFC: the break-apart damage trigger (timer table slot 10).
    if (sys->Timers.GetTimers()[10].Active == 0)
    {
        // Missile reaction: [[Sys+0x38]+0x17e8]; unordered fails. A failed test clears
        // m_BreakApartNotified.
        bool doPulse = false;
        if (missileValue > 0.0f)
        {
            float const threshold =
                sys->Timers.GetOwner()->PersonalityData.FormationParams.BreakApartFormationMissileReactionTime;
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
            float const duration = formation.BreakApartFormationMissileReactionTime;
            IObjRW* leader = nullptr;
            IObjRW* const own = sys->OwnerObject();
            (void)own->GetFormationLeader(leader);
            if (leader != nullptr)
            {
                // Receiver is Sys->Owner, the IBehaviorManager.
                sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
                // Only strictly greater makes the second call.
                if (duration > 0.0f)
                    sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, duration);
            }
        }
    }
    else if (m_BreakApartNotified == 0)
    {
        // Duration is Sys+0x17d8; same leader query and the same gate on the second call.
        m_BreakApartNotified = 1;
        float const duration = formation.BreakFormationDamageTriggerTime;
        IObjRW* leader = nullptr;
        IObjRW* const own = sys->OwnerObject();
        (void)own->GetFormationLeader(leader);
        if (leader != nullptr)
        {
            sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
            if (duration > 0.0f)
                sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, duration);
        }
    }

    if (m_BreakingFormation != 0)
        m_BreakFormationTimer = (float)((double)dt + (double)m_BreakFormationTimer);
    else
        m_BreakFormationTimer = 0.0f;
}

// ============================================================================
// FUN_062ebf50 -- ComputeFormationFollowerEnvelope. MSVC reuses several frame slots in
// this function. See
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

bool FormationLeaderState::ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out)
{
    SystemManager* const sys = m_Owner;
    if (sys->OwnerObject() == nullptr)
        return false;

    // The one-argument is_cruise_active overload (+0x60), not the (bool&, bool&) one at +0x5c.
    bool cruise = false;
    sys->OwnerObject()->IsCruiseActive(cruise);

    // FLT_MAX sentinel for the per-follower minimum (an immediate store, not .rdata).
    float minFollowerAngularSpeed = 3.402823466e+38f; // 0x7f7fffff

    ThrustEquipType const thrustType = cruise ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    float minFollowerSpeed =
        Behavior_GetSpeed(sys->OwnerObject(), 1.0f, thrustType); // FUN_062e5af0

    // Four of the five out fields are written before the follower-count early-out, so a
    // `false` return still leaves this partial result for the caller.
    out->Speed = minFollowerSpeed;
    out->Throttle = 1.0f;
    out->AngularThrottle = 1.0f;
    out->CruiseAllowed = 1;

    // 0x503 is the "is a CShip" mask. Retail calls CShip::get_formation_followers
    // non-virtually even when the mask misses (this == 0, a fault at 062b4ac0; 062ec04d); the
    // port counts no followers for a non-ship owner.
    CObject const* const obj = sys->OwnerObject()->Cobject();
    CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);

    // The receiver's embedded 32-entry scratch array (+0x1c..+0x9c).
    IObjRW** const followers = m_FollowerScratch;
    unsigned const count =
        ship != nullptr ? (unsigned)ship->GetFormationFollowers(followers, 0x20) : 0;

    // Retail's `TEST; JBE` rejects only an exactly-zero count, hence unsigned.
    if (count == 0)
        return false;

    sys->SelfTarget.RefreshPos();

    // Retail calls get_transform once and reads through the pointer for the whole loop.
    IObjInspect const* const ext = sys->SelfTarget.Iface;
    Transform const* const hoistedXform = &ext->GetTransform();

    Vector ownerFacing = { 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&ownerFacing, sys->OwnerObject());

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

        sys->SelfTarget.RefreshPos();

        // Retail passes the Transform where an Matrix is expected: rotate only.
        Vector rotatedOffset;
        Acquire3DMathEngine()->TransformMatrix(rotatedOffset, hoistedXform->rotation, formationOffset);

        Vector const desiredPos = { rotatedOffset.x + sys->SelfTarget.CachedPos.x,
                                    rotatedOffset.y + sys->SelfTarget.CachedPos.y,
                                    rotatedOffset.z + sys->SelfTarget.CachedPos.z };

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
        out->Speed = targetSpeed;

        // FUN_062e5b70.
        out->Throttle =
            Behavior_GetProjectedThrottle(sys->OwnerObject(), targetSpeed, thrustType);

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
        out->AngularSpeed = angularTarget;

        // FUN_062e5ba0.
        out->AngularThrottle = Behavior_GetProjectedAxisThrottleXY(sys->OwnerObject(), angularTarget);
    }
    else
    {
        // Nothing to hold back for: the owner's own full speed and turn rate.
        out->Speed = Behavior_GetSpeed(sys->OwnerObject(), 1.0f, thrustType);
        out->Throttle = 1.0f;
        // FUN_062e5b20 with both arguments 1.0f, unlike the in-loop (1.0f, 0.0f).
        out->AngularSpeed = Behavior_GetAngularSpeedXY(sys->OwnerObject(), 1.0f, 1.0f);
        out->AngularThrottle = 1.0f;
    }

    // While cruising the flag keeps the 1 stored above. Otherwise it means "the formation
    // is tight"; NaN in either test writes 0.
    if (!cruise)
        out->CruiseAllowed = (maxProjection < 20.0f && (double)minAlignCos > 0.99) ? 1 : 0;

    return true;
}

// ----------------------------------------------------------------------------
// The two leader watchers. +0x0C watches the FORMATION leader, +0x14 the FOLLOW leader;
// the bytes +0xBD..+0xC5 are per-leader state dropped whenever the watched leader changes
// identity.
// ----------------------------------------------------------------------------

// Eight byte stores of 0 to +0xBD..+0xC4, inlined in both callers.
void FormationLeaderState::ClearLeaderStateBytes()
{
    m_OrderPending = 0;
    m_LeaderExitGateIDValid = 0;
    m_LeaderDockTargetIDValid = 0;
    m_BreakingFormation = 0;
    m_LeaderIdleFormation = 0;
    m_OrderCommitDirectly = 0;
    m_ForceAttackFormation = 0;
    m_BreakApartNotified = 0;
}

// FUN_062ec870. The get_id call orders below are retail's.
void FormationLeaderState::SetFormationLeader(IObjRW* target)
{
    if (target != nullptr)
    {
        // Our own ship's id first, then Target's.
        unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
        if (target->GetID() == selfID)
            return;

        // Target's id first, then the watched leader's.
        if (IsWatcherLive(m_FormationLeaderWatcher))
        {
            unsigned int const targetID = target->GetID();
            if (WatchedObject(m_FormationLeaderWatcher)->GetID() != targetID)
                m_LeaderSuppressed = 0;
        }

        // The watched leader's id first, then Target's.
        bool sameLeader = false;
        if (IsWatcherLive(m_FormationLeaderWatcher))
        {
            unsigned int const watchedID = WatchedObject(m_FormationLeaderWatcher)->GetID();
            sameLeader = target->GetID() == watchedID;
        }

        if (!sameLeader)
        {
            ClearLeaderStateBytes();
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
        unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
        if (target->GetID() == selfID)
        {
            m_FollowLeaderWatcher.Set(nullptr);
        }
        else
        {
            // The watched leader's id first, then Target's (both tests).
            if (IsWatcherLive(m_FollowLeaderWatcher))
            {
                unsigned int const watchedID = WatchedObject(m_FollowLeaderWatcher)->GetID();
                if (watchedID != target->GetID())
                    m_LeaderSuppressed = 0;
            }

            bool sameLeader = false;
            if (IsWatcherLive(m_FollowLeaderWatcher))
            {
                unsigned int const watchedID = WatchedObject(m_FollowLeaderWatcher)->GetID();
                sameLeader = target->GetID() == watchedID;
            }

            if (!sameLeader)
            {
                ClearLeaderStateBytes();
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
    IObjRW* const ownerObj = m_Owner->OwnerObject();
    static_cast<IObjAffect*>(ownerObj)->SetFollowLeader(followLeader);
}

// FUN_062ec6b0.
void FormationLeaderState::SyncFormationLeader()
{
    if (m_Owner != nullptr && IsWatcherLive(m_Owner->Watcher))
    {
        IObjRW* const ownerObj = m_Owner->OwnerObject();

        IObjRW* formationLeader = nullptr;
        ownerObj->GetFormationLeader(formationLeader); // +0xB0

        if (formationLeader != nullptr)
        {
            // Our own ship's id first, then the leader's.
            unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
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

                IDirectiveInfo const* const directive = leaderMgr->GetCurrentDirective();
                bool const idleFormation = directive->Kind == DIRECTIVE_INFO_BEHAVIOR && directive->Priority == pub::AI::DIR_PRI_NONE;
                m_ReleaseRequested = 0;
                m_LeaderIdleFormation = idleFormation ? 1 : 0;
                return;
            }

            // is_dying is asked again (a second call on the dying path).
            if (formationLeader->IsDying())
            {
                IObjRW* const ship = m_Owner->OwnerObject();
                static_cast<IObjAffect*>(ship)->PlayShipVoice(SHIP_VOICE_FORMATION_LOST, 0); // +0x6C
                SetFormationLeader(nullptr);
                m_ReleaseRequested = 0;
                return;
            }
        }
    }

    // The owning ship is re-read without a null test (retail's null arm reads [4]).
    if (m_ReleaseRequested == 0 && m_LeaderSuppressed == 0 && IsWatcherLive(m_FormationLeaderWatcher) &&
        m_LeaderExitGateIDValid == 0)
    {
        IObjRW* const ship = m_Owner->OwnerObject();
        static_cast<IObjAffect*>(ship)->PlayShipVoice(SHIP_VOICE_FORMATION_LOST, 0);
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
void FormationLeaderState::SetDirectiveOrder(unsigned char orderPending, unsigned int orderObjectID, unsigned int orderSecondObjectID,
                                                  unsigned char orderCommitDirectly, unsigned int orderLaneParam)
{
    m_OrderPending = orderPending;
    m_OrderObjectID = orderObjectID;
    m_OrderSecondObjectID = orderSecondObjectID;
    m_OrderCommitDirectly = orderCommitDirectly;
    m_OrderLaneParam = orderLaneParam;
}

// FUN_062ec610: packs the order into the caller's 0x10-byte block. Sole call site:
// BaseFollowerBehavior::OnUpdate (0x062cbac4, its FollowerDirectiveOrder block).
void FormationLeaderState::GetDirectiveOrder(FollowerDirectiveOrder* out) const
{
    out->DockObjectID = m_OrderObjectID;
    out->SecondaryObjectID = m_OrderSecondObjectID;
    out->OrderPending = m_OrderPending;
    out->MidLane = m_OrderCommitDirectly;
    *reinterpret_cast<unsigned int*>(&out->MaxRange) = m_OrderLaneParam;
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
bool FormationLeaderState::IsWithinFormationExitTime() const
{
    SystemManager* const sys = m_Owner;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (m_BreakingFormation == 0)
        return false;
    // Sys+0x181c; strictly less (unordered is false).
    return m_BreakFormationTimer < sys->PersonalityData.FormationParams.FormationExitMaxTime;
}

// FUN_062ecb20, RET 0. Gate A. Callers: BuzzBehavior::EvaluateReadiness (.text:062c6121),
// EvadeBehavior (062c7b36), FaceBehavior (062c8c6a), StrafeBehavior (062c9735), TrailBehavior
// (062ca834) and BaseFollowerBehavior::OnUpdate (062cbc64), all on m_SysMgr+0x1364.
bool FormationLeaderState::FollowerDirectiveGateA() const
{
    SystemManager* const sys = m_Owner;   // [ESI+8], no null test
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    // Sys+0x1958: jobParams.bForceAttackFormation.
    if (sys->PersonalityData.JobParams.ForceAttackFormation == 0)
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
        if (mgr != nullptr && mgr->GetCurrentBehaviorIndex() == BEHAVIOR_FACE)
            return false;
        // Sys+0x17cc; strictly greater or unordered is false.
        return m_ForceAttackCycleTimer <= sys->PersonalityData.FormationParams.ForceAttackFormationActiveTime;
    }

    // Sys->Owner (the IBehaviorManager), no null test.
    if (sys->Owner->GetCurrentBehaviorIndex() != BEHAVIOR_FORMATION)
        return false;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (m_BreakingFormation == 0)
        return false;
    // Same test as gate B.
    return m_BreakFormationTimer < sys->PersonalityData.FormationParams.FormationExitMaxTime;
}

// Helpers local to this file.
namespace
{
    // The formation leader of the ship the record belongs to: SystemManager::Watcher's object
    // (-8), get_formation_leader (+0xb0) into a zeroed local. Retail dispatches through the
    // downcast without testing it.
    IObjRW* FormationLeaderOfRecordOwner(SystemManager* sys)
    {
        IObjRW* const self = sys->OwnerObject();
        IObjRW* leader = nullptr;
        self->GetFormationLeader(leader);
        return leader;
    }
} // namespace

// FUN_062ecc60, RET 4.
void FormationLeaderState::NotifyLeaderBreakApart(float delay)
{
    IObjRW* const leader = FormationLeaderOfRecordOwner(m_Owner);
    if (leader == nullptr)
        return;
    m_Owner->Owner->QueueNotification(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
    // The second notification needs Delay > 0 (unordered skips).
    if (delay > 0.0f)
        m_Owner->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, delay);
}

// FUN_062ecce0, RET 0.
void FormationLeaderState::NotifyLeaderRegroup()
{
    IObjRW* const leader = FormationLeaderOfRecordOwner(m_Owner);
    if (leader == nullptr)
        return;
    m_Owner->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, 0.0f);
}

// FUN_062ecc50, RET 4.
void FormationLeaderState::SetForceAttackFormation(unsigned char value)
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
    unsigned int const id = sys->SelfTarget.Iface->GetID();
    IObjRW* const self = sys->OwnerObject();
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
    IObjRW* const ownerObj = m_Owner->OwnerObject();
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
