// The equipment archetypes: CEquipmentArchetype and its subclasses, from the loot crate and
// the launchers to the projectile, munition, mine and counter-measure archetypes.
//
// Retail: Common.dll, class Archetype::Equipment and its subclasses.

#pragma once

#include "Common/Archetype.h"

namespace Archetype
{
    // Thin: Root + equipment scalars. sizeof 0x70. Leaf classes for alloc_equip switch.
    struct COMMON_API CEquipmentArchetype : public CRootArchetype  // retail: Equipment
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CEquipmentArchetype& operator=(CEquipmentArchetype const&) = default;

        explicit CEquipmentArchetype(ICliObj* companion = nullptr);

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // Base default 0 (unnamed HpAttachmentType value). Overridden by many leaves.
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // Slots 7-9 of retail's Equipment vftable (.rdata:0639988c..06399894).
        // Slot 7 (+0x1c). Base 0x1260 (ICF body `MOV EAX,ECX; RET`): the item is its own loot.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        // Slot 8 (+0x20). Base 0xc5390 (ICF body `XOR EAX,EAX; RET`): no cargo pod.
        virtual CCargoPodArchetype* GetPodAppearance();  // retail: get_pod_appearance
        // Slot 9 (+0x24). Base 0x3ba00 (ICF body `XOR AL,AL; RET`); AttachedEquipment says true.
        virtual bool IsAttached() const;  // retail: is_attached

        float Volume;                 // +0x5C
        bool UseCount;               // +0x60 default true
        int UnitsPerContainer;        // +0x64 default 1
        IDString TractoredExplosion; // +0x68 tractored_explosion
        bool Lootable;               // +0x6C lootable, default true
    };

    // sizeof 0x70 same as Equipment. listing ctor 0x94460 / LoadEquipment 0x97c50:
    // Equipment::Equipment then LootCrate vtable; get_class_type 8. No read/load override.
    struct COMMON_API CLootCrateArchetype : public CEquipmentArchetype  // retail: LootCrate
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CLootCrateArchetype& operator=(CLootCrateArchetype const&) = default;

        explicit CLootCrateArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    // sizeof 0x88. LoadEquipment operator_new / ctor 0x95310. listing AttachedEquipment::read 0x953b0.
    // retail: AttachedEquipment
    struct COMMON_API CAttachedEquipmentArchetype : public CEquipmentArchetype
    {
    public:
        explicit CAttachedEquipmentArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual bool IsAttached() const;  // retail: is_attached

        // Retail Archetype::AttachedEquipment::operator=, one of the "inherit=" shape-copy
        // family driven by Equipment::InheritFrom (FUN_062f3ea0's dispatch).
        CAttachedEquipmentArchetype& operator=(CAttachedEquipmentArchetype const& other);

        IDString SeparationExplosion; // +0x70
        IDString DebrisType;          // +0x74
        float ChildImpulse;            // +0x78
        float ParentImpulse;           // +0x7c
        CacheString HPChild;           // +0x80  INI HP_child string; not engine bind
        int Toughness;                 // +0x84
    };

    // sizeof 0xa0. ctor 0x96010. Parent of Gun / MineDropper / CMDropper. listing read 0x960f0.
    struct COMMON_API CLauncherArchetype : public CAttachedEquipmentArchetype  // retail: Launcher
    {
    public:
        explicit CLauncherArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Retail Archetype::Launcher::operator=, part of the "inherit=" shape-copy family;
        // see Equipment::InheritFrom.
        CLauncherArchetype& operator=(CLauncherArchetype const& other);

        float DamagePerFire;              // +0x88
        float PowerUsage;                 // +0x8c
        float RefireDelay;                // +0x90
        float MuzzleVelocity;             // +0x94
        IDString ProjectileArchetype;    // +0x98  CELauncher GetEquipment
        CacheString UseAnimation;         // +0x9c
    };

    // sizeof 0x80. CEPower reads Capacity @ +0x70 / thrustCapacity @ +0x78.
    struct COMMON_API CPowerArchetype : public CEquipmentArchetype  // retail: Power
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CPowerArchetype& operator=(CPowerArchetype const&) = default;

        explicit CPowerArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float Capacity;            // +0x70
        float ChargeRate;          // +0x74
        float ThrustCapacity;      // +0x78
        float ThrustChargeRate;    // +0x7c
    };

    // Retail size 0x8c.
    struct COMMON_API CEngineArchetype : public CEquipmentArchetype  // retail: Engine
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CEngineArchetype& operator=(CEngineArchetype const&) = default;

        explicit CEngineArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // INI keys from Engine::read (0x062950b0).
        float ThrustMultiplier;           // +0x70  max_force; GetThrust multiplies by this
        float LinearDrag;                 // +0x74  GetLinearDrag returns this; GetCruiseDrag adds CRUISE_DRAG
        float PowerDrawFactor;            // +0x78  power_usage; GetPowerDraw multiplies abs(throttle) by this
        float CruisePowerUsage;           // +0x7c  cruise_power_usage; GetCruisePowerDraw returns this
        float CruiseChargeTime;           // +0x80  cruise_charge_time; EngageCruise seeds the charge timer
        bool Indestructible;             // +0x84  indestructible
        float ReverseFraction;            // +0x88  reverse_fraction; GetThrust uses ONLY when throttle < 0
    };

    // Retail size 0x74.
    struct COMMON_API CArmorArchetype : public CEquipmentArchetype  // retail: Armor
    {
    public:
        explicit CArmorArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Retail Archetype::Armor::operator=, part of the
        // "inherit=" shape-copy family -- reused verbatim for RepairDroid/RepairKit/
        // ShieldBattery too (same Equipment+1-field shape); see Equipment::InheritFrom.
        CArmorArchetype& operator=(CArmorArchetype const& other);

        float HitPtsScale;   // +0x70  hit_pts_scale, default 1
    };

    // Retail size 0x88.
    struct COMMON_API CShieldArchetype : public CAttachedEquipmentArchetype  // retail: Shield
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CShieldArchetype& operator=(CShieldArchetype const&) = default;

        explicit CShieldArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    // retail: ShieldGenerator
    // Retail size 0xb8.
    struct COMMON_API CShieldGeneratorArchetype : public CAttachedEquipmentArchetype
    {
    public:
        explicit CShieldGeneratorArchetype(ICliObj* companion = nullptr);
        // 0xe240 (??0ShieldGenerator@Archetype@@QAE@ABU01@@Z): memberwise, the hp_shield_type
        // array copied into a block of exactly its size (retail's VC6 vector copy ctor).
        CShieldGeneratorArchetype(CShieldGeneratorArchetype const& other);
        // 0xe3c0: Root::operator= and every scalar inline, then the VC6 vector operator= on
        // the hp_shield_type array (capacity kept when it suffices).
        CShieldGeneratorArchetype& operator=(CShieldGeneratorArchetype const& other);
        virtual ~CShieldGeneratorArchetype();
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        int GetNumberOfHPTypes() const;  // retail: get_number_of_hp_types
        HPAttachmentType GetHPTypeByIndex(int index) const;  // retail: get_hp_type_by_index

        unsigned HPType;              // +0x88  hp_type (single), default 5 = HP_TYPE_SHIELD_GENERATOR
        IDString ShieldType;         // +0x8c  shield_type
        float RegenerationRate;       // +0x90
        float MaxCapacity;            // +0x94
        float ConstantPowerDraw;      // +0x98
        float RebuildPowerDraw;       // +0x9c
        float OfflineThreshold;       // +0xa0
        float OfflineRebuildTime;     // +0xa4
        // +0xa8 the allocator byte of retail's VC6 vector<unsigned> hp_shield_type (+0xa8..+0xb7):
        // read (062f5bc1) and operator= pass +0xa8 as the vector, the ctor stores the byte from a
        // stack allocator and the copy ctor copies it. Zero in the port.
        unsigned char HPShieldTypesAllocator;
        // +0xac/+0xb0/+0xb4: malloc'd [begin,end,cap) array of hp_shield_type ids (retail
        // VC6 vector<unsigned>, doubling growth). ~ShieldGenerator frees hpShieldTypesBegin.
        unsigned* HPShieldTypesBegin;  // +0xac
        unsigned* HPShieldTypesEnd;    // +0xb0
        unsigned* HPShieldTypesCap;    // +0xb4
    };

    // Retail size 0x90.
    struct COMMON_API CThrusterArchetype : public CAttachedEquipmentArchetype  // retail: Thruster
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CThrusterArchetype& operator=(CThrusterArchetype const&) = default;

        explicit CThrusterArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float PowerUsage; // +0x88
        float MaxThrust;  // +0x8C
    };

    // Retail size 0xd4.
    struct COMMON_API CGunArchetype : public CLauncherArchetype  // retail: Gun
    {
    public:
        explicit CGunArchetype(ICliObj* companion = nullptr);
        // 0xea00 (??0Gun@Archetype@@QAE@ABU01@@Z): memberwise, the hp_gun_type array copied
        // into a block of exactly its size (retail's VC6 vector copy ctor).
        CGunArchetype(CGunArchetype const& other);
        // 0xebe0: Root::operator= and every scalar inline, then the VC6 vector operator= on the
        // hp_gun_type array (capacity kept when it suffices), then +0xcc / +0xd0.
        CGunArchetype& operator=(CGunArchetype const& other);
        ~CGunArchetype();
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float GetMunitionRange() const;  // retail: get_munition_range
        int GetNumberOfHPTypes() const;  // retail: get_number_of_hp_types

        float DispersionAngle;            // +0xa0  degrees * 0.01745329
        float TurnRate;                   // +0xa4  ctor 15 deg in rad
        float AzimuthMin;                 // +0xa8
        float AzimuthMax;                 // +0xac
        float ElevationMin;               // +0xb0
        float ElevationMax;               // +0xb4
        bool AzimuthValid;               // +0xb8
        bool ElevationValid;             // +0xb9
        bool AutoTurret;                 // +0xba
        // +0xbc the allocator byte of retail's VC6 vector<unsigned> hp_gun_type (+0xbc..+0xcb):
        // read (062f65e6) and operator= pass +0xbc as the vector, the ctor stores the byte from a
        // stack allocator and the copy ctor copies it. Zero in the port. Aligned to 4 like the
        // vector object it stands for, so +0xbb stays alignment padding.
        alignas(4) unsigned char HPGunTypesAllocator; // +0xbc
        // +0xc0/+0xc4/+0xc8: malloc'd [begin,end,cap) array of hp_gun_type ids (retail
        // VC6 vector<unsigned>, doubling growth). ~Gun frees hpGunTypesBegin.
        unsigned* HPGunTypesBegin;              // +0xc0
        unsigned* HPGunTypesEnd;                // +0xc4
        unsigned* HPGunTypesCap;                // +0xc8
        mutable bool RangeCached;              // +0xcc  get_munition_range() memoized-flag
        mutable float CachedMunitionRange;      // +0xd0  get_munition_range() cached result

        HPAttachmentType GetHPTypeByIndex(int index) const;  // retail: get_hp_type_by_index
    };

    // Retail size 0xa0.
    struct COMMON_API CMineDropperArchetype : public CLauncherArchetype  // retail: MineDropper
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CMineDropperArchetype& operator=(CMineDropperArchetype const&) = default;

        explicit CMineDropperArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
    };

    // retail: CounterMeasureDropper
    // Retail size 0xa4.
    struct COMMON_API CCounterMeasureDropperArchetype : public CLauncherArchetype
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CCounterMeasureDropperArchetype& operator=(CCounterMeasureDropperArchetype const&) = default;

        explicit CCounterMeasureDropperArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float AIRangeSq;   // +0xa0  ai_range, squared on read; default 0
    };

    // Retail size 0x7c.
    struct COMMON_API CScannerArchetype : public CEquipmentArchetype  // retail: Scanner
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CScannerArchetype& operator=(CScannerArchetype const&) = default;

        explicit CScannerArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float PowerThreshold;         // +0x70  power_usage, cargo scan power check
        float RadarRange;             // +0x74  range, GetRadarRange scan range multiplier
        float CargoScanRange;         // +0x78  cargo_scan_range, GetCargoScanRange
    };

    // Retail size 0x74.
    struct COMMON_API CLightArchetype : public CEquipmentArchetype  // retail: Light
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CLightArchetype& operator=(CLightArchetype const&) = default;

        explicit CLightArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type

        bool AlwaysOn;       // +0x70  always_on, default true
        bool DockingLight;   // +0x71  docking_light, default false
    };

    // Retail size 0x78.
    struct COMMON_API CTractorArchetype : public CEquipmentArchetype  // retail: Tractor
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CTractorArchetype& operator=(CTractorArchetype const&) = default;

        explicit CTractorArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float MaxLength;   // +0x70  max_length, default 0
        float ReachSpeed;  // +0x74  reach_speed, default 100.0
    };

    // Retail size 0x88.
    struct COMMON_API CCargoPodArchetype : public CAttachedEquipmentArchetype  // retail: CargoPod
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CCargoPodArchetype& operator=(CCargoPodArchetype const&) = default;

        explicit CCargoPodArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
    };

    // retail: AttachedFXEquip
    // Retail size 0x70.
    struct COMMON_API CAttachedFXEquipArchetype : public CEquipmentArchetype
    {
    public:
        explicit CAttachedFXEquipArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Retail Archetype::AttachedFXEquip::operator=, part of the "inherit=" shape-copy
        // family -- reused verbatim for LootCrate too (same bare-Equipment shape); see
        // Equipment::InheritFrom.
        CAttachedFXEquipArchetype& operator=(CAttachedFXEquipArchetype const& other);
    };

    // retail: InternalFXEquip
    // Retail size 0x74.
    struct COMMON_API CInternalFXEquipArchetype : public CEquipmentArchetype
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CInternalFXEquipArchetype& operator=(CInternalFXEquipArchetype const&) = default;

        explicit CInternalFXEquipArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        CacheString UseAnimation;   // +0x70  use_animation
    };

    // Retail size 0x74.
    struct COMMON_API CRepairDroidArchetype : public CEquipmentArchetype  // retail: RepairDroid
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CRepairDroidArchetype& operator=(CRepairDroidArchetype const&) = default;

        explicit CRepairDroidArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float RepairRate;   // +0x70  repair_rate, default 0
    };

    // retail: CloakingDevice
    // Retail size 0x9c.
    struct COMMON_API CCloakingDeviceArchetype : public CAttachedEquipmentArchetype
    {
    public:
        explicit CCloakingDeviceArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Retail Archetype::CloakingDevice::operator=, part of the "inherit=" shape-copy
        // family; see Equipment::InheritFrom.
        CCloakingDeviceArchetype& operator=(CCloakingDeviceArchetype const& other);

        float PowerUsage;      // +0x88  power_usage
        float CloakInTime;     // +0x8c  cloakin_time
        float CloakOutTime;    // +0x90  cloakout_time
        unsigned CloakInFX;    // +0x94  cloakin_fx, CreateID
        unsigned CloakOutFX;   // +0x98  cloakout_fx, CreateID
    };

    // sizeof 0x7c. listing read 0x94550. get_class_type 0xa.
    struct COMMON_API CCommodityArchetype : public CEquipmentArchetype  // retail: Commodity
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CCommodityArchetype& operator=(CCommodityArchetype const&) = default;

        explicit CCommodityArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float GetDecayPerSecond() const;  // retail: get_decay_per_second
        // Slot 7, 0x94720: lootAppearance (+0x74), or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        // Slot 8, 0x94730: podAppearance (+0x78) as stored.
        virtual CCargoPodArchetype* GetPodAppearance();  // retail: get_pod_appearance

        float DecayPerSecond;             // +0x70
        CEquipmentArchetype* LootAppearance;        // +0x74  GetEquipmentByName; miss → 0
        CCargoPodArchetype* PodAppearance;          // +0x78  only if class 9
    };

    // sizeof 0x74. listing read 0x94d60 shared with ShieldBattery.
    struct COMMON_API CRepairKitArchetype : public CEquipmentArchetype  // retail: RepairKit
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CRepairKitArchetype& operator=(CRepairKitArchetype const&) = default;

        explicit CRepairKitArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // Slot 7, 0x94e30 (one body for RepairKit and ShieldBattery): lootAppearance (+0x70),
        // or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* LootAppearance;        // +0x70
    };

    // Retail size 0x74.
    struct COMMON_API CShieldBatteryArchetype : public CEquipmentArchetype  // retail: ShieldBattery
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CShieldBatteryArchetype& operator=(CShieldBatteryArchetype const&) = default;

        explicit CShieldBatteryArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // Slot 7, 0x94e30 (one body for RepairKit and ShieldBattery): lootAppearance (+0x70),
        // or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* LootAppearance;        // +0x70
    };

    // sizeof 0x70 same as Equipment; get_class_type 0x1d.
    // retail: TradeLaneEquip
    struct COMMON_API CTradeLaneEquipArchetype : public CEquipmentArchetype
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CTradeLaneEquipArchetype& operator=(CTradeLaneEquipArchetype const&) = default;

        explicit CTradeLaneEquipArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    // sizeof 0x80. Base of Munition / Mine / CounterMeasure. listing read 0x96de0.
    struct COMMON_API CProjectileArchetype : public CEquipmentArchetype  // retail: Projectile
    {
    public:
        explicit CProjectileArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // Slot 7, 0x96f90: lootAppearance (+0x7c), or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        // Retail Archetype::Projectile::operator=. Not used by FUN_062f3ea0's dispatch
        // (Munition/Mine/CounterMeasure::operator= each inline it), but a real retail symbol.
        CProjectileArchetype& operator=(CProjectileArchetype const& other);

        float Lifetime;                   // +0x70
        float OwnerSafeTime;              // +0x74  default -1
        bool RequiresAmmo;               // +0x78
        bool ForceGunOri;                // +0x79
        CEquipmentArchetype* LootAppearance;        // +0x7c
    };

    // sizeof 0xb0. listing read 0x97090. load 0x97450 (empty DA_archetype → BEAM_ARCH).
    struct COMMON_API CMunitionArchetype : public CProjectileArchetype  // retail: Munition
    {
    public:
        explicit CMunitionArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual bool Load();  // retail: load
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // BEAM_ARCH_INDEX (protected, below; export ordinal 1223, .data 0x063ecd20, initially
        // -1) is the lazily-filled, non-const cache of the "BEAM_ARCH" compound archetype
        // handle that these load and free.
        static void LoadBeamArchIdx();
        static void FreeBeamArchIdx();

        // Seeker values, from the "seeker" key's tokens (Munition::read).
        enum : unsigned
        {
            SEEKER_NONE = 0,
            SEEKER_DUMB = 1,
            SEEKER_LOCK = 2,
        };

        bool IsGuided() const { return Seeker != SEEKER_NONE; }  // retail: is_guided

        // Retail Archetype::Munition::operator=, part of the "inherit=" shape-copy family;
        // see Equipment::InheritFrom.
        CMunitionArchetype& operator=(CMunitionArchetype const& other);

        float HullDamage;                 // +0x80  damage / hull_damage
        float EnergyDamage;               // +0x84
        IDString WeaponType;             // +0x88
        IDString Motor;                  // +0x8c
        unsigned Seeker;                  // +0x90  SEEKER_NONE / SEEKER_DUMB / SEEKER_LOCK
        float TimeToLock;                 // +0x94
        float SeekerRange;                // +0x98
        float SeekerFovCos;               // +0x9c  cos(deg * 0.01745329), default 1
        float MaxAngularVelocity;         // +0xa0  default 100
        float DetonationDistSq;           // +0xa4  dist * dist
        unsigned HPType;                  // +0xa8  PTR_s_hp_gun table, default 4
        bool CruiseDisruptor;            // +0xac

    protected:
        // Protected in retail: ?free_resources@Munition@Archetype@@MAEXXZ (MAE) and
        // ?BEAM_ARCH_INDEX@Munition@Archetype@@1JA (1 = protected static).
        virtual void FreeResources();  // retail: free_resources
        static long s_BeamArchIndex;  // retail: BEAM_ARCH_INDEX

        // ShieldGenerator::get_hp_type_by_index (062f5e40) reads its default table
        // DAT_063ecc98[0..0x22]; entry 0x22 is one past the 34-dword table and lands on
        // BEAM_ARCH_INDEX (.data 063ecd20), which retail returns as the hp type.
        friend struct CShieldGeneratorArchetype;
    };

    // Retail size 0x94.
    struct COMMON_API CMineArchetype : public CProjectileArchetype  // retail: Mine
    {
    public:
        explicit CMineArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Retail Archetype::Mine::operator=, part of the "inherit=" shape-copy family; see
        // Equipment::InheritFrom.
        CMineArchetype& operator=(CMineArchetype const& other);

        float LinearDrag;                 // +0x80
        float DetonationDist;             // +0x84  not squared
        float SeekDist;                   // +0x88
        float Acceleration;               // +0x8c  default -1
        float TopSpeed;                   // +0x90  default 40
    };

    // retail: CounterMeasure
    // Retail size 0x8c.
    struct COMMON_API CCounterMeasureArchetype : public CProjectileArchetype
    {
    public:
        explicit CCounterMeasureArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Retail Archetype::CounterMeasure::operator=, part of the "inherit=" shape-copy
        // family; see Equipment::InheritFrom.
        CCounterMeasureArchetype& operator=(CCounterMeasureArchetype const& other);

        float LinearDrag;                 // +0x80
        float Range;                      // +0x84
        int DiversionPctg;                // +0x88  _ftol of diversion_pctg
    };
}
