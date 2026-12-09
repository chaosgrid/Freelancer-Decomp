// The equipment archetypes: Archetype::Equipment and its non-weapon leaves.
//
// Covers AttachedEquipment, Power, Engine, Armor, Shield, ShieldGenerator, Thruster, Scanner,
// Light, Tractor, CargoPod, the FX equipment, RepairDroid, CloakingDevice, Commodity, RepairKit,
// ShieldBattery, TradeLaneEquip and LootCrate. Retail has all archetypes in one translation unit,
// split here by family.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "ArchetypeInternal.h"

#include "Common/Object.h" // CollisionGroupDesc (get_undamaged_collision_group_list)
#include "Common/Fuse.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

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
    // Helpers local to this file.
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
    } // namespace

    CEquipmentArchetype::CEquipmentArchetype(ICliObj* inCompanion)
        : CRootArchetype(inCompanion)
        , Volume(0.0f)
        , UseCount(true)
        , UnitsPerContainer(1)
        , Lootable(true)
    {
        TractoredExplosion.Clear();
        HitPts = 1.0f;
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
                    ICliObj* ownCompanion = Companion;
                    if (ownCompanion != nullptr)
                    {
                        CliObjAddRef(ownCompanion);
                        CliObjInherit(ownCompanion, src.Companion);
                    }
                    IDString savedNickname = Nickname;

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
                        dst.DecayPerSecond = leafSrc.DecayPerSecond;
                        dst.LootAppearance = leafSrc.LootAppearance;
                        dst.PodAppearance = leafSrc.PodAppearance;
                        break;
                    }

                    case A_CLASS_POWER:
                    {
                        CopyEquipmentFields(*this, src);
                        CPowerArchetype& dst = (CPowerArchetype&)*this;
                        CPowerArchetype const& leafSrc = (CPowerArchetype const&)src;
                        dst.Capacity = leafSrc.Capacity;
                        dst.ChargeRate = leafSrc.ChargeRate;
                        dst.ThrustCapacity = leafSrc.ThrustCapacity;
                        dst.ThrustChargeRate = leafSrc.ThrustChargeRate;
                        break;
                    }

                    case A_CLASS_ENGINE:
                    {
                        CopyEquipmentFields(*this, src);
                        CEngineArchetype& dst = (CEngineArchetype&)*this;
                        CEngineArchetype const& leafSrc = (CEngineArchetype const&)src;
                        dst.ThrustMultiplier = leafSrc.ThrustMultiplier;
                        dst.LinearDrag = leafSrc.LinearDrag;
                        dst.PowerDrawFactor = leafSrc.PowerDrawFactor;
                        dst.CruisePowerUsage = leafSrc.CruisePowerUsage;
                        dst.CruiseChargeTime = leafSrc.CruiseChargeTime;
                        dst.Indestructible = leafSrc.Indestructible;
                        dst.ReverseFraction = leafSrc.ReverseFraction;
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
                        dst.PowerUsage = leafSrc.PowerUsage;
                        dst.MaxThrust = leafSrc.MaxThrust;
                        break;
                    }

                    case A_CLASS_LAUNCHER:
                    {
                        // Retail's case 0x10 inlines the copy rather than calling Launcher::operator=;
                        // same result.
                        (CAttachedEquipmentArchetype&)*this = (CAttachedEquipmentArchetype const&)src;
                        CLauncherArchetype& dst = (CLauncherArchetype&)*this;
                        CLauncherArchetype const& leafSrc = (CLauncherArchetype const&)src;
                        dst.DamagePerFire = leafSrc.DamagePerFire;
                        dst.PowerUsage = leafSrc.PowerUsage;
                        dst.RefireDelay = leafSrc.RefireDelay;
                        dst.MuzzleVelocity = leafSrc.MuzzleVelocity;
                        dst.ProjectileArchetype = leafSrc.ProjectileArchetype;
                        dst.UseAnimation = leafSrc.UseAnimation;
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
                        dst.AIRangeSq = leafSrc.AIRangeSq;
                        break;
                    }

                    case A_CLASS_SCANNER:
                    {
                        CopyEquipmentFields(*this, src);
                        CScannerArchetype& dst = (CScannerArchetype&)*this;
                        CScannerArchetype const& leafSrc = (CScannerArchetype const&)src;
                        dst.PowerThreshold = leafSrc.PowerThreshold;
                        dst.RadarRange = leafSrc.RadarRange;
                        dst.CargoScanRange = leafSrc.CargoScanRange;
                        break;
                    }

                    case A_CLASS_LIGHT:
                    {
                        CopyEquipmentFields(*this, src);
                        CLightArchetype& dst = (CLightArchetype&)*this;
                        CLightArchetype const& leafSrc = (CLightArchetype const&)src;
                        dst.AlwaysOn = leafSrc.AlwaysOn;
                        dst.DockingLight = leafSrc.DockingLight;
                        break;
                    }

                    case A_CLASS_TRACTOR:
                    {
                        CopyEquipmentFields(*this, src);
                        CTractorArchetype& dst = (CTractorArchetype&)*this;
                        CTractorArchetype const& leafSrc = (CTractorArchetype const&)src;
                        dst.MaxLength = leafSrc.MaxLength;
                        dst.ReachSpeed = leafSrc.ReachSpeed;
                        break;
                    }

                    case A_CLASS_INTERNAL_FX:
                    {
                        CopyEquipmentFields(*this, src);
                        CInternalFXEquipArchetype& dst = (CInternalFXEquipArchetype&)*this;
                        CInternalFXEquipArchetype const& leafSrc = (CInternalFXEquipArchetype const&)src;
                        dst.UseAnimation = leafSrc.UseAnimation;
                        break;
                    }

                    case A_CLASS_REPAIR_DROID:
                    {
                        CopyEquipmentFields(*this, src);
                        CRepairDroidArchetype& dst = (CRepairDroidArchetype&)*this;
                        CRepairDroidArchetype const& leafSrc = (CRepairDroidArchetype const&)src;
                        dst.RepairRate = leafSrc.RepairRate;
                        break;
                    }

                    case A_CLASS_REPAIR_KIT:
                    {
                        CopyEquipmentFields(*this, src);
                        CRepairKitArchetype& dst = (CRepairKitArchetype&)*this;
                        CRepairKitArchetype const& leafSrc = (CRepairKitArchetype const&)src;
                        dst.LootAppearance = leafSrc.LootAppearance;
                        break;
                    }

                    case A_CLASS_SHIELD_BATTERY:
                    {
                        CopyEquipmentFields(*this, src);
                        CShieldBatteryArchetype& dst = (CShieldBatteryArchetype&)*this;
                        CShieldBatteryArchetype const& leafSrc = (CShieldBatteryArchetype const&)src;
                        dst.LootAppearance = leafSrc.LootAppearance;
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
                    Nickname = savedNickname;
                    CliObjRelease(Companion);
                    Companion = ownCompanion;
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
            UseCount = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("units_per_container"))
        {
            UnitsPerContainer = reader.GetValueInt(0);
            return true;
        }

        // Dead in retail too: Root::read already takes "hit_pts".
        if (reader.IsValue("hit_pts"))
        {
            HitPts = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("volume"))
        {
            Volume = reader.GetValueFloat(0);
            return true;
        }

        // The no-argument get_value_string (the whole value).
        if (reader.IsValue("tractored_explosion"))
        {
            TractoredExplosion.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("lootable"))
        {
            Lootable = reader.GetValueBool(0);
            return true;
        }

        return false;
    }

    void CEquipmentArchetype::Redefine(CRootArchetype const& other)
    {
        CRootArchetype::Redefine(other);
        CEquipmentArchetype const* donor = static_cast<CEquipmentArchetype const*>(&other);
        if (donor->UseCount != UseCount)
            UseCount = donor->UseCount;
        if (donor->UnitsPerContainer != UnitsPerContainer)
            UnitsPerContainer = donor->UnitsPerContainer;
        if (donor->Volume != Volume)
            Volume = donor->Volume;
        if (donor->Lootable != Lootable)
            Lootable = donor->Lootable;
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

    // Retail: 0x06261260
    CEquipmentArchetype* CEquipmentArchetype::GetLootAppearance()
    {
        return this;
    }

    // Retail: 0x06325390
    CCargoPodArchetype* CEquipmentArchetype::GetPodAppearance()
    {
        return nullptr;
    }

    // Retail: 0x0629ba00
    bool CEquipmentArchetype::IsAttached() const
    {
        return false;
    }

    // Retail: 0x062f4720
    CEquipmentArchetype* CCommodityArchetype::GetLootAppearance()
    {
        if (LootAppearance != nullptr)
            return LootAppearance;
        return this;
    }

    // Retail: 0x062f4730
    CCargoPodArchetype* CCommodityArchetype::GetPodAppearance()
    {
        return PodAppearance;
    }

    // One body for both classes (both keep the pointer at +0x70).
    // Retail: 0x062f4e30
    CEquipmentArchetype* CRepairKitArchetype::GetLootAppearance()
    {
        if (LootAppearance != nullptr)
            return LootAppearance;
        return this;
    }

    CEquipmentArchetype* CShieldBatteryArchetype::GetLootAppearance()
    {
        if (LootAppearance != nullptr)
            return LootAppearance;
        return this;
    }

    CLootCrateArchetype::CLootCrateArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        // Listing 0x94460: objectType LOOT. LoadEquipment inlines this ctor.
        ObjectType = OBJ_LOOT;
    }

    AClassType CLootCrateArchetype::GetClassType() const
    {
        return A_CLASS_LOOT_CRATE;
    }

    CAttachedEquipmentArchetype::CAttachedEquipmentArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , ChildImpulse(0.0f)
        , ParentImpulse(0.0f)
        , Toughness(0)
    {
        SeparationExplosion.Clear();
        DebrisType.Clear();
        HPChild.Clear();
    }

    bool CAttachedEquipmentArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("separation_explosion"))
        {
            SeparationExplosion.ID = CreateID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("debris_type"))
        {
            DebrisType.ID = CreateID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("child_impulse"))
        {
            ChildImpulse = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("parent_impulse"))
        {
            ParentImpulse = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("HP_child"))
        {
            HPChild.Value = StringAlloc(reader.GetValueString(0), false);
            return true;
        }

        if (reader.IsValue("toughness"))
        {
            Toughness = reader.GetValueInt(0);
            return true;
        }

        return false;
    }

    void CAttachedEquipmentArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CAttachedEquipmentArchetype const* donor = static_cast<CAttachedEquipmentArchetype const*>(&other);
        if (donor->SeparationExplosion.ID != SeparationExplosion.ID)
            SeparationExplosion.ID = donor->SeparationExplosion.ID;
        if (donor->DebrisType.ID != DebrisType.ID)
            DebrisType.ID = donor->DebrisType.ID;
        if (donor->ChildImpulse != ChildImpulse)
            ChildImpulse = donor->ChildImpulse;
        if (donor->ParentImpulse != ParentImpulse)
            ParentImpulse = donor->ParentImpulse;
        if (donor->HPChild.Value != HPChild.Value)
            HPChild.Value = donor->HPChild.Value;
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
        SeparationExplosion = other.SeparationExplosion;
        DebrisType = other.DebrisType;
        ChildImpulse = other.ChildImpulse;
        ParentImpulse = other.ParentImpulse;
        HPChild = other.HPChild;
        Toughness = other.Toughness;
        return *this;
    }


    CPowerArchetype::CPowerArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , Capacity(0.0f)
        , ChargeRate(0.0f)
        , ThrustCapacity(0.0f)
        , ThrustChargeRate(0.0f)
    {
    }

    bool CPowerArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("capacity"))
        {
            Capacity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("charge_rate"))
        {
            ChargeRate = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("thrust_capacity"))
        {
            ThrustCapacity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("thrust_charge_rate"))
        {
            ThrustChargeRate = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CPowerArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CPowerArchetype const* donor = static_cast<CPowerArchetype const*>(&other);
        if (donor->Capacity != Capacity)
            Capacity = donor->Capacity;
        if (donor->ChargeRate != ChargeRate)
            ChargeRate = donor->ChargeRate;
        if (donor->ThrustCapacity != ThrustCapacity)
            ThrustCapacity = donor->ThrustCapacity;
        if (donor->ThrustChargeRate != ThrustChargeRate)
            ThrustChargeRate = donor->ThrustChargeRate;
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
        , ThrustMultiplier(0.0f)
        , LinearDrag(0.0f)
        , PowerDrawFactor(0.0f)
        , CruisePowerUsage(0.0f)
        , CruiseChargeTime(0.0f)
        , Indestructible(false)
        , ReverseFraction(0.0f)
    {
    }

    // Common.dll.c 0x950b0.
    bool CEngineArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("power_usage"))
        {
            PowerDrawFactor = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cruise_power_usage"))
        {
            CruisePowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cruise_charge_time"))
        {
            CruiseChargeTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("max_force"))
        {
            ThrustMultiplier = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("linear_drag"))
        {
            LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("indestructible"))
        {
            Indestructible = reader.GetValueBool(0);
            return true;
        }

        if (!reader.IsValue("reverse_fraction"))
            return false;

        ReverseFraction = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x951c0.
    void CEngineArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CEngineArchetype const* donor = static_cast<CEngineArchetype const*>(&other);
        if (donor->PowerDrawFactor != PowerDrawFactor)
            PowerDrawFactor = donor->PowerDrawFactor;
        if (donor->CruisePowerUsage != CruisePowerUsage)
            CruisePowerUsage = donor->CruisePowerUsage;
        if (donor->CruiseChargeTime != CruiseChargeTime)
            CruiseChargeTime = donor->CruiseChargeTime;
        if (donor->ThrustMultiplier != ThrustMultiplier)
            ThrustMultiplier = donor->ThrustMultiplier;
        if (donor->LinearDrag != LinearDrag)
            LinearDrag = donor->LinearDrag;
        if (donor->ReverseFraction != ReverseFraction)
            ReverseFraction = donor->ReverseFraction;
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
        , HitPtsScale(1.0f)
    {
    }

    // Common.dll.c 0x952d0.
    bool CArmorArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("hit_pts_scale"))
            return false;

        HitPtsScale = reader.GetValueFloat(0);
        return true;
    }

    // RVA 0x946f0 -- shared code (Armor/Commodity/RepairDroid::redefine are folded into one
    // COMDAT since they all just compare-and-copy the float at +0x70).
    void CArmorArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CArmorArchetype const* donor = static_cast<CArmorArchetype const*>(&other);
        if (donor->HitPtsScale != HitPtsScale)
            HitPtsScale = donor->HitPtsScale;
    }

    AClassType CArmorArchetype::GetClassType() const
    {
        return A_CLASS_ARMOR;
    }

    HPAttachmentType CArmorArchetype::GetHPType() const
    {
        return HP_TYPE_INTERNAL;
    }

    // Also used by the "inherit=" donor copy for RepairDroid/RepairKit/
    // ShieldBattery (same Equipment + one-field shape). No self test.
    // Retail: 0x0626dd20
    CArmorArchetype& CArmorArchetype::operator=(CArmorArchetype const& other)
    {
        CEquipmentArchetype::operator=(other);
        HitPtsScale = other.HitPtsScale;
        return *this;
    }

    CShieldArchetype::CShieldArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
    {
        HitPts = 0.0f;
    }

    AClassType CShieldArchetype::GetClassType() const
    {
        return A_CLASS_SHIELD;
    }

    CShieldGeneratorArchetype::CShieldGeneratorArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
        , HPType(HP_TYPE_SHIELD_GENERATOR)
        , RegenerationRate(0.0f)
        , MaxCapacity(0.0f)
        , ConstantPowerDraw(0.0f)
        , RebuildPowerDraw(0.0f)
        , OfflineThreshold(0.0f)
        , OfflineRebuildTime(0.0f)
        , HPShieldTypesBegin(nullptr)
        , HPShieldTypesEnd(nullptr)
        , HPShieldTypesCap(nullptr)
    {
        ShieldType.Clear();
        HPShieldTypesAllocator = 0;
    }

    CShieldGeneratorArchetype::~CShieldGeneratorArchetype()
    {
        // Common.dll.c 0xe5d0: free the dynamic array living at +0xac before Root's base
        // destructor runs.
        free(HPShieldTypesBegin);
        HPShieldTypesBegin = nullptr;
        HPShieldTypesEnd = nullptr;
        HPShieldTypesCap = nullptr;
    }


    CShieldGeneratorArchetype::CShieldGeneratorArchetype(CShieldGeneratorArchetype const& other)
        : CAttachedEquipmentArchetype(other)
        , HPType(other.HPType)
        , ShieldType(other.ShieldType)
        , RegenerationRate(other.RegenerationRate)
        , MaxCapacity(other.MaxCapacity)
        , ConstantPowerDraw(other.ConstantPowerDraw)
        , RebuildPowerDraw(other.RebuildPowerDraw)
        , OfflineThreshold(other.OfflineThreshold)
        , OfflineRebuildTime(other.OfflineRebuildTime)
    {
        // Retail 0x0626e240: Root::Root(Other), the Equipment / AttachedEquipment / own
        // scalars (+0x5c..+0xa4) and the allocator byte at +0xa8 copied, then the array.
        HPShieldTypesAllocator = other.HPShieldTypesAllocator;
        CopyConstructHPTypes(HPShieldTypesBegin, HPShieldTypesEnd, HPShieldTypesCap,
                             other.HPShieldTypesBegin, other.HPShieldTypesEnd);
    }

    CShieldGeneratorArchetype& CShieldGeneratorArchetype::operator=(CShieldGeneratorArchetype const& other)
    {
        // Retail 0x0626e3c0: no self test except around the array; +0xa8 is not copied.
        CEquipmentArchetype::operator=(other);
        SeparationExplosion = other.SeparationExplosion;
        DebrisType = other.DebrisType;
        ChildImpulse = other.ChildImpulse;
        ParentImpulse = other.ParentImpulse;
        HPChild = other.HPChild;
        Toughness = other.Toughness;
        HPType = other.HPType;
        ShieldType = other.ShieldType;
        RegenerationRate = other.RegenerationRate;
        MaxCapacity = other.MaxCapacity;
        ConstantPowerDraw = other.ConstantPowerDraw;
        RebuildPowerDraw = other.RebuildPowerDraw;
        OfflineThreshold = other.OfflineThreshold;
        OfflineRebuildTime = other.OfflineRebuildTime;
        if (this != &other)
        {
            AssignHPTypes(HPShieldTypesBegin, HPShieldTypesEnd, HPShieldTypesCap,
                          other.HPShieldTypesBegin, other.HPShieldTypesEnd);
        }
        return *this;
    }

    // Helpers local to this file.
    namespace
    {
        // Common.dll.c 0x95980 hp_shield_type push. VC6 vector<unsigned> push_back: grow by
        // doubling (1 if empty/size<2) when full, else append in place.
        void PushShieldHPType(CShieldGeneratorArchetype& gen, unsigned value)
        {
            if (gen.HPShieldTypesEnd == gen.HPShieldTypesCap)
            {
                unsigned oldSize = gen.HPShieldTypesBegin != nullptr
                                       ? (unsigned)(gen.HPShieldTypesEnd - gen.HPShieldTypesBegin)
                                       : 0;
                unsigned growth = (gen.HPShieldTypesBegin == nullptr || oldSize < 2) ? 1 : oldSize;
                unsigned newCount = oldSize + growth;
                unsigned* newBuf = static_cast<unsigned*>(malloc(newCount * sizeof(unsigned)));
                if (gen.HPShieldTypesBegin != nullptr)
                    memcpy(newBuf, gen.HPShieldTypesBegin, oldSize * sizeof(unsigned));
                newBuf[oldSize] = value;
                free(gen.HPShieldTypesBegin);
                gen.HPShieldTypesBegin = newBuf;
                gen.HPShieldTypesEnd = newBuf + oldSize + 1;
                gen.HPShieldTypesCap = newBuf + newCount;
            }
            else
            {
                *gen.HPShieldTypesEnd = value;
                gen.HPShieldTypesEnd += 1;
            }
        }
    } // namespace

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
                HPType = HP_TYPE_ELITE_SHIELD_GENERATOR;
                return true;
            }
            HPType = value;
            return true;
        }

        if (reader.IsValue("shield_type"))
        {
            ShieldType.ID = CreateID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("regeneration_rate"))
        {
            RegenerationRate = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("max_capacity"))
        {
            MaxCapacity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("constant_power_draw"))
        {
            ConstantPowerDraw = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("rebuild_power_draw"))
        {
            RebuildPowerDraw = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("offline_rebuild_time"))
        {
            OfflineRebuildTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("offline_threshold"))
        {
            OfflineThreshold = reader.GetValueFloat(0);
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

    // Common.dll.c 0x95d50. Notably HpType (+0x88) and maxCapacity (+0x94) are NOT redefined.
    void CShieldGeneratorArchetype::Redefine(CRootArchetype const& other)
    {
        CAttachedEquipmentArchetype::Redefine(other);
        CShieldGeneratorArchetype const* donor = static_cast<CShieldGeneratorArchetype const*>(&other);
        if (donor->ShieldType.ID != ShieldType.ID)
            ShieldType.ID = donor->ShieldType.ID;
        if (donor->RegenerationRate != RegenerationRate)
            RegenerationRate = donor->RegenerationRate;
        if (donor->ConstantPowerDraw != ConstantPowerDraw)
            ConstantPowerDraw = donor->ConstantPowerDraw;
        if (donor->RebuildPowerDraw != RebuildPowerDraw)
            RebuildPowerDraw = donor->RebuildPowerDraw;
        if (donor->OfflineRebuildTime != OfflineRebuildTime)
            OfflineRebuildTime = donor->OfflineRebuildTime;
        if (donor->OfflineThreshold != OfflineThreshold)
            OfflineThreshold = donor->OfflineThreshold;
    }

    AClassType CShieldGeneratorArchetype::GetClassType() const
    {
        return A_CLASS_SHIELD_GENERATOR;
    }

    // Retail 0x2d50: return *(this+0x88) -- reads the (single) HpType field directly,
    // unlike get_hp_type_by_index which walks the dynamic HpShieldTypes array.
    HPAttachmentType CShieldGeneratorArchetype::GetHPType() const
    {
        return (HPAttachmentType)HPType;
    }

    CThrusterArchetype::CThrusterArchetype(ICliObj* inCompanion)
        : CAttachedEquipmentArchetype(inCompanion)
        , PowerUsage(0.0f)
        , MaxThrust(0.0f)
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
            PowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("max_force"))
        {
            MaxThrust = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CThrusterArchetype::Redefine(CRootArchetype const& other)
    {
        // Common.dll.c 0x95fb0
        CAttachedEquipmentArchetype::Redefine(other);
        CThrusterArchetype const* donor = static_cast<CThrusterArchetype const*>(&other);
        if (donor->PowerUsage != PowerUsage)
            PowerUsage = donor->PowerUsage;
        if (donor->MaxThrust != MaxThrust)
            MaxThrust = donor->MaxThrust;
    }

    // Retail: 0x062f48e0
    CScannerArchetype::CScannerArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        PowerThreshold = 0.0f;
        RadarRange = 1000.0f;
        CargoScanRange = 0.0f;
    }

    // Common.dll.c 0x94960.
    bool CScannerArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("power_usage"))
        {
            PowerThreshold = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("range"))
        {
            RadarRange = reader.GetValueFloat(0);
            return true;
        }

        if (!reader.IsValue("cargo_scan_range"))
            return false;

        CargoScanRange = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x949e0.
    void CScannerArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CScannerArchetype const* donor = static_cast<CScannerArchetype const*>(&other);
        if (donor->PowerThreshold != PowerThreshold)
            PowerThreshold = donor->PowerThreshold;
        if (donor->RadarRange != RadarRange)
            RadarRange = donor->RadarRange;
        if (donor->CargoScanRange != CargoScanRange)
            CargoScanRange = donor->CargoScanRange;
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
        , AlwaysOn(true)
        , DockingLight(false)
    {
    }

    // Common.dll.c 0x94aa0.
    bool CLightArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("always_on"))
        {
            AlwaysOn = reader.GetValueBool(0);
            return true;
        }

        if (!reader.IsValue("docking_light"))
            return false;

        DockingLight = reader.GetValueBool(0);
        return true;
    }

    AClassType CLightArchetype::GetClassType() const
    {
        return A_CLASS_LIGHT;
    }

    CTractorArchetype::CTractorArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        MaxLength = 0.0f;
        ReachSpeed = 100.0f;
    }

    // Common.dll.c 0x94b80
    bool CTractorArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;
        if (reader.IsValue("max_length"))
        {
            MaxLength = reader.GetValueFloat(0);
            return true;
        }
        if (!reader.IsValue("reach_speed"))
            return false;
        ReachSpeed = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x94be0
    void CTractorArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CTractorArchetype const* donor = static_cast<CTractorArchetype const*>(&other);
        if (donor->MaxLength != MaxLength)
            MaxLength = donor->MaxLength;
        if (donor->ReachSpeed != ReachSpeed)
            ReachSpeed = donor->ReachSpeed;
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

    // Also used by the "inherit=" donor copy for LootCrate (same bare
    // Equipment shape). No self test.
    // Retail: 0x0626daa0
    CAttachedFXEquipArchetype& CAttachedFXEquipArchetype::operator=(CAttachedFXEquipArchetype const& other)
    {
        CEquipmentArchetype::operator=(other);
        return *this;
    }

    CInternalFXEquipArchetype::CInternalFXEquipArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        UseAnimation.Clear();
    }

    // Common.dll.c 0x94fb0.
    bool CInternalFXEquipArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("use_animation"))
            return false;

        UseAnimation.Value = StringAlloc(reader.GetValueString(), false);
        return true;
    }

    // Common.dll.c 0x95000.
    void CInternalFXEquipArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CInternalFXEquipArchetype const* donor = static_cast<CInternalFXEquipArchetype const*>(&other);
        if (donor->UseAnimation.Value != UseAnimation.Value)
            UseAnimation.Value = donor->UseAnimation.Value;
    }

    AClassType CInternalFXEquipArchetype::GetClassType() const
    {
        return A_CLASS_INTERNAL_FX;
    }

    CRepairDroidArchetype::CRepairDroidArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , RepairRate(0.0f)
    {
    }

    // Common.dll.c 0x94ca0.
    bool CRepairDroidArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("repair_rate"))
            return false;

        RepairRate = reader.GetValueFloat(0);
        return true;
    }

    // Common.dll.c 0x946f0 -- shared COMDAT with Armor::redefine/Commodity::redefine.
    void CRepairDroidArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CRepairDroidArchetype const* donor = static_cast<CRepairDroidArchetype const*>(&other);
        if (donor->RepairRate != RepairRate)
            RepairRate = donor->RepairRate;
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
        , PowerUsage(0.0f)
        , CloakInTime(0.0f)
        , CloakOutTime(0.0f)
        , CloakInFX(0)
        , CloakOutFX(0)
    {
    }

    // Common.dll.c 0x956b0.
    bool CCloakingDeviceArchetype::Read(INIReader& reader)
    {
        if (CAttachedEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("power_usage"))
        {
            PowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cloakin_time"))
        {
            CloakInTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cloakout_time"))
        {
            CloakOutTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("cloakin_fx"))
        {
            CloakInFX = CreateID(reader.GetValueString());
            return true;
        }

        if (!reader.IsValue("cloakout_fx"))
            return false;

        CloakOutFX = CreateID(reader.GetValueString());
        return true;
    }

    // Common.dll.c 0x957a0. Only powerUsage is redefined; the other cloak fields are not.
    void CCloakingDeviceArchetype::Redefine(CRootArchetype const& other)
    {
        CAttachedEquipmentArchetype::Redefine(other);
        CCloakingDeviceArchetype const* donor = static_cast<CCloakingDeviceArchetype const*>(&other);
        if (donor->PowerUsage != PowerUsage)
            PowerUsage = donor->PowerUsage;
    }

    AClassType CCloakingDeviceArchetype::GetClassType() const
    {
        return A_CLASS_CLOAKING_DEVICE;
    }

    // Used by the "inherit=" donor copy. No self test.
    // Retail: 0x0626e0a0
    CCloakingDeviceArchetype& CCloakingDeviceArchetype::operator=(CCloakingDeviceArchetype const& other)
    {
        CAttachedEquipmentArchetype::operator=(other);
        PowerUsage = other.PowerUsage;
        CloakInTime = other.CloakInTime;
        CloakOutTime = other.CloakOutTime;
        CloakInFX = other.CloakInFX;
        CloakOutFX = other.CloakOutFX;
        return *this;
    }

    CCommodityArchetype::CCommodityArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , DecayPerSecond(0.0f)
        , LootAppearance(nullptr)
        , PodAppearance(nullptr)
    {
        ObjectType = OBJ_LOOT;
    }

    bool CCommodityArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("decay_per_second"))
        {
            DecayPerSecond = reader.GetValueFloat(0);
            return true;
        }

        if (ReadLootAppearance(reader, LootAppearance))
            return true;

        if (!reader.IsValue("pod_appearance"))
            return false;

        CEquipmentArchetype* found = LookupLootAppearance(reader.GetValueString());
        if (found != nullptr && found->GetClassType() == A_CLASS_CARGO_POD)
            PodAppearance = static_cast<CCargoPodArchetype*>(found);
        return true;

    }

    void CCommodityArchetype::Redefine(CRootArchetype const& other)
    {
        CEquipmentArchetype::Redefine(other);
        CCommodityArchetype const* donor = static_cast<CCommodityArchetype const*>(&other);
        if (donor->DecayPerSecond != DecayPerSecond)
            DecayPerSecond = donor->DecayPerSecond;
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
        float cap = HitPts * 0.25f;
        if (DecayPerSecond < cap)
            return DecayPerSecond;
        return cap;
    }

    CRepairKitArchetype::CRepairKitArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
        , LootAppearance(nullptr)
    {
    }

    bool CRepairKitArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        return ReadLootAppearance(reader, LootAppearance);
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
        , LootAppearance(nullptr)
    {
    }

    bool CShieldBatteryArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        return ReadLootAppearance(reader, LootAppearance);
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
        if (HPShieldTypesBegin == nullptr)
            return 0x22;
        int count = (int)(HPShieldTypesEnd - HPShieldTypesBegin);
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

        unsigned count = (HPShieldTypesBegin != nullptr)
                             ? (unsigned)(HPShieldTypesEnd - HPShieldTypesBegin)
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
            return (HPAttachmentType)HPShieldTypesBegin[index];
        return HP_TYPE_NONE;
    }
}
