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
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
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

    // The barrel count every CELauncher member uses: the leading run of bound barrels. The
    // original has no upper bound, so with all eight bound it reads past m_Barrels[7] (CEGun's
    // yaw joint, or whatever follows) until it meets a -1; here it stops at eight.
    unsigned CountLauncherBarrels(CELauncher const& launcher)
    {
        unsigned count = 0;
        unsigned barrel = 0;
        for (; barrel < 8; ++barrel)
        {
            if (launcher.GetBarrels()[barrel].EngineIndex == -1)
                break;
            count += 1;
        }
        return count;
    }

    // A barrel-local point through the barrel instance's engine transform. No guards.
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

    // Connect's hardpoint name ("HPFire0", capital P as in the original); the digit at index 7
    // is patched per barrel.
    char g_LauncherHPFireName[9] = { 'H', 'P', 'F', 'i', 'r', 'e', '0', '\0', '\0' };
} // namespace

// Retail: 0x062992b0
CELauncher::CELauncher(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                       Archetype::CLauncherArchetype const* archObj, bool missionFlag)
    : CAttachedEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
    , m_Projectile(nullptr)
    , m_RefireElapsed(0.0f)
{
    // The original only sets each barrel's EngineIndex; here the rest of the records starts at
    // zero.
    memset(m_Barrels, 0, sizeof(m_Barrels));
    unsigned barrel = 0;
    for (; barrel < 8; ++barrel)
        m_Barrels[barrel].EngineIndex = -1;

    Archetype::CLauncherArchetype* launcherArch = static_cast<Archetype::CLauncherArchetype*>(m_Arch);
    m_Projectile = Archetype::GetEquipment(launcherArch->ProjectileArchetype.ID);
    if (m_Projectile == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Failed to find projectile archetype for gun.  Archetype is \"%s\"",
              g_CELauncherSource, 0x22, launcherArch->ProjectileArchetype.GetString());
    }
    else
    {
        m_Projectile->Load();
    }
}

// Retail: 0x062969d0
CELauncher::CELauncher(CELauncher const& other)
    : CAttachedEquip(other)
    , m_Projectile(other.m_Projectile)
    , m_RefireElapsed(other.m_RefireElapsed)
{
    memcpy(m_Barrels, other.m_Barrels, sizeof(m_Barrels));
}

// Retail: 0x06299380
CELauncher::~CELauncher()
{
    // The projectile is released with no null test (a missing one was only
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
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x062993e0
bool CELauncher::Update(float dt, unsigned flags)
{
    if (m_RefireElapsed < 10000.0f)
        m_RefireElapsed = dt + m_RefireElapsed;
    return CAttachedEquip::Update(dt, flags);
}

// Retail: 0x06299470
bool CELauncher::IsDisabled() const
{
    // NaN health is not disabled. No m_Owner null test.
    if (m_Owner->GetWeaponsOffline() == 0)
        return false;
    return GetRelativeHealth() <= 0.0f;
}

// Retail: 0x06299410
void CELauncher::GetStatus(EquipStatus& outStatus) const
{
    CEquip::GetStatus(outStatus);
    if ((outStatus.Flags & (EQUIP_STATUS_FLAG_DESTROYED | EQUIP_STATUS_FLAG_DISABLED)) != 0)
        return;

    if (GetAmmoCount() == 0)
    {
        outStatus.EquipFlags |= LAUNCHER_STATUS_INSUFFICIENT_AMMO;
        return;
    }
    if (PowerNeedsMet())
        outStatus.EquipFlags |= LAUNCHER_STATUS_POWER_NEEDS_MET;
    if (RefireDelayElapsed())
        outStatus.EquipFlags |= LAUNCHER_STATUS_REFIRE_ELAPSED;
}

// Retail: 0x062994a0
bool CELauncher::Connect(char const* hpName)
{
    // As in the original, the shared name buffer is patched in place for every barrel.
    if (!CAttachedEquip::Connect(hpName))
        return false;

    unsigned barrel = 0;
    for (; barrel < 8; ++barrel)
    {
        g_LauncherHPFireName[7] = (char)('1' + barrel);
        long found = -1;   // read only after a hit
        HardpointInfo info;
        if (!FindHardpointOS(GetRootIndex(), g_LauncherHPFireName, found, info))
        {
            if (barrel != 0)
                return true;
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s has no HpFire01 hardpoint.", g_CELauncherSource,
                  0x6f, m_Arch->DAArchetype.Value);
            return false;
        }
        m_Barrels[barrel].EngineIndex = (int)(found);
        m_Barrels[barrel].Orient = info.Orient;
        m_Barrels[barrel].Position = info.Position;
    }
    return true;
}

// Retail: 0x0629a1f0
void CELauncher::Disconnect()
{
    for (unsigned barrel = 0; barrel < 8; ++barrel)
        m_Barrels[barrel].EngineIndex = INVALID_ENGINE_INSTANCE;
    CAttachedEquip::Disconnect();
}

// Retail: 0x062995c0
FireResult CELauncher::Fire(Vector const& target)
{
    FireResult result = CanFire(target);
    if (result != FIRE_REFIRE_DELAY)
        m_RefireElapsed = 0.0f;
    return result;
}

// Retail: 0x062995f0
void CELauncher::ConsumeFireResources()
{
    int count = (int)(CountLauncherBarrels(*this));
    DrawAmmoFromCargo(count);
    DrawPower(count);
}

// Retail: 0x06299630
void CELauncher::ComputeLaunchInfo(std::vector<ProjLaunchInfo>& out, Vector const& target) const
{
    // The original leaves the default record's Orient and padding unset; here they start at
    // zero.
    unsigned count = CountLauncherBarrels(*this);
    unsigned barrel = 0;
    for (; barrel < count; ++barrel)
    {
        ProjLaunchInfo info;
        memset(&info, 0, sizeof(info));
        info.LockSubID = SUBOBJ_ID_NONE;
        out.push_back(info);
        ComputeLaunchInfoOneBarrel(out.back(), (int)(barrel), target);
    }
}

// Retail: 0x06299580
double CELauncher::GetPowerDrawPerFire() const
{
    // Returned unrounded. No m_Arch test.
    return (double)CountLauncherBarrels(*this) * LauncherArch()->PowerUsage;
}

// Retail: 0x06299a10
int CELauncher::GetAmmoCount() const
{
    // -1 when no ammo is needed, else the first matching cargo's count, else 0.
    // No m_Projectile / m_Owner / m_Arch tests.
    Archetype::CProjectileArchetype const* proj = static_cast<Archetype::CProjectileArchetype const*>(m_Projectile);
    if (!proj->RequiresAmmo)
        return -1;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* equip = m_Owner->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->EquipArch()->Nickname.ID == m_Projectile->Nickname.ID)
            return (int)(static_cast<CECargo*>(equip)->GetCount());
        equip = m_Owner->GetEquipManager().Traverse(walk);
    }
    return 0;
}

// Retail: 0x0629a060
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

// Retail: 0x06299f80
FireResult CELauncher::CanFire(Vector const& target) const
{
    // The cloak percentage is read with no m_Owner test, yet the tradelane check tests m_Owner
    // -- both as in the original.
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

// Retail: 0x0629a140
bool CELauncher::PowerNeedsMet() const
{
    // Unrounded; NaN fails. No m_Owner test.
    double const left = (double)(m_Owner->GetPower()) - GetPowerDrawPerFire();
    return left >= 0.0;
}

// Retail: 0x0629a180
void CELauncher::DrawPower(int barrelCount)
{
    // Unrounded until the store, clamped at 0. No m_Owner / m_Arch tests.
    double const cost = (double)(barrelCount) *
                        LauncherArch()->PowerUsage;
    if (!(cost > 0.0))
        return;
    double next = (double)(m_Owner->GetPower()) - cost;
    if (0.0 > next)
        next = 0.0;
    m_Owner->SetPower((float)(next));
}

// Retail: 0x0629a0a0
void CELauncher::DrawAmmoFromCargo(int barrelCount)
{
    // The first matching cargo gives up the ammo. No null guards.
    Archetype::CProjectileArchetype* proj = static_cast<Archetype::CProjectileArchetype*>(m_Projectile);
    if (!proj->RequiresAmmo)
        return;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* equip = m_Owner->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->EquipArch()->Nickname.ID == m_Projectile->Nickname.ID)
        {
            static_cast<CECargo*>(equip)->RemoveFromStack((unsigned)(barrelCount));
            return;
        }
        equip = m_Owner->GetEquipManager().Traverse(walk);
    }
    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: CELauncher::DrawAmmoFromCargo(%d).  Ammo pack not found!",
          g_CELauncherSource, 0x197, barrelCount);
}

// Retail: 0x0629a1d0
bool CELauncher::RefireDelayElapsed() const
{
    // NaN fails. No m_Arch test.
    return LauncherArch()->RefireDelay <= m_RefireElapsed;
}

// Retail: 0x062996e0
void CELauncher::ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                            Vector const& target) const
{
    // Leaves out.LockTarget / out.LockSubID as the caller's default. No m_Owner test.
    Vector const ownerVel = m_Owner->GetVelocity();
    // The barrel point.
    Vector muzzle;
    muzzle.x = 0.0f;
    muzzle.y = 0.0f;
    muzzle.z = 0.0f;
    if (!IsDestroyed())
        muzzle = BarrelPointWS(m_Barrels[barrel].EngineIndex, m_Barrels[barrel].Position);
    Vector delta;
    delta.x = target.x - muzzle.x;
    delta.y = target.y - muzzle.y;
    delta.z = target.z - muzzle.z;
    // Unrounded; no zero-length guard.
    double const scale = (double)(LauncherArch()->MuzzleVelocity) /
                         sqrt(((double)(delta.y) * delta.y +
                               (double)(delta.z) * delta.z) +
                              (double)(delta.x) * delta.x);
    Vector dirVel;
    dirVel.x = (float)(delta.x * scale);
    dirVel.y = (float)(delta.y * scale);
    dirVel.z = (float)(delta.z * scale);
    out.Pos = muzzle;
    out.Velocity.x = ownerVel.x + dirVel.x;
    out.Velocity.y = dirVel.y + ownerVel.y;
    out.Velocity.z = dirVel.z + ownerVel.z;
    // Oriented along the muzzle velocity alone, not the total.
    out.Orient = LookMatrix(dirVel);
}

// Retail: 0x062998d0
void CELauncher::ComputeProjectilePosAndVelocityOneBarrel(Vector& pos, Vector& vel, int barrel,
                                                          Vector const& target) const
{
    // Unlike ComputeLaunchInfoOneBarrel, dx and dy stay unrounded, dz and the
    // scale are rounded to float. No zero-length guard.
    Vector muzzle;
    muzzle.x = 0.0f;
    muzzle.y = 0.0f;
    muzzle.z = 0.0f;
    if (!IsDestroyed())
        muzzle = BarrelPointWS(m_Barrels[barrel].EngineIndex, m_Barrels[barrel].Position);
    double const dx = (double)(target.x) - muzzle.x;
    double const dy = (double)(target.y) - muzzle.y;
    float const dz = (float)((double)(target.z) - muzzle.z);
    pos = muzzle;
    float const scale = (float)(
        (double)(LauncherArch()->MuzzleVelocity) /
        sqrt(((double)(dz) * dz + dy * dy) + dx * dx));
    vel.x = (float)(dx * scale);
    vel.y = (float)(dy * scale);
    vel.z = (float)((double)(dz) * scale);
}

// Retail: 0x06299f60
unsigned CELauncher::GetProjectilesPerFire() const
{
    return CountLauncherBarrels(*this);
}

// Retail: 0x06299a90
CELauncher::Barrel const* CELauncher::GetBarrelInfo(unsigned index) const
{
    // No index test.
    if (IsDestroyed())
        return nullptr;
    if (m_Barrels[index].EngineIndex == -1)
        return nullptr;
    return &m_Barrels[index];
}

// Retail: 0x06299ac0
Vector CELauncher::GetBarrelPosWS(unsigned barrel) const
{
    // No index or -1 test.
    Vector out;
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (!IsDestroyed())
        out = BarrelPointWS(m_Barrels[barrel].EngineIndex, m_Barrels[barrel].Position);
    return out;
}

// Retail: 0x06299b70
Vector CELauncher::GetBarrelDirWS(unsigned barrel) const
{
    // No index or -1 test.
    Vector out;
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (!IsDestroyed())
        out = BarrelDirWS(m_Barrels[barrel].EngineIndex, m_Barrels[barrel].Orient);
    return out;
}

// Retail: 0x06299c40
Vector CELauncher::GetAvgBarrelPosWS() const
{
    // Float sums times an unrounded reciprocal (no zero-count guard). Not called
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

// Retail: 0x06299da0
Vector CELauncher::GetAvgBarrelDirWS() const
{
    // As GetAvgBarrelPosWS. Not called inside Common.dll.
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

// Retail: 0x0629fb90
Archetype::CLauncherArchetype const* CELauncher::LauncherArch() const
{
    return static_cast<Archetype::CLauncherArchetype const*>(m_Arch);
}

// Retail: 0x062969c0
Archetype::CProjectileArchetype const* CELauncher::ProjectileArch() const
{
    return static_cast<Archetype::CProjectileArchetype const*>(m_Projectile);
}
