// The server-side equipment wrappers: ServerEquip and its subclasses SrvThruster, SrvGun,
// SrvLauncher, SrvMineDropper, SrvCounterMeasureDropper and SrvRepairDroid, which an EqObj
// creates for its equipment.
//
// The classes are declared in SrvGameObject.h, which also has the RTTI evidence behind the
// GameObject hierarchy and the list of things this port does not model yet.
//
// Retail: Server.dll, class ServerEquip and subclasses.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"   // StarSystem::OnObjectDestroyed (GameObject::destroy)
#include "Server/PlayerDB.h"
#include "Common/CmnMisc.h"    // SUBOBJ_ID_NONE (Ship::AllocateEquipID)
#include "Common/ELauncher.h"
#include "Server/CreateInfo.h" // Server_MathEngine (DAT_06d8d71c)
#include "X86Math/X86Math.h"          // CI3DMathEngine::MatrixToQuaternion
#include <cmath>
#include <windows.h>
#include "Common/INIReader.h"              // StringAlloc (EqObj::*_by_name / DumpCargo)
#include "Server/Pub.h"           // Players, Server_BroadcastGroupControl (EqObj::destroy)
#include "Common/Loot.h"

// ---------------------------------------------------------------------------
// ServerEquip family -- .text:06ced2d0 .. .text:06cee2e5
// ---------------------------------------------------------------------------

// .text:06ced2d0: vtable .rdata:06d65744; ConnectServerEquip with no null test.
CServerEquip::CServerEquip(CEquip* inEquip, CSrvEqObj* inOwner)
    : m_Equip(inEquip)
    , m_Owner(inOwner)
{
    m_Equip->ConnectServerEquip(this);
}

// .text:06ced330 (scalar deleting destructor .text:06ced300; the one every
// subclass table carries is .text:06ce8c20).
CServerEquip::~CServerEquip()
{
    if (m_Equip != nullptr)
        m_Equip->NotifyDisconnecting(this);
}

// slot 0 -- .text:06ced360. Only event 0xa (the equip is going away); no null
// test on the held equip.
void CServerEquip::Notify(Event code, void* param)
{
    (void)param;
    if (code != EQUIP_DESTROYING)
        return;
    m_Equip->NotifyDisconnecting(this);
    m_Equip = nullptr;
}

// slot 2 -- .text:06ced350; Dt is not read.
bool CServerEquip::Update(float dt)
{
    (void)dt;
    return m_Equip != nullptr;
}

// new(0x0c), vtable .rdata:06d65564.
CSrvThruster::CSrvThruster(CEquip* inEquip, CSrvEqObj* inOwner)
    : CServerEquip(inEquip, inOwner)
{
}

// .text:06ced380.
void CSrvThruster::Notify(Event code, void* param)
{
    (void)param;
    if (code == NOT_ENOUGH_POWER)
    {
        // An AI-owned object (OwnerPlayer read through the unguarded narrowing)
        // switches its thrusters off: a tail jump into the owner's IObjAffect
        // slot +0x54 with both arguments rewritten to 0. A player's object
        // ignores the event.
        if (GetOwner()->Csimple()->GetOwnerPlayer() == 0)
            GetOwner()->ToggleThrusters(false, 0);
        return;
    }
    if (code == EQUIP_DESTROYING)
    {
        // The base body, inlined.
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// new(0x0c), vtable .rdata:06d65544. Its notify body follows (.text:06d06a40, in
// retail's StarSystem address range).
CSrvTractor::CSrvTractor(CEquip* inEquip, CSrvEqObj* inOwner)
    : CServerEquip(inEquip, inOwner)
{
}

// LAB_06d06a40 -- SrvTractor's vtable slot 0 (.rdata:06d65544).
void CSrvTractor::Notify(Event code, void* param)
{
    // Event 0x18: TractorArm::Update's consume timer ran out; Param is the TractorArm.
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
                // The mask only matches Loot::GetTypeBits.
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

// new(0x14), vtable .rdata:06d65554.
CSrvRepairDroid::CSrvRepairDroid(CEquip* inEquip, CSrvEqObj* inOwner)
    : CServerEquip(inEquip, inOwner)
    , m_RepairTimer(0.0f)
    , m_TargetID(SUBOBJ_ID_NONE)
{
}

// .text:06ced3f0.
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

    // Only past 2.0f (DAT_06d6573c); the timer keeps counting otherwise.
    m_RepairTimer = dt + m_RepairTimer;
    if (!(m_RepairTimer > 2.0f))
        return true;

    // A failed lookup, or a target already at 1.0f or above (DAT_06d65520;
    // unordered too), drops the target.
    float relative = 0.0f;
    if (!droid->GetOwner()->GetSubObjRelativeHealth(m_TargetID, relative) || !(relative < 1.0f))
    {
        m_TargetID = SUBOBJ_ID_NONE;
        m_RepairTimer = 0.0f;
        return true;
    }

    // A cause-0x11 list from this droid's owner.
    DamageList repair;
    repair.m_Cause = DamageCause::REPAIR_DROID;
    repair.m_InflictorID = GetOwner()->GetID();
    repair.m_InflictorOwner = GetOwner()->Csimple()->GetOwnerPlayer();

    // Failing the hit-point lookup, the target is dropped.
    float current = 0.0f;
    if (droid->GetOwner()->GetSubObjHitPts(m_TargetID, current))
    {
        // The droid pays for the repair out of its own hit points: Amount =
        // repair_rate (RepairDroid+0x70) * timer, floored at 0 (GetHitPoints
        // re-read for the store).
        float const amount = static_cast<CERepairDroid*>(droid)->RepairDroidArch()->m_RepairRate * m_RepairTimer;
        float droidHitPts = 0.0f;
        if (droid->GetHitPoints() - amount > 0.0f)
            droidHitPts = droid->GetHitPoints() - amount;
        repair.AddDamageEntry(droid->GetID(), droidHitPts, DamageEntry::SubObjFate::NONE);

        // The target's max: current / relative when the relative health is
        // above 0, else get_sub_obj_max_hit_pts.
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

// FUN_06ced6a0.
unsigned short CSrvRepairDroid::PickTarget() const
{
    float lowest = 1.0f;
    unsigned short best = SUBOBJ_ID_NONE;

    // The equip owner's (CEquip+0x04) attached, non-shield equipment: a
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

// The launcher wrappers' shared base. Retail has no constructor of its own:
// the factory stores +0x0c = 0 inline and never writes +0x10 (operator new
// garbage); deviation: the port zeroes both.
CSrvLauncher::CSrvLauncher(CEquip* inEquip, CSrvEqObj* inOwner)
    : CServerEquip(inEquip, inOwner)
    , m_FireCount(0)
    , m_LastDamageTime(0.0)
{
}

// slot 4 -- .text:06ced7a0, shared by the mine and countermeasure tables;
// SourceClient is not read. The barrels' average world position plus their
// average direction scaled to 1e10 (DAT_06d65750) over its length (on the x87
// stack), handed to slot 3.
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
    return Fire(target);                                            // vt +0x0c
}

// FUN_06ced840 (the Vector is not read).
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

    // A player's current ship (PlayerDB::is_valid inlined, PlayerData+0x3e4
    // against the id) with an ammunition-using projectile (Projectile+0x78)
    // loses one round of it from the player's cargo (FUN_06d4f260: the
    // projectile's nickname, 1, 1.0f, no notify).
    unsigned int const ownerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    unsigned int const ownerID = GetOwner()->GetID();
    if (!g_Players.IsValid(ownerPlayer))
        return true;

    PlayerData& player = g_Players[ownerPlayer];
    if (player.GetShipObjectID() == ownerID)
    {
        Archetype::CProjectileArchetype const* const projectile = launcher->ProjectileArch();
        if (projectile->m_RequiresAmmo)
            player.RemoveCargo(projectile->m_Nickname.m_ID, 1, 1.0f, false);
    }
    return true;
}

// Vtable .rdata:06d65574, new(0x18).
CSrvMineDropper::CSrvMineDropper(CEquip* inEquip, CSrvEqObj* inOwner)
    : CSrvLauncher(inEquip, inOwner)
{
}

// slot 3 -- .text:06ced940.
bool CSrvMineDropper::Fire(Vector const& target)
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return false;
    if (GetOwner()->IsDestroyed())
        return false;
    CELauncher* const launcher = static_cast<CELauncher*>(m_Equip);
    // FIRE_OK is 9.
    if (launcher->Fire(target) != FIRE_OK)
        return false;
    launcher->ConsumeFireResources();                              // vt +0x94
    ++m_FireCount;
    Launch(target);                                                // FUN_06ced9d0
    return true;
}

// slot 5 -- .text:06ced9a0.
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
        record.position = info.pos;
        record.orientation = info.orient;
        record.velocity = info.velocity;
    }
} // namespace

// FUN_06ced9d0.
void CSrvMineDropper::Launch(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);   // vt +0x98
    if (shots.empty())
        return;

    // Deviation: retail leaves +0x4c/+0x50 (guided-only) as stack garbage; the
    // port value-initialises.
    ServerLaunchRecord record = {};
    record.equipID = SUBOBJ_ID_NONE;
    record.ownerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.ownerID = GetOwner()->GetID();
    record.arch = static_cast<CEMineDropper*>(m_Equip)->MineArch();
    record.equipID = m_Equip->GetID();

    // StarSystem FUN_06d08ef0 per shot, the system re-read each time.
    for (std::vector<ProjLaunchInfo>::const_iterator it = shots.begin(); it != shots.end(); ++it)
    {
        SrvLauncherCopyLaunchInfo(record, *it);
        GetOwner()->GetOwnerSystem()->CreateMine(record);
    }
}

// Vtable .rdata:06d65590, new(0x18).
CSrvCounterMeasureDropper::CSrvCounterMeasureDropper(CEquip* inEquip, CSrvEqObj* inOwner)
    : CSrvLauncher(inEquip, inOwner)
{
}

// slot 0 -- .text:06cedb30.
void CSrvCounterMeasureDropper::Notify(Event code, void* param)
{
    (void)param;
    if (code == INCOMING_MISSILE_DETECTED)
    {
        // An AI owner drops a countermeasure through its own IObjAffect slot
        // +0x34: count 1, no target position, client -1.
        if (GetOwner()->Csimple()->GetOwnerPlayer() != 0)
            return;
        unsigned short const equipID = m_Equip->GetID();
        GetOwner()->FireWeapons(&equipID, 1, nullptr, -1);
        return;
    }
    if (code == EQUIP_DESTROYING)
    {
        // The base body, inlined.
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// slot 3 -- .text:06cedba0.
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
    Launch(target);                                                // FUN_06cedc30
    return true;
}

// slot 5 -- .text:06cedc00.
bool CSrvCounterMeasureDropper::FireUnchecked(Vector const& target)
{
    if (!UseAmmo(target))
        return false;
    Launch(target);
    return true;
}

// FUN_06cedc30. SrvMineDropper::launch with the
// countermeasure archetype (CECounterMeasureDropper::CounterMeasureArch) and
// StarSystem FUN_06d092c0.
void CSrvCounterMeasureDropper::Launch(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);
    if (shots.empty())
        return;

    ServerLaunchRecord record = {};
    record.equipID = SUBOBJ_ID_NONE;
    record.ownerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.ownerID = GetOwner()->GetID();
    record.arch = static_cast<CECounterMeasureDropper*>(m_Equip)->CounterMeasureArch();
    record.equipID = m_Equip->GetID();

    for (std::vector<ProjLaunchInfo>::const_iterator it = shots.begin(); it != shots.end(); ++it)
    {
        SrvLauncherCopyLaunchInfo(record, *it);
        GetOwner()->GetOwnerSystem()->CreateCounterMeasure(record);
    }
}

// Vtable .rdata:06d655ac, new(0x18).
CSrvGun::CSrvGun(CEquip* inEquip, CSrvEqObj* inOwner)
    : CSrvLauncher(inEquip, inOwner)
{
}

// slot 3 -- .text:06cedd90.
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

    // A seeking munition (Munition+0x90) goes out as guided missiles; anything
    // else as bullets, and only outside single player.
    if (static_cast<CEGun*>(m_Equip)->MunitionArch()->m_Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        LaunchGuided(target);                                      // vt +0x1c
        return true;
    }
    if (!SinglePlayer())
        LaunchBullets(target);                                     // vt +0x18
    return true;
}

// slot 4 -- .text:06cede30.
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
    // target's frame (EngineObject+0x08 orientation, +0x2c position).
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
    system->NotifyFireWeapon(ownerID, equipIDs, target, sourceClient);   // FUN_06d0e2e0
    return fired;
}

// slot 5 -- .text:06cee000. No bullets here: only a seeking munition is
// launched after UseAmmo.
bool CSrvGun::FireUnchecked(Vector const& target)
{
    if (!UseAmmo(target))
        return false;
    if (static_cast<CEGun*>(m_Equip)->MunitionArch()->m_Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
        LaunchGuided(target);                                      // vt +0x1c
    return true;
}

// slot 6 -- .text:06cee1f0.
void CSrvGun::LaunchBullets(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);   // vt +0x98

    // The system is read once here.
    CStarSystem* const system = GetOwner()->GetOwnerSystem();
    ServerBulletRecord record = {};
    record.ownerID = GetOwner()->GetID();
    record.arch = static_cast<CEGun*>(m_Equip)->MunitionArch();
    record.equipID = m_Equip->GetID();

    // StarSystem FUN_06d099e0 per shot.
    for (std::vector<ProjLaunchInfo>::const_iterator it = shots.begin(); it != shots.end(); ++it)
    {
        record.position = it->pos;
        record.orientation = it->orient;
        record.velocity = it->velocity;
        system->CreateBullet(record);
    }
}

// slot 7 -- .text:06cee040.
void CSrvGun::LaunchGuided(Vector const& target)
{
    std::vector<ProjLaunchInfo> shots;
    static_cast<CELauncher*>(m_Equip)->ComputeLaunchInfo(shots, target);   // vt +0x98
    if (shots.empty())
        return;

    ServerLaunchRecord record = {};
    record.equipID = SUBOBJ_ID_NONE;
    record.targetID = 0;
    record.targetSubID = SUBOBJ_ID_NONE;
    record.ownerPlayer = GetOwner()->Csimple()->GetOwnerPlayer();
    record.ownerID = GetOwner()->GetID();
    record.arch = static_cast<CEGun*>(m_Equip)->MunitionArch();
    record.equipID = m_Equip->GetID();

    // Per shot: the lock target's id (CSimple+0xb0) or 0, its sub-object, and
    // StarSystem FUN_06d09640 (system re-read each time).
    for (std::vector<ProjLaunchInfo>::const_iterator it = shots.begin(); it != shots.end(); ++it)
    {
        SrvLauncherCopyLaunchInfo(record, *it);
        record.targetID = (it->lockTarget != nullptr) ? it->lockTarget->GetID() : 0;
        record.targetSubID = it->lockSubID;
        GetOwner()->GetOwnerSystem()->CreateGuided(record);
    }
}
