// CELauncher: the launcher equipment, base of the gun, mine and countermeasure droppers.
//
// Declared in ELauncher.h; shared helpers are in EquipInternal.h.
//
// Retail: Common.dll, Common\CELauncher.cpp.

#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"     // Acquire3DMathEngine
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"    // EquipStatus, EquipStatusFlag*
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"     // SUBOBJ_ID_NONE
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Helpers local to this file.
namespace
{
    const char g_CELauncherSource[] = "E:\\FL\\Scratch\\Source\\Common\\CELauncher.cpp";

    // The barrel count every CELauncher member inlines: the leading run of bound barrels.
    // Deviation: retail has no upper bound, so with all eight bound it reads past Barrels[7]
    // (CEGun's yaw joint, or whatever follows) until it meets a -1; the port stops at eight.
    unsigned CountLauncherBarrels(CELauncher const& launcher)
    {
        unsigned count = 0;
        unsigned barrel = 0;
        for (; barrel < 8; ++barrel)
        {
            if (launcher.GetBarrels()[barrel].engineIndex == -1)
                break;
            count += 1;
        }
        return count;
    }

    // A barrel-local point through the barrel instance's engine transform (inlined in three
    // members). No guards.
    Vector BarrelPointWS(long instance, Vector const& local)
    {
        Transform const xform = *DALib::g_Engine->GetInstanceTransform(instance);
        Vector out;
        Acquire3DMathEngine()->TransformXform(out, xform, local);
        return out;
    }

    // A barrel's world firing direction: -Z of (instance orientation * hardpoint orientation).
    // No guards.
    Vector BarrelDirWS(long instance, Matrix const& hpOrient)
    {
        Matrix const ori = *DALib::g_Engine->GetInstanceOrientation(instance);
        Matrix world;
        Acquire3DMathEngine()->MulMatrix(world, ori, hpOrient);
        Vector out;
        out.x = -world.e[0][2];
        out.y = -world.e[1][2];
        out.z = -world.e[2][2];
        return out;
    }

    // DAT_063eb6b0: Connect's hardpoint name ("HPFire0", capital P in the raw PE); the digit at
    // +7 is patched per barrel.
    char g_LauncherHPFireName[9] = { 'H', 'P', 'F', 'i', 'r', 'e', '0', '\0', '\0' };
} // namespace

CELauncher::CELauncher(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                       Archetype::CLauncherArchetype const* archObj, bool missionFlag)
    : CAttachedEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
    , m_Projectile(nullptr)
    , m_RefireElapsed(0.0f)
{
    // FUN_062992b0. Deviation: retail only sets each barrel's EngineIndex; the port zeroes the
    // rest of the records.
    memset(m_Barrels, 0, sizeof(m_Barrels));
    unsigned barrel = 0;
    for (; barrel < 8; ++barrel)
        m_Barrels[barrel].engineIndex = -1;

    Archetype::CLauncherArchetype* launcherArch = static_cast<Archetype::CLauncherArchetype*>(m_Arch);
    m_Projectile = Archetype::GetEquipment(launcherArch->m_ProjectileArchetype.m_ID);
    if (m_Projectile == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Failed to find projectile archetype for gun.  Archetype is \"%s\"",
              g_CELauncherSource, 0x22, launcherArch->m_ProjectileArchetype.GetString());
    }
    else
    {
        m_Projectile->Load();
    }
}

CELauncher::CELauncher(CELauncher const& other)
    : CAttachedEquip(other)
    , m_Projectile(other.m_Projectile)
    , m_RefireElapsed(other.m_RefireElapsed)
{
    memcpy(m_Barrels, other.m_Barrels, sizeof(m_Barrels));
}

CELauncher::~CELauncher()
{
    // FUN_06299380. The projectile is released with no null test (a missing one was only
    // reported by the ctor).
    CExternalEquip::Destroy();
    m_Projectile->Release();
}

CELauncher* __cdecl CELauncher::Cast(CEquip* equip)
{
    if (equip == nullptr)
        return nullptr;
    unsigned typeBits = equip->GetType();
    if (typeBits != EQUIP_TYPE_GUN && typeBits != EQUIP_TYPE_MINE_DROPPER &&
        typeBits != EQUIP_TYPE_CM_DROPPER)
        return nullptr;
    return static_cast<CELauncher*>(equip);
}

CELauncher const* __cdecl CELauncher::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

bool CELauncher::Update(float dt, unsigned flags)
{
    if (m_RefireElapsed < 10000.0f)
        m_RefireElapsed = dt + m_RefireElapsed;
    return CAttachedEquip::Update(dt, flags);
}

bool CELauncher::IsDisabled() const
{
    // FUN_06299470. NaN health is not disabled. No Owner null test.
    if (m_Owner->GetWeaponsOffline() == 0)
        return false;
    return GetRelativeHealth() <= 0.0f;
}

void CELauncher::GetStatus(EquipStatus& outStatus) const
{
    // RVA 0x39410. EquipFlags: 4 out of ammo (and stop), 8 power met, 2 refire elapsed.
    CEquip::GetStatus(outStatus);
    if ((outStatus.flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) != 0)
        return;

    if (GetAmmoCount() == 0)
    {
        outStatus.equipFlags |= LAUNCHER_STATUS_INSUFFICIENT_AMMO;
        return;
    }
    if (PowerNeedsMet())
        outStatus.equipFlags |= LAUNCHER_STATUS_POWER_NEEDS_MET;
    if (RefireDelayElapsed())
        outStatus.equipFlags |= LAUNCHER_STATUS_REFIRE_ELAPSED;
}

bool CELauncher::Connect(char const* hpName)
{
    // FUN_062994a0. Retail patches the shared .data name buffer in place for every barrel.
    if (!CAttachedEquip::Connect(hpName))
        return false;

    unsigned barrel = 0;
    for (; barrel < 8; ++barrel)
    {
        g_LauncherHPFireName[7] = (char)('1' + barrel);
        long found = -1;   // retail reuses the HpName argument slot; read only after a hit
        HardpointInfo info;
        if (!FindHardpointOS(GetRootIndex(), g_LauncherHPFireName, found, info))
        {
            if (barrel != 0)
                return true;
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s has no HpFire01 hardpoint.", g_CELauncherSource,
                  0x6f, m_Arch->m_DAArchetype.m_Value);
            return false;
        }
        m_Barrels[barrel].engineIndex = (int)(found);
        m_Barrels[barrel].orient = info.orient;
        m_Barrels[barrel].position = info.position;
    }
    return true;
}

void CELauncher::Disconnect()
{
    // RVA 0x3a1f0
    for (unsigned barrel = 0; barrel < 8; ++barrel)
        m_Barrels[barrel].engineIndex = INVALID_ENGINE_INSTANCE;
    CAttachedEquip::Disconnect();
}

FireResult CELauncher::Fire(Vector const& target)
{
    FireResult result = CanFire(target);
    if (result != FIRE_REFIRE_DELAY)
        m_RefireElapsed = 0.0f;
    return result;
}

void CELauncher::ConsumeFireResources()
{
    int count = (int)(CountLauncherBarrels(*this));
    DrawAmmoFromCargo(count);
    DrawPower(count);
}

void CELauncher::ComputeLaunchInfo(std::vector<ProjLaunchInfo>& out, Vector const& target) const
{
    // FUN_06299630 (push_back is FUN_0629a4c0). Deviation: the default record's Orient and pad
    // bytes are unwritten in retail; zeroed here.
    unsigned count = CountLauncherBarrels(*this);
    unsigned barrel = 0;
    for (; barrel < count; ++barrel)
    {
        ProjLaunchInfo info;
        memset(&info, 0, sizeof(info));
        info.lockSubID = SUBOBJ_ID_NONE;
        out.push_back(info);
        ComputeLaunchInfoOneBarrel(out.back(), (int)(barrel), target);
    }
}

double CELauncher::GetPowerDrawPerFire() const
{
    // FUN_06299580: returned unrounded in ST0. No Arch test.
    return (double)CountLauncherBarrels(*this) * LauncherArch()->m_PowerUsage;
}

int CELauncher::GetAmmoCount() const
{
    // FUN_06299a10: -1 when no ammo is needed, else the first matching cargo's count, else 0.
    // No Projectile / Owner / Arch tests.
    Archetype::CProjectileArchetype const* proj = static_cast<Archetype::CProjectileArchetype const*>(m_Projectile);
    if (!proj->m_RequiresAmmo)
        return -1;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* equip = m_Owner->GetMutableEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->EquipArch()->m_Nickname.m_ID == m_Projectile->m_Nickname.m_ID)
            return (int)(static_cast<CECargo*>(equip)->GetCount());
        equip = m_Owner->GetMutableEquipManager().Traverse(walk);
    }
    return 0;
}

bool CELauncher::AmmoNeedsMet() const
{
    int ammo = GetAmmoCount();
    if (ammo < 0)
        return true;
    unsigned need = CountLauncherBarrels(*this);
    if (need != 0 && (unsigned)(ammo) < need)
        return false;
    return true;
}

FireResult CELauncher::CanFire(Vector const& target) const
{
    // FUN_06299f80. m_CloakPercent is read with no Owner test, yet the tradelane check tests
    // Owner -- both as in retail.
    (void)target;
    if (IsDestroyed())
        return FIRE_DESTROYED;
    if (IsDisabled())
        return FIRE_DISABLED;
    if (!RefireDelayElapsed())
        return FIRE_REFIRE_DELAY;
    if (!PowerNeedsMet())
        return FIRE_NO_POWER;
    if (!AmmoNeedsMet())
        return FIRE_NO_AMMO;
    if (m_Owner->GetCloakPercentage() >= 1.0f)
        return FIRE_CLOAK_ACTIVE;
    if (m_Owner != nullptr && IsObjectClass(m_Owner, CObject::CLASS_SHIP))
    {
        CShip* ship = static_cast<CShip*>(m_Owner);
        if (ship->IsUsingTradelane())
            return FIRE_TRADELANE;
    }
    return FIRE_OK;
}

bool CELauncher::PowerNeedsMet() const
{
    // FUN_0629a140: unrounded; NaN fails. No Owner test.
    double const left = (double)(m_Owner->GetPower()) - GetPowerDrawPerFire();
    return left >= 0.0;
}

void CELauncher::DrawPower(int barrelCount)
{
    // FUN_0629a180: unrounded until the store, clamped at 0. No Owner / Arch tests.
    double const cost = (double)(barrelCount) *
                        LauncherArch()->m_PowerUsage;
    if (!(cost > 0.0))
        return;
    double next = (double)(m_Owner->GetPower()) - cost;
    if (0.0 > next)
        next = 0.0;
    m_Owner->SetPower((float)(next));
}

void CELauncher::DrawAmmoFromCargo(int barrelCount)
{
    // FUN_0629a0a0: the first matching cargo gives up the ammo. No null guards.
    Archetype::CProjectileArchetype* proj = static_cast<Archetype::CProjectileArchetype*>(m_Projectile);
    if (!proj->m_RequiresAmmo)
        return;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* equip = m_Owner->GetMutableEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->EquipArch()->m_Nickname.m_ID == m_Projectile->m_Nickname.m_ID)
        {
            static_cast<CECargo*>(equip)->RemoveFromStack((unsigned)(barrelCount));
            return;
        }
        equip = m_Owner->GetMutableEquipManager().Traverse(walk);
    }
    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: CELauncher::DrawAmmoFromCargo(%d).  Ammo pack not found!",
          g_CELauncherSource, 0x197, barrelCount);
}

bool CELauncher::RefireDelayElapsed() const
{
    // FUN_0629a1d0: NaN fails. No Arch test.
    return LauncherArch()->m_RefireDelay <= m_RefireElapsed;
}

void CELauncher::ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                            Vector const& target) const
{
    // FUN_062996e0. Leaves lockTarget / LockSubId as the caller's default. No Owner test.
    Vector const ownerVel = m_Owner->GetVelocity();
    // FUN_06299880 for the barrel point.
    Vector muzzle;
    muzzle.x = 0.0f;
    muzzle.y = 0.0f;
    muzzle.z = 0.0f;
    if (!IsDestroyed())
        muzzle = BarrelPointWS(m_Barrels[barrel].engineIndex, m_Barrels[barrel].position);
    Vector delta;
    delta.x = target.x - muzzle.x;
    delta.y = target.y - muzzle.y;
    delta.z = target.z - muzzle.z;
    // Unrounded; no zero-length guard.
    double const scale = (double)(LauncherArch()->m_MuzzleVelocity) /
                         sqrt(((double)(delta.y) * delta.y +
                               (double)(delta.z) * delta.z) +
                              (double)(delta.x) * delta.x);
    Vector dirVel;
    dirVel.x = (float)(delta.x * scale);
    dirVel.y = (float)(delta.y * scale);
    dirVel.z = (float)(delta.z * scale);
    out.pos = muzzle;
    out.velocity.x = ownerVel.x + dirVel.x;
    out.velocity.y = dirVel.y + ownerVel.y;
    out.velocity.z = dirVel.z + ownerVel.z;
    // Oriented along the muzzle velocity alone, not the total.
    out.orient = LookMatrix(dirVel);
}

void CELauncher::ComputeProjectilePosAndVelocityOneBarrel(Vector& pos, Vector& vel, int barrel,
                                                          Vector const& target) const
{
    // FUN_062998d0. Unlike ComputeLaunchInfo_OneBarrel, dx and dy stay unrounded, dz and the
    // scale are rounded to float. No zero-length guard.
    Vector muzzle;
    muzzle.x = 0.0f;
    muzzle.y = 0.0f;
    muzzle.z = 0.0f;
    if (!IsDestroyed())
        muzzle = BarrelPointWS(m_Barrels[barrel].engineIndex, m_Barrels[barrel].position);
    double const dx = (double)(target.x) - muzzle.x;
    double const dy = (double)(target.y) - muzzle.y;
    float const dz = (float)((double)(target.z) - muzzle.z);
    pos = muzzle;
    float const scale = (float)(
        (double)(LauncherArch()->m_MuzzleVelocity) /
        sqrt(((double)(dz) * dz + dy * dy) + dx * dx));
    vel.x = (float)(dx * scale);
    vel.y = (float)(dy * scale);
    vel.z = (float)((double)(dz) * scale);
}

unsigned CELauncher::GetProjectilesPerFire() const
{
    return CountLauncherBarrels(*this);
}

CELauncher::Barrel const* CELauncher::GetBarrelInfo(unsigned index) const
{
    // FUN_06299a90; no index test.
    if (IsDestroyed())
        return nullptr;
    if (m_Barrels[index].engineIndex == -1)
        return nullptr;
    return &m_Barrels[index];
}

Vector CELauncher::GetBarrelPosWS(unsigned barrel) const
{
    // FUN_06299ac0. No index or -1 test.
    Vector out;
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (!IsDestroyed())
        out = BarrelPointWS(m_Barrels[barrel].engineIndex, m_Barrels[barrel].position);
    return out;
}

Vector CELauncher::GetBarrelDirWS(unsigned barrel) const
{
    // FUN_06299b70. No index or -1 test.
    Vector out;
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (!IsDestroyed())
        out = BarrelDirWS(m_Barrels[barrel].engineIndex, m_Barrels[barrel].orient);
    return out;
}

Vector CELauncher::GetAvgBarrelPosWS() const
{
    // FUN_06299c40: float sums times an unrounded reciprocal (no zero-count guard). Not called
    // inside Common.dll.
    Vector sum;
    sum.x = 0.0f;
    sum.y = 0.0f;
    sum.z = 0.0f;
    unsigned count = CountLauncherBarrels(*this);
    for (unsigned barrel = 0; barrel < count; ++barrel)
    {
        Vector pos = GetBarrelPosWS(barrel);
        sum.x = pos.x + sum.x;
        sum.y = pos.y + sum.y;
        sum.z = pos.z + sum.z;
    }
    double const inv = 1.0 / (double)((int)(count));
    Vector out;
    out.x = (float)(sum.x * inv);
    out.y = (float)(sum.y * inv);
    out.z = (float)(sum.z * inv);
    return out;
}

Vector CELauncher::GetAvgBarrelDirWS() const
{
    // FUN_06299da0, as GetAvgBarrelPosWS. Not called inside Common.dll.
    Vector sum;
    sum.x = 0.0f;
    sum.y = 0.0f;
    sum.z = 0.0f;
    unsigned count = CountLauncherBarrels(*this);
    for (unsigned barrel = 0; barrel < count; ++barrel)
    {
        Vector dir = GetBarrelDirWS(barrel);
        sum.x = dir.x + sum.x;
        sum.y = dir.y + sum.y;
        sum.z = dir.z + sum.z;
    }
    double const inv = 1.0 / (double)((int)(count));
    Vector out;
    out.x = (float)(sum.x * inv);
    out.y = (float)(sum.y * inv);
    out.z = (float)(sum.z * inv);
    return out;
}

Archetype::CLauncherArchetype const* CELauncher::LauncherArch() const
{
    return static_cast<Archetype::CLauncherArchetype const*>(m_Arch);
}

Archetype::CProjectileArchetype const* CELauncher::ProjectileArch() const
{
    // RVA 0x369c0 (ICF-shared).
    return static_cast<Archetype::CProjectileArchetype const*>(m_Projectile);
}
