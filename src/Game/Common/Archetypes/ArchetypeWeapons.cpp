// The weapon archetypes: Launcher, Gun, MineDropper, CounterMeasureDropper, Projectile, Munition,
// Mine and CounterMeasure.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "Common/Explosion.h"
#include "ArchetypeInternal.h"

#include "Common/Object.h"
#include "Common/Fuse.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "Math/X87Trig.h"

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <set>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace Archetype
{
    // Helpers local to this file.
    namespace
    {
        unsigned LookupHPType(char const* name)
        {
            unsigned value = HP_TYPE_GUN;
            if (TryLookupHPType(name, &value))
                return value;
            return HP_TYPE_GUN;
        }

        // The guns CGunArchetype::GetHPType has reported a missing projectile for.
        std::set<unsigned> g_ReportedGunsWithoutProjectile;
    } // namespace

    // Retail: 0x062f6f90
    CEquipmentArchetype* CProjectileArchetype::GetLootAppearance()
    {
        if (LootAppearance != nullptr)
            return LootAppearance;
        return this;
    }

    CLauncherArchetype::CLauncherArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
        , DamagePerFire(0.0f)
        , PowerUsage(0.0f)
        , RefireDelay(0.0f)
        , MuzzleVelocity(0.0f)
    {
        ProjectileArchetype.Clear();
        UseAnimation.Clear();
    }

    bool CLauncherArchetype::Read(INIReader& reader)
    {
        if (CAttachedEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("damage_per_fire"))
        {
            DamagePerFire = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("power_usage"))
        {
            PowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("refire_delay"))
        {
            RefireDelay = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("muzzle_velocity"))
        {
            MuzzleVelocity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("projectile_archetype"))
        {
            ProjectileArchetype.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("use_animation"))
        {
            UseAnimation.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        return false;
    }

    void CLauncherArchetype::Redefine(CRootArchetype const& other)
    {
        CAttachedEquipmentArchetype::Redefine(other);
        CLauncherArchetype const* donor = static_cast<CLauncherArchetype const*>(&other);
        if (donor->PowerUsage != PowerUsage)
            PowerUsage = donor->PowerUsage;
        if (donor->MuzzleVelocity != MuzzleVelocity)
            MuzzleVelocity = donor->MuzzleVelocity;
        if (donor->ProjectileArchetype.ID != ProjectileArchetype.ID)
            ProjectileArchetype.ID = donor->ProjectileArchetype.ID;
        if (donor->RefireDelay != RefireDelay)
            RefireDelay = donor->RefireDelay;
    }

    AClassType CLauncherArchetype::GetClassType() const
    {
        return A_CLASS_LAUNCHER;
    }

    // No self test.
    // Retail: 0x0626e8d0
    CLauncherArchetype& CLauncherArchetype::operator=(CLauncherArchetype const& other)
    {
        CAttachedEquipmentArchetype::operator=(other);
        DamagePerFire = other.DamagePerFire;
        PowerUsage = other.PowerUsage;
        RefireDelay = other.RefireDelay;
        MuzzleVelocity = other.MuzzleVelocity;
        ProjectileArchetype = other.ProjectileArchetype;
        UseAnimation = other.UseAnimation;
        return *this;
    }

    CGunArchetype::CGunArchetype(ICliObj* inCompanion)
        : CLauncherArchetype(inCompanion)
        , DispersionAngle(0.0f)
        , TurnRate(0.2617994f)  // 15 degrees in radians
        , AzimuthMin(0.0f)
        , AzimuthMax(0.0f)
        , ElevationMin(0.0f)
        , ElevationMax(0.0f)
        , AzimuthValid(false)
        , ElevationValid(false)
        , AutoTurret(false)
        , HPGunTypesBegin(nullptr)
        , HPGunTypesEnd(nullptr)
        , HPGunTypesCap(nullptr)
        , RangeCached(false)
        , CachedMunitionRange(0.0f)
    {
        HPGunTypesAllocator = 0;
    }

    // Retail: 0x0626ea00
    CGunArchetype::CGunArchetype(CGunArchetype const& other)
        : CLauncherArchetype(other)
        , DispersionAngle(other.DispersionAngle)
        , TurnRate(other.TurnRate)
        , AzimuthMin(other.AzimuthMin)
        , AzimuthMax(other.AzimuthMax)
        , ElevationMin(other.ElevationMin)
        , ElevationMax(other.ElevationMax)
        , AzimuthValid(other.AzimuthValid)
        , ElevationValid(other.ElevationValid)
        , AutoTurret(other.AutoTurret)
        , RangeCached(other.RangeCached)
        , CachedMunitionRange(other.CachedMunitionRange)
    {
        // The allocator byte is copied, then the array.
        HPGunTypesAllocator = other.HPGunTypesAllocator;
        CopyConstructHPTypes(HPGunTypesBegin, HPGunTypesEnd, HPGunTypesCap,
                             other.HPGunTypesBegin, other.HPGunTypesEnd);
    }

    // Retail: 0x0626ebe0
    CGunArchetype& CGunArchetype::operator=(CGunArchetype const& other)
    {
        // No self test except around the array; HPGunTypesAllocator is not copied.
        CEquipmentArchetype::operator=(other);
        SeparationExplosion = other.SeparationExplosion;
        DebrisType = other.DebrisType;
        ChildImpulse = other.ChildImpulse;
        ParentImpulse = other.ParentImpulse;
        HPChild = other.HPChild;
        Toughness = other.Toughness;
        DamagePerFire = other.DamagePerFire;
        PowerUsage = other.PowerUsage;
        RefireDelay = other.RefireDelay;
        MuzzleVelocity = other.MuzzleVelocity;
        ProjectileArchetype = other.ProjectileArchetype;
        UseAnimation = other.UseAnimation;
        DispersionAngle = other.DispersionAngle;
        TurnRate = other.TurnRate;
        AzimuthMin = other.AzimuthMin;
        AzimuthMax = other.AzimuthMax;
        ElevationMin = other.ElevationMin;
        ElevationMax = other.ElevationMax;
        AzimuthValid = other.AzimuthValid;
        ElevationValid = other.ElevationValid;
        AutoTurret = other.AutoTurret;
        if (this != &other)
        {
            AssignHPTypes(HPGunTypesBegin, HPGunTypesEnd, HPGunTypesCap,
                          other.HPGunTypesBegin, other.HPGunTypesEnd);
        }
        RangeCached = other.RangeCached;
        CachedMunitionRange = other.CachedMunitionRange;
        return *this;
    }

    // Retail: 0x0626ee50
    CGunArchetype::~CGunArchetype()
    {
        // Frees the hp-type array before the base destructors run.
        free(HPGunTypesBegin);
        HPGunTypesBegin = nullptr;
        HPGunTypesEnd = nullptr;
        HPGunTypesCap = nullptr;
    }

    // Helpers local to this file.
    namespace
    {
        // The hp_gun_type push, the original's vector<unsigned> push_back: when full it grows by
        // the current size (by 1 when empty or below 2), else it appends in place. Mirrors
        // PushShieldHPType in ArchetypeEquipment.cpp.
        void PushGunHPType(CGunArchetype& weapon, unsigned value)
        {
            if (weapon.HPGunTypesEnd == weapon.HPGunTypesCap)
            {
                unsigned oldSize = weapon.HPGunTypesBegin != nullptr
                                       ? (unsigned)(weapon.HPGunTypesEnd - weapon.HPGunTypesBegin)
                                       : 0;
                unsigned growth = (weapon.HPGunTypesBegin == nullptr || oldSize < 2) ? 1 : oldSize;
                unsigned newCount = oldSize + growth;
                unsigned* newBuf = static_cast<unsigned*>(malloc(newCount * sizeof(unsigned)));
                if (weapon.HPGunTypesBegin != nullptr)
                    memcpy(newBuf, weapon.HPGunTypesBegin, oldSize * sizeof(unsigned));
                newBuf[oldSize] = value;
                free(weapon.HPGunTypesBegin);
                weapon.HPGunTypesBegin = newBuf;
                weapon.HPGunTypesEnd = newBuf + oldSize + 1;
                weapon.HPGunTypesCap = newBuf + newCount;
            }
            else
            {
                *weapon.HPGunTypesEnd = value;
                weapon.HPGunTypesEnd += 1;
            }
        }
    } // namespace

    // Retail: 0x062f63d0
    bool CGunArchetype::Read(INIReader& reader)
    {
        if (CLauncherArchetype::Read(reader))
            return true;

        if (reader.IsValue("dispersion_angle"))
        {
            // The float degree-to-radian factor times the unrounded value, rounded once.
            DispersionAngle = (float)(reader.ValueNum(0) * (double)0.017453292f);
            return true;
        }

        if (reader.IsValue("auto_turret"))
        {
            AutoTurret = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("turn_rate"))
        {
            // Same as dispersion_angle.
            TurnRate = (float)(reader.ValueNum(0) * (double)0.017453292f);
            return true;
        }

        if (reader.IsValue("gun_azimuth"))
        {
            // The stored max is rounded, but the difference is taken on the unrounded value and
            // stays unrounded; a span in [1, 360] (unordered included) sets the flag.
            AzimuthMin = reader.GetValueFloat(0);
            double const maxRaw = reader.ValueNum(1);
            AzimuthMax = (float)maxRaw;
            double delta = maxRaw - AzimuthMin;
            if (!(delta < 0.0) && !(delta > 360.0) && !(delta < 1.0))
                AzimuthValid = true;
            return true;
        }

        if (reader.IsValue("gun_elevation"))
        {
            // Same tests as gun_azimuth.
            ElevationMin = reader.GetValueFloat(0);
            double const maxRaw = reader.ValueNum(1);
            ElevationMax = (float)maxRaw;
            double delta = maxRaw - ElevationMin;
            if (!(delta < 0.0) && !(delta > 360.0) && !(delta < 1.0))
                ElevationValid = true;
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
        if (donor->DispersionAngle != DispersionAngle)
            DispersionAngle = donor->DispersionAngle;
        if (donor->TurnRate != TurnRate)
            TurnRate = donor->TurnRate;
    }

    // Turret guns report HP_TYPE_TURRET; otherwise, if a projectile archetype is linked, it is
    // looked up in g_EquipmentDB and the linked munition's HPType field is returned (its
    // GetHPType() is not called). A gun whose projectile does not exist fits no hardpoint
    // (HP_TYPE_NONE); the silent lookup keeps the log to one line per gun.
    // Retail: 0x062f67f0
    HPAttachmentType CGunArchetype::GetHPType() const
    {
        if (AutoTurret)
            return HP_TYPE_TURRET;
        if (ProjectileArchetype.IsEmpty())
            return HP_TYPE_NONE;
        CEquipmentArchetype* found = g_EquipmentDB.Find(ProjectileArchetype.ID);
        if (found == nullptr)
        {
            if (g_ReportedGunsWithoutProjectile.insert(Nickname.ID).second)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: [Gun] 0x%08x names projectile_archetype 0x%08x, which "
                      "does not exist; the gun fits no hardpoint\n",
                      g_ArchetypeSource, __LINE__, Nickname.ID, ProjectileArchetype.ID);
            }
            return HP_TYPE_NONE;
        }
        return (HPAttachmentType)(static_cast<CMunitionArchetype*>(found))->HPType;
    }

    HPAttachmentType CGunArchetype::GetHPTypeByIndex(int index) const
    {
        // The default table, used only when the hp_gun_type list is empty.
        static HPAttachmentType const EMPTY_GUN_HP_TYPES[24] = {
            HP_TYPE_GUN,            HP_TYPE_GUN_SPECIAL1,    HP_TYPE_GUN_SPECIAL2,    HP_TYPE_GUN_SPECIAL3,
            HP_TYPE_GUN_SPECIAL4,    HP_TYPE_GUN_SPECIAL5,    HP_TYPE_GUN_SPECIAL6,    HP_TYPE_GUN_SPECIAL7,
            HP_TYPE_GUN_SPECIAL8,    HP_TYPE_GUN_SPECIAL9,    HP_TYPE_GUN_SPECIAL10,   HP_TYPE_TURRET_SPECIAL1,
            HP_TYPE_TURRET_SPECIAL2, HP_TYPE_TURRET_SPECIAL3, HP_TYPE_TURRET_SPECIAL4, HP_TYPE_TURRET_SPECIAL5,
            HP_TYPE_TURRET_SPECIAL6, HP_TYPE_TURRET_SPECIAL7, HP_TYPE_TURRET_SPECIAL8, HP_TYPE_TURRET_SPECIAL9,
            HP_TYPE_TURRET_SPECIAL10, HP_TYPE_TORPEDO_SPECIAL1, HP_TYPE_TORPEDO_SPECIAL2,
            HP_TYPE_NONE};

        unsigned count = (HPGunTypesBegin != nullptr)
                             ? (unsigned)(HPGunTypesEnd - HPGunTypesBegin)
                             : 0;
        if (count == 0)
        {
            if (index >= 0 && index < 24)
                return EMPTY_GUN_HP_TYPES[index];
            return HP_TYPE_NONE;
        }
        // The original also accepts index == count and reads the value past the end; here it
        // answers HP_TYPE_NONE, as for every other out-of-range index.
        if (index >= 0 && (unsigned)index < count)
            return (HPAttachmentType)HPGunTypesBegin[index];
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

    // Retail: 0x0626d450
    HPAttachmentType CMineDropperArchetype::GetHPType() const
    {
        return HP_TYPE_MINE_DROPPER;
    }

    CCounterMeasureDropperArchetype::CCounterMeasureDropperArchetype(ICliObj* inCompanion)
        : CLauncherArchetype(inCompanion)
        , AIRangeSq(0.0f)
    {
    }

    // Retail: 0x062f6cd0
    bool CCounterMeasureDropperArchetype::Read(INIReader& reader)
    {
        if (CLauncherArchetype::Read(reader))
            return true;

        if (!reader.IsValue("ai_range"))
            return false;

        // The unrounded value is squared, then rounded once.
        double range = reader.ValueNum(0);
        AIRangeSq = (float)(range * range);
        return true;
    }

    // Retail: 0x062f6d20
    void CCounterMeasureDropperArchetype::Redefine(CRootArchetype const& other)
    {
        CLauncherArchetype::Redefine(other);
        CCounterMeasureDropperArchetype const* donor = static_cast<CCounterMeasureDropperArchetype const*>(&other);
        if (donor->AIRangeSq != AIRangeSq)
            AIRangeSq = donor->AIRangeSq;
    }

    AClassType CCounterMeasureDropperArchetype::GetClassType() const
    {
        return A_CLASS_COUNTER_MEASURE_DROPPER;
    }

    // Retail: 0x0626db50
    HPAttachmentType CCounterMeasureDropperArchetype::GetHPType() const
    {
        return HP_TYPE_COUNTERMEASURE_DROPPER;
    }

    CProjectileArchetype::CProjectileArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , Lifetime(0.0f)
        , OwnerSafeTime(-1.0f)
        , RequiresAmmo(false)
        , ForceGunOri(false)
        , LootAppearance(nullptr)
    {
    }

    bool CProjectileArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("lifetime"))
        {
            Lifetime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("owner_safe_time"))
        {
            OwnerSafeTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("requires_ammo"))
        {
            RequiresAmmo = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("force_gun_ori"))
        {
            ForceGunOri = reader.GetValueBool(0);
            return true;
        }

        return ReadLootAppearance(reader, LootAppearance);
    }

    void CProjectileArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CProjectileArchetype const* donor = static_cast<CProjectileArchetype const*>(&other);
        if (donor->Lifetime != Lifetime)
            Lifetime = donor->Lifetime;
        if (donor->OwnerSafeTime != OwnerSafeTime)
            OwnerSafeTime = donor->OwnerSafeTime;
        if (donor->RequiresAmmo != RequiresAmmo)
            RequiresAmmo = donor->RequiresAmmo;
        if (donor->ForceGunOri != ForceGunOri)
            ForceGunOri = donor->ForceGunOri;
    }

    AClassType CProjectileArchetype::GetClassType() const
    {
        return A_CLASS_PROJECTILE;
    }

    // The "inherit=" donor copy never calls it directly (in the original, the
    // CMunitionArchetype, CMineArchetype and CCounterMeasureArchetype operator= inline the same
    // copy). No self test.
    // Retail: 0x0626f250
    CProjectileArchetype& CProjectileArchetype::operator=(CProjectileArchetype const& other)
    {
        CEquipmentArchetype::operator=(other);
        Lifetime = other.Lifetime;
        OwnerSafeTime = other.OwnerSafeTime;
        RequiresAmmo = other.RequiresAmmo;
        ForceGunOri = other.ForceGunOri;
        LootAppearance = other.LootAppearance;
        return *this;
    }

    CMunitionArchetype::CMunitionArchetype(ICliObj* inCompanion)
        : CProjectileArchetype(inCompanion)
        , HullDamage(0.0f)
        , EnergyDamage(0.0f)
        , Seeker(SEEKER_NONE)
        , TimeToLock(0.0f)
        , SeekerRange(0.0f)
        , SeekerFovCos(1.0f)
        , MaxAngularVelocity(100.0f)
        , DetonationDistSq(0.0f)
        , HPType(HP_TYPE_GUN)
        , CruiseDisruptor(false)
    {
        WeaponType.Clear();
        Motor.Clear();
        ObjectType = OBJ_BULLET;
    }

    bool CMunitionArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("damage") || reader.IsValue("hull_damage"))
        {
            HullDamage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("energy_damage"))
        {
            EnergyDamage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("weapon_type"))
        {
            WeaponType.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("motor"))
        {
            Motor.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("seeker"))
        {
            // DACOM.DLL stricmp.
            char const* kind = reader.GetValueString();
            if (CallDacomStricmp("dumb", kind) == 0)
                Seeker = SEEKER_DUMB;
            else if (CallDacomStricmp("lock", kind) == 0)
                Seeker = SEEKER_LOCK;
            else
                Seeker = SEEKER_NONE;

            if (Seeker != SEEKER_NONE)
                ObjectType = OBJ_GUIDED;
            else
                ObjectType = OBJ_BULLET;
            return true;
        }

        if (reader.IsValue("time_to_lock"))
        {
            TimeToLock = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seeker_range"))
        {
            SeekerRange = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seeker_fov_deg"))
        {
            // The unrounded value times the float degrees-to-radians constant, then the x87
            // cosine, rounded once.
            double deg = reader.ValueNum(0);
            SeekerFovCos = X87CosF(deg * (double)0.017453292f);
            return true;
        }

        if (reader.IsValue("max_angular_velocity"))
        {
            MaxAngularVelocity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("detonation_dist"))
        {
            // The unrounded value squared.
            double dist = reader.ValueNum(0);
            DetonationDistSq = (float)(dist * dist);
            return true;
        }

        if (reader.IsValue("hp_type"))
        {
            HPType = LookupHPType(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("cruise_disruptor"))
        {
            CruiseDisruptor = reader.GetValueBool(0);
            return true;
        }

        return false;
    }

    long CMunitionArchetype::s_BeamArchIndex = -1;

    // Called from the LoadEquipment tail and Archetype::Free, which need the protected static.
    void CMunitionArchetype::LoadBeamArchIdx()
    {
        // The result is stored as is. No engine test.
        if (s_BeamArchIndex != -1)
            return;

        EngineArchetypeName name;
        name.Name = "BEAM_ARCH";
        name.CRC = DACOM_CRC::GetCRC32("BEAM_ARCH");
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

    // Retail: 0x062f7450
    bool CMunitionArchetype::Load()
    {
        // Without a DA_archetype it takes the shared BEAM_ARCH handle and AddRefs it
        // unconditionally (even while it is still -1). Otherwise CRootArchetype::Load, which the
        // original inlines.
        if (DAArchetype.Value[0] == '\0')
        {
            EngineIndex = s_BeamArchIndex;
            DALib::g_Engine->AddRefHandle(EngineIndex);
            LoadCount += 1;
            return true;
        }
        return CRootArchetype::Load();
    }

    // Retail: 0x062f7580
    void CMunitionArchetype::FreeResources()
    {
        // Without a DA_archetype it releases the BEAM_ARCH reference when held. Otherwise
        // CRootArchetype::FreeResources, which the original inlines.
        if (DAArchetype.Value[0] == '\0')
        {
            if (EngineIndex != -1)
            {
                DALib::g_Engine->ReleaseHandle(EngineIndex);
                EngineIndex = -1;
            }
            CliObjFreeResources(Companion);
            return;
        }
        CRootArchetype::FreeResources();
    }

    void CMunitionArchetype::Redefine(CRootArchetype const& other)
    {
        CProjectileArchetype::Redefine(other);
        CMunitionArchetype const* donor = static_cast<CMunitionArchetype const*>(&other);
        if (donor->HullDamage != HullDamage)
            HullDamage = donor->HullDamage;
        if (donor->EnergyDamage != EnergyDamage)
            EnergyDamage = donor->EnergyDamage;
        if (donor->WeaponType.ID != WeaponType.ID)
            WeaponType.ID = donor->WeaponType.ID;
        if (donor->Motor.ID != Motor.ID)
            Motor.ID = donor->Motor.ID;
        if (donor->TimeToLock != TimeToLock)
            TimeToLock = donor->TimeToLock;
        if (donor->SeekerRange != SeekerRange)
            SeekerRange = donor->SeekerRange;
        if (donor->SeekerFovCos != SeekerFovCos)
            SeekerFovCos = donor->SeekerFovCos;
        if (donor->MaxAngularVelocity != MaxAngularVelocity)
            MaxAngularVelocity = donor->MaxAngularVelocity;
    }

    AClassType CMunitionArchetype::GetClassType() const
    {
        return A_CLASS_MUNITION;
    }

    // Distinct from the HPType field, which CGunArchetype::GetHPType() reads directly off a
    // linked munition.
    // Retail: 0x0626c9a0
    HPAttachmentType CMunitionArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    // Used by the "inherit=" donor copy. No self test.
    // Retail: 0x0626f3e0
    CMunitionArchetype& CMunitionArchetype::operator=(CMunitionArchetype const& other)
    {
        CProjectileArchetype::operator=(other);
        HullDamage = other.HullDamage;
        EnergyDamage = other.EnergyDamage;
        WeaponType = other.WeaponType;
        Motor = other.Motor;
        Seeker = other.Seeker;
        TimeToLock = other.TimeToLock;
        SeekerRange = other.SeekerRange;
        SeekerFovCos = other.SeekerFovCos;
        MaxAngularVelocity = other.MaxAngularVelocity;
        DetonationDistSq = other.DetonationDistSq;
        HPType = other.HPType;
        CruiseDisruptor = other.CruiseDisruptor;
        return *this;
    }

    CMineArchetype::CMineArchetype(ICliObj* inCompanion)
        : CProjectileArchetype(inCompanion)
        , LinearDrag(0.0f)
        , DetonationDist(0.0f)
        , SeekDist(0.0f)
        , Acceleration(-1.0f)
        , TopSpeed(40.0f)
    {
        RequiresAmmo = true;
        ObjectType = OBJ_MINE;
    }

    bool CMineArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("linear_drag"))
        {
            LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("detonation_dist"))
        {
            DetonationDist = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seek_dist"))
        {
            SeekDist = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("acceleration"))
        {
            Acceleration = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("top_speed"))
        {
            TopSpeed = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CMineArchetype::Redefine(CRootArchetype const& other)
    {
        CProjectileArchetype::Redefine(other);
        CMineArchetype const* donor = static_cast<CMineArchetype const*>(&other);
        if (donor->LinearDrag != LinearDrag)
            LinearDrag = donor->LinearDrag;
        if (donor->DetonationDist != DetonationDist)
            DetonationDist = donor->DetonationDist;
        if (donor->SeekDist != SeekDist)
            SeekDist = donor->SeekDist;
        if (donor->TopSpeed != TopSpeed)
            TopSpeed = donor->TopSpeed;
        if (donor->Acceleration != Acceleration)
            Acceleration = donor->Acceleration;
    }

    AClassType CMineArchetype::GetClassType() const
    {
        return A_CLASS_MINE;
    }

    // Retail: 0x0626c9a0
    HPAttachmentType CMineArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    // Used by the "inherit=" donor copy. No self test.
    // Retail: 0x0626f5f0
    CMineArchetype& CMineArchetype::operator=(CMineArchetype const& other)
    {
        CProjectileArchetype::operator=(other);
        LinearDrag = other.LinearDrag;
        DetonationDist = other.DetonationDist;
        SeekDist = other.SeekDist;
        Acceleration = other.Acceleration;
        TopSpeed = other.TopSpeed;
        return *this;
    }

    CCounterMeasureArchetype::CCounterMeasureArchetype(ICliObj* inCompanion)
        : CProjectileArchetype(inCompanion)
        , LinearDrag(0.0f)
        , Range(0.0f)
        , DiversionPctg(0)
    {
        RequiresAmmo = true;
    }

    bool CCounterMeasureArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("linear_drag"))
        {
            LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("range"))
        {
            Range = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("diversion_pctg"))
        {
            // The unrounded value, truncated.
            DiversionPctg = (int)reader.ValueNum(0);
            return true;
        }

        return false;
    }

    void CCounterMeasureArchetype::Redefine(CRootArchetype const& other)
    {
        CProjectileArchetype::Redefine(other);
        CCounterMeasureArchetype const* donor = static_cast<CCounterMeasureArchetype const*>(&other);
        if (donor->LinearDrag != LinearDrag)
            LinearDrag = donor->LinearDrag;
        if (donor->Range != Range)
            Range = donor->Range;
        if (donor->DiversionPctg != DiversionPctg)
            DiversionPctg = donor->DiversionPctg;
    }

    AClassType CCounterMeasureArchetype::GetClassType() const
    {
        return A_CLASS_COUNTER_MEASURE;
    }

    // Used by the "inherit=" donor copy. No self test.
    // Retail: 0x0626f790
    CCounterMeasureArchetype& CCounterMeasureArchetype::operator=(CCounterMeasureArchetype const& other)
    {
        CProjectileArchetype::operator=(other);
        LinearDrag = other.LinearDrag;
        Range = other.Range;
        DiversionPctg = other.DiversionPctg;
        return *this;
    }

    // Retail: 0x0626c9a0
    HPAttachmentType CCounterMeasureArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    // Memoized in RangeCached / CachedMunitionRange. No motor: range = munition Lifetime *
    // MuzzleVelocity. With a motor: delay-phase coast + accelerated burn distance + post-burn
    // coast at the burned-up-to velocity.
    // Retail: 0x062f6910
    float CGunArchetype::GetMunitionRange() const
    {
        if (RangeCached)
            return CachedMunitionRange;

        CachedMunitionRange = 0.0f;

        CEquipmentArchetype* found = g_EquipmentDB.Get(ProjectileArchetype.ID);
        if (found == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Gun::get_munition_range() failed: Couldn't find [Munition] %s for [Gun] %s",
                  g_ArchetypeSource, 0xd2d, ProjectileArchetype.GetString(), Nickname.GetString());
            return CachedMunitionRange;
        }

        CMunitionArchetype* muni = static_cast<CMunitionArchetype*>(found);
        if (muni->Motor.IsEmpty())
        {
            CachedMunitionRange = muni->Lifetime * MuzzleVelocity;
            RangeCached = true;
            return CachedMunitionRange;
        }

        MotorData const* motor = g_MotorDB.Get(muni->Motor.ID);
        if (motor == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Gun::get_munition_range() failed: Couldn't find [Motor] %s for [Munition] %s for [Gun] %s",
                  g_ArchetypeSource, 0xd25, muni->Motor.GetString(), ProjectileArchetype.GetString(),
                  Nickname.GetString());
            return CachedMunitionRange;
        }

        // The whole sum stays in double, in the original's order of operations; only the final
        // value is rounded to float.
        double const mv = MuzzleVelocity;
        double const burnTime = motor->Lifetime;
        double const accel = motor->Accel;
        double sum = motor->Delay * mv;
        sum = sum + burnTime * burnTime * accel * 0.5;
        sum = sum + mv * burnTime;
        double const postBurn = (muni->Lifetime - burnTime) * (burnTime * accel + mv);
        CachedMunitionRange = (float)(postBurn + sum);
        RangeCached = true;
        return CachedMunitionRange;
    }

    // Retail: 0x062f68a0
    int CGunArchetype::GetNumberOfHPTypes() const
    {
        // Falls back to 23 (the default table's real entries) when the hp_gun_type list is
        // empty.
        int count = (HPGunTypesBegin != nullptr)
                        ? (int)(HPGunTypesEnd - HPGunTypesBegin)
                        : 0;
        return count != 0 ? count : 0x17;
    }
}
