// The equipment archetypes: Archetype::Equipment and its non-weapon leaves.
//
// Covers the attached equipment, power, engine, armor, shield, shield generator, thruster,
// scanner, light, tractor, cargo pod, FX equipment, repair droid, cloaking device, commodity,
// repair kit, shield battery, trade lane and loot crate archetypes. The original has all
// archetypes in one translation unit; here they are split by family.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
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
        // Shared prefix copy for the "inherit=" donor copy: the defaulted
        // CEquipmentArchetype::operator=, which runs CRootArchetype::operator= first (Companion
        // Release + AddRef) and then the equipment fields. The donor copy's later Release of the
        // donor Companion only balances because of that AddRef; a plain store would destroy the
        // donor's companion (e.g. light_equip.ini White -> SmallWhite -> MediumWhite). No self
        // test.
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
                // The donor copy, an immediately invoked lambda so that no invented name is
                // exported. A dispatch on GetClassType() grouped by memory shape: the original
                // reuses one leaf's operator= for siblings of the same layout. Classes with no
                // case (root, eq-obj, solar, ship, asteroid, dynamic asteroid, bare equipment,
                // attached equipment, projectile, and A_CLASS_ARMOR) copy no fields at all, as in
                // the original.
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
                        // CShieldGeneratorArchetype::operator='s body, which the original inlines.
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
                        // The original inlines this copy rather than calling
                        // CLauncherArchetype::operator=; same result.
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
                        // CGunArchetype::operator='s body, which the original inlines.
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
                    // and restore ownCompanion (whose AddRef above balanced the copy's Release).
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

        // Never reached, as in the original: CRootArchetype::Read already takes "hit_pts".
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

        // The no-argument GetValueString (the whole value).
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

    // Base default; overridden by many leaves.
    // Retail: 0x06325390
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

    // One body in the original for both classes.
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

    // Retail: 0x062f4460
    CLootCrateArchetype::CLootCrateArchetype(ICliObj* inCompanion)
        : CEquipmentArchetype(inCompanion)
    {
        // LoadEquipment inlines this constructor.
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

    // Also exported as the CCargoPodArchetype and CShieldArchetype operator=: the
    // CEquipmentArchetype part, then the attached-equipment fields. No self test.
    // Retail: 0x0626df50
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

    // Retail: 0x0626d450
    AClassType CPowerArchetype::GetClassType() const
    {
        return A_CLASS_POWER;
    }

    // Retail: 0x062d1740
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

    // Retail: 0x062f50b0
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

    // Retail: 0x062f51c0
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

    // Retail: 0x0626db50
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

    // Retail: 0x062f52d0
    bool CArmorArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("hit_pts_scale"))
            return false;

        HitPtsScale = reader.GetValueFloat(0);
        return true;
    }

    // The original shares one body with the CCommodityArchetype and CRepairDroidArchetype
    // Redefine.
    // Retail: 0x062f46f0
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

    // The original's "inherit=" donor copy also uses it for CRepairDroidArchetype,
    // CRepairKitArchetype and CShieldBatteryArchetype (same one-field shape). No self test.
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

    // Retail: 0x0626e5d0
    CShieldGeneratorArchetype::~CShieldGeneratorArchetype()
    {
        // Frees the hp-type array before the base destructors run.
        free(HPShieldTypesBegin);
        HPShieldTypesBegin = nullptr;
        HPShieldTypesEnd = nullptr;
        HPShieldTypesCap = nullptr;
    }


    // Retail: 0x0626e240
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
        // The base parts, the own scalars and the allocator byte are copied, then the array.
        HPShieldTypesAllocator = other.HPShieldTypesAllocator;
        CopyConstructHPTypes(HPShieldTypesBegin, HPShieldTypesEnd, HPShieldTypesCap,
                             other.HPShieldTypesBegin, other.HPShieldTypesEnd);
    }

    // Retail: 0x0626e3c0
    CShieldGeneratorArchetype& CShieldGeneratorArchetype::operator=(CShieldGeneratorArchetype const& other)
    {
        // No self test except around the array; HPShieldTypesAllocator is not copied.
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
        // The hp_shield_type push, the original's vector<unsigned> push_back: when full it grows
        // by the current size (by 1 when empty or below 2), else it appends in place.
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

    // Retail: 0x062f5980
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

    // HPType and MaxCapacity are not redefined.
    // Retail: 0x062f5d50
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

    // Retail: 0x0626ded0
    AClassType CShieldGeneratorArchetype::GetClassType() const
    {
        return A_CLASS_SHIELD_GENERATOR;
    }

    // Reads the single HPType field, unlike GetHPTypeByIndex, which walks the hp_shield_type
    // array.
    // Retail: 0x06262d50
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

    // Retail: 0x0626dec0
    HPAttachmentType CThrusterArchetype::GetHPType() const
    {
        return HP_TYPE_THRUSTER;
    }

    // Retail: 0x062f5f40
    bool CThrusterArchetype::Read(INIReader& reader)
    {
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

    // Retail: 0x062f5fb0
    void CThrusterArchetype::Redefine(CRootArchetype const& other)
    {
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

    // Retail: 0x062f4960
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

    // Retail: 0x062f49e0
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

    // Retail: 0x062f4aa0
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

    // Retail: 0x062f4b80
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

    // Retail: 0x062f4be0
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

    // Retail: 0x0626dec0
    AClassType CCargoPodArchetype::GetClassType() const
    {
        return A_CLASS_CARGO_POD;
    }

    // Retail: 0x0626ded0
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

    // Also used by the "inherit=" donor copy for CLootCrateArchetype (same bare
    // equipment shape). No self test.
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

    // Retail: 0x062f4fb0
    bool CInternalFXEquipArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("use_animation"))
            return false;

        UseAnimation.Value = StringAlloc(reader.GetValueString(), false);
        return true;
    }

    // Retail: 0x062f5000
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

    // Retail: 0x062f4ca0
    bool CRepairDroidArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (!reader.IsValue("repair_rate"))
            return false;

        RepairRate = reader.GetValueFloat(0);
        return true;
    }

    // The original shares one body with the CArmorArchetype and CCommodityArchetype Redefine.
    // Retail: 0x062f46f0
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

    // Retail: 0x062f56b0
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

    // Only PowerUsage is redefined; the other cloak fields are not.
    // Retail: 0x062f57a0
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

    // The original shares one body with the CArmorArchetype and CRepairDroidArchetype Redefine.
    // Retail: 0x062f46f0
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

    // Retail: 0x063624b0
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


    // Retail: 0x062f5e20
    int CShieldGeneratorArchetype::GetNumberOfHPTypes() const
    {
        // Falls back to 34, the size of the default table, when the hp_shield_type list is
        // empty.
        if (HPShieldTypesBegin == nullptr)
            return 0x22;
        int count = (int)(HPShieldTypesEnd - HPShieldTypesBegin);
        return count != 0 ? count : 0x22;
    }

    // Retail: 0x062f5e40
    HPAttachmentType CShieldGeneratorArchetype::GetHPTypeByIndex(int index) const
    {
        // The default hp-type table used when the shield generator has no hp_shield_type
        // list.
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
            // As in the original, 0..34 are accepted; index 34 is one past the table and reads
            // the value stored after it, CMunitionArchetype::s_BeamArchIndex.
            if (index >= 0 && index < 34)
                return DEFAULT_SHIELD_HP_TYPES[index];
            if (index == 0x22)
                return (HPAttachmentType)CMunitionArchetype::s_BeamArchIndex;
            return HP_TYPE_NONE;
        }
        // The original also accepts index == count (one past the end); here the range stops at
        // count, like CGunArchetype::GetHPTypeByIndex.
        if (index >= 0 && (unsigned)index < count)
            return (HPAttachmentType)HPShieldTypesBegin[index];
        return HP_TYPE_NONE;
    }
}
