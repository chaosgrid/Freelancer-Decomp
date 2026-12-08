// SystemManagerGunGroupManager: the AI's gun groups on a ship (SystemManager+0x12C), covering
// construction, slot timing, hardpoint resolution, the auto-turret target scan and the
// per-tick timers.
//
// The fire passes are in AIFireControl.cpp; the class is declared in
// SystemManager.h.
//
// Retail: Common.dll.

#include "Common/SystemManager.h"
#include "Common/AISteer.h"   // AITarget, AITarget::GetCachedRange
#include "Common/CmnMisc.h"      // SUBOBJ_ID_NONE
#include "Common/IObjInspectImpl.h"     // IObjInspect, IObjRW, ObjRwFromWatchable
#include "AITargetList.h" // SystemManagerTimerTable::BuildAITargetList, GetAITargetList (ScanAutoTurretTargets)
#include "Common/Object.h"
#include "Common/ELauncher.h" // CELauncher::cast / GetBarrelPosWS (ScanAutoTurretTargets)

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>


// ============================================================================
// SystemManagerGunGroupManager -- FUN_062e9330.
// ============================================================================
// Helpers local to this file.
namespace
{
    // The ctor's per-slot loop (retail's puVar1 walks each record's +0x03 byte).
    void InitGunGroupArray(GunGroupSlot* slots)
    {
        for (int i = 0; i < 0x40; ++i)
        {
            GunGroupSlot& slot = slots[i];
            slot.AutoTurret = 0;
            slot.SeekerMunition = 0;
            slot.FireTick = 0;
            slot.BurstTime = 3.0f;
            slot.NoBurstTime = 1.5f;
            slot.FireInterval = 0.5f;
            slot.Phase = 0.0f;                                  // retail stores int 0
            slot.Field_0x1C = 0;
        }
    }
} // namespace

void SystemManagerGunGroupManager::Construct()
{
    // Every member starts at zero: m_TargetWatcher through its constructor, the members the
    // steps below do not write here.
    m_LastGunFireResult = 0;
    m_AimOffset.x = 0.0f;
    m_AimOffset.y = 0.0f;
    m_AimOffset.z = 0.0f;
    m_ScanTimer = 0.0f;
    for (int i = 0; i < 0x40; ++i)
    {
        m_Guns[i].HardpointID = 0;
        m_Guns[i].MunitionKind = 0;
        m_MineDroppers[i].HardpointID = 0;
        m_MineDroppers[i].MunitionKind = 0;
    }
    m_MineDropperCount = 0;
    m_CmDroppers = CmDropperWatcher();

    m_ScanPeriod = 1.0f;

    InitGunGroupArray(m_Guns);
    InitGunGroupArray(m_MineDroppers);

    // m_LineOfFireCache[16]: {inUse=0, TargetId=0, HardpointId=0, Age=0, RefreshTimer=0,
    // needsRefresh=1, blocked=0}.
    for (int i = 0; i < 0x10; ++i)
    {
        FLauncherFireCacheSlot& slot = m_LineOfFireCache[i];
        slot.InUse = 0;
        slot.TargetID = 0;
        slot.HardpointID = 0;
        slot.NeedsRefresh = 1;
        slot.Age = 0.0f;
        slot.RefreshTimer = 0.0f;
        slot.Blocked = 0;
    }

    m_Owner = nullptr;
    m_Enabled = 1;

    m_GunFireIntervalTime = 0.5f;
    m_AutoTurretIntervalTime = 0.5f;
    m_MissileLaunchIntervalVariance = 0.5f;
    m_GunFireNoBurstIntervalTime = 2.0f;
    m_AutoTurretNoBurstIntervalTime = 2.0f;

    m_TargetType = 0;
    m_CruiseHeldTime = 0.0f;
    m_GunCount = 0;
    m_FireAllGuns = 0;

    Field_0x108C = 0.09817477f;                         // 0x3dc90fdb == PI/32
    m_GunFireBurstIntervalVariance = 0.3f;
    m_AutoTurretBurstIntervalVariance = 0.3f;
    Field_0x107C = 0.0f;
    m_MissileLaunchAllowOutOfRange = 0.0f;
    m_WideConeAngle = 0.09817477f;

    m_AimRefreshTimer = 0.0f;
    Field_0x834 = -1;

    m_GunFireIntervalVariance = 0.2f;
    m_GunFireBurstIntervalTime = 4.0f;
    m_AutoTurretBurstIntervalTime = 4.0f;
    m_MissileLaunchIntervalTime = 3.0f;
    m_MissileLaunchConeAngle = 3.14159274f;
    m_MineLaunchInterval = 5.0f;
    m_MineLaunchConeAngle = 0.3926991f;
    m_GunFireAccuracyConeAngle = 0.05f;
    m_GunRange = 1100.0f;
    m_MissileLaunchRange = 800.0f;
}

// Helpers local to this file.
namespace
{
    // rand() * float 2^-15 (.rdata:063997d0), kept unrounded by every user below.
    double RandUnit()
    {
        return (double)rand() * (double)3.0517578125e-05f;
    }

    // The jitter term FUN_062e9500 repeats five times: Neg = -Half is stored as a float, the
    // rest stays unrounded until the final store.
    float JitterAround(float half, float scale)
    {
        float const neg = -half;
        double const unit = RandUnit();
        return (float)((((double)half - neg) * unit + neg) * scale + scale);
    }
} // namespace

// FUN_062e9500; Slot is a Guns or m_MineDroppers record. Every term stays on the x87 stack until
// its store.
void SystemManagerGunGroupManager::RandomizeSlotTiming(GunGroupSlot* slot)
{
    int const caseValue = slot->MunitionKind;

    bool haveResult = true;
    float result = 0.0f;
    switch (caseValue)
    {
    case GunGroupSlot::KIND_PLAIN:
        if (slot->AutoTurret == 0)
        {
            slot->BurstTime = JitterAround(m_GunFireBurstIntervalVariance, m_GunFireBurstIntervalTime);
            slot->NoBurstTime = JitterAround(m_GunFireBurstIntervalVariance, m_GunFireNoBurstIntervalTime);
            result = JitterAround(m_GunFireIntervalVariance, m_GunFireIntervalTime);
        }
        else
        {
            // Doubles .rdata:0639df88 / 0639fe28.
            slot->BurstTime = JitterAround(m_AutoTurretBurstIntervalVariance, m_AutoTurretBurstIntervalTime);
            slot->NoBurstTime = JitterAround(m_AutoTurretBurstIntervalVariance, m_AutoTurretNoBurstIntervalTime);
            result = (float)((RandUnit() * 0.5 + 0.75) * m_AutoTurretIntervalTime);
        }
        break;
    case GunGroupSlot::KIND_SEEKER:
        result = JitterAround(m_MissileLaunchIntervalVariance, m_MissileLaunchIntervalTime);
        break;
    case GunGroupSlot::KIND_TORPEDO:
    case GunGroupSlot::KIND_MINE_DROPPER:
        // The doubles at .rdata:063a07f0 / 063a07e8 are (double)0.40000004f and (double)0.8f.
        slot->BurstTime = 0.0f;
        slot->NoBurstTime = 0.0f;
        result = (float)((RandUnit() * (double)0.40000004f + (double)0.8f) * m_MissileLaunchIntervalTime);
        break;
    case GunGroupSlot::KIND_CRUISE_DISRUPTOR:
        // Owner+0x176c: anti_cruise_missile_interval_time.
        slot->FireInterval = m_Owner->PersonalityData.MissileParams.AntiCruiseMissileIntervalTime;
        haveResult = false;
        break;
    default:
        haveResult = false;
        break;
    }

    if (haveResult)
        slot->FireInterval = result;

    // Phase = S * Unit - S, in [-S, 0).
    float const neg = -slot->FireInterval;
    double const unit = RandUnit();
    slot->Phase = (float)(-(double)neg * unit + neg);
}

// FUN_062e9770. One stack slot serves as every get_equipment_val's out-parameter; it is
// a reused scratch slot, not the iteration counter or a parameter.
int SystemManagerGunGroupManager::PopulateSlots(unsigned short const* sourceIDs, int maxCount,
                                                GunGroupSlot* slots, bool mineDroppers)
{
    if (sourceIDs == nullptr || slots == nullptr)
        return 0;

    int count = 0;
    if (maxCount > 0)
    {
        GunGroupSlot* slot = slots;
        do
        {
            unsigned short const id = sourceIDs[count];
            if (id == SUBOBJ_ID_NONE)
                break;
            slot->HardpointID = id;
            slot->AutoTurret = 0;
            slot->MunitionKind = GunGroupSlot::KIND_UNCLASSIFIED;
            ++count;
            ++slot;
        } while (count < maxCount);
    }

    if (count == 0)
        return 0;

    // One EquipStatus built once (retail only clears its flag bits) and reused by every
    // get_equipment_status call below; the callee only rewrites those bits.
    EquipStatus status{};

    // No own-ship null tests below, as in retail.
    unsigned short const* sourceCursor = sourceIDs;
    GunGroupSlot* slot = slots;
    for (int remaining = count; remaining != 0; --remaining)
    {
        if (mineDroppers)
        {
            slot->MunitionKind = GunGroupSlot::KIND_MINE_DROPPER;
        }
        else
        {
            EquipmentVal val{};
            int const result = m_Owner->OwnerObject()->GetEquipmentVal(val, slot->HardpointID, EQUIP_VAL_MUNITION_KIND, 0.0f);
            if (result == 0)
            {
                int classify;
                std::memcpy(&classify, &val, sizeof(classify));
                int newKind = -1;
                switch (classify)
                {
                case MUNITION_KIND_PLAIN: newKind = GunGroupSlot::KIND_PLAIN; break;
                case MUNITION_KIND_SEEKER: newKind = GunGroupSlot::KIND_SEEKER; break;
                case MUNITION_KIND_TORPEDO: newKind = GunGroupSlot::KIND_TORPEDO; break;
                case MUNITION_KIND_CRUISE_DISRUPTOR: newKind = GunGroupSlot::KIND_CRUISE_DISRUPTOR; break;
                default: break; // retail's own jump table has exactly 4 entries; anything else leaves the field untouched
                }
                if (newKind != -1)
                    slot->MunitionKind = newKind;
            }
        }

        {
            // Only the low byte is tested.
            EquipmentVal val{};
            int const result = m_Owner->OwnerObject()->GetEquipmentVal(val, slot->HardpointID, EQUIP_VAL_AUTO_TURRET, 0.0f);
            unsigned char lowByte;
            std::memcpy(&lowByte, &val, sizeof(lowByte));
            if (result == 0 && lowByte != 0)
                slot->AutoTurret = 1;
        }

        {
            // Its low byte is stored.
            EquipmentVal val{};
            int const result = m_Owner->OwnerObject()->GetEquipmentVal(val, slot->HardpointID, EQUIP_VAL_SEEKER, 0.0f);
            if (result == 0)
                std::memcpy(&slot->SeekerMunition, &val, sizeof(slot->SeekerMunition));
        }

        // A non-player ship whose Status bit 0 is clear toggles the item on.
        if (m_Owner->OwnerObject()->GetEquipmentStatus(status, slot->HardpointID) == 0 &&
            !m_Owner->OwnerObject()->IsPlayer() &&
            (status.Flags & EQUIP_STATUS_FLAG_ACTIVE) == 0)
        {
            m_Owner->OwnerObject()->ToggleItem(sourceCursor, true, -1);
        }

        ++sourceCursor;
        ++slot;
    }

    return count;
}

// FUN_062e9990. A failed find_equipment leaves that count at 0. False only without an own
// ship.
bool SystemManagerGunGroupManager::ResolveHardpoints()
{
    // Only this first resolution is null-tested, as in retail.
    if (m_Owner->OwnerObject() == nullptr)
        return false;

    m_GunCount = 0;
    {
        unsigned short gunIDs[0x40];
        int const result = m_Owner->OwnerObject()->FindEquipment(gunIDs, 0x40, EQUIP_TYPE_GUN);
        if (result == 0)
            m_GunCount = PopulateSlots(gunIDs, 0x40, m_Guns, false);
    }

    m_MineDropperCount = 0;
    {
        unsigned short mineDropperIDs[0x40];
        int const result = m_Owner->OwnerObject()->FindEquipment(mineDropperIDs, 0x40, EQUIP_TYPE_MINE_DROPPER);
        if (result == 0)
            m_MineDropperCount = PopulateSlots(mineDropperIDs, 0x40, m_MineDroppers, true);
    }

    return true;
}

// FUN_062e9a60, RET 4 (one stack argument). True even when
// find_equipment fails.
bool SystemManagerGunGroupManager::SetShieldActive(int mode)
{
    if (m_Owner->OwnerObject() == nullptr)
        return false;

    // The re-resolved owners are not null-tested, as in retail. Every retail caller passes 0
    // or 1 for Mode.
    unsigned short hardpointID = SUBOBJ_ID_NONE;
    int const result = m_Owner->OwnerObject()->FindEquipment(&hardpointID, 1, EQUIP_TYPE_SHIELD);
    if (result == 0)
    {
        m_Owner->OwnerObject()->ToggleItem(&hardpointID, mode != 0, -1);
    }

    return true;
}

// FUN_062e9ae0, RET 4. The own ship is called through untested; m_GunCount is compared unsigned
// and re-read after every call, as in retail.
bool SystemManagerGunGroupManager::Retarget(IObjRW* newTarget)
{
    if (newTarget == nullptr)
        return false;

    if (newTarget == CurrentTarget())
        return true;

    m_TargetWatcher.Set(newTarget);

    // Retail queries get_type on a live watch and discards the result.
    if (IsWatcherLive(m_TargetWatcher))
    {
        unsigned scratch = 0;
        (void)CurrentTarget()->GetType(scratch);
    }

    m_Owner->OwnerObject()->SetTarget(CurrentTarget(), SUBOBJ_ID_NONE, -1);

    // A player ship stops here.
    if (m_Owner->OwnerObject()->IsPlayer())
        return true;

    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
        m_Owner->OwnerObject()->SetGunTarget(&m_Guns[index].HardpointID, newTarget, SUBOBJ_ID_NONE, -1);
    return true;
}

// FUN_062e9c00. No null test on the ship, as in retail; m_GunCount is compared unsigned and
// re-read after every call.
void SystemManagerGunGroupManager::ClearGunTargets()
{
    for (unsigned index = 0; index < (unsigned)m_GunCount; ++index)
        m_Owner->OwnerObject()->SetGunTarget(&m_Guns[index].HardpointID, nullptr, SUBOBJ_ID_NONE, -1);
}

// FUN_062e9c50, RET 4. The only caller is IBehaviorManager::UpdateBehaviorTick
// (.text:062d2ce9), on ticks where our own ship is not the player.
void SystemManagerGunGroupManager::ScanAutoTurretTargets(float dt)
{
    // The stored timer is rounded, but the compare uses the unrounded sum; the scan runs only
    // when it strictly exceeds the period.
    double const sumD = (double)dt + (double)m_ScanTimer;
    float const newTimer = (float)sumD;
    m_ScanTimer = newTimer;
    if (!(sumD > (double)m_ScanPeriod))
        return;

    // fmod of the stored (rounded) sum.
    m_ScanTimer = (float)std::fmod((double)newTimer, (double)m_ScanPeriod);

    // 1.2 is double DAT_0639fa60; rounded to float once.
    double const range = (double)m_GunRange * 1.2;
    float const rangeSq = (float)(range * range);

    SystemManager* const sys = m_Owner;
    IObjInspect const* const ownIface = sys->SelfTarget.Iface;

    // When our ship is the player, remember its own target and subtarget.
    unsigned short playerSubTarget = SUBOBJ_ID_NONE;
    IObjRW* playerTarget = nullptr;
    if (ownIface->IsPlayer())
    {
        IObjRW* queried = nullptr;
        ownIface->GetTarget(queried);
        playerTarget = queried;
        if (queried != nullptr)
        {
            // The out-slot is the Dt argument slot, which get_target has just filled with the
            // target pointer: its low word is what stays if get_subtarget writes nothing.
            unsigned short queriedSub = (unsigned short)(std::uintptr_t)queried;
            ownIface->GetSubtarget(queriedSub);
            playerSubTarget = queriedSub;
        }
    }

    // The self record's lazily cached type flags.
    AITarget* const selfRecord = &sys->SelfTarget;
    bool const selfMayEngage = (selfRecord->GetFlags() & (OBJ_DOCKING_RING | OBJ_TRADELANE_RING)) == 0;
    bool anyHostile = false;

    // Unsigned index, m_GunCount re-read on every pass.
    for (unsigned slotIndex = 0; slotIndex < (unsigned)m_GunCount; ++slotIndex)
    {
        GunGroupSlot& slot = m_Guns[slotIndex];

        if (slot.AutoTurret == 0)
            continue;

        float bestDistSq = 3.40282347e+38f;
        IObjInspect* bestIface = nullptr;

        AITargetVector* const list = GetAITargetList(sys)->BuildAITargetList();
        for (AITarget* elem = list->Begin; elem != list->End; ++elem)
        {
            // FUN_062ee530: the candidate must match the job attack order.
            if (!sys->Targeting.MatchesAttackOrder(elem))
                continue;

            // Retail does not null-test the CEqObj before reading its m_EquipManager (+0xE4).
            CObject const* const ownerCObj = m_Owner->OwnerObject()->Cobject();
            CEqObj* const ownerEq = ObjectCast<CEqObj>(const_cast<CObject*>(ownerCObj), CObject::CLASS_EQ_OBJ);
            CELauncher* const launcher = CELauncher::Cast(ownerEq->GetEquipManager().FindByID(slot.HardpointID));
            if (launcher == nullptr)
                continue;

            // Squared distance from barrel 0, rounded to float once.
            Vector const barrelPos = launcher->GetBarrelPosWS(0);
            Vector const& elemPos = elem->Iface->GetPosition();
            double const dx = (double)elemPos.x - (double)barrelPos.x;
            double const dy = (double)elemPos.y - (double)barrelPos.y;
            double const dz = (double)elemPos.z - (double)barrelPos.z;
            float const distSq = (float)((dz * dz + dy * dy) + dx * dx);

            // A ship-class candidate whose behavior manager was created with content creation
            // type 2 is skipped unless bSelfMayEngage.
            CObject const* const elemCObj = elem->Iface->Cobject();
            if (elemCObj != nullptr && IsObjectClass(elemCObj, CObject::CLASS_SHIP))
            {
                IBehaviorManager* const elemMgr = ((CEqObj*)elemCObj)->GetBehaviorInterface();
                if (elemMgr != nullptr && elemMgr->GetContentCbCreationType() == pub::AI::CContentCallback::CREATION_MISSION && !selfMayEngage)
                    continue;
            }

            // FUN_062e6a80 inlined. Only an ordered attitude <= -0.6f (DAT_063a0790) counts as
            // hostile.
            float attitude = 0.0f;
            float reverse = 0.0f;
            elem->GetCachedRange(&attitude, &reverse);
            if (!(attitude <= -0.6f))
                continue;

            // Any hostile counts, in range or not; unordered stays in range.
            anyHostile = true;
            if (distSq > rangeSq)
                continue;

            bool canPoint = false;
            m_Owner->OwnerObject()->CanPointAt(canPoint, slot.HardpointID, elem->Iface->GetPosition(), 0.3f);

            // Strictly nearer, ordered.
            if (canPoint && distSq < bestDistSq)
            {
                bestDistSq = distSq;
                bestIface = elem->Iface;
            }
        }

        // The player's own subtarget carries over only when the pick is the player's target.
        unsigned short const subTarget = (static_cast<void*>(bestIface) == static_cast<void*>(playerTarget))
            ? playerSubTarget
            : SUBOBJ_ID_NONE;

        m_Owner->OwnerObject()->SetGunTarget(&slot.HardpointID, static_cast<IObjRW*>(bestIface), subTarget, -1);
    }

    // FUN_062ee280: 0 when any hostile was seen this scan, 2 otherwise.
    if ((selfRecord->GetFlags() & OBJ_SHIP_MASK) != 0)
        return;
    sys->Targeting.SetAttackState(anyHostile ? CTargetManager::ATTACK_STATE_ENGAGED : CTargetManager::ATTACK_STATE_COMBAT_OVER);
}

// Helpers local to this file.
namespace
{
    // FUN_062ea220's per-slot phase step, shared by the gun (+0x44) and mine-dropper (+0x84c)
    // loops, which are byte-identical apart from the base and the count.
    void StepGunGroupPhase(GunGroupSlot& slot, float dt)
    {
        float const phase = slot.Phase;

        if (slot.MunitionKind != GunGroupSlot::KIND_PLAIN)
        {
            slot.FireTick = 1;
            slot.Phase = dt + phase;
            return;
        }

        float const period = slot.FireInterval;
        if (!(period > 0.0f))
        {
            slot.FireTick = 1;
        }
        else
        {
            // The flag is set on the tick the phase wraps past a period boundary.
            double const a = std::fmod((double)dt + (double)phase, (double)period);
            double const b = std::fmod((double)phase, (double)period);
            slot.FireTick = (b > a) ? 1 : 0;
        }

        // The unrounded sum is compared; past burstTime the phase restarts at -noBurstTime.
        double const newPhase = (double)dt + (double)phase;
        slot.Phase = (float)newPhase;
        if (newPhase > (double)slot.BurstTime)
            slot.Phase = -slot.NoBurstTime;
    }
} // namespace

// FUN_062ea220, RET 4.
void SystemManagerGunGroupManager::UpdateTimers(float dt)
{
    m_AimRefreshTimer = m_AimRefreshTimer - dt;

    // The sixteen line-of-fire cache records (the layout IsLineOfFireBlocked uses).
    for (int slotIndex = 0; slotIndex < 0x10; ++slotIndex)
    {
        FLauncherFireCacheSlot& slot = m_LineOfFireCache[slotIndex];
        if (slot.InUse == 0)
            continue;

        float const age = dt + slot.Age;
        slot.Age = age;

        if (slot.NeedsRefresh == 0)
        {
            // 1.0f is DAT_063a07ac; below it (or unordered) keeps counting.
            double const refreshAge = (double)dt + (double)slot.RefreshTimer;
            slot.RefreshTimer = (float)refreshAge;
            if (refreshAge >= 1.0)
            {
                slot.RefreshTimer = 0.0f;
                slot.NeedsRefresh = 1;
            }
        }

        // A record older than 10 s (DAT_063a07a8) is evicted.
        if (!(age > 10.0f))
            continue;

        slot.InUse = 0;
        slot.TargetID = 0;
        slot.HardpointID = SUBOBJ_ID_NONE;
        slot.NeedsRefresh = 1;
        slot.Age = 0.0f;
        slot.RefreshTimer = 0.0f;
        slot.Blocked = 0;
    }

    // How long the target has been in cruise.
    if (IsWatcherLive(m_TargetWatcher))
    {
        bool cruise = false;
        (void)CurrentTarget()->IsCruiseActive(cruise);
        if (cruise)
            m_CruiseHeldTime = dt + m_CruiseHeldTime;
        else
            m_CruiseHeldTime = 0.0f;
    }
    else
    {
        m_CruiseHeldTime = 0.0f;
    }

    // The counts are re-read every iteration.
    for (int index = 0; index < m_GunCount; ++index)
        StepGunGroupPhase(m_Guns[index], dt);

    for (int index = 0; index < m_MineDropperCount; ++index)
        StepGunGroupPhase(m_MineDroppers[index], dt);
}
