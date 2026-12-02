// The equipment archetypes: Archetype::Equipment and its non-weapon leaves.
//
// Covers AttachedEquipment, Power, Engine, Armor, Shield, ShieldGenerator, Thruster, Scanner,
// Light, Tractor, CargoPod, the FX equipment, RepairDroid, CloakingDevice, Commodity, RepairKit,
// ShieldBattery, TradeLaneEquip and LootCrate. Retail has all archetypes in one translation unit,
// split here by family.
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
        // Shared prefix copy for the "inherit=" donor copy (FUN_062f3ea0): the defaulted
        // Equipment::operator=, which runs Root::operator= first (Companion Release + AddRef,
        // not a raw store) and then the Equipment fields every leaf inlines. FUN_062f3ea0's
        // later Release of the donor Companion only balances because of that AddRef (a raw
        // copy destroys the donor's companion, e.g. light_equip.ini White -> SmallWhite ->
        // MediumWhite). No self test.
        void CopyEquipmentFields(CEquipmentArchetype& dst, CEquipmentArchetype const& src)
        {
            dst.CEquipmentArchetype::operator=(src);
        }
    }

    CEquipmentArchetype::CEquipmentArchetype(ICliObj* inCompanion)
        : CRootArchetype(inCompanion)
        , m_Volume(0.0f)
        , m_UseCount(true)
        , m_UnitsPerContainer(1)
        , m_Lootable(true)
    {
        m_TractoredExplosion.Clear();
        m_HitPts = 1.0f;
    }

    bool CEquipmentArchetype::Read(INIReader& reader)
    {
        if (CRootArchetype::Read(reader))
            return true;

        if (reader.IsValue("inherit"))
        {
            unsigned nicknameID = CreateID(reader.GetValueString());
            CEquipmentArchetype* donor = g_EquipmentDB.Get(nicknameID);
            if (donor != nullptr)
            {
                // FUN_062f3ea0, the donor copy; an immediately-invoked lambda so the port exports
                // no invented name. A dispatch on get_class_type() grouped by memory shape: retail
                // reuses one leaf's operator= for siblings of the same layout. Classes with no
                // case (Root/EqObj/Solar/Ship/Asteroid/DynamicAsteroid, bare Equipment/
                // AttachedEquipment/Projectile, and Armor, 0x22) copy no fields at all, as retail.
                [&](CEquipmentArchetype const& src)
                {
                    if (GetClassType() != src.GetClassType())
                        return;

                    // AddRef + Inherit the own companion from the donor's, with the pre-copy
                    // pointers.
                    ICliObj* ownCompanion = m_Companion;
                    if (ownCompanion != nullptr)
                    {
                        CliObjAddRef(ownCompanion);
                        CliObjInherit(ownCompanion, src.m_Companion);
                    }
                    IDString savedNickname = m_Nickname;

                    switch (GetClassType())
                    {
                    case A_CLASS_LOOT_CRATE:
                    case A_CLASS_ATTACHED_FX:
                        CopyEquipmentFields(*this, src);
                        break;

                    case A_CLASS_CARGO_POD:
                    case A_CLASS_SHIELD:
                        (CAttachedEquipmentArchetype&)*this = (CAttachedEquipmentArchetype const&)src;
                        break;

                    case A_CLASS_COMMODITY:
                    {
                        CopyEquipmentFields(*this, src);
                        CCommodityArchetype& dst = (CCommodityArchetype&)*this;
                        CCommodityArchetype const& leafSrc = (CCommodityArchetype const&)src;
                        dst.m_DecayPerSecond = leafSrc.m_DecayPerSecond;
                        dst.m_LootAppearance = leafSrc.m_LootAppearance;
                        dst.m_PodAppearance = leafSrc.m_PodAppearance;
                        break;
                    }

                    case A_CLASS_POWER:
                    {
                        CopyEquipmentFields(*this, src);
                        CPowerArchetype& dst = (CPowerArchetype&)*this;
                        CPowerArchetype const& leafSrc = (CPowerArchetype const&)src;
                        dst.m_Capacity = leafSrc.m_Capacity;
                        dst.m_ChargeRate = leafSrc.m_ChargeRate;
                        dst.m_ThrustCapacity = leafSrc.m_ThrustCapacity;
                        dst.m_ThrustChargeRate = leafSrc.m_ThrustChargeRate;
                        break;
                    }

                    case A_CLASS_ENGINE:
                    {
                        CopyEquipmentFields(*this, src);
                        CEngineArchetype& dst = (CEngineArchetype&)*this;
                        CEngineArchetype const& leafSrc = (CEngineArchetype const&)src;
                        dst.m_ThrustMultiplier = leafSrc.m_ThrustMultiplier;
                        dst.m_LinearDrag = leafSrc.m_LinearDrag;
                        dst.m_PowerDrawFactor = leafSrc.m_PowerDrawFactor;
                        dst.m_CruisePowerUsage = leafSrc.m_CruisePowerUsage;
                        dst.m_CruiseChargeTime = leafSrc.m_CruiseChargeTime;
                        dst.m_Indestructible = leafSrc.m_Indestructible;
                        dst.m_ReverseFraction = leafSrc.m_ReverseFraction;
                        break;
                    }

                    case A_CLASS_SHIELD_GENERATOR:
                        // ShieldGenerator::operator='s body, inlined in retail.
                        (CShieldGeneratorArchetype&)*this = (CShieldGeneratorArchetype const&)src;
                        break;

                    case A_CLASS_THRUSTER:
                    {
                        (CAttachedEquipmentArchetype&)*this = (CAttachedEquipmentArchetype const&)src;
                        CThrusterArchetype& dst = (CThrusterArchetype&)*this;
                        CThrusterArchetype const& leafSrc = (CThrusterArchetype const&)src;
                        dst.m_PowerUsage = leafSrc.m_PowerUsage;
                        dst.m_MaxThrust = leafSrc.m_MaxThrust;
                        break;
                    }

                    case A_CLASS_LAUNCHER:
                    {
                        // Retail's case 0x10 inlines the copy rather than calling Launcher::operator=;
                        // same result.
                        (CAttachedEquipmentArchetype&)*this = (CAttachedEquipmentArchetype const&)src;
                        CLauncherArchetype& dst = (CLauncherArchetype&)*this;
                        CLauncherArchetype const& leafSrc = (CLauncherArchetype const&)src;
                        dst.m_DamagePerFire = leafSrc.m_DamagePerFire;
                        dst.m_PowerUsage = leafSrc.m_PowerUsage;
                        dst.m_RefireDelay = leafSrc.m_RefireDelay;
                        dst.m_MuzzleVelocity = leafSrc.m_MuzzleVelocity;
                        dst.m_ProjectileArchetype = leafSrc.m_ProjectileArchetype;
                        dst.m_UseAnimation = leafSrc.m_UseAnimation;
                        break;
                    }

                    case A_CLASS_GUN:
                        // Gun::operator='s body, inlined in retail.
                        (CGunArchetype&)*this = (CGunArchetype const&)src;
                        break;

                    case A_CLASS_MINE_DROPPER:
                        (CLauncherArchetype&)*this = (CLauncherArchetype const&)src;
                        break;

                    case A_CLASS_COUNTER_MEASURE_DROPPER:
                    {
                        (CLauncherArchetype&)*this = (CLauncherArchetype const&)src;
                        CCounterMeasureDropperArchetype& dst = (CCounterMeasureDropperArchetype&)*this;
                        CCounterMeasureDropperArchetype const& leafSrc = (CCounterMeasureDropperArchetype const&)src;
                        dst.m_AIRangeSq = leafSrc.m_AIRangeSq;
                        break;
                    }

                    case A_CLASS_SCANNER:
                    {
                        CopyEquipmentFields(*this, src);
                        CScannerArchetype& dst = (CScannerArchetype&)*this;
                        CScannerArchetype const& leafSrc = (CScannerArchetype const&)src;
                        dst.m_PowerThreshold = leafSrc.m_PowerThreshold;
                        dst.m_RadarRange = leafSrc.m_RadarRange;
                        dst.m_CargoScanRange = leafSrc.m_CargoScanRange;
                        break;
                    }

                    case A_CLASS_LIGHT:
                    {
                        CopyEquipmentFields(*this, src);
                        CLightArchetype& dst = (CLightArchetype&)*this;
                        CLightArchetype const& leafSrc = (CLightArchetype const&)src;
                        dst.m_AlwaysOn = leafSrc.m_AlwaysOn;
                        dst.m_DockingLight = leafSrc.m_DockingLight;
                        break;
                    }

                    case A_CLASS_TRACTOR:
                    {
                        CopyEquipmentFields(*this, src);
                        CTractorArchetype& dst = (CTractorArchetype&)*this;
                        CTractorArchetype const& leafSrc = (CTractorArchetype const&)src;
                        dst.m_MaxLength = leafSrc.m_MaxLength;
                        dst.m_ReachSpeed = leafSrc.m_ReachSpeed;
                        break;
                    }

                    case A_CLASS_INTERNAL_FX:
                    {
                        CopyEquipmentFields(*this, src);
                        CInternalFXEquipArchetype& dst = (CInternalFXEquipArchetype&)*this;
                        CInternalFXEquipArchetype const& leafSrc = (CInternalFXEquipArchetype const&)src;
                        dst.m_UseAnimation = leafSrc.m_UseAnimation;
                        break;
                    }

                    case A_CLASS_REPAIR_DROID:
                    {
                        CopyEquipmentFields(*this, src);
                        CRepairDroidArchetype& dst = (CRepairDroidArchetype&)*this;
                        CRepairDroidArchetype const& leafSrc = (CRepairDroidArchetype const&)src;
                        dst.m_RepairRate = leafSrc.m_RepairRate;
                        break;
                    }

                    case A_CLASS_REPAIR_KIT:
                    {
                        CopyEquipmentFields(*this, src);
                        CRepairKitArchetype& dst = (CRepairKitArchetype&)*this;
                        CRepairKitArchetype const& leafSrc = (CRepairKitArchetype const&)src;
                        dst.m_LootAppearance = leafSrc.m_LootAppearance;
                        break;
                    }

                    case A_CLASS_SHIELD_BATTERY:
                    {
                        CopyEquipmentFields(*this, src);
                        CShieldBatteryArchetype& dst = (CShieldBatteryArchetype&)*this;
                        CShieldBatteryArchetype const& leafSrc = (CShieldBatteryArchetype const&)src;
                        dst.m_LootAppearance = leafSrc.m_LootAppearance;
                        break;
                    }

                    case A_CLASS_CLOAKING_DEVICE:
                        (CCloakingDeviceArchetype&)*this = (CCloakingDeviceArchetype const&)src;
                        break;

                    case A_CLASS_TRADE_LANE:
                        CopyEquipmentFields(*this, src);
                        break;

                    case A_CLASS_MUNITION:
                        (CMunitionArchetype&)*this = (CMunitionArchetype const&)src;
                        break;

                    case A_CLASS_MINE:
                        (CMineArchetype&)*this = (CMineArchetype const&)src;
                        break;

                    case A_CLASS_COUNTER_MEASURE:
                        (CCounterMeasureArchetype&)*this = (CCounterMeasureArchetype const&)src;
                        break;

                    default:
                        break;
                    }

                    // The shape copy left Companion as the donor with one extra AddRef: drop it
                    // and restore OwnCompanion (whose AddRef above balanced the copy's Release).
                    m_Nickname = savedNickname;
                    CliObjRelease(m_Companion);
                    m_Companion = ownCompanion;
                }(*donor);
                return true;
            }

            // ArchDB::Get() has already dumped an ERROR; retail warns as well.
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: 'inherit' failed. couldn't find %s",
                  g_ArchetypeSource, 0x828, reader.GetValueString());
            return true;
        }

        if (reader.IsValue("use_count"))
        {
            m_UseCount = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("units_per_container"))
        {
            m_UnitsPerContainer = reader.GetValueInt(0);
            return true;
        }

        // Dead in retail too: Root::read already takes "hit_pts".
        if (reader.IsValue("hit_pts"))
        {
            m_HitPts = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("volume"))
        {
            m_Volume = reader.GetValueFloat(0);
            return true;
        }

        // The no-argument get_value_string (the whole value).
        if (reader.IsValue("tractored_explosion"))
        {
            m_TractoredExplosion.m_ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("lootable"))
        {
            m_Lootable = reader.GetValueBool(0);
            return true;
        }

        return false;
    }

    void CEquipmentArchetype::Redefine(CRootArchetype const& other)
    {
        CRootArchetype::Redefine(other);
        CEquipmentArchetype const* donor = static_cast<CEquipmentArchetype const*>(&other);
        if (donor->m_UseCount != m_UseCount)
            m_UseCount = donor->m_UseCount;
        if (donor->m_UnitsPerContainer != m_UnitsPerContainer)
            m_UnitsPerContainer = donor->m_UnitsPerContainer;
        if (donor->m_Volume != m_Volume)
            m_Volume = donor->m_Volume;
        if (donor->m_Lootable != m_Lootable)
            m_Lootable = donor->m_Lootable;
    }

    AClassType CEquipmentArchetype::GetClassType() const
    {
        return A_CLASS_EQUIPMENT;
    }

    // Base default (retail 0xc5390, folded with unrelated "return 0" accessors).
    // Overridden by many leaves; see each subclass for its own constant/logic.
    HPAttachmentType CEquipmentArchetype::GetHPType() const
    {
        return HP_TYPE_NONE;
    }

    // 0x06261260 (ICF-shared).
    CEquipmentArchetype* CEquipmentArchetype::GetLootAppearance()
    {
        return this;
    }

    // 0x06325390 (ICF-shared).
    CCargoPodArchetype* CEquipmentArchetype::GetPodAppearance()
    {
        return nullptr;
    }

    // 0x0629ba00 (ICF-shared).
    bool CEquipmentArchetype::IsAttached() const
    {
        return false;
    }

    // 0x062f4720 (+0x74).
    CEquipmentArchetype* CCommodityArchetype::GetLootAppearance()
    {
        if (m_LootAppearance != nullptr)
            return m_LootAppearance;
        return this;
    }

    // 0x062f4730 (+0x78).
    CCargoPodArchetype* CCommodityArchetype::GetPodAppearance()
    {
        return m_PodAppearance;
    }

    // 0x062f4e30, one body for both classes (both keep the pointer at +0x70).
    CEquipmentArchetype* CRepairKitArchetype::GetLootAppearance()
    {
        if (m_LootAppearance != nullptr)
            return m_LootAppearance;
        return this;
    }

    CEquipmentArchetype* CShieldBatteryArchetype::GetLootAppearance()
    {
        if (m_LootAppearance != nullptr)
            return m_LootAppearance;
        return this;
    }

    CLootCrateArchetype::CLootCrateArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        // Listing 0x94460: m_ObjectType LOOT. LoadEquipment inlines this ctor.
        m_ObjectType = OBJ_LOOT;
    }

    AClassType CLootCrateArchetype::GetClassType() const
    {
        return A_CLASS_LOOT_CRATE;
    }

    CAttachedEquipmentArchetype::CAttachedEquipmentArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_ChildImpulse(0.0f)
        , m_ParentImpulse(0.0f)
        , m_Toughness(0)
    {
        m_SeparationExplosion.Clear();
        m_DebrisType.Clear();
        m_HPChild.Clear();
    }

    bool CAttachedEquipmentArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("separation_explosion"))
        {
            m_SeparationExplosion.m_ID = CreateID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("debris_type"))
        {
            m_DebrisType.m_ID = CreateID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("child_impulse"))
        {
            m_ChildImpulse = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("parent_impulse"))
        {
            m_ParentImpulse = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("HP_child"))
        {
            m_HPChild.m_Value = StringAlloc(reader.GetValueString(0), false);
            return true;
        }

        if (reader.IsValue("toughness"))
        {
            m_Toughness = reader.GetValueInt(0);
            return true;
        }

        return false;
    }

    void CAttachedEquipmentArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CAttachedEquipmentArchetype const* donor = static_cast<CAttachedEquipmentArchetype const*>(&other);
        if (donor->m_SeparationExplosion.m_ID != m_SeparationExplosion.m_ID)
            m_SeparationExplosion.m_ID = donor->m_SeparationExplosion.m_ID;
        if (donor->m_DebrisType.m_ID != m_DebrisType.m_ID)
            m_DebrisType.m_ID = donor->m_DebrisType.m_ID;
        if (donor->m_ChildImpulse != m_ChildImpulse)
            m_ChildImpulse = donor->m_ChildImpulse;
        if (donor->m_ParentImpulse != m_ParentImpulse)
            m_ParentImpulse = donor->m_ParentImpulse;
        if (donor->m_HPChild.m_Value != m_HPChild.m_Value)
            m_HPChild.m_Value = donor->m_HPChild.m_Value;
    }

    AClassType CAttachedEquipmentArchetype::GetClassType() const
    {
        return A_CLASS_ATTACHED_EQUIPMENT;
    }

    bool CAttachedEquipmentArchetype::IsAttached() const
    {
        return true;
    }

    // Retail 0626df50 (also exported as CargoPod / Shield::operator=): Root::operator=, the
    // Equipment shape +0x5c..+0x6c, then dwords +0x70..+0x84. No self test.
    CAttachedEquipmentArchetype& CAttachedEquipmentArchetype::operator=(CAttachedEquipmentArchetype const& other)
    {
        CEquipmentArchetype::operator=(other);
        m_SeparationExplosion = other.m_SeparationExplosion;
        m_DebrisType = other.m_DebrisType;
        m_ChildImpulse = other.m_ChildImpulse;
        m_ParentImpulse = other.m_ParentImpulse;
        m_HPChild = other.m_HPChild;
        m_Toughness = other.m_Toughness;
        return *this;
    }


    CPowerArchetype::CPowerArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_Capacity(0.0f)
        , m_ChargeRate(0.0f)
        , m_ThrustCapacity(0.0f)
        , m_ThrustChargeRate(0.0f)
    {
    }

    bool CPowerArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("capacity"))
        {
            m_Capacity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("charge_rate"))
        {
            m_ChargeRate = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("thrust_capacity"))
        {
            m_ThrustCapacity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("thrust_charge_rate"))
        {
            m_ThrustChargeRate = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CPowerArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CPowerArchetype const* donor = static_cast<CPowerArchetype const*>(&other);
        if (donor->m_Capacity != m_Capacity)
            m_Capacity = donor->m_Capacity;
        if (donor->m_ChargeRate != m_ChargeRate)
            m_ChargeRate = donor->m_ChargeRate;
        if (donor->m_ThrustCapacity != m_ThrustCapacity)
            m_ThrustCapacity = donor->m_ThrustCapacity;
        if (donor->m_ThrustChargeRate != m_ThrustChargeRate)
            m_ThrustChargeRate = donor->m_ThrustChargeRate;
    }

    AClassType CPowerArchetype::GetClassType() const
    {
        return A_CLASS_POWER;
    }

    // Retail 0x71740, folded with Solar::get_class_type and other generic-equipment
    // get_hp_type overrides -- all return the same unnamed constant 2.
    HPAttachmentType CPowerArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    CEngineArchetype::CEngineArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_ThrustMultiplier(0.0f)
        , m_LinearDrag(0.0f)
        , m_PowerDrawFactor(0.0f)
        , m_CruisePowerUsage(0.0f)
        , m_CruiseChargeTime(0.0f)
        , m_Indestructible(false)
        , m_ReverseFraction(0.0f)
    {
        Pad85[0] = 0;
        Pad85[1] = 0;
        Pad85[2] = 0;
    }

    // Common.dll.c 0x950b0.
    bool CEngineArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("power_usage"))
        {
            m_PowerDrawFactor = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cruise_power_usage"))
        {
            m_CruisePowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cruise_charge_time"))
        {
            m_CruiseChargeTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("max_force"))
        {
            m_ThrustMultiplier = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("linear_drag"))
        {
            m_LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("indestructible"))
        {
            m_Indestructible = reader.GetValueBool(0);
            return true;
        }

        if (!reader.IsValue("reverse_fraction"))
            return false;

        m_ReverseFraction = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x951c0.
    void CEngineArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CEngineArchetype const* donor = static_cast<CEngineArchetype const*>(&other);
        if (donor->m_PowerDrawFactor != m_PowerDrawFactor)
            m_PowerDrawFactor = donor->m_PowerDrawFactor;
        if (donor->m_CruisePowerUsage != m_CruisePowerUsage)
            m_CruisePowerUsage = donor->m_CruisePowerUsage;
        if (donor->m_CruiseChargeTime != m_CruiseChargeTime)
            m_CruiseChargeTime = donor->m_CruiseChargeTime;
        if (donor->m_ThrustMultiplier != m_ThrustMultiplier)
            m_ThrustMultiplier = donor->m_ThrustMultiplier;
        if (donor->m_LinearDrag != m_LinearDrag)
            m_LinearDrag = donor->m_LinearDrag;
        if (donor->m_ReverseFraction != m_ReverseFraction)
            m_ReverseFraction = donor->m_ReverseFraction;
    }

    AClassType CEngineArchetype::GetClassType() const
    {
        return A_CLASS_ENGINE;
    }

    HPAttachmentType CEngineArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    CArmorArchetype::CArmorArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_HitPtsScale(1.0f)
    {
    }

    // Common.dll.c 0x952d0.
    bool CArmorArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("hit_pts_scale"))
            return false;

        m_HitPtsScale = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x946f0 -- shared code (Ghidra folds Armor/Commodity/RepairDroid::redefine
    // into one COMDAT since they all just compare-and-copy the float at +0x70).
    void CArmorArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CArmorArchetype const* donor = static_cast<CArmorArchetype const*>(&other);
        if (donor->m_HitPtsScale != m_HitPtsScale)
            m_HitPtsScale = donor->m_HitPtsScale;
    }

    AClassType CArmorArchetype::GetClassType() const
    {
        return A_CLASS_ARMOR;
    }

    HPAttachmentType CArmorArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    // Retail 0626dd20, also used by the "inherit=" donor copy for RepairDroid/RepairKit/
    // ShieldBattery (same Equipment + one-field shape). No self test.
    CArmorArchetype& CArmorArchetype::operator=(CArmorArchetype const& other)
    {
        CEquipmentArchetype::operator=(other);
        m_HitPtsScale = other.m_HitPtsScale;
        return *this;
    }

    CShieldArchetype::CShieldArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
    {
        m_HitPts = 0.0f;
    }

    AClassType CShieldArchetype::GetClassType() const
    {
        return A_CLASS_SHIELD;
    }

    CShieldGeneratorArchetype::CShieldGeneratorArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
        , m_HPType(HP_TYPE_SHIELD_GENERATOR)
        , m_RegenerationRate(0.0f)
        , m_MaxCapacity(0.0f)
        , m_ConstantPowerDraw(0.0f)
        , m_RebuildPowerDraw(0.0f)
        , m_OfflineThreshold(0.0f)
        , m_OfflineRebuildTime(0.0f)
        , m_HPShieldTypesBegin(nullptr)
        , m_HPShieldTypesEnd(nullptr)
        , m_HPShieldTypesCap(nullptr)
    {
        m_ShieldType.Clear();
        memset(m_PadA8, 0, sizeof(m_PadA8));
    }

    CShieldGeneratorArchetype::~CShieldGeneratorArchetype()
    {
        // Common.dll.c 0xe5d0: free the dynamic array living at +0xac before Root's base
        // destructor runs.
        free(m_HPShieldTypesBegin);
        m_HPShieldTypesBegin = nullptr;
        m_HPShieldTypesEnd = nullptr;
        m_HPShieldTypesCap = nullptr;
    }


    CShieldGeneratorArchetype::CShieldGeneratorArchetype(CShieldGeneratorArchetype const& other)
        : CAttachedEquipmentArchetype(other)
        , m_HPType(other.m_HPType)
        , m_ShieldType(other.m_ShieldType)
        , m_RegenerationRate(other.m_RegenerationRate)
        , m_MaxCapacity(other.m_MaxCapacity)
        , m_ConstantPowerDraw(other.m_ConstantPowerDraw)
        , m_RebuildPowerDraw(other.m_RebuildPowerDraw)
        , m_OfflineThreshold(other.m_OfflineThreshold)
        , m_OfflineRebuildTime(other.m_OfflineRebuildTime)
    {
        // Retail 0x0626e240: Root::Root(Other), the Equipment / AttachedEquipment / own
        // scalars (+0x5c..+0xa4) and the allocator byte at +0xa8 copied, then the array.
        memset(m_PadA8, 0, sizeof(m_PadA8));
        m_PadA8[0] = other.m_PadA8[0];
        CopyConstructHPTypes(m_HPShieldTypesBegin, m_HPShieldTypesEnd, m_HPShieldTypesCap,
                             other.m_HPShieldTypesBegin, other.m_HPShieldTypesEnd);
    }

    CShieldGeneratorArchetype& CShieldGeneratorArchetype::operator=(CShieldGeneratorArchetype const& other)
    {
        // Retail 0x0626e3c0: no self test except around the array; +0xa8 is not copied.
        CEquipmentArchetype::operator=(other);
        m_SeparationExplosion = other.m_SeparationExplosion;
        m_DebrisType = other.m_DebrisType;
        m_ChildImpulse = other.m_ChildImpulse;
        m_ParentImpulse = other.m_ParentImpulse;
        m_HPChild = other.m_HPChild;
        m_Toughness = other.m_Toughness;
        m_HPType = other.m_HPType;
        m_ShieldType = other.m_ShieldType;
        m_RegenerationRate = other.m_RegenerationRate;
        m_MaxCapacity = other.m_MaxCapacity;
        m_ConstantPowerDraw = other.m_ConstantPowerDraw;
        m_RebuildPowerDraw = other.m_RebuildPowerDraw;
        m_OfflineThreshold = other.m_OfflineThreshold;
        m_OfflineRebuildTime = other.m_OfflineRebuildTime;
        if (this != &other)
        {
            AssignHPTypes(m_HPShieldTypesBegin, m_HPShieldTypesEnd, m_HPShieldTypesCap,
                          other.m_HPShieldTypesBegin, other.m_HPShieldTypesEnd);
        }
        return *this;
    }

    namespace
    {
        // Common.dll.c 0x95980 hp_shield_type push. VC6 vector<unsigned> push_back: grow by
        // doubling (1 if empty/size<2) when full, else append in place.
        void PushShieldHPType(CShieldGeneratorArchetype& gen, unsigned value)
        {
            if (gen.m_HPShieldTypesEnd == gen.m_HPShieldTypesCap)
            {
                unsigned oldSize = gen.m_HPShieldTypesBegin != nullptr
                                       ? (unsigned)(gen.m_HPShieldTypesEnd - gen.m_HPShieldTypesBegin)
                                       : 0;
                unsigned growth = (gen.m_HPShieldTypesBegin == nullptr || oldSize < 2) ? 1 : oldSize;
                unsigned newCount = oldSize + growth;
                unsigned* newBuf = static_cast<unsigned*>(malloc(newCount * sizeof(unsigned)));
                if (gen.m_HPShieldTypesBegin != nullptr)
                    memcpy(newBuf, gen.m_HPShieldTypesBegin, oldSize * sizeof(unsigned));
                newBuf[oldSize] = value;
                free(gen.m_HPShieldTypesBegin);
                gen.m_HPShieldTypesBegin = newBuf;
                gen.m_HPShieldTypesEnd = newBuf + oldSize + 1;
                gen.m_HPShieldTypesCap = newBuf + newCount;
            }
            else
            {
                *gen.m_HPShieldTypesEnd = value;
                gen.m_HPShieldTypesEnd += 1;
            }
        }
    }

    // Common.dll.c 0x95980.
    bool CShieldGeneratorArchetype::Read(INIReader& reader)
    {
        if (CAttachedEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("hp_type"))
        {
            unsigned value = 0;
            if (!TryLookupHPType(reader.GetValueString(0), &value))
            {
                m_HPType = HP_TYPE_ELITE_SHIELD_GENERATOR;
                return true;
            }
            m_HPType = value;
            return true;
        }

        if (reader.IsValue("shield_type"))
        {
            m_ShieldType.m_ID = CreateID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("regeneration_rate"))
        {
            m_RegenerationRate = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("max_capacity"))
        {
            m_MaxCapacity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("constant_power_draw"))
        {
            m_ConstantPowerDraw = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("rebuild_power_draw"))
        {
            m_RebuildPowerDraw = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("offline_rebuild_time"))
        {
            m_OfflineRebuildTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("offline_threshold"))
        {
            m_OfflineThreshold = reader.GetValueFloat(0);
            return true;
        }

        if (!reader.IsValue("hp_shield_type"))
            return false;

        unsigned index = 0;
        while (!reader.IsValueEmpty(index))
        {
            unsigned value = 0;
            if (TryLookupHPType(reader.GetValueString(index), &value))
                PushShieldHPType(*this, value);
            index += 1;
        }
        return true;
    }

    // Common.dll.c 0x95d50. Notably HpType (+0x88) and m_MaxCapacity (+0x94) are NOT redefined.
    void CShieldGeneratorArchetype::Redefine(CRootArchetype const& other)
    {
        CAttachedEquipmentArchetype::Redefine(other);
        CShieldGeneratorArchetype const* donor = static_cast<CShieldGeneratorArchetype const*>(&other);
        if (donor->m_ShieldType.m_ID != m_ShieldType.m_ID)
            m_ShieldType.m_ID = donor->m_ShieldType.m_ID;
        if (donor->m_RegenerationRate != m_RegenerationRate)
            m_RegenerationRate = donor->m_RegenerationRate;
        if (donor->m_ConstantPowerDraw != m_ConstantPowerDraw)
            m_ConstantPowerDraw = donor->m_ConstantPowerDraw;
        if (donor->m_RebuildPowerDraw != m_RebuildPowerDraw)
            m_RebuildPowerDraw = donor->m_RebuildPowerDraw;
        if (donor->m_OfflineRebuildTime != m_OfflineRebuildTime)
            m_OfflineRebuildTime = donor->m_OfflineRebuildTime;
        if (donor->m_OfflineThreshold != m_OfflineThreshold)
            m_OfflineThreshold = donor->m_OfflineThreshold;
    }

    AClassType CShieldGeneratorArchetype::GetClassType() const
    {
        return A_CLASS_SHIELD_GENERATOR;
    }

    // Retail 0x2d50: return *(this+0x88) -- reads the (single) HpType field directly,
    // unlike get_hp_type_by_index which walks the dynamic HpShieldTypes array.
    HPAttachmentType CShieldGeneratorArchetype::GetHPType() const
    {
        return (HPAttachmentType)m_HPType;
    }

    CThrusterArchetype::CThrusterArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
        , m_PowerUsage(0.0f)
        , m_MaxThrust(0.0f)
    {
    }

    AClassType CThrusterArchetype::GetClassType() const
    {
        return A_CLASS_THRUSTER;
    }

    // Retail 0xdec0, folded with CargoPod::get_class_type.
    HPAttachmentType CThrusterArchetype::GetHPType() const
    {
        return HP_TYPE_THRUSTER;
    }

    bool CThrusterArchetype::Read(INIReader& reader)
    {
        // Common.dll.c 0x95f40
        if (CAttachedEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("power_usage"))
        {
            m_PowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("max_force"))
        {
            m_MaxThrust = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CThrusterArchetype::Redefine(CRootArchetype const& other)
    {
        // Common.dll.c 0x95fb0
        CAttachedEquipmentArchetype::Redefine(other);
        CThrusterArchetype const* donor = static_cast<CThrusterArchetype const*>(&other);
        if (donor->m_PowerUsage != m_PowerUsage)
            m_PowerUsage = donor->m_PowerUsage;
        if (donor->m_MaxThrust != m_MaxThrust)
            m_MaxThrust = donor->m_MaxThrust;
    }

    CScannerArchetype::CScannerArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        // Retail 062f48e0.
        m_PowerThreshold = 0.0f;
        m_RadarRange = 1000.0f;
        m_CargoScanRange = 0.0f;
    }

    // Common.dll.c 0x94960.
    bool CScannerArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("power_usage"))
        {
            m_PowerThreshold = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("range"))
        {
            m_RadarRange = reader.GetValueFloat(0);
            return true;
        }

        if (!reader.IsValue("cargo_scan_range"))
            return false;

        m_CargoScanRange = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x949e0.
    void CScannerArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CScannerArchetype const* donor = static_cast<CScannerArchetype const*>(&other);
        if (donor->m_PowerThreshold != m_PowerThreshold)
            m_PowerThreshold = donor->m_PowerThreshold;
        if (donor->m_RadarRange != m_RadarRange)
            m_RadarRange = donor->m_RadarRange;
        if (donor->m_CargoScanRange != m_CargoScanRange)
            m_CargoScanRange = donor->m_CargoScanRange;
    }

    AClassType CScannerArchetype::GetClassType() const
    {
        return A_CLASS_SCANNER;
    }

    HPAttachmentType CScannerArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    CLightArchetype::CLightArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_AlwaysOn(true)
        , m_DockingLight(false)
    {
        Pad72[0] = 0;
        Pad72[1] = 0;
    }

    // Common.dll.c 0x94aa0.
    bool CLightArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("always_on"))
        {
            m_AlwaysOn = reader.GetValueBool(0);
            return true;
        }

        if (!reader.IsValue("docking_light"))
            return false;

        m_DockingLight = reader.GetValueBool(0);
        return true;
    }

    AClassType CLightArchetype::GetClassType() const
    {
        return A_CLASS_LIGHT;
    }

    CTractorArchetype::CTractorArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        m_MaxLength = 0.0f;
        m_ReachSpeed = 100.0f;
    }

    // Common.dll.c 0x94b80
    bool CTractorArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;
        if (reader.IsValue("max_length"))
        {
            m_MaxLength = reader.GetValueFloat(0);
            return true;
        }
        if (!reader.IsValue("reach_speed"))
            return false;
        m_ReachSpeed = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x94be0
    void CTractorArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CTractorArchetype const* donor = static_cast<CTractorArchetype const*>(&other);
        if (donor->m_MaxLength != m_MaxLength)
            m_MaxLength = donor->m_MaxLength;
        if (donor->m_ReachSpeed != m_ReachSpeed)
            m_ReachSpeed = donor->m_ReachSpeed;
    }

    AClassType CTractorArchetype::GetClassType() const
    {
        return A_CLASS_TRACTOR;
    }

    HPAttachmentType CTractorArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    CCargoPodArchetype::CCargoPodArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
    {
    }

    AClassType CCargoPodArchetype::GetClassType() const
    {
        return A_CLASS_CARGO_POD;
    }

    // Retail 0xded0, folded with ShieldGenerator::get_class_type.
    HPAttachmentType CCargoPodArchetype::GetHPType() const
    {
        return HP_TYPE_CARGO_POD;
    }

    CAttachedFXEquipArchetype::CAttachedFXEquipArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
    }

    AClassType CAttachedFXEquipArchetype::GetClassType() const
    {
        return A_CLASS_ATTACHED_FX;
    }

    // Retail 0626daa0, also used by the "inherit=" donor copy for LootCrate (same bare
    // Equipment shape). No self test.
    CAttachedFXEquipArchetype& CAttachedFXEquipArchetype::operator=(CAttachedFXEquipArchetype const& other)
    {
        CEquipmentArchetype::operator=(other);
        return *this;
    }

    CInternalFXEquipArchetype::CInternalFXEquipArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        m_UseAnimation.Clear();
    }

    // Common.dll.c 0x94fb0.
    bool CInternalFXEquipArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("use_animation"))
            return false;

        m_UseAnimation.m_Value = StringAlloc(reader.GetValueString(), false);
        return true;
    }

    // Common.dll.c 0x95000.
    void CInternalFXEquipArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CInternalFXEquipArchetype const* donor = static_cast<CInternalFXEquipArchetype const*>(&other);
        if (donor->m_UseAnimation.m_Value != m_UseAnimation.m_Value)
            m_UseAnimation.m_Value = donor->m_UseAnimation.m_Value;
    }

    AClassType CInternalFXEquipArchetype::GetClassType() const
    {
        return A_CLASS_INTERNAL_FX;
    }

    CRepairDroidArchetype::CRepairDroidArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_RepairRate(0.0f)
    {
    }

    // Common.dll.c 0x94ca0.
    bool CRepairDroidArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("repair_rate"))
            return false;

        m_RepairRate = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x946f0 -- shared COMDAT with Armor::redefine/Commodity::redefine.
    void CRepairDroidArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CRepairDroidArchetype const* donor = static_cast<CRepairDroidArchetype const*>(&other);
        if (donor->m_RepairRate != m_RepairRate)
            m_RepairRate = donor->m_RepairRate;
    }

    AClassType CRepairDroidArchetype::GetClassType() const
    {
        return A_CLASS_REPAIR_DROID;
    }

    HPAttachmentType CRepairDroidArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    CCloakingDeviceArchetype::CCloakingDeviceArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
        , m_PowerUsage(0.0f)
        , m_CloakInTime(0.0f)
        , m_CloakOutTime(0.0f)
        , m_CloakInFX(0)
        , m_CloakOutFX(0)
    {
    }

    // Common.dll.c 0x956b0.
    bool CCloakingDeviceArchetype::Read(INIReader& reader)
    {
        if (CAttachedEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("power_usage"))
        {
            m_PowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cloakin_time"))
        {
            m_CloakInTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cloakout_time"))
        {
            m_CloakOutTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cloakin_fx"))
        {
            m_CloakInFX = CreateID(reader.GetValueString());
            return true;
        }

        if (!reader.IsValue("cloakout_fx"))
            return false;

        m_CloakOutFX = CreateID(reader.GetValueString());
        return true;
    }

    // Common.dll.c 0x957a0. Only m_PowerUsage is redefined; the other cloak fields are not.
    void CCloakingDeviceArchetype::Redefine(CRootArchetype const& other)
    {
        CAttachedEquipmentArchetype::Redefine(other);
        CCloakingDeviceArchetype const* donor = static_cast<CCloakingDeviceArchetype const*>(&other);
        if (donor->m_PowerUsage != m_PowerUsage)
            m_PowerUsage = donor->m_PowerUsage;
    }

    AClassType CCloakingDeviceArchetype::GetClassType() const
    {
        return A_CLASS_CLOAKING_DEVICE;
    }

    // Retail 0626e0a0, used by the "inherit=" donor copy. No self test.
    CCloakingDeviceArchetype& CCloakingDeviceArchetype::operator=(CCloakingDeviceArchetype const& other)
    {
        CAttachedEquipmentArchetype::operator=(other);
        m_PowerUsage = other.m_PowerUsage;
        m_CloakInTime = other.m_CloakInTime;
        m_CloakOutTime = other.m_CloakOutTime;
        m_CloakInFX = other.m_CloakInFX;
        m_CloakOutFX = other.m_CloakOutFX;
        return *this;
    }

    CCommodityArchetype::CCommodityArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_DecayPerSecond(0.0f)
        , m_LootAppearance(nullptr)
        , m_PodAppearance(nullptr)
    {
        m_ObjectType = OBJ_LOOT;
    }

    bool CCommodityArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("decay_per_second"))
        {
            m_DecayPerSecond = reader.GetValueFloat(0);
            return true;
        }

        if (ReadLootAppearance(reader, m_LootAppearance))
            return true;

        if (!reader.IsValue("pod_appearance"))
            return false;

        CEquipmentArchetype* found = LookupLootAppearance(reader.GetValueString());
        if (found != nullptr && found->GetClassType() == A_CLASS_CARGO_POD)
            m_PodAppearance = static_cast<CCargoPodArchetype*>(found);
        return true;

    }

    void CCommodityArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CCommodityArchetype const* donor = static_cast<CCommodityArchetype const*>(&other);
        if (donor->m_DecayPerSecond != m_DecayPerSecond)
            m_DecayPerSecond = donor->m_DecayPerSecond;
    }

    AClassType CCommodityArchetype::GetClassType() const
    {
        return A_CLASS_COMMODITY;
    }

    // Retail 0x1024b0, folded with EqObj::get_class_type.
    HPAttachmentType CCommodityArchetype::GetHPType() const
    {
        return HP_TYPE_COMMODITY;
    }

    float CCommodityArchetype::GetDecayPerSecond() const
    {
        float cap = m_HitPts * 0.25f;
        if (m_DecayPerSecond < cap)
            return m_DecayPerSecond;
        return cap;
    }

    CRepairKitArchetype::CRepairKitArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_LootAppearance(nullptr)
    {
    }

    bool CRepairKitArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        return ReadLootAppearance(reader, m_LootAppearance);
    }

    AClassType CRepairKitArchetype::GetClassType() const
    {
        return A_CLASS_REPAIR_KIT;
    }

    HPAttachmentType CRepairKitArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    CShieldBatteryArchetype::CShieldBatteryArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , m_LootAppearance(nullptr)
    {
    }

    bool CShieldBatteryArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        return ReadLootAppearance(reader, m_LootAppearance);
    }

    AClassType CShieldBatteryArchetype::GetClassType() const
    {
        return A_CLASS_SHIELD_BATTERY;
    }

    HPAttachmentType CShieldBatteryArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    CTradeLaneEquipArchetype::CTradeLaneEquipArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
    }

    AClassType CTradeLaneEquipArchetype::GetClassType() const
    {
        return A_CLASS_TRADE_LANE;
    }


    int CShieldGeneratorArchetype::GetNumberOfHPTypes() const
    {
        // 0x95e20: falls back to 0x22 (34) when the custom hp_shield_type list is empty.
        if (m_HPShieldTypesBegin == nullptr)
            return 0x22;
        int count = (int)(m_HPShieldTypesEnd - m_HPShieldTypesBegin);
        return count != 0 ? count : 0x22;
    }

    HPAttachmentType CShieldGeneratorArchetype::GetHPTypeByIndex(int index) const
    {
        // DAT_063ecc98, 34 dwords: the default hp-type table used when the shield generator
        // has no custom hp_type list (0x95e40).
        static HPAttachmentType const DEFAULT_SHIELD_HP_TYPES[34] = {
            HP_TYPE_SHIELD_GENERATOR,          HP_TYPE_FIGHTER_SHIELD_GENERATOR,
            HP_TYPE_ELITE_SHIELD_GENERATOR,     HP_TYPE_FREIGHTER_SHIELD_GENERATOR,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL1,    HP_TYPE_FIGHTER_SHIELD_SPECIAL2,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL3,    HP_TYPE_FIGHTER_SHIELD_SPECIAL4,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL5,    HP_TYPE_FIGHTER_SHIELD_SPECIAL6,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL7,    HP_TYPE_FIGHTER_SHIELD_SPECIAL8,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL9,    HP_TYPE_FIGHTER_SHIELD_SPECIAL10,
            HP_TYPE_ELITE_SHIELD_SPECIAL1,      HP_TYPE_ELITE_SHIELD_SPECIAL2,
            HP_TYPE_ELITE_SHIELD_SPECIAL3,      HP_TYPE_ELITE_SHIELD_SPECIAL4,
            HP_TYPE_ELITE_SHIELD_SPECIAL5,      HP_TYPE_ELITE_SHIELD_SPECIAL6,
            HP_TYPE_ELITE_SHIELD_SPECIAL7,      HP_TYPE_ELITE_SHIELD_SPECIAL8,
            HP_TYPE_ELITE_SHIELD_SPECIAL9,      HP_TYPE_ELITE_SHIELD_SPECIAL10,
            HP_TYPE_FREIGHTER_SHIELD_SPECIAL1,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL2,
            HP_TYPE_FREIGHTER_SHIELD_SPECIAL3,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL4,
            HP_TYPE_FREIGHTER_SHIELD_SPECIAL5,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL6,
            HP_TYPE_FREIGHTER_SHIELD_SPECIAL7,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL8,
            HP_TYPE_FREIGHTER_SHIELD_SPECIAL9,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL10};

        unsigned count = (m_HPShieldTypesBegin != nullptr)
                             ? (unsigned)(m_HPShieldTypesEnd - m_HPShieldTypesBegin)
                             : 0;
        if (count == 0)
        {
            // Retail accepts 0..0x22; index 0x22 is one past the table and reads the next .data
            // dword, Munition::BEAM_ARCH_INDEX (063ecd20) -- reproduced.
            if (index >= 0 && index < 34)
                return DEFAULT_SHIELD_HP_TYPES[index];
            if (index == 0x22)
                return (HPAttachmentType)CMunitionArchetype::s_BeamArchIndex;
            return HP_TYPE_NONE;
        }
        // Retail also accepts Index == Count (one past the end); the port stops at Count like
        // Gun::get_hp_type_by_index (safety fix, docs/deviations.md).
        if (index >= 0 && (unsigned)index < count)
            return (HPAttachmentType)m_HPShieldTypesBegin[index];
        return HP_TYPE_NONE;
    }
}
