// AI weapon fire control: the gun, missile and mine-dropper passes that decide when an NPC
// ship fires, and the countermeasure dropper.
//
// The passes are members of SystemManagerGunGroupManager, driven by SustainedThresholdTimer; the
// countermeasure-dropper block at SystemManager+0x1344 is CmDropperWatcher. The classes are
// declared in common_systemmanager.h.
//
// Retail: Common.dll (062e6a20, 062e8400, 062ea050..062ebb10).

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "AI/common_systemmanager_internal.h" // CmnSysMgr::IsWatcherLive / WatchedObject
#include "X86Math/X86Math.h"
#include "Common/Csys.h"          // Acquire3DMathEngine, Matrix
#include "Common/PhySys.h"        // PhySys::FindRayCollisions, RayHit
#include "Common/CmnMisc.h"          // RandomVector, SUBOBJ_ID_NONE
#include "Common/Equip.h"        // CELauncher::cast/GetBarrelPosWS, CEquipManager::FindByID
#include "Common/Object.h"       // CShip, CEqObj::get_behavior_interface
#include "Common/SystemManager.h" // SystemManager, SystemManagerGunGroupManager
#include "Common/IObjDB.h"        // IObjDB::GetZoneDB
#include "Common/Universe.h"      // Universe::ISystem
#include "AI/common_aitargetlist.h"  // SystemManagerTimerTable::BuildAITargetList (HasTargetInForwardArc)
#include "Math/X87Trig.h"             // X87Tan (062eabf0 FPTAN)

#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;
using CmnSysMgr::IsWatcherLive;

// FUN_062e6a20, thiscall, RET 8. Both compares need strictly-greater (unordered fails).
bool SustainedThresholdTimer::Update(float deltaTime, float level)
{
    if (level > 0.0f && level > m_TriggerThreshold)
    {
        m_Active = 1;
    }
    else if (!m_Active)
    {
        return false;
    }

    // The sum is stored as float but compared unrounded.
    double const sum = (double)deltaTime + m_Accumulator;
    m_Accumulator = (float)sum;
    if (sum > m_Duration)
    {
        m_Accumulator = 0.0f;
        m_Active = 0;
        return false;
    }
    return true;
}

// `[[this+4]+8] ? -8 : 0`, the pattern every method below repeats (e.g. 062ea0f4-062ea0fe).
IObjRW* SystemManagerGunGroupManager::OwnShip() const
{
    return WatchedObject(m_Owner->m_Watcher);
}

// `[this+8] ? -8 : 0` (e.g. 062eae19-062eae22).
IObjRW* SystemManagerGunGroupManager::CurrentTarget() const
{
    return WatchedObject(TargetWatcher());
}

// FUN_062ea050, thiscall on &SystemManager::m_GunGroups.
bool SystemManagerGunGroupManager::FireAutoTurrets()
{
    if (m_Enabled == 0)
        return false;
    SystemManager* const sys = m_Owner;
    if (sys->m_Targeting.m_AttackState != CTargetManager::ATTACK_STATE_ENGAGED)
        return false;

    // No spread for the player's ship.
    float spreadAngle = m_GunFireAccuracyConeAngle;
    if (sys->m_SelfTarget.m_Iface->IsPlayer())
        spreadAngle = 0.0f;

    // ForceAll is Sys+0xbc, the fire-guns damage reaction timer's Active byte.
    unsigned char const forceAll = sys->m_Timers.m_Timers[6].m_Active;
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        // Phase less than 0 or unordered falls to the ForceAll test.
        bool eligible = slot.phase >= 0.0f && slot.fireTick != 0;
        if (!eligible && forceAll == 0)
            continue;
        if (slot.autoTurret == 0)
            continue;

        // The gun's own target id; nonzero status or (id & 0x3fffffff) == 0 skips.
        EquipmentVal val{};
        int const status = OwnShip()->GetEquipmentVal(val, slot.hardpointID, EQUIP_VAL_TARGET_ID, 0.0f);
        if (status != 0)
            continue;
        unsigned targetID;
        std::memcpy(&targetID, &val, sizeof(targetID));
        if ((targetID & 0x3fffffff) == 0)
            continue;

        IObjRW* const target = sys->m_ObjectDB->FindByID(&targetID);
        if (target == nullptr)
            continue;

        if (CanFireLauncherAtTarget(slot.hardpointID, target, m_GunRange) != 1)
            continue;

        // 0x3d567750 == pi/60.
        bool pointing = false;
        OwnShip()->IsPointingAt(pointing, slot.hardpointID, 0.05235988f);
        if (!pointing)
            continue;

        Vector firePos;
        ComputeLeadFirePosition(&firePos, target, SUBOBJ_ID_NONE, 1, spreadAngle, slot.hardpointID);

        OwnShip()->FireWeapons(&slot.hardpointID, 1, &firePos, -1);

        // A classified munition restarts its phase at -fireInterval.
        if (slot.munitionKind != GunGroupSlot::KIND_PLAIN)
            slot.phase = -slot.fireInterval;
    }
    return true;
}

// FUN_062ea770, RET 0xc.
int SystemManagerGunGroupManager::CanFireLauncherAtTarget(unsigned short hardpointID, IObjRW* target,
                                                          float rangeThreshold)
{
    if (target == nullptr)
        return 2;
    if (!IsWatcherLive(m_Owner->m_Watcher))
        return 2;

    // Retail clears only some EquipStatus bits before the call; every bit read below
    // is one of them.
    EquipStatus status{};
    int const callResult = OwnShip()->GetEquipmentStatus(status, hardpointID);
    unsigned char const flags = status.flags;
    unsigned char const equipFlags = (unsigned char)status.equipFlags;

    int result = 2;
    if (callResult == 0 && (flags & EQUIP_STATUS_FLAG_ACTIVE) != 0 && (flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) == 0 && (equipFlags & (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET)) != 0)
    {
        Vector targetPos;
        GetIfacePositionOrZero(&targetPos, target);

        // Retail does not test the CEqObj before using its m_EquipManager (+0xe4): the
        // own ship is always one here.
        CObject* obj = (CObject*)OwnShip()->Cobject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            obj = nullptr;
        CEqObj* const eqObj = static_cast<CEqObj*>(obj);
        CELauncher* const launcher = CELauncher::Cast(eqObj->m_EquipManager.FindByID(hardpointID));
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
    (void)OwnShip()->Cobject();

    // A hit on the target itself is not a blocker.
    CObject const* targetObj = target->Cobject();
    if (targetObj == nullptr || ((unsigned)targetObj->m_ObjectClass & 1) != 1)
        targetObj = nullptr;

    FLauncherFireCacheSlot* const slots = m_LineOfFireCache;
    int freeIndex = -1;
    int matchIndex = -1;
    for (int i = 0; i < 16; ++i)
    {
        if (!slots[i].inUse)
        {
            if (freeIndex == -1)
                freeIndex = i;
            continue;
        }
        if (slots[i].targetID == targetID && slots[i].hardpointID == hardpointID)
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
        newSlot.needsRefresh = 1;
        newSlot.age = 0.0f;
        newSlot.refreshTimer = 0.0f;
        newSlot.blocked = 0;
        newSlot.inUse = 1;
        newSlot.targetID = targetID;
        newSlot.hardpointID = hardpointID;
        return false;
    }

    // A fresh match answers its cached byte; a stale one is cleared and recomputed.
    FLauncherFireCacheSlot& slot = slots[matchIndex];
    if (slot.needsRefresh == 0)
        return slot.blocked != 0;

    slot.needsRefresh = 0;
    slot.blocked = 0;
    slot.age = 0.0f;

    // No null test before the m_EquipManager access: the own ship is a CEqObj.
    CObject* own = (CObject*)OwnShip()->Cobject();
    if (own == nullptr || !IsObjectClass(own, CObject::CLASS_EQ_OBJ))
        own = nullptr;
    CELauncher* const launcher = CELauncher::Cast(static_cast<CEqObj*>(own)->m_EquipManager.FindByID(hardpointID));
    if (launcher == nullptr)
        return slot.blocked != 0;

    if (launcher->IsDestroyed())
        return slot.blocked != 0;
    if (launcher->IsDisabled())
        return slot.blocked != 0;

    Vector const barrelPos = launcher->GetBarrelPosWS(0);
    Vector const barrelDir = launcher->GetBarrelDirWS(0);

    Universe::ISystem const* const system = sys->m_ObjectDB->GetZoneDB();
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
        CObject* const hitObj = hits[i].object;
        if (hitObj == nullptr)
            continue;
        unsigned const hitClass = (unsigned)hitObj->m_ObjectClass;
        if ((hitClass & CObject::CLASS_EQ_OBJ) != CObject::CLASS_EQ_OBJ)
            continue;
        if (hitClass != CObject::CLASS_SOLAR && hitClass != CObject::CLASS_SHIP)
            continue;
        if (hitObj == targetObj)
            continue;

        // The first such hit decides: blocked when the target is farther from the barrel
        // than the hit (unordered: not blocked). Sums in double; only the target's dz is
        // rounded to float.
        double const hx = (double)hits[i].point.x - barrelPos.x;
        double const hy = (double)hits[i].point.y - barrelPos.y;
        double const hz = (double)hits[i].point.z - barrelPos.z;
        double const tx = (double)targetPos.x - barrelPos.x;
        double const ty = (double)targetPos.y - barrelPos.y;
        float const tz = (float)((double)targetPos.z - barrelPos.z);
        double const hitSq = (hz * hz + hy * hy) + hx * hx;
        double const targetSq = ((double)tz * tz + ty * ty) + tx * tx;
        if (targetSq > hitSq)
            slot.blocked = 1;
        return slot.blocked != 0;
    }

    return slot.blocked != 0;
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
            (void)OwnShip()->GetTgtLeadFirePos(subtargetID, leadPos);
        }
        else
        {
            // CShip::get_tgt_lead_fire_pos on the own ship; a null object, another class
            // or a false answer falls back to the target's position.
            CObject const* const obj = OwnShip()->Cobject();
            bool got = false;
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SHIP))
                got = static_cast<CShip const*>(obj)->GetTgtLeadFirePos(leadPos);
            if (!got)
                leadPos = target->GetPosition();
        }
    }

    // AITarget::RefreshPos, inlined by retail.
    sys->m_SelfTarget.RefreshPos();

    Vector dirVec;
    Vec3Assign(&dirVec, leadPos.x - sys->m_SelfTarget.m_CachedPos.x, leadPos.y - sys->m_SelfTarget.m_CachedPos.y,
               leadPos.z - sys->m_SelfTarget.m_CachedPos.z);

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
        exponent = sys->m_PersonalityData.m_GunParams.gunFireAccuracyPower;
    }
    else
    {
        exponent = sys->m_PersonalityData.m_GunParams.gunFireAccuracyPowerNpc;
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

    if ((sys->m_Targeting.m_SelectionPriority & 1) == 0)
        return 8;

    if (!IsWatcherLive(sys->m_Watcher))
        return 0;
    if (!IsWatcherLive(TargetWatcher()))
        return 0;

    // Retail queries the own ship's get_target into a local nobody reads.
    int count = 0;
    unsigned char override = 0;
    float spreadAngle = m_GunFireAccuracyConeAngle;
    IObjRW* unusedTarget = nullptr;
    (void)OwnShip()->GetTarget(unusedTarget);

    if ((m_TargetType & 0x30000000) != 0)
    {
        override = 1;
        spreadAngle = 0.0f;
    }

    // ForceAll is Sys+0xbc, the fire-guns damage reaction timer's Active byte.
    unsigned char const forceAll = sys->m_Timers.m_Timers[6].m_Active;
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
        m_AimRefreshTimer = sys->m_PersonalityData.m_GunParams.gunTargetPointSwitchTime;
    }

    // 64 ids, the size of retail's frame; Guns holds at most 0x40 slots
    // (ResolveHardpoints).
    unsigned short fireIDs[64];
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        // Phase less than 0 or unordered is not ready.
        bool const ready = slot.phase >= 0.0f && slot.fireTick != 0;
        if (!ready && override == 0 && forceAll == 0)
            continue;

        if (slot.munitionKind != GunGroupSlot::KIND_PLAIN || slot.autoTurret != 0)
            continue;

        result = CanFireLauncherAtTarget(slot.hardpointID, CurrentTarget(), m_GunRange);
        if (result != 1 && forceAll == 0)
            continue;

        OwnShip()->SetGunTarget(&slot.hardpointID, CurrentTarget(), SUBOBJ_ID_NONE, -1);

        // 0x3d567750 == pi/60. No bound check on FireIds in retail.
        bool pointing = false;
        OwnShip()->IsPointingAt(pointing, slot.hardpointID, 0.05235988f);
        if (pointing || forceAll != 0)
        {
            fireIDs[count] = slot.hardpointID;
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
    CObject const* const obj = OwnShip()->Cobject();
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

    OwnShip()->FireWeapons(fireIDs, (unsigned)count, &firePos, -1);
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
    if (!IsWatcherLive(sys->m_Watcher))
        return 0;

    unsigned const shipFlags = (unsigned)sys->m_Targeting.m_SelectionPriority;
    if ((m_TargetType & 0x30000000) != 0)
        return 2;

    // Sys+0xdc, the fire-missiles damage reaction timer's Active byte.
    unsigned char const forceFire = sys->m_Timers.m_Timers[8].m_Active != 0 ? 1 : 0;

    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
    {
        GunGroupSlot& slot = m_Guns[index];

        // Phase less than 0 or unordered skips.
        if (!(slot.phase >= 0.0f))
            continue;
        if (slot.fireTick == 0)
            continue;

        // bWide picks the aim angle below.
        int const kind = slot.munitionKind;
        unsigned char wide = 0;
        if (kind == GunGroupSlot::KIND_SEEKER)
        {
            // seekerMunition set: ShipFlags bit 1; clear: bit 2, wide.
            if (slot.seekerMunition != 0)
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
            if (!(m_CruiseHeldTime > sys->m_PersonalityData.m_MissileParams.antiCruiseMissilePreFireDelay))
                continue;

            // AITarget::RefreshPos, inlined by retail.
            sys->m_SelfTarget.RefreshPos();

            // The 0x5f3759df fast length of the unrounded squared distance.
            Vector const& targetPos = CurrentTarget()->GetPosition();
            double const dx = (double)targetPos.x - sys->m_SelfTarget.m_CachedPos.x;
            double const dy = (double)targetPos.y - sys->m_SelfTarget.m_CachedPos.y;
            double const dz = (double)targetPos.z - sys->m_SelfTarget.m_CachedPos.z;
            double const dist = InlineFastLength((dz * dz + dy * dy) + dx * dx);

            // Strictly inside (min, max); unordered fails.
            if (!(dist > sys->m_PersonalityData.m_MissileParams.antiCruiseMissileMinDistance))
                continue;
            if (!(dist < sys->m_PersonalityData.m_MissileParams.antiCruiseMissileMaxDistance))
                continue;
        }
        else
        {
            continue;
        }

        result = CanFireLauncherAtTarget(slot.hardpointID, CurrentTarget(), m_MissileLaunchRange);
        if (result != 1)
            continue;

        OwnShip()->SetGunTarget(&slot.hardpointID, CurrentTarget(), SUBOBJ_ID_NONE, -1);

        bool pointing = false;
        float const angle = wide != 0 ? m_WideConeAngle : m_MissileLaunchConeAngle;
        OwnShip()->IsPointingAt(pointing, slot.hardpointID, angle);
        if (!pointing && forceFire == 0)
            continue;

        // A classified munition restarts its phase at -fireInterval.
        OwnShip()->FireWeapons(&slot.hardpointID, 1, nullptr, -1);
        if (slot.munitionKind != GunGroupSlot::KIND_PLAIN)
            slot.phase = -slot.fireInterval;
    }

    return result;
}

namespace
{
    // DAT_063fca5c: a .data byte (uninitialised, so 0 at load) whose only reference in
    // the module is the read at .text:062eb4df. Kept as the global it is.
    unsigned char g_NearFieldAimResetSuppressed = 0;
}

// FUN_062e8400.
bool SystemManagerTimerTable::HasTargetInForwardArc(float maxAngle, float maxRange)
{
    // The loop re-reads End on every pass.
    AITargetVector* const list = BuildAITargetList();
    for (AITarget* elem = list->m_Begin; elem != list->m_End; ++elem)
    {
        // Lazily cached type (flag raised after the call).
        if (elem->m_FlagsValid == 0)
        {
            elem->m_Iface->GetType(elem->m_CachedFlags);
            elem->m_FlagsValid = 1;
        }
        if ((elem->m_CachedFlags & OBJ_SHIP_MASK) == 0)
            continue;

        elem->RefreshPos();
        AITarget* const own = &m_Owner->m_SelfTarget;
        own->RefreshPos();

        Vector d;
        d.x = own->m_CachedPos.x - elem->m_CachedPos.x;
        d.y = own->m_CachedPos.y - elem->m_CachedPos.y;
        d.z = own->m_CachedPos.z - elem->m_CachedPos.z;

        // The rounded dot is kept for the cosine below; the unrounded one must be
        // strictly positive.
        Matrix const& ownRotA = own->m_Iface->GetTransform().rotation;
        Vector const ownFwdA{ -ownRotA.e[0][2], -ownRotA.e[1][2], -ownRotA.e[2][2] };
        double const dot = ((double)ownFwdA.z * d.z + (double)ownFwdA.y * d.y) + (double)ownFwdA.x * d.x;
        float const dotF = (float)dot;
        if (!(dot > 0.0))
            continue;

        double const distSq = ((double)d.z * d.z + (double)d.y * d.y) + (double)d.x * d.x;
        if (!((double)maxRange * maxRange > distSq))
            continue;

        // 100.0f is DAT_0639fb58.
        Vector const velocity = elem->m_Iface->GetVelocity();
        double const speedSq = ((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                               (double)velocity.x * velocity.x;
        if (!(speedSq > 100.0))
            continue;

        // Headings nearly parallel: dot strictly above 0.95f (DAT_06399e78).
        Matrix const& ownRotB = own->m_Iface->GetTransform().rotation;
        Vector const ownFwdB{ -ownRotB.e[0][2], -ownRotB.e[1][2], -ownRotB.e[2][2] };
        Matrix const& tgtRot = elem->m_Iface->GetTransform().rotation;
        Vector const tgtFwd{ -tgtRot.e[0][2], -tgtRot.e[1][2], -tgtRot.e[2][2] };
        double const heading = ((double)ownFwdB.z * tgtFwd.z + (double)ownFwdB.y * tgtFwd.y) +
                               (double)tgtFwd.x * ownFwdB.x;
        if (!(heading > (double)0.95f))
            continue;

        // FUN_062e6a80: only a hostile attitude (<= -0.6f, DAT_063a0790) goes on.
        float attitude;
        float reverseAttitude;
        elem->GetCachedRange(&attitude, &reverseAttitude);
        if (!(attitude <= -0.6f))
            continue;

        // cos = DotF / |D| capped at 1.0f and rounded; inside MaxAngle returns true.
        double const ratio = (double)dotF / std::sqrt(distSq);
        float const cosine = (1.0 < ratio) ? 1.0f : (float)ratio;
        if (std::acos((double)cosine) <= (double)maxAngle)
            return true;
    }
    return false;
}

// FUN_062eb390, RET 4 (the stack argument is never read).
unsigned SystemManagerGunGroupManager::UpdateMineDropState()
{
    unsigned result = 0;

    if (!IsWatcherLive(TargetWatcher()))
        return 0;
    SystemManager* const sys = m_Owner;
    if (!IsWatcherLive(sys->m_Watcher))
        return 0;

    if ((m_TargetType & 0x30000000) != 0)
        return 2;

    // bAggressive is Sys+0xcc, the drop-mines damage reaction timer's Active byte. The
    // own speed must exceed 20.0f (DAT_0639b21c).
    bool const aggressive = sys->m_Timers.m_Timers[7].m_Active != 0;
    Vector const velocity = sys->m_SelfTarget.m_Iface->GetVelocity();
    double const speed = std::sqrt(((double)velocity.z * velocity.z + (double)velocity.y * velocity.y) +
                                   (double)velocity.x * velocity.x);
    if (!(speed > 20.0))
        return result;

    // Unless aggressive, a hostile must be in the forward arc (mine_launch_range).
    if (!aggressive &&
        !sys->m_Timers.HasTargetInForwardArc(m_MineLaunchConeAngle, sys->m_PersonalityData.m_MineParams.mineLaunchRange))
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
            if (!(slot.phase >= 0.0f))
                continue;
            if (slot.fireTick == 0)
                continue;
        }

        OwnShip()->GetEquipmentStatus(status, slot.hardpointID);
        if ((status.equipFlags & (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET)) != (LAUNCHER_STATUS_REFIRE_ELAPSED | LAUNCHER_STATUS_POWER_NEEDS_MET))
            continue;

        // The result becomes 1 before the DAT_063fca5c test.
        result = 1;
        if (g_NearFieldAimResetSuppressed != 0)
            continue;

        OwnShip()->FireWeapons(&slot.hardpointID, 1, nullptr, -1);
        if (slot.munitionKind != GunGroupSlot::KIND_PLAIN)
            slot.phase = -slot.fireInterval;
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
        OwnShip()->FireWeapons(&m_MineDroppers[index].hardpointID, 1, nullptr, -1);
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
        if (slot.munitionKind == GunGroupSlot::KIND_PLAIN &&
            OwnShip()->GetEquipmentVal(value, slot.hardpointID, EQUIP_VAL_RANGE, 0.0f) == 0)
        {
            // Only a strictly greater value replaces Max.
            ++matchCount;
            sum = (float)((double)value.value + sum);
            if (value.value > maximum)
                maximum = value.value;
        }

        ++index;
    } while (index < (unsigned)m_GunCount);

    if (matchCount <= 0)
        return false;

    *outAverage = (float)((double)sum / (double)matchCount);
    *outMax = maximum;
    return true;
}

// FUN_062eb6c0. The call at 062eb740 is IBehaviorManager::get_sys (Ghidra names the ICF
// fold CPlayerTradeOffer::GetTargetPlayerID). Structural twin:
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
    if (!sys->m_SelfTarget.m_Iface->IsPlayer() && sys->m_PersonalityData.m_FormationParams.leaderMakesMeTougher != 0)
    {
        IObjRW* const leader = sys->m_FormationLeaders.GetFormationLeader();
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
                    sys->m_LeaderParamsBorrowed = 1;
                }
            }
        }
    }

    pub::AI::Personality::GunUseStruct const& gun = src->m_PersonalityData.m_GunParams;
    pub::AI::Personality::MineUseStruct const& mine = src->m_PersonalityData.m_MineParams;
    pub::AI::Personality::MissileUseStruct const& missile = src->m_PersonalityData.m_MissileParams;

    // Copies in retail order.
    m_GunFireIntervalTime = gun.gunFireIntervalTime;                              // +0x1704
    m_GunFireIntervalVariance = gun.gunFireIntervalVariancePercent;               // +0x1708
    m_AutoTurretIntervalTime = gun.autoTurretIntervalTime;                        // +0x1730
    m_GunFireBurstIntervalTime = gun.gunFireBurstIntervalTime;                    // +0x170c
    m_GunFireBurstIntervalVariance = gun.gunFireBurstIntervalVariancePercent;     // +0x1710
    m_AutoTurretBurstIntervalTime = gun.autoTurretBurstIntervalTime;              // +0x1734
    m_AutoTurretBurstIntervalVariance = gun.autoTurretBurstIntervalVariancePercent; // +0x173c
    m_GunFireNoBurstIntervalTime = gun.gunFireNoBurstIntervalTime;                // +0x1714
    m_AutoTurretNoBurstIntervalTime = gun.autoTurretNoBurstIntervalTime;          // +0x1738
    m_GunFireAccuracyConeAngle = gun.gunFireAccuracyConeAngle;                    // +0x1718

    // ((R - NegR) * Frac + NegR + 1.0) * gun_range_threshold in double, with
    // R = gun_range_threshold_variance_percent, NegR = float(-R), Frac = rand() * 2^-15
    // (DAT_063997d0); 1.0 is the double DAT_06399410.
    float const spreadRange = gun.gunRangeThresholdVariancePercent;
    float const negRange = -spreadRange;
    double const frac = (double)std::rand() * (double)3.0517578125e-05f;
    float const spreadValue =
        (float)((((double)spreadRange - (double)negRange) * frac + (double)negRange + 1.0) * (double)gun.gunRangeThreshold);

    // m_GunRange = longest gun range * SpreadValue, only when FUN_062eb5a0 succeeds.
    float statAvg = 0.0f, statMax = 0.0f;
    if (ComputeGunRangeStats(&statAvg, &statMax))
        m_GunRange = (float)((double)statMax * (double)spreadValue);

    m_MissileLaunchRange = missile.missileLaunchRange;                                    // +0x174c
    m_MissileLaunchAllowOutOfRange = (float)missile.missileLaunchAllowOutOfRange;        // +0x1750 byte, FILD

    // fire_style MULTIPLE (0) -> 1, SINGLE (1) -> 0, anything else keeps it.
    int const fireStyle = gun.fireStyle;
    if (fireStyle == pub::AI::Personality::GunUseStruct::FIRE_STYLE_MULTIPLE)
        m_FireAllGuns = 1;
    else if (fireStyle == pub::AI::Personality::GunUseStruct::FIRE_STYLE_SINGLE)
        m_FireAllGuns = 0;

    m_MissileLaunchIntervalTime = missile.missileLaunchIntervalTime;                 // +0x1754
    m_MissileLaunchIntervalVariance = missile.missileLaunchIntervalVariancePercent;  // +0x1758
    m_MissileLaunchConeAngle = missile.missileLaunchConeAngle;                       // +0x175c
    m_MineLaunchInterval = mine.mineLaunchInterval;                                  // +0x1740
    m_MineLaunchConeAngle = mine.mineLaunchConeAngle;                                // +0x1744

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
        unsigned short const& slotID = m_Guns[index].hardpointID;

        EquipmentVal val{};
        int const callResult = OwnShip()->GetEquipmentVal(val, slotID, EQUIP_VAL_MUNITION_KIND, 0.0f);

        // Signed range test on the returned dword.
        int classify;
        std::memcpy(&classify, &val, sizeof(classify));
        if (callResult == 0 && classify >= 0 && classify <= MUNITION_KIND_TORPEDO)
        {
            // Retail clears only some EquipStatus bits; zero-init is the defined
            // superset. The call's result is not tested.
            EquipStatus status{};
            (void)OwnShip()->GetEquipmentStatus(status, slotID);

            if ((status.flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) == 0)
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
    if (m_Active == newState)
        return;

    // One whole EquipStatus reused for every id: GetStatus ORs into EquipFlags (+4), so a
    // smaller local overflows. Retail clears only some bits once (FUN_062e8270's body);
    // zero-init is the defined superset, and only Flags bit 0 is read.
    EquipStatus status{};

    // Count is re-read after every iteration.
    unsigned short* id = m_IDs;
    for (int index = 0; index < m_Count; ++index, ++id)
    {
        // No null test on the watched object in retail.
        IObjRW* const obj = WatchedObject(m_Owner->m_Watcher);
        if (obj->GetEquipmentStatus(status, *id) != 0)
            continue;

        if ((status.flags & EQUIP_STATUS_FLAG_ACTIVE) == newState)
            continue;

        // Retail re-reads Owner and the watcher.
        IObjRW* const obj2 = WatchedObject(m_Owner->m_Watcher);
        obj2->ToggleItem(id, newState != 0, -1);
    }

    // Stored after the loop, also when the count was <= 0.
    m_Active = newState;
}

// FUN_062eb9d0.
bool CmDropperWatcher::Bind(SystemManager* newOwner)
{
    if (newOwner == nullptr)
        return false;
    if (!IsWatcherLive(newOwner->m_Watcher))
        return false;

    m_Owner = newOwner;

    // A player's droppers are left alone and the bind still succeeds. is_player is
    // called untested.
    if (newOwner->m_SelfTarget.m_Iface->IsPlayer())
        return true;

    m_Active = 0;
    m_Timer = 0.0f;
    m_Count = 0;

    // Retail (062eba2d) passes 0x40 as the capacity although Ids holds 8 ushorts (this block
    // is at SystemManager+0x1344, FormationLeaderState starts at +0x1364) and counts up to
    // 0x40, so with exactly eight countermeasure droppers the terminator runs into the
    // formation-leader block, and from nine on the ids do too. The port passes 8 and counts
    // at most 8: a ship with more droppers cycles the first eight.
    int const MAX_IDS = (int)(sizeof(m_IDs) / sizeof(m_IDs[0]));
    IObjRW* const obj = WatchedObject(m_Owner->m_Watcher);
    int const result = obj->FindEquipment(m_IDs, (unsigned)MAX_IDS, EQUIP_TYPE_CM_DROPPER);

    // Count the ids up to the first zero, at most 8.
    if (result == 0)
    {
        int index = 0;
        unsigned short const* cursor = m_IDs;
        do
        {
            if (*cursor == 0)
                break;
            ++m_Count;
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
    if (m_Owner->m_SelfTarget.m_Iface->IsPlayer())
        return;

    SystemManager* const sys = m_Owner;
    pub::AI::Personality::CountermeasureUseStruct const& cmParams = sys->m_PersonalityData.m_CMParams;

    // The unrounded sum is compared; unordered keeps the timer.
    double const sum = (double)dt + (double)m_Timer;
    m_Timer = (float)sum;
    if (sum >= (double)cmParams.countermeasureUnactiveTime)
        m_Timer = 0.0f;

    if (m_Timer < cmParams.countermeasureActiveTime)
    {
        SetActive(1);
        return;
    }

    if (!(m_Timer < cmParams.countermeasureUnactiveTime))
        return;

    // No null test on the watched object.
    IObjRW* const obj = WatchedObject(sys->m_Watcher);
    if (!obj->IsPlayer())
        SetActive(0);
}
