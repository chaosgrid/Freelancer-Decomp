// The weapon archetypes: Launcher, Gun, MineDropper, CounterMeasureDropper, Projectile, Munition,
// Mine and CounterMeasure.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "common_archetype.h"
#include "Archetypes/common_archetype_internal.h"

#include "common_cobject.h" // CollisionGroupDesc (get_undamaged_collision_group_list)
#include "common_fuses.h"
#include "common_ini.h"
#include "common_misc.h"
#include "common_phyarch.h"
#include "common_universe.h"
#include "DALib.h"
#include "dacom.h"
#include "readfile.h"
#include "x87_trig.h" // X87CosF (Munition::read seeker_fov_deg)

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace Archetype
{
    namespace
    {
        unsigned LookupHPType(char const* name)
        {
            unsigned value = HP_TYPE_GUN;
            if (TryLookupHPType(name, &value))
                return value;
            return HP_TYPE_GUN;
        }
    }

    // 0x062f6f90 (+0x7c).
    CEquipmentArchetype* CProjectileArchetype::GetLootAppearance()
    {
        if (m_LootAppearance != nullptr)
            return m_LootAppearance;
        return this;
    }

    CLauncherArchetype::CLauncherArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
        , m_DamagePerFire(0.0f)
        , m_PowerUsage(0.0f)
        , m_RefireDelay(0.0f)
        , m_MuzzleVelocity(0.0f)
    {
        m_ProjectileArchetype.Clear();
        m_UseAnimation.Clear();
    }

    bool CLauncherArchetype::Read(INIReader& reader)
    {
        if (CAttachedEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("damage_per_fire"))
        {
            m_DamagePerFire = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("power_usage"))
        {
            m_PowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("refire_delay"))
        {
            m_RefireDelay = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("muzzle_velocity"))
        {
            m_MuzzleVelocity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("projectile_archetype"))
        {
            m_ProjectileArchetype.m_ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("use_animation"))
        {
            m_UseAnimation.m_Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        return false;
    }

    void CLauncherArchetype::Redefine(CRootArchetype const& other)
    {
        CAttachedEquipmentArchetype::Redefine(other);
        CLauncherArchetype const* donor = static_cast<CLauncherArchetype const*>(&other);
        if (donor->m_PowerUsage != m_PowerUsage)
            m_PowerUsage = donor->m_PowerUsage;
        if (donor->m_MuzzleVelocity != m_MuzzleVelocity)
            m_MuzzleVelocity = donor->m_MuzzleVelocity;
        if (donor->m_ProjectileArchetype.m_ID != m_ProjectileArchetype.m_ID)
            m_ProjectileArchetype.m_ID = donor->m_ProjectileArchetype.m_ID;
        if (donor->m_RefireDelay != m_RefireDelay)
            m_RefireDelay = donor->m_RefireDelay;
    }

    AClassType CLauncherArchetype::GetClassType() const
    {
        return A_CLASS_LAUNCHER;
    }

    // Retail 0626e8d0. No self test.
    CLauncherArchetype& CLauncherArchetype::operator=(CLauncherArchetype const& other)
    {
        CAttachedEquipmentArchetype::operator=(other);
        m_DamagePerFire = other.m_DamagePerFire;
        m_PowerUsage = other.m_PowerUsage;
        m_RefireDelay = other.m_RefireDelay;
        m_MuzzleVelocity = other.m_MuzzleVelocity;
        m_ProjectileArchetype = other.m_ProjectileArchetype;
        m_UseAnimation = other.m_UseAnimation;
        return *this;
    }

    CGunArchetype::CGunArchetype(ICliObj* inCompanion)
        : CLauncherArchetype(inCompanion)
        , m_DispersionAngle(0.0f)
        , m_TurnRate(0.2617994f)  // 0x3e860a92, 15 degrees in radians
        , m_AzimuthMin(0.0f)
        , m_AzimuthMax(0.0f)
        , m_ElevationMin(0.0f)
        , m_ElevationMax(0.0f)
        , m_AzimuthValid(false)
        , m_ElevationValid(false)
        , m_AutoTurret(false)
        , m_PadBb(0)
        , m_HPGunTypesBegin(nullptr)
        , m_HPGunTypesEnd(nullptr)
        , m_HPGunTypesCap(nullptr)
        , m_RangeCached(false)
        , m_CachedMunitionRange(0.0f)
    {
        memset(m_PadBc, 0, sizeof(m_PadBc));
        m_PadCD[0] = 0;
        m_PadCD[1] = 0;
        m_PadCD[2] = 0;
    }

    CGunArchetype::CGunArchetype(CGunArchetype const& other)
        : CLauncherArchetype(other)
        , m_DispersionAngle(other.m_DispersionAngle)
        , m_TurnRate(other.m_TurnRate)
        , m_AzimuthMin(other.m_AzimuthMin)
        , m_AzimuthMax(other.m_AzimuthMax)
        , m_ElevationMin(other.m_ElevationMin)
        , m_ElevationMax(other.m_ElevationMax)
        , m_AzimuthValid(other.m_AzimuthValid)
        , m_ElevationValid(other.m_ElevationValid)
        , m_AutoTurret(other.m_AutoTurret)
        , m_PadBb(0)
        , m_RangeCached(other.m_RangeCached)
        , m_CachedMunitionRange(other.m_CachedMunitionRange)
    {
        // Retail 0x0626ea00; +0xbb is not copied, the allocator byte at +0xbc is.
        memset(m_PadBc, 0, sizeof(m_PadBc));
        m_PadBc[0] = other.m_PadBc[0];
        CopyConstructHPTypes(m_HPGunTypesBegin, m_HPGunTypesEnd, m_HPGunTypesCap,
                             other.m_HPGunTypesBegin, other.m_HPGunTypesEnd);
        m_PadCD[0] = 0;
        m_PadCD[1] = 0;
        m_PadCD[2] = 0;
    }

    CGunArchetype& CGunArchetype::operator=(CGunArchetype const& other)
    {
        // Retail 0x0626ebe0: no self test except around the array; the allocator byte at +0xbc
        // is not copied.
        CEquipmentArchetype::operator=(other);
        m_SeparationExplosion = other.m_SeparationExplosion;
        m_DebrisType = other.m_DebrisType;
        m_ChildImpulse = other.m_ChildImpulse;
        m_ParentImpulse = other.m_ParentImpulse;
        m_HPChild = other.m_HPChild;
        m_Toughness = other.m_Toughness;
        m_DamagePerFire = other.m_DamagePerFire;
        m_PowerUsage = other.m_PowerUsage;
        m_RefireDelay = other.m_RefireDelay;
        m_MuzzleVelocity = other.m_MuzzleVelocity;
        m_ProjectileArchetype = other.m_ProjectileArchetype;
        m_UseAnimation = other.m_UseAnimation;
        m_DispersionAngle = other.m_DispersionAngle;
        m_TurnRate = other.m_TurnRate;
        m_AzimuthMin = other.m_AzimuthMin;
        m_AzimuthMax = other.m_AzimuthMax;
        m_ElevationMin = other.m_ElevationMin;
        m_ElevationMax = other.m_ElevationMax;
        m_AzimuthValid = other.m_AzimuthValid;
        m_ElevationValid = other.m_ElevationValid;
        m_AutoTurret = other.m_AutoTurret;
        if (this != &other)
        {
            AssignHPTypes(m_HPGunTypesBegin, m_HPGunTypesEnd, m_HPGunTypesCap,
                          other.m_HPGunTypesBegin, other.m_HPGunTypesEnd);
        }
        m_RangeCached = other.m_RangeCached;
        m_CachedMunitionRange = other.m_CachedMunitionRange;
        return *this;
    }

    CGunArchetype::~CGunArchetype()
    {
        // Common.dll.c 0xee50: free the dynamic array living at +0xc0 before Root's base
        // destructor runs.
        free(m_HPGunTypesBegin);
        m_HPGunTypesBegin = nullptr;
        m_HPGunTypesEnd = nullptr;
        m_HPGunTypesCap = nullptr;
    }

    namespace
    {
        // Common.dll.c 0x96550 hp_gun_type push. VC6 vector<unsigned> push_back: grow by
        // doubling (1 if empty/size<2) when full, else append in place. Mirrors
        // PushShieldHPType for ShieldGenerator::HpShieldTypes* above.
        void PushGunHPType(CGunArchetype& weapon, unsigned value)
        {
            if (weapon.m_HPGunTypesEnd == weapon.m_HPGunTypesCap)
            {
                unsigned oldSize = weapon.m_HPGunTypesBegin != nullptr
                                       ? (unsigned)(weapon.m_HPGunTypesEnd - weapon.m_HPGunTypesBegin)
                                       : 0;
                unsigned growth = (weapon.m_HPGunTypesBegin == nullptr || oldSize < 2) ? 1 : oldSize;
                unsigned newCount = oldSize + growth;
                unsigned* newBuf = static_cast<unsigned*>(malloc(newCount * sizeof(unsigned)));
                if (weapon.m_HPGunTypesBegin != nullptr)
                    memcpy(newBuf, weapon.m_HPGunTypesBegin, oldSize * sizeof(unsigned));
                newBuf[oldSize] = value;
                free(weapon.m_HPGunTypesBegin);
                weapon.m_HPGunTypesBegin = newBuf;
                weapon.m_HPGunTypesEnd = newBuf + oldSize + 1;
                weapon.m_HPGunTypesCap = newBuf + newCount;
            }
            else
            {
                *weapon.m_HPGunTypesEnd = value;
                weapon.m_HPGunTypesEnd += 1;
            }
        }
    }

    bool CGunArchetype::Read(INIReader& reader)
    {
        if (CLauncherArchetype::Read(reader))
            return true;

        if (reader.IsValue("dispersion_angle"))
        {
            // DAT_0639d210 times the unrounded value, rounded once.
            m_DispersionAngle = (float)(reader.ValueNum(0) * (double)0.017453292f);
            return true;
        }

        if (reader.IsValue("auto_turret"))
        {
            m_AutoTurret = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("turn_rate"))
        {
            // Same as dispersion_angle.
            m_TurnRate = (float)(reader.ValueNum(0) * (double)0.017453292f);
            return true;
        }

        if (reader.IsValue("gun_azimuth"))
        {
            // The stored max is rounded, but the difference is taken on the unrounded value and
            // stays unrounded; a span in [1, 360] (unordered included) sets the flag.
            m_AzimuthMin = reader.GetValueFloat(0);
            double const maxRaw = reader.ValueNum(1);
            m_AzimuthMax = (float)maxRaw;
            double delta = maxRaw - m_AzimuthMin;
            if (!(delta < 0.0) && !(delta > 360.0) && !(delta < 1.0))
                m_AzimuthValid = true;
            return true;
        }

        if (reader.IsValue("gun_elevation"))
        {
            // Same tests as gun_azimuth.
            m_ElevationMin = reader.GetValueFloat(0);
            double const maxRaw = reader.ValueNum(1);
            m_ElevationMax = (float)maxRaw;
            double delta = maxRaw - m_ElevationMin;
            if (!(delta < 0.0) && !(delta > 360.0) && !(delta < 1.0))
                m_ElevationValid = true;
            return true;
        }

        if (!reader.IsValue("hp_gun_type"))
            return false;

        unsigned index = 0;
        while (!reader.IsValueEmpty(index))
        {
            unsigned hpType = 0;
            if (TryLookupHPType(reader.GetValueString(index), &hpType))
                PushGunHPType(*this, hpType);
            index += 1;
        }
        return true;

    }

    void CGunArchetype::Redefine(CRootArchetype const& other)
    {
        CLauncherArchetype::Redefine(other);
        CGunArchetype const* donor = static_cast<CGunArchetype const*>(&other);
        if (donor->m_DispersionAngle != m_DispersionAngle)
            m_DispersionAngle = donor->m_DispersionAngle;
        if (donor->m_TurnRate != m_TurnRate)
            m_TurnRate = donor->m_TurnRate;
    }

    // Retail 0x967f0. Turret guns report HP_TYPE_TURRET; otherwise, if a projectile archetype
    // is linked, look it up in g_EquipmentDB and return the linked Munition's own HpType field
    // (+0xa8) -- a direct field read, not a vcall to Munition::get_hp_type().
    HPAttachmentType CGunArchetype::GetHPType() const
    {
        if (m_AutoTurret)
            return HP_TYPE_TURRET;
        if (m_ProjectileArchetype.IsEmpty())
            return HP_TYPE_NONE;
        // ArchDB::Get inlined. A miss reads +0xa8 through null in retail (a deterministic
        // fault); reproduced, no null test.
        CEquipmentArchetype* found = g_EquipmentDB.Get(m_ProjectileArchetype.m_ID);
        return (HPAttachmentType)(static_cast<CMunitionArchetype*>(found))->m_HPType;
    }

    HPAttachmentType CGunArchetype::GetHPTypeByIndex(int index) const
    {
        // DAT_063ecc38, 24 dwords, used only when the list is empty.
        static HPAttachmentType const EMPTY_GUN_HP_TYPES[24] = {
            HP_TYPE_GUN,            HP_TYPE_GUN_SPECIAL1,    HP_TYPE_GUN_SPECIAL2,    HP_TYPE_GUN_SPECIAL3,
            HP_TYPE_GUN_SPECIAL4,    HP_TYPE_GUN_SPECIAL5,    HP_TYPE_GUN_SPECIAL6,    HP_TYPE_GUN_SPECIAL7,
            HP_TYPE_GUN_SPECIAL8,    HP_TYPE_GUN_SPECIAL9,    HP_TYPE_GUN_SPECIAL10,   HP_TYPE_TURRET_SPECIAL1,
            HP_TYPE_TURRET_SPECIAL2, HP_TYPE_TURRET_SPECIAL3, HP_TYPE_TURRET_SPECIAL4, HP_TYPE_TURRET_SPECIAL5,
            HP_TYPE_TURRET_SPECIAL6, HP_TYPE_TURRET_SPECIAL7, HP_TYPE_TURRET_SPECIAL8, HP_TYPE_TURRET_SPECIAL9,
            HP_TYPE_TURRET_SPECIAL10, HP_TYPE_TORPEDO_SPECIAL1, HP_TYPE_TORPEDO_SPECIAL2,
            HP_TYPE_NONE};

        unsigned count = (m_HPGunTypesBegin != nullptr)
                             ? (unsigned)(m_HPGunTypesEnd - m_HPGunTypesBegin)
                             : 0;
        if (count == 0)
        {
            if (index >= 0 && index < 24)
                return EMPTY_GUN_HP_TYPES[index];
            return HP_TYPE_NONE;
        }
        // Deviation: retail also accepts Index == Count and reads the dword past the end; the
        // port answers 0 for it, as for every other out-of-range index.
        if (index >= 0 && (unsigned)index < count)
            return (HPAttachmentType)m_HPGunTypesBegin[index];
        return HP_TYPE_NONE;
    }

    AClassType CGunArchetype::GetClassType() const
    {
        return A_CLASS_GUN;
    }

    CMineDropperArchetype::CMineDropperArchetype(ICliObj* inCompanion)
        : CLauncherArchetype(inCompanion)
    {
    }

    AClassType CMineDropperArchetype::GetClassType() const
    {
        return A_CLASS_MINE_DROPPER;
    }

    // Retail 0xd450, folded with Power::get_class_type.
    HPAttachmentType CMineDropperArchetype::GetHPType() const
    {
        return HP_TYPE_MINE_DROPPER;
    }

    CCounterMeasureDropperArchetype::CCounterMeasureDropperArchetype(ICliObj* inCompanion)
        : CLauncherArchetype(inCompanion)
        , m_AIRangeSq(0.0f)
    {
    }

    // Common.dll.c 0x96cd0.
    bool CCounterMeasureDropperArchetype::Read(INIReader& reader)
    {
        if (CLauncherArchetype::Read(reader))
            return true;

        if (!reader.IsValue("ai_range"))
            return false;

        // The unrounded value is squared, then rounded once.
        double range = reader.ValueNum(0);
        m_AIRangeSq = (float)(range * range);
        return true;
    }

    // Common.dll.c 0x96d20.
    void CCounterMeasureDropperArchetype::Redefine(CRootArchetype const& other)
    {
        CLauncherArchetype::Redefine(other);
        CCounterMeasureDropperArchetype const* donor = static_cast<CCounterMeasureDropperArchetype const*>(&other);
        if (donor->m_AIRangeSq != m_AIRangeSq)
            m_AIRangeSq = donor->m_AIRangeSq;
    }

    AClassType CCounterMeasureDropperArchetype::GetClassType() const
    {
        return A_CLASS_COUNTER_MEASURE_DROPPER;
    }

    // Retail 0xdb50, folded with Engine::get_class_type.
    HPAttachmentType CCounterMeasureDropperArchetype::GetHPType() const
    {
        return HP_TYPE_COUNTERMEASURE_DROPPER;
    }

    CProjectileArchetype::CProjectileArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_Lifetime(0.0f)
        , m_OwnerSafeTime(-1.0f)
        , m_RequiresAmmo(false)
        , m_ForceGunOri(false)
        , m_LootAppearance(nullptr)
    {
        Pad7a[0] = 0;
        Pad7a[1] = 0;
    }

    bool CProjectileArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("lifetime"))
        {
            m_Lifetime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("owner_safe_time"))
        {
            m_OwnerSafeTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("requires_ammo"))
        {
            m_RequiresAmmo = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("force_gun_ori"))
        {
            m_ForceGunOri = reader.GetValueBool(0);
            return true;
        }

        return ReadLootAppearance(reader, m_LootAppearance);
    }

    void CProjectileArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CProjectileArchetype const* donor = static_cast<CProjectileArchetype const*>(&other);
        if (donor->m_Lifetime != m_Lifetime)
            m_Lifetime = donor->m_Lifetime;
        if (donor->m_OwnerSafeTime != m_OwnerSafeTime)
            m_OwnerSafeTime = donor->m_OwnerSafeTime;
        if (donor->m_RequiresAmmo != m_RequiresAmmo)
            m_RequiresAmmo = donor->m_RequiresAmmo;
        if (donor->m_ForceGunOri != m_ForceGunOri)
            m_ForceGunOri = donor->m_ForceGunOri;
    }

    AClassType CProjectileArchetype::GetClassType() const
    {
        return A_CLASS_PROJECTILE;
    }

    // Retail 0626f250. The "inherit=" donor copy never calls it directly (the Munition / Mine /
    // CounterMeasure operator= inline the same copy). No self test.
    CProjectileArchetype& CProjectileArchetype::operator=(CProjectileArchetype const& other)
    {
        CEquipmentArchetype::operator=(other);
        m_Lifetime = other.m_Lifetime;
        m_OwnerSafeTime = other.m_OwnerSafeTime;
        m_RequiresAmmo = other.m_RequiresAmmo;
        m_ForceGunOri = other.m_ForceGunOri;
        m_LootAppearance = other.m_LootAppearance;
        return *this;
    }

    CMunitionArchetype::CMunitionArchetype(ICliObj* inCompanion)
        : CProjectileArchetype(inCompanion)
        , m_HullDamage(0.0f)
        , m_EnergyDamage(0.0f)
        , m_Seeker(SEEKER_NONE)
        , m_TimeToLock(0.0f)
        , m_SeekerRange(0.0f)
        , m_SeekerFovCos(1.0f)
        , m_MaxAngularVelocity(100.0f)
        , m_DetonationDistSq(0.0f)
        , m_HPType(HP_TYPE_GUN)
        , m_CruiseDisruptor(false)
    {
        m_WeaponType.Clear();
        m_Motor.Clear();
        m_PadAd[0] = 0;
        m_PadAd[1] = 0;
        m_PadAd[2] = 0;
        m_ObjectType = OBJ_BULLET;
    }

    bool CMunitionArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("damage") || reader.IsValue("hull_damage"))
        {
            m_HullDamage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("energy_damage"))
        {
            m_EnergyDamage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("weapon_type"))
        {
            m_WeaponType.m_ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("motor"))
        {
            m_Motor.m_ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("seeker"))
        {
            // DACOM.DLL stricmp.
            char const* kind = reader.GetValueString();
            if (CallDacomStricmp("dumb", kind) == 0)
                m_Seeker = SEEKER_DUMB;
            else if (CallDacomStricmp("lock", kind) == 0)
                m_Seeker = SEEKER_LOCK;
            else
                m_Seeker = SEEKER_NONE;

            if (m_Seeker != SEEKER_NONE)
                m_ObjectType = OBJ_GUIDED;
            else
                m_ObjectType = OBJ_BULLET;
            return true;
        }

        if (reader.IsValue("time_to_lock"))
        {
            m_TimeToLock = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seeker_range"))
        {
            m_SeekerRange = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seeker_fov_deg"))
        {
            // DAT_0639d210 times the unrounded value, retail's inline FCOS, rounded once.
            double deg = reader.ValueNum(0);
            m_SeekerFovCos = X87CosF(deg * (double)0.017453292f);
            return true;
        }

        if (reader.IsValue("max_angular_velocity"))
        {
            m_MaxAngularVelocity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("detonation_dist"))
        {
            // The unrounded value squared.
            double dist = reader.ValueNum(0);
            m_DetonationDistSq = (float)(dist * dist);
            return true;
        }

        if (reader.IsValue("hp_type"))
        {
            m_HPType = LookupHPType(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("cruise_disruptor"))
        {
            m_CruiseDisruptor = reader.GetValueBool(0);
            return true;
        }

        return false;
    }

    long CMunitionArchetype::s_BeamArchIndex = -1;

    // Port-only names for code retail inlines into its two callers (they need the protected
    // static): the LoadEquipment tail (062f930e) and Archetype::Free (062fab7f).
    void CMunitionArchetype::LoadBeamArchIdx()
    {
        // The result is stored as is. No engine test.
        if (s_BeamArchIndex != -1)
            return;

        EngineArchetypeName name;
        name.text = "BEAM_ARCH";
        name.crc = DACOM_CRC::GetCRC32("BEAM_ARCH");
        s_BeamArchIndex = (long)DALib::g_Engine->CreateCompoundArchetype(&name);
    }

    void CMunitionArchetype::FreeBeamArchIdx()
    {
        // No engine test.
        if (s_BeamArchIndex == -1)
            return;
        DALib::g_Engine->ReleaseHandle(s_BeamArchIndex);
        s_BeamArchIndex = -1;
    }

    bool CMunitionArchetype::Load()
    {
        // FUN_062f7450: without a DA_archetype take the shared BEAM_ARCH handle and AddRef it
        // unconditionally (even while it is still -1). Otherwise Root::load, inlined in retail.
        if (m_DAArchetype.m_Value[0] == '\0')
        {
            m_EngineIndex = s_BeamArchIndex;
            DALib::g_Engine->AddRefHandle(m_EngineIndex);
            m_LoadCount += 1;
            return true;
        }
        return CRootArchetype::Load();
    }

    void CMunitionArchetype::FreeResources()
    {
        // FUN_062f7580: without a DA_archetype release the BEAM_ARCH reference when held.
        // Otherwise Root::free_resources, inlined in retail.
        if (m_DAArchetype.m_Value[0] == '\0')
        {
            if (m_EngineIndex != -1)
            {
                DALib::g_Engine->ReleaseHandle(m_EngineIndex);
                m_EngineIndex = -1;
            }
            CliObjFreeResources(m_Companion);
            return;
        }
        CRootArchetype::FreeResources();
    }

    void CMunitionArchetype::Redefine(CRootArchetype const& other)
    {
        CProjectileArchetype::Redefine(other);
        CMunitionArchetype const* donor = static_cast<CMunitionArchetype const*>(&other);
        if (donor->m_HullDamage != m_HullDamage)
            m_HullDamage = donor->m_HullDamage;
        if (donor->m_EnergyDamage != m_EnergyDamage)
            m_EnergyDamage = donor->m_EnergyDamage;
        if (donor->m_WeaponType.m_ID != m_WeaponType.m_ID)
            m_WeaponType.m_ID = donor->m_WeaponType.m_ID;
        if (donor->m_Motor.m_ID != m_Motor.m_ID)
            m_Motor.m_ID = donor->m_Motor.m_ID;
        if (donor->m_TimeToLock != m_TimeToLock)
            m_TimeToLock = donor->m_TimeToLock;
        if (donor->m_SeekerRange != m_SeekerRange)
            m_SeekerRange = donor->m_SeekerRange;
        if (donor->m_SeekerFovCos != m_SeekerFovCos)
            m_SeekerFovCos = donor->m_SeekerFovCos;
        if (donor->m_MaxAngularVelocity != m_MaxAngularVelocity)
            m_MaxAngularVelocity = donor->m_MaxAngularVelocity;
    }

    AClassType CMunitionArchetype::GetClassType() const
    {
        return A_CLASS_MUNITION;
    }

    // Retail 0xc9a0, folded with Ship::get_class_type / Mine::get_hp_type /
    // CounterMeasure::get_hp_type. Distinct from the HpType field (+0xa8), which
    // Gun::get_hp_type() reads directly off a linked Munition record.
    HPAttachmentType CMunitionArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    // Retail 0626f3e0, used by the "inherit=" donor copy. No self test.
    CMunitionArchetype& CMunitionArchetype::operator=(CMunitionArchetype const& other)
    {
        CProjectileArchetype::operator=(other);
        m_HullDamage = other.m_HullDamage;
        m_EnergyDamage = other.m_EnergyDamage;
        m_WeaponType = other.m_WeaponType;
        m_Motor = other.m_Motor;
        m_Seeker = other.m_Seeker;
        m_TimeToLock = other.m_TimeToLock;
        m_SeekerRange = other.m_SeekerRange;
        m_SeekerFovCos = other.m_SeekerFovCos;
        m_MaxAngularVelocity = other.m_MaxAngularVelocity;
        m_DetonationDistSq = other.m_DetonationDistSq;
        m_HPType = other.m_HPType;
        m_CruiseDisruptor = other.m_CruiseDisruptor;
        return *this;
    }

    CMineArchetype::CMineArchetype(ICliObj* inCompanion)
        : CProjectileArchetype(inCompanion)
        , m_LinearDrag(0.0f)
        , m_DetonationDist(0.0f)
        , m_SeekDist(0.0f)
        , m_Acceleration(-1.0f)
        , m_TopSpeed(40.0f)
    {
        m_RequiresAmmo = true;
        m_ObjectType = OBJ_MINE;
    }

    bool CMineArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("linear_drag"))
        {
            m_LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("detonation_dist"))
        {
            m_DetonationDist = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seek_dist"))
        {
            m_SeekDist = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("acceleration"))
        {
            m_Acceleration = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("top_speed"))
        {
            m_TopSpeed = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CMineArchetype::Redefine(CRootArchetype const& other)
    {
        CProjectileArchetype::Redefine(other);
        CMineArchetype const* donor = static_cast<CMineArchetype const*>(&other);
        if (donor->m_LinearDrag != m_LinearDrag)
            m_LinearDrag = donor->m_LinearDrag;
        if (donor->m_DetonationDist != m_DetonationDist)
            m_DetonationDist = donor->m_DetonationDist;
        if (donor->m_SeekDist != m_SeekDist)
            m_SeekDist = donor->m_SeekDist;
        if (donor->m_TopSpeed != m_TopSpeed)
            m_TopSpeed = donor->m_TopSpeed;
        if (donor->m_Acceleration != m_Acceleration)
            m_Acceleration = donor->m_Acceleration;
    }

    AClassType CMineArchetype::GetClassType() const
    {
        return A_CLASS_MINE;
    }

    HPAttachmentType CMineArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    // Retail 0626f5f0, used by the "inherit=" donor copy. No self test.
    CMineArchetype& CMineArchetype::operator=(CMineArchetype const& other)
    {
        CProjectileArchetype::operator=(other);
        m_LinearDrag = other.m_LinearDrag;
        m_DetonationDist = other.m_DetonationDist;
        m_SeekDist = other.m_SeekDist;
        m_Acceleration = other.m_Acceleration;
        m_TopSpeed = other.m_TopSpeed;
        return *this;
    }

    CCounterMeasureArchetype::CCounterMeasureArchetype(ICliObj* inCompanion)
        : CProjectileArchetype(inCompanion)
        , m_LinearDrag(0.0f)
        , m_Range(0.0f)
        , m_DiversionPctg(0)
    {
        m_RequiresAmmo = true;
    }

    bool CCounterMeasureArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("linear_drag"))
        {
            m_LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("range"))
        {
            m_Range = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("diversion_pctg"))
        {
            // _ftol on the unrounded value.
            m_DiversionPctg = (int)reader.ValueNum(0);
            return true;
        }

        return false;
    }

    void CCounterMeasureArchetype::Redefine(CRootArchetype const& other)
    {
        CProjectileArchetype::Redefine(other);
        CCounterMeasureArchetype const* donor = static_cast<CCounterMeasureArchetype const*>(&other);
        if (donor->m_LinearDrag != m_LinearDrag)
            m_LinearDrag = donor->m_LinearDrag;
        if (donor->m_Range != m_Range)
            m_Range = donor->m_Range;
        if (donor->m_DiversionPctg != m_DiversionPctg)
            m_DiversionPctg = donor->m_DiversionPctg;
    }

    AClassType CCounterMeasureArchetype::GetClassType() const
    {
        return A_CLASS_COUNTER_MEASURE;
    }

    // Retail 0626f790, used by the "inherit=" donor copy. No self test.
    CCounterMeasureArchetype& CCounterMeasureArchetype::operator=(CCounterMeasureArchetype const& other)
    {
        CProjectileArchetype::operator=(other);
        m_LinearDrag = other.m_LinearDrag;
        m_Range = other.m_Range;
        m_DiversionPctg = other.m_DiversionPctg;
        return *this;
    }

    HPAttachmentType CCounterMeasureArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    // Common.dll.c 0x96910. Memoized in m_RangeCached/m_CachedMunitionRange (Gun+0xcc/+0xd0).
    // No motor: range = Munition::Lifetime * m_MuzzleVelocity. With a motor: delay-phase coast
    // + accelerated burn distance + post-burn coast at the burned-up-to velocity.
    float CGunArchetype::GetMunitionRange() const
    {
        if (m_RangeCached)
            return m_CachedMunitionRange;

        m_CachedMunitionRange = 0.0f;

        CEquipmentArchetype* found = g_EquipmentDB.Get(m_ProjectileArchetype.m_ID);
        if (found == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Gun::get_munition_range() failed: Couldn't find [Munition] %s for [Gun] %s",
                  g_ArchetypeSource, 0xd2d, m_ProjectileArchetype.GetString(), m_Nickname.GetString());
            return m_CachedMunitionRange;
        }

        CMunitionArchetype* muni = static_cast<CMunitionArchetype*>(found);
        if (muni->m_Motor.IsEmpty())
        {
            m_CachedMunitionRange = muni->m_Lifetime * m_MuzzleVelocity;
            m_RangeCached = true;
            return m_CachedMunitionRange;
        }

        MotorData const* motor = g_MotorDB.Get(muni->m_Motor.m_ID);
        if (motor == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Gun::get_munition_range() failed: Couldn't find [Motor] %s for [Munition] %s for [Gun] %s",
                  g_ArchetypeSource, 0xd25, muni->m_Motor.GetString(), m_ProjectileArchetype.GetString(),
                  m_Nickname.GetString());
            return m_CachedMunitionRange;
        }

        // The whole sum stays unrounded in retail's operation order (the intermediate stores
        // into +0xd0 are overwritten); only the final value is rounded.
        double const mv = m_MuzzleVelocity;
        double const burnTime = motor->m_Lifetime;
        double const accel = motor->m_Accel;
        double sum = motor->m_Delay * mv;
        sum = sum + burnTime * burnTime * accel * 0.5;
        sum = sum + mv * burnTime;
        double const postBurn = (muni->m_Lifetime - burnTime) * (burnTime * accel + mv);
        m_CachedMunitionRange = (float)(postBurn + sum);
        m_RangeCached = true;
        return m_CachedMunitionRange;
    }

    int CGunArchetype::GetNumberOfHPTypes() const
    {
        // 0x968a0: falls back to 0x17 (the built-in table's real entries) when the custom
        // hp_gun_type list is empty.
        int count = (m_HPGunTypesBegin != nullptr)
                        ? (int)(m_HPGunTypesEnd - m_HPGunTypesBegin)
                        : 0;
        return count != 0 ? count : 0x17;
    }
}
