// The server-side equipment wrappers: CServerEquip and its subclasses CSrvThruster,
// CSrvTractor, CSrvGun, CSrvLauncher, CSrvMineDropper, CSrvCounterMeasureDropper and
// CSrvRepairDroid, which a CSrvEqObj creates for its equipment.
//
// The classes are declared in SrvGameObject.h.
//
// Retail: Server.dll, class ServerEquip and subclasses.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Server/PlayerDB.h"
#include "Common/CmnMisc.h"
#include "Common/ELauncher.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include <cmath>
#include <windows.h>
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/Loot.h"

// ---------------------------------------------------------------------------
// CServerEquip family
// ---------------------------------------------------------------------------

// ConnectServerEquip with no null test.
// Retail: 0x06ced2d0
CServerEquip::CServerEquip(CEquip* inEquip, CSrvEqObj* inOwner)
    : m_Equip(inEquip)
    , m_Owner(inOwner)
{
    m_Equip->ConnectServerEquip(this);
}

// Retail: 0x06ced330
CServerEquip::~CServerEquip()
{
    if (m_Equip != nullptr)
        m_Equip->NotifyDisconnecting(this);
}

// Only EQUIP_DESTROYING (the equip is going away); no null
// test on the held equip.
// Retail: 0x06ced360
void CServerEquip::Notify(Event code, void* param)
{
    (void)param;
    if (code != EQUIP_DESTROYING)
        return;
    m_Equip->NotifyDisconnecting(this);
    m_Equip = nullptr;
}

// dt is not read.
// Retail: 0x06ced350
bool CServerEquip::Update(float dt)
{
    (void)dt;
    return m_Equip != nullptr;
}

CSrvThruster::CSrvThruster(CEquip* inEquip, CSrvEqObj* inOwner)
    : CServerEquip(inEquip, inOwner)
{
}

// Retail: 0x06ced380
void CSrvThruster::Notify(Event code, void* param)
{
    (void)param;
    if (code == NOT_ENOUGH_POWER)
    {
        // An AI-owned object (OwnerPlayer read through the unguarded narrowing)
        // switches its thrusters off through the owner's ToggleThrusters with both
        // arguments 0. A player's object ignores the event.
        if (GetOwner()->Csimple()->GetOwnerPlayer() == 0)
            GetOwner()->ToggleThrusters(false, 0);
        return;
    }
    if (code == EQUIP_DESTROYING)
    {
        // The same as CServerEquip::Notify.
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

CSrvTractor::CSrvTractor(CEquip* inEquip, CSrvEqObj* inOwner)
    : CServerEquip(inEquip, inOwner)
{
}

// Retail: 0x06d06a40
void CSrvTractor::Notify(Event code, void* param)
{
    // TractorArm::Update's consume timer ran out; param is the TractorArm.
    if (code == TRACTOR_ARM_ACQUIRE_TIME_UP)
    {
        CLoot* const target = static_cast<TractorArm*>(param)->GetTarget();
        if (target != nullptr)
        {
            // The owner's CShip, not null-tested before the call.
            CObject* const raw = (GetOwner() != nullptr) ? GetOwner()->GetCObject() : nullptr;
            CShip* const shipCobj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

            int const space = shipCobj->GetSpaceForCargoType(target->ContentsArch());
            if (space != 0)
            {
                // The mask only matches CSrvLoot::GetTypeBits.
                CSrvGameObject* const lootObj = GetOwner()->GetOwnerSystem()->FindObject(target->GetID(), OBJ_LOOT);
                if (lootObj != nullptr && !lootObj->IsDestroyed())
                {
                    GetOwner()->GetOwnerSystem()->TractorLoot(static_cast<CSrvLoot*>(lootObj), GetOwner(),
                                                     (unsigned int)space, m_Equip->GetID());
                }
            }
        }
    }

    // Always the base body.
    CServerEquip::Notify(code, param);
}

CSrvRepairDroid::CSrvRepairDroid(CEquip* inEquip, CSrvEqObj* inOwner)
    : CServerEquip(inEquip, inOwner)
    , m_RepairTimer(0.0f)
    , m_TargetID(SUBOBJ_ID_NONE)
{
}

// Retail: 0x06ced3f0
bool CSrvRepairDroid::Update(float dt)
{
    CEquip* const droid = m_Equip;
    if (droid == nullptr)
        return false;

    if (!droid->IsActive())
        return true;

    if (m_TargetID == SUBOBJ_ID_NONE)
        m_TargetID = PickTarget();
    if (m_TargetID == SUBOBJ_ID_NONE)
        return true;

    // Only past 2.0f; the timer keeps counting otherwise.
    m_RepairTimer = dt + m_RepairTimer;
    if (!(m_RepairTimer > 2.0f))
        return true;

    // A failed lookup, or a target already at 1.0f or above (unordered too), drops
    // the target.
    float relative = 0.0f;
    if (!droid->GetOwner()->GetSubObjRelativeHealth(m_TargetID, relative) || !(relative < 1.0f))
    {
        m_TargetID = SUBOBJ_ID_NONE;
        m_RepairTimer = 0.0f;
        return true;
    }

    // A DamageCause::REPAIR_DROID list from this droid's owner.
    DamageList repair;
    repair.Cause = DamageCause::REPAIR_DROID;
    repair.InflictorID = GetOwner()->GetID();
    repair.InflictorOwner = GetOwner()->Csimple()->GetOwnerPlayer();

    // Failing the hit-point lookup, the target is dropped.
    float current = 0.0f;
    if (droid->GetOwner()->GetSubObjHitPts(m_TargetID, current))
    {
        // The droid pays for the repair out of its own hit points: amount =
        // RepairRate * timer, the droid's rest floored at 0 (GetHitPoints
        // re-read for the store).
        float const amount = static_cast<CERepairDroid*>(droid)->RepairDroidArch()->RepairRate * m_RepairTimer;
        float droidHitPts = 0.0f;
        if (droid->GetHitPoints() - amount > 0.0f)
            droidHitPts = droid->GetHitPoints() - amount;
        repair.AddDamageEntry(droid->GetID(), droidHitPts, DamageEntry::SubObjFate::NONE);

        // The target's max: current / relative when the relative health is
        // above 0, else GetSubObjMaxHitPts.
        float maxHitPts = 0.0f;
        if (relative > 0.0f)
            maxHitPts = current / relative;
        else
            droid->GetOwner()->GetSubObjMaxHitPts(m_TargetID, maxHitPts);

        // Capped at the max (>= and unordered take the max).
        double const repaired = (double)amount + current;
        float newHitPts = maxHitPts;
        if (repaired < maxHitPts)
            newHitPts = (float)repaired;
        repair.AddDamageEntry(m_TargetID, newHitPts, DamageEntry::SubObjFate::NONE);

        GetOwner()->ApplyDamageList(repair);
    }
    else
    {
        m_TargetID = SUBOBJ_ID_NONE;
    }

    m_RepairTimer = 0.0f;
    return true;
}

// Retail: 0x06ced6a0
unsigned short CSrvRepairDroid::PickTarget() const
{
    float lowest = 1.0f;
    unsigned short best = SUBOBJ_ID_NONE;

    // The equip owner's attached, non-shield equipment: a
    // relative health strictly below the best so far wins.
    CEqObj* const ce = m_Equip->GetOwner();
    EquipTraverser walk;
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* item = equipment.Traverse(walk); item != nullptr; item = equipment.Traverse(walk))
    {
        if (CAttachedEquip::Cast(item) == nullptr)
            continue;
        if (item->GetType() == EQUIP_TYPE_SHIELD)
            continue;
        // Compared unrounded; only the winner is rounded to float.
        double const relative = item->GetRelativeHealth();
        if (relative < lowest)
        {
            lowest = (float)relative;
            best = item->GetID();
        }
    }

    // Then every arch group the same way.
    ArchGrpTraverser groups;
    ArchGroupManager const& groupManager = ce->GetArchGroups();
    for (ArchGroup const* group = groupManager.Traverse(groups); group != nullptr;
         group = groupManager.Traverse(groups))
    {
        double const relative = group->GetRelativeHealth();
        if (relative < lowest)
        {
            lowest = (float)relative;
            best = group->GetID();
        }
    }
    return best;
}

// The launcher wrappers' shared base. The original has no constructor of its
// own: the factory zeroes the fire count inline and leaves the last damage time
// unset; here both start at zero.
CSrvLauncher::CSrvLauncher(CEquip* inEquip, CSrvEqObj* inOwner)
    : CServerEquip(inEquip, inOwner)
    , m_FireCount(0)
    , LastDamageTime(0.0)
{
}

// Shared by the mine and countermeasure droppers; sourceClient is not read. The
// barrels' average world position plus their average direction scaled to 1e10
// over its length (the scale unrounded, on the x87), handed to Fire.
// Retail: 0x06ced7a0
bool CSrvLauncher::FireForward(int sourceClient)
{
    (void)sourceClient;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    Vector const position = launcher->GetAvgBarrelPosWS();
    Vector direction = launcher->GetAvgBarrelDirWS();

    double const scale = 10000000000.0 /
        sqrt(((double)direction.y * direction.y + (double)direction.z * direction.z) +
             (double)direction.x * direction.x);
    direction.x = (float)(direction.x * scale);
    direction.y = (float)(direction.y * scale);
    direction.z = (float)(direction.z * scale);

    Vector const target = { position.x + direction.x, direction.y + position.y, direction.z + position.z };
    return Fire(target);
}

// The target is not read.
// Retail: 0x06ced840
bool CSrvLauncher::UseAmmo(Vector const& target)
{
    (void)target;

    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;

    ++m_FireCount;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);

    // Outside single player the ammunition must be there and is paid for.
    if (!SinglePlayer())
    {
        if (!launcher->AmmoNeedsMet())
            return false;
        launcher->ConsumeFireResources();
    }

    // A player's current ship with an ammunition-using projectile loses one
    // round of it from the player's cargo (no notify).
    unsigned int const ownerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    unsigned int const ownerID = GetOwner()->GetID();
    if (!g_Players.IsValid(ownerPlayer))
        return true;

    PlayerData& player = g_Players[ownerPlayer];
    if (player.ShipObjectID == ownerID)
    {
        Archetype::CProjectileArchetype const* const projectile = launcher->ProjectileArch();
        if (projectile->RequiresAmmo)
            player.RemoveCargo(projectile->Nickname.ID, 1, 1.0f, false);
    }
    return true;
}

CSrvMineDropper::CSrvMineDropper(CEquip* inEquip, CSrvEqObj* inOwner)
    : CSrvLauncher(inEquip, inOwner)
{
}

// Retail: 0x06ced940
bool CSrvMineDropper::Fire(Vector const& target)
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    if (launcher->Fire(target) != FIRE_OK)
        return false;
    launcher->ConsumeFireResources();
    ++m_FireCount;
    Launch(target);
    return true;
}

// Retail: 0x06ced9a0
bool CSrvMineDropper::FireUnchecked(Vector const& target)
{
    if (!UseAmmo(target))
        return false;
    Launch(target);
    return true;
}

// Helpers local to this file.
namespace
{
    // Fills the per-shot part of a launch record from one ProjLaunchInfo.
    void SrvLauncherCopyLaunchInfo(ServerLaunchRecord& record, ProjLaunchInfo const& info)
    {
        record.Position = info.Pos;
        record.Orientation = info.Orient;
        record.Velocity = info.Velocity;
    }
} // namespace

// Retail: 0x06ced9d0
void CSrvMineDropper::Launch(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);
    if (shots.empty())
        return;

    // The original leaves the guided-only target fields unset; here the record is
    // value-initialised.
    ServerLaunchRecord record = {};
    record.EquipID = SUBOBJ_ID_NONE;
    record.OwnerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.OwnerID = GetOwner()->GetID();
    record.Arch = static_cast<CEMineDropper*>(m_Equip)->MineArch();
    record.EquipID = m_Equip->GetID();

    // CStarSystem::CreateMine per shot, the system re-read each time.
    for (std::vector<ProjLaunchInfo>::const_iterator it = shots.begin(); it != shots.end(); ++it)
    {
        SrvLauncherCopyLaunchInfo(record, *it);
        GetOwner()->GetOwnerSystem()->CreateMine(record);
    }
}

CSrvCounterMeasureDropper::CSrvCounterMeasureDropper(CEquip* inEquip, CSrvEqObj* inOwner)
    : CSrvLauncher(inEquip, inOwner)
{
}

// Retail: 0x06cedb30
void CSrvCounterMeasureDropper::Notify(Event code, void* param)
{
    (void)param;
    if (code == INCOMING_MISSILE_DETECTED)
    {
        // An AI owner drops a countermeasure through its own FireWeapons:
        // count 1, no target position, client -1.
        if (GetOwner()->Csimple()->GetOwnerPlayer() != 0)
            return;
        unsigned short const equipID = m_Equip->GetID();
        GetOwner()->FireWeapons(&equipID, 1, nullptr, -1);
        return;
    }
    if (code == EQUIP_DESTROYING)
    {
        // The same as CServerEquip::Notify.
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// Retail: 0x06cedba0
bool CSrvCounterMeasureDropper::Fire(Vector const& target)
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    if (launcher->Fire(target) != FIRE_OK)
        return false;
    launcher->ConsumeFireResources();
    ++m_FireCount;
    Launch(target);
    return true;
}

// Retail: 0x06cedc00
bool CSrvCounterMeasureDropper::FireUnchecked(Vector const& target)
{
    if (!UseAmmo(target))
        return false;
    Launch(target);
    return true;
}

// CSrvMineDropper::Launch with the countermeasure archetype
// (CECounterMeasureDropper::CounterMeasureArch) and
// CStarSystem::CreateCounterMeasure.
// Retail: 0x06cedc30
void CSrvCounterMeasureDropper::Launch(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);
    if (shots.empty())
        return;

    ServerLaunchRecord record = {};
    record.EquipID = SUBOBJ_ID_NONE;
    record.OwnerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.OwnerID = GetOwner()->GetID();
    record.Arch = static_cast<CECounterMeasureDropper*>(m_Equip)->CounterMeasureArch();
    record.EquipID = m_Equip->GetID();

    for (std::vector<ProjLaunchInfo>::const_iterator it = shots.begin(); it != shots.end(); ++it)
    {
        SrvLauncherCopyLaunchInfo(record, *it);
        GetOwner()->GetOwnerSystem()->CreateCounterMeasure(record);
    }
}

CSrvGun::CSrvGun(CEquip* inEquip, CSrvEqObj* inOwner)
    : CSrvLauncher(inEquip, inOwner)
{
}

// Retail: 0x06cedd90
bool CSrvGun::Fire(Vector const& target)
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    if (launcher->Fire(target) != FIRE_OK)
        return false;
    launcher->ConsumeFireResources();
    ++m_FireCount;

    // A seeking munition goes out as guided missiles; anything else as
    // bullets, and only outside single player.
    if (static_cast<CEGun*>(m_Equip)->MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        LaunchGuided(target);
        return true;
    }
    if (!SinglePlayer())
        LaunchBullets(target);
    return true;
}

// Retail: 0x06cede30
bool CSrvGun::FireForward(int sourceClient)
{
    // The base aim, but summed (z^2 + y^2) + x^2 here.
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    Vector const position = launcher->GetAvgBarrelPosWS();
    Vector direction = launcher->GetAvgBarrelDirWS();

    double const scale = 10000000000.0 /
        sqrt(((double)direction.z * direction.z + (double)direction.y * direction.y) +
             (double)direction.x * direction.x);
    direction.x = (float)(direction.x * scale);
    direction.y = (float)(direction.y * scale);
    direction.z = (float)(direction.z * scale);
    Vector target = { position.x + direction.x, direction.y + position.y, direction.z + position.z };

    bool const fired = Fire(target);
    if (!fired)
        return false;

    CStarSystem* const system = GetOwner()->GetOwnerSystem();
    if (system == nullptr)
        return fired;

    // Outside single player, a locked target turns the aim point into the
    // target's frame.
    if (!SinglePlayer())
    {
        CSimple* lockTarget = nullptr;
        unsigned short lockSubID = SUBOBJ_ID_NONE;
        static_cast<CEGun*>(m_Equip)->GetTarget(lockTarget, lockSubID);
        if (lockTarget != nullptr)
        {
            Vector local;
            Server_MathEngine()->InverseTransform(
                local, lockTarget->GetTransform(), target);
            target = local;
        }
    }

    std::vector<unsigned short> equipIDs;
    equipIDs.insert(equipIDs.begin(), 1, m_Equip->GetID());
    unsigned int const ownerID = GetOwner()->GetID();
    system->NotifyFireWeapon(ownerID, equipIDs, target, sourceClient);
    return fired;
}

// No bullets here: only a seeking munition is
// launched after UseAmmo.
// Retail: 0x06cee000
bool CSrvGun::FireUnchecked(Vector const& target)
{
    if (!UseAmmo(target))
        return false;
    if (static_cast<CEGun*>(m_Equip)->MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
        LaunchGuided(target);
    return true;
}

// Retail: 0x06cee1f0
void CSrvGun::LaunchBullets(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);

    // The system is read once here.
    CStarSystem* const system = GetOwner()->GetOwnerSystem();
    ServerBulletRecord record = {};
    record.OwnerID = GetOwner()->GetID();
    record.Arch = static_cast<CEGun*>(m_Equip)->MunitionArch();
    record.EquipID = m_Equip->GetID();

    // CStarSystem::CreateBullet per shot.
    for (std::vector<ProjLaunchInfo>::const_iterator it = shots.begin(); it != shots.end(); ++it)
    {
        record.Position = it->Pos;
        record.Orientation = it->Orient;
        record.Velocity = it->Velocity;
        system->CreateBullet(record);
    }
}

// Retail: 0x06cee040
void CSrvGun::LaunchGuided(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);
    if (shots.empty())
        return;

    ServerLaunchRecord record = {};
    record.EquipID = SUBOBJ_ID_NONE;
    record.TargetID = 0;
    record.TargetSubID = SUBOBJ_ID_NONE;
    record.OwnerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.OwnerID = GetOwner()->GetID();
    record.Arch = static_cast<CEGun*>(m_Equip)->MunitionArch();
    record.EquipID = m_Equip->GetID();

    // Per shot: the lock target's id or 0, its sub-object, and
    // CStarSystem::CreateGuided (system re-read each time).
    for (std::vector<ProjLaunchInfo>::const_iterator it = shots.begin(); it != shots.end(); ++it)
    {
        SrvLauncherCopyLaunchInfo(record, *it);
        record.TargetID = (it->LockTarget != nullptr) ? it->LockTarget->GetID() : 0;
        record.TargetSubID = it->LockSubID;
        GetOwner()->GetOwnerSystem()->CreateGuided(record);
    }
}
