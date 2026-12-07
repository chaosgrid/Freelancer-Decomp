// AI weapon fire control: the gun, missile and mine-dropper passes that decide when an NPC
// ship fires, and the countermeasure dropper.
//
// The passes are members of SystemManagerGunGroupManager, driven by SustainedThresholdTimer; the
// countermeasure-dropper block at SystemManager+0x1344 is CmDropperWatcher. The classes are
// declared in SystemManager.h.
//
// Retail: Common.dll (062e6a20, 062ea050..062ebb10).

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"          // Acquire3DMathEngine, Matrix
#include "Common/PhySys.h"        // PhySys::FindRayCollisions, RayHit
#include "Common/CmnMisc.h"          // RandomVector, SUBOBJ_ID_NONE
#include "Common/ELauncher.h"    // CELauncher::cast/GetBarrelPosWS
#include "Common/Equip.h"        // CEquipManager::FindByID
#include "Common/Object.h"
#include "Common/SystemManager.h" // SystemManager, SystemManagerGunGroupManager
#include "Common/IObjDB.h"        // IObjDB::GetZoneDB
#include "Common/Universe.h"      // Universe::ISystem
#include "AITargetList.h"  // SystemManagerTimerTable::BuildAITargetList (HasTargetInForwardArc)
#include "Math/X87Trig.h"             // X87Tan (062eabf0 FPTAN)

#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// FUN_062e6a20, thiscall, RET 8. Both compares need strictly-greater (unordered fails).
bool SustainedThresholdTimer::Update(float deltaTime, float level)
{
    if (level > 0.0f && level > TriggerThreshold)
    {
        Active = 1;
    }
    else if (!Active)
    {
        return false;
    }

    // The sum is stored as float but compared unrounded.
    double const sum = (double)deltaTime + Accumulator;
    Accumulator = (float)sum;
    if (sum > Duration)
    {
        Accumulator = 0.0f;
        Active = 0;
        return false;
    }
    return true;
}

// `[this+8] ? -8 : 0` (e.g. 062eae19-062eae22).
IObjRW* SystemManagerGunGroupManager::CurrentTarget() const
{
    return WatchedObject(TargetWatcher());
}

// FUN_062ea050, thiscall on &SystemManager::GunGroups.
bool SystemManagerGunGroupManager::FireAutoTurrets()
{
    if (m_Enabled == 0)
        return false;
    SystemManager* const sys = m_Owner;
    if (sys->Targeting.GetAttackState() != CTargetManager::ATTACK_STATE_ENGAGED)
        return false;

    // No spread for the player's ship.
    float spreadAngle = m_GunFireAccuracyConeAngle;
    if (sys->SelfTarget.Iface->IsPlayer())
        spreadAngle = 0.0f;

    // ForceAll is Sys+0xbc, the fire-guns damage reaction timer's Active byte.
    unsigned char const forceAll = sys->Timers.GetTimers()[6].Active;
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        // Phase less than 0 or unordered falls to the ForceAll test.
        bool eligible = slot.Phase >= 0.0f && slot.FireTick != 0;
        if (!eligible && forceAll == 0)
            continue;
        if (slot.AutoTurret == 0)
            continue;

        // The gun's own target id; nonzero status or (id & 0x3fffffff) == 0 skips.
        EquipmentVal val{};
        int const status = m_Owner->OwnerObject()->GetEquipmentVal(val, slot.HardpointID, EQUIP_VAL_TARGET_ID, 0.0f);
        if (status != 0)
            continue;
        unsigned targetID;
        std::memcpy(&targetID, &val, sizeof(targetID));
        if ((targetID & 0x3fffffff) == 0)
            continue;

        IObjRW* const target = sys->ObjectDB->FindByID(&targetID);
        if (target == nullptr)
            continue;

        if (CanFireLauncherAtTarget(slot.HardpointID, target, m_GunRange) != 1)
            continue;

        // 0x3d567750 == pi/60.
        bool pointing = false;
        m_Owner->OwnerObject()->IsPointingAt(pointing, slot.HardpointID, 0.05235988f);
        if (!pointing)
            continue;

        Vector firePos;
        ComputeLeadFirePosition(&firePos, target, SUBOBJ_ID_NONE, 1, spreadAngle, slot.HardpointID);

        m_Owner->OwnerObject()->FireWeapons(&slot.HardpointID, 1, &firePos, -1);

        // A classified munition restarts its phase at -fireInterval.
        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
            slot.Phase = -slot.FireInterval;
    }
    return true;
}

// FUN_062ea770, RET 0xc.
int SystemManagerGunGroupManager::CanFireLauncherAtTarget(unsigned short hardpointID, IObjRW* target,
                                                          float rangeThreshold)
{
    if (target == nullptr)
        return 2;
    if (!IsWatcherLive(m_Owner->Watcher))
        return 2;

    // Retail clears only some EquipStatus bits before the call; every bit read below
    // is one of them.
    EquipStatus status{};
    int const callResult = m_Owner->OwnerObject()->GetEquipmentStatus(status, hardpointID);
    unsigned char const flags = status.Flags;
    unsigned char const equipFlags = (unsigned char)status.EquipFlags;

    int result = 2;
    if (callResult == 0 && (flags & EQUIP_STATUS_FLAG_ACTIVE) != 0 && (flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) == 0 && (equipFlags & (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET)) != 0)
    {
        Vector targetPos;
        GetIfacePositionOrZero(&targetPos, target);

        // Retail does not test the CEqObj before using its m_EquipManager (+0xe4): the
        // own ship is always one here.
        CObject* obj = (CObject*)m_Owner->OwnerObject()->Cobject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            obj = nullptr;
        CEqObj* const eqObj = static_cast<CEqObj*>(obj);
        CELauncher* const launcher = CELauncher::Cast(eqObj->GetEquipManager().FindByID(hardpointID));
        if (launcher == nullptr)
            return 0;

        // Out of range (or unordered) -> 5, else 1 and the line-of-fire check.
        Vector const barrelPos = launcher->GetBarrelPosWS(0);
        double const dx = (double)targetPos.x - barrelPos.x;
        double const dy = (double)targetPos.y - barrelPos.y;
        double const dz = (double)targetPos.z - barrelPos.z;
        double const dist = InlineFastLength((dz * dz + dy * dy) + dx * dx);
        if (!(dist < (double)rangeThreshold))
            return 5;
        result = 1;
    }
    else
    {
        if ((flags & 1) == 0)
            result = 0;
        if ((equipFlags & LAUNCHER_STATUS_INSUFFICIENT_AMMO) != 0)
            result = 4;
        if ((equipFlags & LAUNCHER_STATUS_POWER_NEEDS_MET) != 0)
            return 3;
        if (result != 1)
            return result;
    }

    if (IsLineOfFireBlocked(target, hardpointID))
        result = 7;
    return result;
}

// FUN_062ea450, RET 8. Results are cached per (target, hardpoint) in 16 slots.
bool SystemManagerGunGroupManager::IsLineOfFireBlocked(IObjRW* target, unsigned short hardpointID)
{
    SystemManager* const sys = m_Owner;

    unsigned const targetID = target->GetID();

    // Retail fetches the own ship's cobject() and discards it.
    (void)m_Owner->OwnerObject()->Cobject();

    // A hit on the target itself is not a blocker.
    CObject const* targetObj = target->Cobject();
    if (targetObj == nullptr || ((unsigned)targetObj->GetObjectClass() & 1) != 1)
        targetObj = nullptr;

    FLauncherFireCacheSlot* const slots = m_LineOfFireCache;
    int freeIndex = -1;
    int matchIndex = -1;
    for (int i = 0; i < 16; ++i)
    {
        if (!slots[i].InUse)
        {
            if (freeIndex == -1)
                freeIndex = i;
            continue;
        }
        if (slots[i].TargetID == targetID && slots[i].HardpointID == hardpointID)
        {
            matchIndex = i;
            break;
        }
    }

    // No match: claim the first free slot, if any, and answer false.
    if (matchIndex == -1)
    {
        if (freeIndex == -1)
            return false;

        FLauncherFireCacheSlot& newSlot = slots[freeIndex];
        newSlot.NeedsRefresh = 1;
        newSlot.Age = 0.0f;
        newSlot.RefreshTimer = 0.0f;
        newSlot.Blocked = 0;
        newSlot.InUse = 1;
        newSlot.TargetID = targetID;
        newSlot.HardpointID = hardpointID;
        return false;
    }

    // A fresh match answers its cached byte; a stale one is cleared and recomputed.
    FLauncherFireCacheSlot& slot = slots[matchIndex];
    if (slot.NeedsRefresh == 0)
        return slot.Blocked != 0;

    slot.NeedsRefresh = 0;
    slot.Blocked = 0;
    slot.Age = 0.0f;

    // No null test before the m_EquipManager access: the own ship is a CEqObj.
    CObject* own = (CObject*)m_Owner->OwnerObject()->Cobject();
    if (own == nullptr || !IsObjectClass(own, CObject::CLASS_EQ_OBJ))
        own = nullptr;
    CELauncher* const launcher = CELauncher::Cast(static_cast<CEqObj*>(own)->GetEquipManager().FindByID(hardpointID));
    if (launcher == nullptr)
        return slot.Blocked != 0;

    if (launcher->IsDestroyed())
        return slot.Blocked != 0;
    if (launcher->IsDisabled())
        return slot.Blocked != 0;

    Vector const barrelPos = launcher->GetBarrelPosWS(0);
    Vector const barrelDir = launcher->GetBarrelDirWS(0);

    Universe::ISystem const* const system = sys->ObjectDB->GetZoneDB();
    unsigned const systemID = system->GetID();
    Vector const targetPos = target->GetPosition();

    // Far = Barrel + Dir * 2000.0f (DAT_0639e678), Near = Barrel + Dir * 20.0f
    // (DAT_0639b21c). x and y add the unrounded product; z's is rounded first.
    Vector farObject;
    farObject.x = (float)((double)barrelDir.x * 2000.0f + barrelPos.x);
    farObject.y = (float)((double)barrelPos.y + (double)barrelDir.y * 2000.0f);
    float const farDz = (float)((double)barrelDir.z * 2000.0f);
    farObject.z = (float)((double)barrelPos.z + farDz);
    Vector nearObject;
    nearObject.x = (float)((double)barrelDir.x * 20.0f + barrelPos.x);
    nearObject.y = (float)((double)barrelDir.y * 20.0f + barrelPos.y);
    float const nearDz = (float)((double)barrelDir.z * 20.0f);
    nearObject.z = (float)((double)nearDz + barrelPos.z);

    PhySys::RayHit hits[8];
    int const hitCount = PhySys::FindRayCollisions(systemID, nearObject, farObject, hits, 8);
    for (int i = 0; i < hitCount; ++i)
    {
        // Only ship-class hits (0x303 / 0x503) other than the target block.
        CObject* const hitObj = hits[i].Object;
        if (hitObj == nullptr)
            continue;
        unsigned const hitClass = (unsigned)hitObj->GetObjectClass();
        if ((hitClass & CObject::CLASS_EQ_OBJ) != CObject::CLASS_EQ_OBJ)
            continue;
        if (hitClass != CObject::CLASS_SOLAR && hitClass != CObject::CLASS_SHIP)
            continue;
        if (hitObj == targetObj)
            continue;

        // The first such hit decides: blocked when the target is farther from the barrel
        // than the hit (unordered: not blocked). Sums in double; only the target's dz is
        // rounded to float.
        double const hx = (double)hits[i].Point.x - barrelPos.x;
        double const hy = (double)hits[i].Point.y - barrelPos.y;
        double const hz = (double)hits[i].Point.z - barrelPos.z;
        double const tx = (double)targetPos.x - barrelPos.x;
        double const ty = (double)targetPos.y - barrelPos.y;
        float const tz = (float)((double)targetPos.z - barrelPos.z);
        double const hitSq = (hz * hz + hy * hy) + hx * hx;
        double const targetSq = ((double)tz * tz + ty * ty) + tx * tx;
        if (targetSq > hitSq)
            slot.Blocked = 1;
        return slot.Blocked != 0;
    }

    return slot.Blocked != 0;
}

// FUN_062ea960, RET 0x18.
void SystemManagerGunGroupManager::ComputeLeadFirePosition(Vector* outPos, IObjRW* target,
                                                           unsigned short unusedSubobjSlot,
                                                           unsigned char useDirectAim, float spreadAngle,
                                                           unsigned short subtargetID)
{
    (void)unusedSubobjSlot; // pushed by every caller, never read
    SystemManager* const sys = m_Owner;

    // The lead position is the translation of a full copy of the target's transform,
    // so without UseDirectAim the result starts at the target's own position.
    Transform targetXform = target->GetTransform();
    Vector& leadPos = targetXform.translation;

    if (useDirectAim != 0)
    {
        if (subtargetID != SUBOBJ_ID_NONE)
        {
            (void)m_Owner->OwnerObject()->GetTgtLeadFirePos(subtargetID, leadPos);
        }
        else
        {
            // CShip::get_tgt_lead_fire_pos on the own ship; a null object, another class
            // or a false answer falls back to the target's position.
            CObject const* const obj = m_Owner->OwnerObject()->Cobject();
            bool got = false;
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SHIP))
                got = static_cast<CShip const*>(obj)->GetTgtLeadFirePos(leadPos);
            if (!got)
                leadPos = target->GetPosition();
        }
    }

    // AITarget::RefreshPos, inlined by retail.
    sys->SelfTarget.RefreshPos();

    Vector dirVec;
    Vec3Assign(&dirVec, leadPos.x - sys->SelfTarget.CachedPos.x, leadPos.y - sys->SelfTarget.CachedPos.y,
               leadPos.z - sys->SelfTarget.CachedPos.z);

    // One rand() * 2^-15 (DAT_063997d0), rounded to float.
    int const randBits = std::rand();
    float const randFrac = (float)((double)randBits * (double)3.0517578125e-05f);

    // A player target slower than sqrt(10) (10.0f is DAT_0639e884) gets LeadPos as is.
    // The exponent is gun_fire_accuracy_power for a player target, _npc otherwise.
    float exponent;
    if (target->IsPlayer())
    {
        Vector const velocity = target->GetVelocity();
        double const speedSq = ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
                               (double)velocity.z * velocity.z;
        if (speedSq < 10.0)
        {
            *outPos = leadPos;
            return;
        }
        exponent = sys->PersonalityData.GunParams.GunFireAccuracyPower;
    }
    else
    {
        exponent = sys->PersonalityData.GunParams.GunFireAccuracyPowerNpc;
    }

    // _CIpow(RandFrac, Exponent) * SpreadAngle.
    float const spread = (float)(std::pow((double)randFrac, (double)exponent) * (double)spreadAngle);

    // Drawn even when the spread is too small to use it.
    Vector const randVec = RandomVector(1.0f);

    // 0.01f is DAT_0639e6b8; unordered returns LeadPos.
    if (!(spread > 0.01f))
    {
        *outPos = leadPos;
        return;
    }

    // Cross = RandVec x DirVec, each component in double, rounded once.
    Vector cross;
    cross.x = (float)((double)dirVec.z * randVec.y - (double)randVec.z * dirVec.y);
    cross.y = (float)((double)randVec.z * dirVec.x - (double)dirVec.z * randVec.x);
    cross.z = (float)((double)dirVec.y * randVec.x - (double)randVec.y * dirVec.x);

    Vector normal;
    VecNormalize3(&cross, &normal);

    // Offset distance = |DirVec| * tan(Spread), unrounded (FPTAN).
    double const dirLength = std::sqrt(((double)dirVec.z * dirVec.z + (double)dirVec.y * dirVec.y) +
                                       (double)dirVec.x * dirVec.x);
    double const dist = dirLength * X87Tan((double)spread);

    // x keeps Normal.x * Dist unrounded before the add; y and z round their product.
    float const offsetY = (float)((double)normal.y * dist);
    float const offsetZ = (float)((double)normal.z * dist);
    outPos->x = (float)((double)normal.x * dist + (double)leadPos.x);
    outPos->y = (float)((double)offsetY + (double)leadPos.y);
    outPos->z = (float)((double)offsetZ + (double)leadPos.z);
}

// FUN_062eb020: thiscall on a Transform, RET 8. The math engine's InverseTransform
// (+0x3c) writes a local that is copied to *Out.
Vector* TransformInversePoint(Transform const* self, Vector* out, Vector const* in)
{
    Vector local;
    Acquire3DMathEngine()->InverseTransform(local, *self, *in);
    *out = local;
    return out;
}

// FUN_062eac70, RET 4 (the stack argument is never read).
int SystemManagerGunGroupManager::UpdateGunFireState()
{
    SystemManager* const sys = m_Owner;

    if ((sys->Targeting.GetSelectionPriority() & 1) == 0)
        return 8;

    if (!IsWatcherLive(sys->Watcher))
        return 0;
    if (!IsWatcherLive(TargetWatcher()))
        return 0;

    // Retail queries the own ship's get_target into a local nobody reads.
    int count = 0;
    unsigned char override = 0;
    float spreadAngle = m_GunFireAccuracyConeAngle;
    IObjRW* unusedTarget = nullptr;
    (void)m_Owner->OwnerObject()->GetTarget(unusedTarget);

    if ((m_TargetType & 0x30000000) != 0)
    {
        override = 1;
        spreadAngle = 0.0f;
    }

    // ForceAll is Sys+0xbc, the fire-guns damage reaction timer's Active byte.
    unsigned char const forceAll = sys->Timers.GetTimers()[6].Active;
    int result = 2;

    IObjRW* const target = CurrentTarget();
    Transform targetXform = target->GetTransform();

    // Refresh the aim point when the timer has run out (unordered skips): the lead
    // position in target-local space, held for gun_target_point_switch_time.
    if (m_AimRefreshTimer <= 0.0f)
    {
        Vector leadPos;
        ComputeLeadFirePosition(&leadPos, target, SUBOBJ_ID_NONE, 0, spreadAngle, SUBOBJ_ID_NONE);
        Vector localAim;
        Vector const* const aim = TransformInversePoint(&targetXform, &localAim, &leadPos);
        m_AimOffset = *aim;
        m_AimRefreshTimer = sys->PersonalityData.GunParams.GunTargetPointSwitchTime;
    }

    // 64 ids, the size of retail's frame; Guns holds at most 0x40 slots
    // (ResolveHardpoints).
    unsigned short fireIDs[64];
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        // Phase less than 0 or unordered is not ready.
        bool const ready = slot.Phase >= 0.0f && slot.FireTick != 0;
        if (!ready && override == 0 && forceAll == 0)
            continue;

        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN || slot.AutoTurret != 0)
            continue;

        result = CanFireLauncherAtTarget(slot.HardpointID, CurrentTarget(), m_GunRange);
        if (result != 1 && forceAll == 0)
            continue;

        m_Owner->OwnerObject()->SetGunTarget(&slot.HardpointID, CurrentTarget(), SUBOBJ_ID_NONE, -1);

        // 0x3d567750 == pi/60. No bound check on FireIds in retail.
        bool pointing = false;
        m_Owner->OwnerObject()->IsPointingAt(pointing, slot.HardpointID, 0.05235988f);
        if (pointing || forceAll != 0)
        {
            fireIDs[count] = slot.HardpointID;
            ++count;
        }

        // fire_style SINGLE stops after the first slot that got here.
        if (m_FireAllGuns == 0)
            break;
    }

    if (count <= 0)
        return result;

    targetXform = CurrentTarget()->GetTransform();

    // CShip::get_tgt_lead_fire_pos of the own ship, else the target's position.
    IObjRW* const positionSource = CurrentTarget();
    Vector targetPos;
    CObject const* const obj = m_Owner->OwnerObject()->Cobject();
    bool got = false;
    if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SHIP))
        got = static_cast<CShip const*>(obj)->GetTgtLeadFirePos(targetPos);
    if (!got)
        targetPos = positionSource->GetPosition();

    // The lead point replaces the copied transform's translation; the stored
    // target-local aim offset is mapped back to world space with it.
    targetXform.translation = targetPos;

    Vector world;
    Acquire3DMathEngine()->TransformXform(world, targetXform, m_AimOffset);
    Vector const firePos = world;

    m_Owner->OwnerObject()->FireWeapons(fireIDs, (unsigned)count, &firePos, -1);
    return result;
}

// FUN_062eb070, RET 4 (the stack argument is never read). Walks Guns like
// UpdateGunFireState but fires only the seeker, HpType-0xa and cruise-disruptor launchers.
int SystemManagerGunGroupManager::UpdateMissileFireState()
{
    int result = 0;

    if (!IsWatcherLive(TargetWatcher()))
        return 0;
    SystemManager* const sys = m_Owner;
    if (!IsWatcherLive(sys->Watcher))
        return 0;

    unsigned const shipFlags = (unsigned)sys->Targeting.GetSelectionPriority();
    if ((m_TargetType & 0x30000000) != 0)
        return 2;

    // Sys+0xdc, the fire-missiles damage reaction timer's Active byte.
    unsigned char const forceFire = sys->Timers.GetTimers()[8].Active != 0 ? 1 : 0;

    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        // Phase less than 0 or unordered skips.
        if (!(slot.Phase >= 0.0f))
            continue;
        if (slot.FireTick == 0)
            continue;

        // bWide picks the aim angle below.
        int const kind = slot.MunitionKind;
        unsigned char wide = 0;
        if (kind == GunGroupSlot::KIND_SEEKER)
        {
            // seekerMunition set: ShipFlags bit 1; clear: bit 2, wide.
            if (slot.SeekerMunition != 0)
            {
                if ((shipFlags & 2) == 0)
                    continue;
            }
            else
            {
                wide = 1;
                if ((shipFlags & 4) == 0)
                    continue;
            }
        }
        else if (kind == GunGroupSlot::KIND_TORPEDO)
        {
            wide = 1;
            if ((shipFlags & 8) == 0)
                continue;
        }
        else if (kind == GunGroupSlot::KIND_CRUISE_DISRUPTOR)
        {
            if (!(m_CruiseHeldTime > sys->PersonalityData.MissileParams.AntiCruiseMissilePreFireDelay))
                continue;

            // AITarget::RefreshPos, inlined by retail.
            sys->SelfTarget.RefreshPos();

            // The 0x5f3759df fast length of the unrounded squared distance.
            Vector const& targetPos = CurrentTarget()->GetPosition();
            double const dx = (double)targetPos.x - sys->SelfTarget.CachedPos.x;
            double const dy = (double)targetPos.y - sys->SelfTarget.CachedPos.y;
            double const dz = (double)targetPos.z - sys->SelfTarget.CachedPos.z;
            double const dist = InlineFastLength((dz * dz + dy * dy) + dx * dx);

            // Strictly inside (min, max); unordered fails.
            if (!(dist > sys->PersonalityData.MissileParams.AntiCruiseMissileMinDistance))
                continue;
            if (!(dist < sys->PersonalityData.MissileParams.AntiCruiseMissileMaxDistance))
                continue;
        }
        else
        {
            continue;
        }

        result = CanFireLauncherAtTarget(slot.HardpointID, CurrentTarget(), m_MissileLaunchRange);
        if (result != 1)
            continue;

        m_Owner->OwnerObject()->SetGunTarget(&slot.HardpointID, CurrentTarget(), SUBOBJ_ID_NONE, -1);

        bool pointing = false;
        float const angle = wide != 0 ? m_WideConeAngle : m_MissileLaunchConeAngle;
        m_Owner->OwnerObject()->IsPointingAt(pointing, slot.HardpointID, angle);
        if (!pointing && forceFire == 0)
            continue;

        // A classified munition restarts its phase at -fireInterval.
        m_Owner->OwnerObject()->FireWeapons(&slot.HardpointID, 1, nullptr, -1);
        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
            slot.Phase = -slot.FireInterval;
    }

    return result;
}

// Variables local to this file.
namespace
{
    // DAT_063fca5c: a .data byte (uninitialised, so 0 at load) whose only reference in
    // the module is the read at .text:062eb4df. Kept as the global it is.
    unsigned char g_NearFieldAimResetSuppressed = 0;
} // namespace

// FUN_062eb390, RET 4 (the stack argument is never read).
unsigned SystemManagerGunGroupManager::UpdateMineDropState()
{
    unsigned result = 0;

    if (!IsWatcherLive(TargetWatcher()))
        return 0;
    SystemManager* const sys = m_Owner;
    if (!IsWatcherLive(sys->Watcher))
        return 0;

    if ((m_TargetType & 0x30000000) != 0)
        return 2;

    // bAggressive is Sys+0xcc, the drop-mines damage reaction timer's Active byte. The
    // own speed must exceed 20.0f (DAT_0639b21c).
    bool const aggressive = sys->Timers.GetTimers()[7].Active != 0;
    Vector const velocity = sys->SelfTarget.Iface->GetVelocity();
    double const speed = std::sqrt(((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                                   (double)velocity.x * velocity.x);
    if (!(speed > 20.0))
        return result;

    // Unless aggressive, a hostile must be in the forward arc (mine_launch_range).
    if (!aggressive &&
        !sys->Timers.HasTargetInForwardArc(m_MineLaunchConeAngle, sys->PersonalityData.MineParams.MineLaunchRange))
        return result;

    // Retail clears only some EquipStatus bits; every bit read below is one of them.
    EquipStatus status{};
    if (m_MineDropperCount == 0)
        return result;

    for (unsigned index = 0; index < (unsigned)m_MineDropperCount; ++index)
    {
        GunGroupSlot& slot = m_MineDroppers[index];

        // Phase less than 0 or unordered skips.
        if (!aggressive)
        {
            if (!(slot.Phase >= 0.0f))
                continue;
            if (slot.FireTick == 0)
                continue;
        }

        m_Owner->OwnerObject()->GetEquipmentStatus(status, slot.HardpointID);
        if ((status.EquipFlags & (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET)) != (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET))
            continue;

        // The result becomes 1 before the DAT_063fca5c test.
        result = 1;
        if (g_NearFieldAimResetSuppressed != 0)
            continue;

        m_Owner->OwnerObject()->FireWeapons(&slot.HardpointID, 1, nullptr, -1);
        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
            slot.Phase = -slot.FireInterval;
    }

    return result;
}

// FUN_062eb550. Sole caller is BuzzBehavior (.text:062c67ee). No null test on the own
// ship; it and the count are re-read every pass (count compared unsigned).
void SystemManagerGunGroupManager::DropAllMines()
{
    if (m_MineDropperCount == 0)
        return;

    unsigned index = 0;
    do
    {
        m_Owner->OwnerObject()->FireWeapons(&m_MineDroppers[index].HardpointID, 1, nullptr, -1);
        ++index;
    } while (index < (unsigned)m_MineDropperCount);
}

// FUN_062eb5a0, RET 8.
bool SystemManagerGunGroupManager::ComputeGunRangeStats(float* outAverage, float* outMax)
{
    if (m_GunCount == 0)
        return false;

    // The value local is not reset per slot.
    int matchCount = 0;
    float maximum = 0.0f;
    float sum = 0.0f;
    EquipmentVal value{};

    unsigned index = 0;
    do
    {
        GunGroupSlot const& slot = m_Guns[index];
        if (slot.MunitionKind == GunGroupSlot::KIND_PLAIN &&
            m_Owner->OwnerObject()->GetEquipmentVal(value, slot.HardpointID, EQUIP_VAL_RANGE, 0.0f) == 0)
        {
            // Only a strictly greater value replaces Max.
            ++matchCount;
            sum = (float)((double)value.Value + sum);
            if (value.Value > maximum)
                maximum = value.Value;
        }

        ++index;
    } while (index < (unsigned)m_GunCount);

    if (matchCount <= 0)
        return false;

    *outAverage = (float)((double)sum / (double)matchCount);
    *outMax = maximum;
    return true;
}

// FUN_062eb6c0. The call at 062eb740 is IBehaviorManager::get_sys (an ICF fold shared with
// CPlayerTradeOffer::GetTargetPlayerID). Structural twin:
// RepairManager::RefreshFromPersonality.
bool SystemManagerGunGroupManager::RefreshFromPersonality()
{
    SystemManager* const sys = m_Owner;
    if (sys == nullptr)
        return false;

    // The config source: the owner unless the formation leader's SystemManager is
    // swapped in below.
    SystemManager* src = sys;

    // Non-player with leader_makes_me_tougher and a live formation leader (Sys+0x1370,
    // gated by Sys+0x1429; see GetFormationLeader). is_player is called untested.
    if (!sys->SelfTarget.Iface->IsPlayer() && sys->PersonalityData.FormationParams.LeaderMakesMeTougher != 0)
    {
        IObjRW* const leader = sys->FormationLeaders.GetFormationLeader();
        if (leader != nullptr)
        {
            CObject const* const obj = leader->Cobject();
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            {
                // The leader's SystemManager becomes the config source and the owner's
                // +0x14 latch is set.
                IBehaviorManager* const iface = ((CEqObj*)obj)->GetBehaviorInterface();
                if (iface != nullptr)
                {
                    src = iface->GetSys();
                    sys->LeaderParamsBorrowed = 1;
                }
            }
        }
    }

    pub::AI::Personality::GunUseStruct const& gun = src->PersonalityData.GunParams;
    pub::AI::Personality::MineUseStruct const& mine = src->PersonalityData.MineParams;
    pub::AI::Personality::MissileUseStruct const& missile = src->PersonalityData.MissileParams;

    // Copies in retail order.
    m_GunFireIntervalTime = gun.GunFireIntervalTime;                              // +0x1704
    m_GunFireIntervalVariance = gun.GunFireIntervalVariancePercent;               // +0x1708
    m_AutoTurretIntervalTime = gun.AutoTurretIntervalTime;                        // +0x1730
    m_GunFireBurstIntervalTime = gun.GunFireBurstIntervalTime;                    // +0x170c
    m_GunFireBurstIntervalVariance = gun.GunFireBurstIntervalVariancePercent;     // +0x1710
    m_AutoTurretBurstIntervalTime = gun.AutoTurretBurstIntervalTime;              // +0x1734
    m_AutoTurretBurstIntervalVariance = gun.AutoTurretBurstIntervalVariancePercent; // +0x173c
    m_GunFireNoBurstIntervalTime = gun.GunFireNoBurstIntervalTime;                // +0x1714
    m_AutoTurretNoBurstIntervalTime = gun.AutoTurretNoBurstIntervalTime;          // +0x1738
    m_GunFireAccuracyConeAngle = gun.GunFireAccuracyConeAngle;                    // +0x1718

    // ((R - NegR) * Frac + NegR + 1.0) * gun_range_threshold in double, with
    // R = gun_range_threshold_variance_percent, NegR = float(-R), Frac = rand() * 2^-15
    // (DAT_063997d0); 1.0 is the double DAT_06399410.
    float const spreadRange = gun.GunRangeThresholdVariancePercent;
    float const negRange = -spreadRange;
    double const frac = (double)std::rand() * (double)3.0517578125e-05f;
    float const spreadValue =
        (float)((((double)spreadRange - (double)negRange) * frac + (double)negRange + 1.0) * (double)gun.GunRangeThreshold);

    // m_GunRange = longest gun range * SpreadValue, only when FUN_062eb5a0 succeeds.
    float statAvg = 0.0f, statMax = 0.0f;
    if (ComputeGunRangeStats(&statAvg, &statMax))
        m_GunRange = (float)((double)statMax * (double)spreadValue);

    m_MissileLaunchRange = missile.MissileLaunchRange;                                    // +0x174c
    m_MissileLaunchAllowOutOfRange = (float)missile.MissileLaunchAllowOutOfRange;        // +0x1750 byte, FILD

    // fire_style MULTIPLE (0) -> 1, SINGLE (1) -> 0, anything else keeps it.
    int const fireStyle = gun.GunFireStyle;
    if (fireStyle == pub::AI::Personality::GunUseStruct::FIRE_STYLE_MULTIPLE)
        m_FireAllGuns = 1;
    else if (fireStyle == pub::AI::Personality::GunUseStruct::FIRE_STYLE_SINGLE)
        m_FireAllGuns = 0;

    m_MissileLaunchIntervalTime = missile.MissileLaunchIntervalTime;                 // +0x1754
    m_MissileLaunchIntervalVariance = missile.MissileLaunchIntervalVariancePercent;  // +0x1758
    m_MissileLaunchConeAngle = missile.MissileLaunchConeAngle;                       // +0x175c
    m_MineLaunchInterval = mine.MineLaunchInterval;                                  // +0x1740
    m_MineLaunchConeAngle = mine.MineLaunchConeAngle;                                // +0x1744

    // Signed count tests, count re-read each pass.
    if (m_GunCount > 0)
    {
        int index = 0;
        do
        {
            RandomizeSlotTiming(&m_Guns[index]);   // FUN_062e9500
            ++index;
        } while (index < m_GunCount);
    }

    if (m_MineDropperCount <= 0)
        return true;

    int index = 0;
    do
    {
        RandomizeSlotTiming(&m_MineDroppers[index]);
        ++index;
    } while (index < m_MineDropperCount);

    return true;
}

// FUN_062eb910. The first ready slot ends the scan with true.
bool SystemManagerGunGroupManager::HasReadyWeaponSlot()
{
    if (m_GunCount == 0)
        return false;

    unsigned index = 0;
    do
    {
        unsigned short const& slotID = m_Guns[index].HardpointID;

        EquipmentVal val{};
        int const callResult = m_Owner->OwnerObject()->GetEquipmentVal(val, slotID, EQUIP_VAL_MUNITION_KIND, 0.0f);

        // Signed range test on the returned dword.
        int classify;
        std::memcpy(&classify, &val, sizeof(classify));
        if (callResult == 0 && classify >= 0 && classify <= MUNITION_KIND_TORPEDO)
        {
            // Retail clears only some EquipStatus bits; zero-init is the defined
            // superset. The call's result is not tested.
            EquipStatus status{};
            (void)m_Owner->OwnerObject()->GetEquipmentStatus(status, slotID);

            if ((status.Flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) == 0)
                return true;
        }

        // Count re-read, unsigned compare.
        ++index;
    } while (index < (unsigned)m_GunCount);

    return false;
}

// FUN_062eb670, RET 0xc (only the target argument is read).
bool SystemManagerGunGroupManager::RunFireControlTick(IObjRW* target)
{
    if (m_Enabled == 0)
        return false;

    if (!Retarget(target))   // FUN_062e9ae0
        return false;

    m_LastGunFireResult = UpdateGunFireState();
    UpdateMissileFireState();
    UpdateMineDropState();
    return true;
}

// FUN_062ebb10.
void CmDropperWatcher::SetActive(unsigned char newState)
{
    if (Active == newState)
        return;

    // One whole EquipStatus reused for every id: GetStatus ORs into EquipFlags (+4), so a
    // smaller local overflows. Retail clears only some bits once (FUN_062e8270's body);
    // zero-init is the defined superset, and only Flags bit 0 is read.
    EquipStatus status{};

    // Count is re-read after every iteration.
    unsigned short* id = IDs;
    for (int index = 0; index < Count; ++index, ++id)
    {
        // No null test on the watched object in retail.
        IObjRW* const obj = Owner->OwnerObject();
        if (obj->GetEquipmentStatus(status, *id) != 0)
            continue;

        if ((status.Flags & EQUIP_STATUS_FLAG_ACTIVE) == newState)
            continue;

        // Retail re-reads Owner and the watcher.
        IObjRW* const obj2 = Owner->OwnerObject();
        obj2->ToggleItem(id, newState != 0, -1);
    }

    // Stored after the loop, also when the count was <= 0.
    Active = newState;
}

// FUN_062eb9d0.
bool CmDropperWatcher::Bind(SystemManager* newOwner)
{
    if (newOwner == nullptr)
        return false;
    if (!IsWatcherLive(newOwner->Watcher))
        return false;

    Owner = newOwner;

    // A player's droppers are left alone and the bind still succeeds. is_player is
    // called untested.
    if (newOwner->SelfTarget.Iface->IsPlayer())
        return true;

    Active = 0;
    Timer = 0.0f;
    Count = 0;

    // Retail (062eba2d) passes 0x40 as the capacity although Ids holds 8 ushorts (this block
    // is at SystemManager+0x1344, FormationLeaderState starts at +0x1364) and counts up to
    // 0x40, so with exactly eight countermeasure droppers the terminator runs into the
    // formation-leader block, and from nine on the ids do too. The port passes 8 and counts
    // at most 8: a ship with more droppers cycles the first eight.
    int const MAX_IDS = (int)(sizeof(IDs) / sizeof(IDs[0]));
    IObjRW* const obj = Owner->OwnerObject();
    int const result = obj->FindEquipment(IDs, (unsigned)MAX_IDS, EQUIP_TYPE_CM_DROPPER);

    // Count the ids up to the first zero, at most 8.
    if (result == 0)
    {
        int index = 0;
        unsigned short const* cursor = IDs;
        do
        {
            if (*cursor == 0)
                break;
            ++Count;
            ++index;
            ++cursor;
        } while (index < MAX_IDS);
    }

    SetActive(1);
    return true;
}

// FUN_062eba70. Cycles the droppers on for countermeasureActiveTime, then off until
// countermeasureUnactiveTime.
void CmDropperWatcher::Update(float dt)
{
    // is_player is called untested.
    if (Owner->SelfTarget.Iface->IsPlayer())
        return;

    SystemManager* const sys = Owner;
    pub::AI::Personality::CountermeasureUseStruct const& cmParams = sys->PersonalityData.CMParams;

    // The unrounded sum is compared; unordered keeps the timer.
    double const sum = (double)dt + (double)Timer;
    Timer = (float)sum;
    if (sum >= (double)cmParams.CountermeasureUnactiveTime)
        Timer = 0.0f;

    if (Timer < cmParams.CountermeasureActiveTime)
    {
        SetActive(1);
        return;
    }

    if (!(Timer < cmParams.CountermeasureUnactiveTime))
        return;

    // No null test on the watched object.
    IObjRW* const obj = sys->OwnerObject();
    if (!obj->IsPlayer())
        SetActive(0);
}
