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

        float m_Volume;                 // +0x5C
        bool m_UseCount;               // +0x60 default true
        int m_UnitsPerContainer;        // +0x64 default 1
        IDString m_TractoredExplosion; // +0x68 tractored_explosion
        bool m_Lootable;               // +0x6C lootable, default true
    };

    static_assert(sizeof(CEquipmentArchetype) == 0x70, "Equipment sizeof 0x70");
    static_assert(offsetof(CEquipmentArchetype, m_Volume) == 0x5C, "Equipment+0x5C volume");
    static_assert(offsetof(CEquipmentArchetype, m_UseCount) == 0x60, "Equipment+0x60 use_count");
    static_assert(offsetof(CEquipmentArchetype, m_UnitsPerContainer) == 0x64, "Equipment+0x64 units_per_container");
    static_assert(offsetof(CEquipmentArchetype, m_TractoredExplosion) == 0x68, "Equipment+0x68 tractored_explosion");
    static_assert(offsetof(CEquipmentArchetype, m_Lootable) == 0x6C, "Equipment+0x6C lootable");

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

    static_assert(sizeof(CLootCrateArchetype) == 0x70, "CLootCrateArchetype sizeof 0x70");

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

        IDString m_SeparationExplosion; // +0x70
        IDString m_DebrisType;          // +0x74
        float m_ChildImpulse;            // +0x78
        float m_ParentImpulse;           // +0x7c
        CacheString m_HPChild;           // +0x80  INI HP_child string; not engine bind
        int m_Toughness;                 // +0x84
    };

    static_assert(sizeof(CAttachedEquipmentArchetype) == 0x88, "CAttachedEquipmentArchetype sizeof 0x88");
    static_assert(offsetof(CAttachedEquipmentArchetype, m_SeparationExplosion) == 0x70,
                  "CAttachedEquipmentArchetype+0x70 separation_explosion");
    static_assert(offsetof(CAttachedEquipmentArchetype, m_HPChild) == 0x80, "CAttachedEquipmentArchetype+0x80 HP_child");
    static_assert(offsetof(CAttachedEquipmentArchetype, m_Toughness) == 0x84, "CAttachedEquipmentArchetype+0x84 toughness");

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

        float m_DamagePerFire;              // +0x88
        float m_PowerUsage;                 // +0x8c
        float m_RefireDelay;                // +0x90
        float m_MuzzleVelocity;             // +0x94
        IDString m_ProjectileArchetype;    // +0x98  CELauncher GetEquipment
        CacheString m_UseAnimation;         // +0x9c
    };

    static_assert(sizeof(CLauncherArchetype) == 0xa0, "Launcher sizeof 0xa0");
    static_assert(offsetof(CLauncherArchetype, m_DamagePerFire) == 0x88, "Launcher+0x88 damage_per_fire");
    static_assert(offsetof(CLauncherArchetype, m_ProjectileArchetype) == 0x98,
                  "Launcher+0x98 projectile_archetype");
    static_assert(offsetof(CLauncherArchetype, m_UseAnimation) == 0x9c, "Launcher+0x9c use_animation");

    // sizeof 0x80. CEPower reads Capacity @ +0x70 / m_ThrustCapacity @ +0x78.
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

        float m_Capacity;            // +0x70
        float m_ChargeRate;          // +0x74
        float m_ThrustCapacity;      // +0x78
        float m_ThrustChargeRate;    // +0x7c
    };

    static_assert(sizeof(CPowerArchetype) == 0x80, "Power sizeof 0x80");
    static_assert(offsetof(CPowerArchetype, m_Capacity) == 0x70, "Power+0x70 capacity");
    static_assert(offsetof(CPowerArchetype, m_ThrustCapacity) == 0x78, "Power+0x78 thrust_capacity");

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
        float m_ThrustMultiplier;           // +0x70  max_force; GetThrust multiplies by this
        float m_LinearDrag;                 // +0x74  GetLinearDrag returns this; GetCruiseDrag adds CRUISE_DRAG
        float m_PowerDrawFactor;            // +0x78  power_usage; GetPowerDraw multiplies abs(throttle) by this
        float m_CruisePowerUsage;           // +0x7c  cruise_power_usage; GetCruisePowerDraw returns this
        float m_CruiseChargeTime;           // +0x80  cruise_charge_time; EngageCruise seeds the charge timer
        bool m_Indestructible;             // +0x84  indestructible
        float m_ReverseFraction;            // +0x88  reverse_fraction; GetThrust uses ONLY when throttle < 0
    };

    static_assert(sizeof(CEngineArchetype) == 0x8c, "Engine sizeof 0x8c");
    static_assert(offsetof(CEngineArchetype, m_ThrustMultiplier) == 0x70, "Engine+0x70 max_force");
    static_assert(offsetof(CEngineArchetype, m_LinearDrag) == 0x74, "Engine+0x74 linear_drag");
    static_assert(offsetof(CEngineArchetype, m_PowerDrawFactor) == 0x78, "Engine+0x78 power_usage");
    static_assert(offsetof(CEngineArchetype, m_CruisePowerUsage) == 0x7c, "Engine+0x7c cruise_power_usage");
    static_assert(offsetof(CEngineArchetype, m_CruiseChargeTime) == 0x80, "Engine+0x80 cruise_charge_time");
    static_assert(offsetof(CEngineArchetype, m_Indestructible) == 0x84, "Engine+0x84 indestructible");
    static_assert(offsetof(CEngineArchetype, m_ReverseFraction) == 0x88, "Engine+0x88 reverse_fraction");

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

        float m_HitPtsScale;   // +0x70  hit_pts_scale, default 1
    };

    static_assert(sizeof(CArmorArchetype) == 0x74, "Armor sizeof 0x74");
    static_assert(offsetof(CArmorArchetype, m_HitPtsScale) == 0x70, "Armor+0x70 hit_pts_scale");

    struct COMMON_API CShieldArchetype : public CAttachedEquipmentArchetype  // retail: Shield
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CShieldArchetype& operator=(CShieldArchetype const&) = default;

        explicit CShieldArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    static_assert(sizeof(CShieldArchetype) == 0x88, "Shield sizeof 0x88");

    // retail: ShieldGenerator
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

        unsigned m_HPType;              // +0x88  hp_type (single), default 5 = HP_TYPE_SHIELD_GENERATOR
        IDString m_ShieldType;         // +0x8c  shield_type
        float m_RegenerationRate;       // +0x90
        float m_MaxCapacity;            // +0x94
        float m_ConstantPowerDraw;      // +0x98
        float m_RebuildPowerDraw;       // +0x9c
        float m_OfflineThreshold;       // +0xa0
        float m_OfflineRebuildTime;     // +0xa4
        // +0xa8 the allocator byte of retail's VC6 vector<unsigned> hp_shield_type (+0xa8..+0xb7):
        // read (062f5bc1) and operator= pass +0xa8 as the vector, the ctor stores the byte from a
        // stack allocator and the copy ctor copies it. Zero in the port.
        unsigned char m_HPShieldTypesAllocator;
        // +0xac/+0xb0/+0xb4: malloc'd [begin,end,cap) array of hp_shield_type ids (retail
        // VC6 vector<unsigned>, doubling growth). ~ShieldGenerator frees m_HPShieldTypesBegin.
        unsigned* m_HPShieldTypesBegin;  // +0xac
        unsigned* m_HPShieldTypesEnd;    // +0xb0
        unsigned* m_HPShieldTypesCap;    // +0xb4
    };

    static_assert(sizeof(CShieldGeneratorArchetype) == 0xb8, "CShieldGeneratorArchetype sizeof 0xb8");
    static_assert(offsetof(CShieldGeneratorArchetype, m_HPType) == 0x88, "CShieldGeneratorArchetype+0x88 hp_type");
    static_assert(offsetof(CShieldGeneratorArchetype, m_ShieldType) == 0x8c, "CShieldGeneratorArchetype+0x8c shield_type");
    static_assert(offsetof(CShieldGeneratorArchetype, m_RegenerationRate) == 0x90,
                  "CShieldGeneratorArchetype+0x90 regeneration_rate");
    static_assert(offsetof(CShieldGeneratorArchetype, m_OfflineRebuildTime) == 0xa4,
                  "CShieldGeneratorArchetype+0xa4 offline_rebuild_time");
    static_assert(offsetof(CShieldGeneratorArchetype, m_HPShieldTypesBegin) == 0xac,
                  "CShieldGeneratorArchetype+0xac hp_shield_type array begin");
    static_assert(offsetof(CShieldGeneratorArchetype, m_HPShieldTypesEnd) == 0xb0,
                  "CShieldGeneratorArchetype+0xb0 hp_shield_type array end");
    static_assert(offsetof(CShieldGeneratorArchetype, m_HPShieldTypesCap) == 0xb4,
                  "CShieldGeneratorArchetype+0xb4 hp_shield_type array cap");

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

        float m_PowerUsage; // +0x88
        float m_MaxThrust;  // +0x8C
    };

    static_assert(sizeof(CThrusterArchetype) == 0x90, "Thruster sizeof 0x90");
    static_assert(offsetof(CThrusterArchetype, m_PowerUsage) == 0x88, "Thruster+0x88 power");
    static_assert(offsetof(CThrusterArchetype, m_MaxThrust) == 0x8C, "Thruster+0x8C thrust");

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

        float m_DispersionAngle;            // +0xa0  degrees * 0.01745329
        float m_TurnRate;                   // +0xa4  ctor 15 deg in rad
        float m_AzimuthMin;                 // +0xa8
        float m_AzimuthMax;                 // +0xac
        float m_ElevationMin;               // +0xb0
        float m_ElevationMax;               // +0xb4
        bool m_AzimuthValid;               // +0xb8
        bool m_ElevationValid;             // +0xb9
        bool m_AutoTurret;                 // +0xba
        // +0xbc the allocator byte of retail's VC6 vector<unsigned> hp_gun_type (+0xbc..+0xcb):
        // read (062f65e6) and operator= pass +0xbc as the vector, the ctor stores the byte from a
        // stack allocator and the copy ctor copies it. Zero in the port. Aligned to 4 like the
        // vector object it stands for, so +0xbb stays alignment padding.
        alignas(4) unsigned char m_HPGunTypesAllocator; // +0xbc
        // +0xc0/+0xc4/+0xc8: malloc'd [begin,end,cap) array of hp_gun_type ids (retail
        // VC6 vector<unsigned>, doubling growth). ~Gun frees m_HPGunTypesBegin.
        unsigned* m_HPGunTypesBegin;              // +0xc0
        unsigned* m_HPGunTypesEnd;                // +0xc4
        unsigned* m_HPGunTypesCap;                // +0xc8
        mutable bool m_RangeCached;              // +0xcc  get_munition_range() memoized-flag
        mutable float m_CachedMunitionRange;      // +0xd0  get_munition_range() cached result

        HPAttachmentType GetHPTypeByIndex(int index) const;  // retail: get_hp_type_by_index
    };

    static_assert(sizeof(CGunArchetype) == 0xd4, "Gun sizeof 0xd4");
    static_assert(offsetof(CGunArchetype, m_DispersionAngle) == 0xa0, "Gun+0xa0 dispersion_angle");
    static_assert(offsetof(CGunArchetype, m_TurnRate) == 0xa4, "Gun+0xa4 turn_rate");
    static_assert(offsetof(CGunArchetype, m_AutoTurret) == 0xba, "Gun+0xba auto_turret");
    static_assert(offsetof(CGunArchetype, m_HPGunTypesAllocator) == 0xbc, "Gun+0xbc hp_gun_type allocator");
    static_assert(offsetof(CGunArchetype, m_HPGunTypesBegin) == 0xc0, "Gun+0xc0 hp_gun_type array begin");
    static_assert(offsetof(CGunArchetype, m_HPGunTypesEnd) == 0xc4, "Gun+0xc4 hp_gun_type array end");
    static_assert(offsetof(CGunArchetype, m_HPGunTypesCap) == 0xc8, "Gun+0xc8 hp_gun_type array cap");
    static_assert(offsetof(CGunArchetype, m_RangeCached) == 0xcc, "Gun+0xcc range cached flag");
    static_assert(offsetof(CGunArchetype, m_CachedMunitionRange) == 0xd0, "Gun+0xd0 cached munition range");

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

    static_assert(sizeof(CMineDropperArchetype) == 0xa0, "CMineDropperArchetype sizeof 0xa0");

    // retail: CounterMeasureDropper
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

        float m_AIRangeSq;   // +0xa0  ai_range, squared on read; default 0
    };

    static_assert(sizeof(CCounterMeasureDropperArchetype) == 0xa4, "CCounterMeasureDropperArchetype sizeof 0xa4");
    static_assert(offsetof(CCounterMeasureDropperArchetype, m_AIRangeSq) == 0xa0,
                  "CCounterMeasureDropperArchetype+0xa0 ai_range^2");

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

        float m_PowerThreshold;         // +0x70  power_usage, cargo scan power check
        float m_RadarRange;             // +0x74  range, GetRadarRange scan range multiplier
        float m_CargoScanRange;         // +0x78  cargo_scan_range, GetCargoScanRange
    };

    static_assert(sizeof(CScannerArchetype) == 0x7c, "Scanner sizeof 0x7c");

    struct COMMON_API CLightArchetype : public CEquipmentArchetype  // retail: Light
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CLightArchetype& operator=(CLightArchetype const&) = default;

        explicit CLightArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type

        bool m_AlwaysOn;       // +0x70  always_on, default true
        bool m_DockingLight;   // +0x71  docking_light, default false
    };

    static_assert(sizeof(CLightArchetype) == 0x74, "Light sizeof 0x74");
    static_assert(offsetof(CLightArchetype, m_AlwaysOn) == 0x70, "Light+0x70 always_on");
    static_assert(offsetof(CLightArchetype, m_DockingLight) == 0x71, "Light+0x71 docking_light");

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

        float m_MaxLength;   // +0x70  max_length, default 0
        float m_ReachSpeed;  // +0x74  reach_speed, default 100.0
    };

    static_assert(sizeof(CTractorArchetype) == 0x78, "Tractor sizeof 0x78");
    static_assert(offsetof(CTractorArchetype, m_MaxLength) == 0x70, "Tractor+0x70 max_length");
    static_assert(offsetof(CTractorArchetype, m_ReachSpeed) == 0x74, "Tractor+0x74 reach_speed");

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

    static_assert(sizeof(CCargoPodArchetype) == 0x88, "CargoPod sizeof 0x88");

    // retail: AttachedFXEquip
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

    static_assert(sizeof(CAttachedFXEquipArchetype) == 0x70, "CAttachedFXEquipArchetype sizeof 0x70");

    // retail: InternalFXEquip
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

        CacheString m_UseAnimation;   // +0x70  use_animation
    };

    static_assert(sizeof(CInternalFXEquipArchetype) == 0x74, "CInternalFXEquipArchetype sizeof 0x74");
    static_assert(offsetof(CInternalFXEquipArchetype, m_UseAnimation) == 0x70, "CInternalFXEquipArchetype+0x70 use_animation");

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

        float m_RepairRate;   // +0x70  repair_rate, default 0
    };

    static_assert(sizeof(CRepairDroidArchetype) == 0x74, "RepairDroid sizeof 0x74");
    static_assert(offsetof(CRepairDroidArchetype, m_RepairRate) == 0x70, "RepairDroid+0x70 repair_rate");

    // retail: CloakingDevice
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

        float m_PowerUsage;      // +0x88  power_usage
        float m_CloakInTime;     // +0x8c  cloakin_time
        float m_CloakOutTime;    // +0x90  cloakout_time
        unsigned m_CloakInFX;    // +0x94  cloakin_fx, CreateID
        unsigned m_CloakOutFX;   // +0x98  cloakout_fx, CreateID
    };

    static_assert(sizeof(CCloakingDeviceArchetype) == 0x9c, "CCloakingDeviceArchetype sizeof 0x9c");
    static_assert(offsetof(CCloakingDeviceArchetype, m_PowerUsage) == 0x88, "CCloakingDeviceArchetype+0x88 power_usage");
    static_assert(offsetof(CCloakingDeviceArchetype, m_CloakOutFX) == 0x98, "CCloakingDeviceArchetype+0x98 cloakout_fx");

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
        // Slot 7, 0x94720: m_LootAppearance (+0x74), or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        // Slot 8, 0x94730: m_PodAppearance (+0x78) as stored.
        virtual CCargoPodArchetype* GetPodAppearance();  // retail: get_pod_appearance

        float m_DecayPerSecond;             // +0x70
        CEquipmentArchetype* m_LootAppearance;        // +0x74  GetEquipmentByName; miss → 0
        CCargoPodArchetype* m_PodAppearance;          // +0x78  only if class 9
    };

    static_assert(sizeof(CCommodityArchetype) == 0x7c, "Commodity sizeof 0x7c");
    static_assert(offsetof(CCommodityArchetype, m_DecayPerSecond) == 0x70, "Commodity+0x70 decay_per_second");
    static_assert(offsetof(CCommodityArchetype, m_LootAppearance) == 0x74, "Commodity+0x74 loot_appearance");
    static_assert(offsetof(CCommodityArchetype, m_PodAppearance) == 0x78, "Commodity+0x78 pod_appearance");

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
        // Slot 7, 0x94e30 (one body for RepairKit and ShieldBattery): m_LootAppearance (+0x70),
        // or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* m_LootAppearance;        // +0x70
    };

    static_assert(sizeof(CRepairKitArchetype) == 0x74, "RepairKit sizeof 0x74");
    static_assert(offsetof(CRepairKitArchetype, m_LootAppearance) == 0x70, "RepairKit+0x70 loot_appearance");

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
        // Slot 7, 0x94e30 (one body for RepairKit and ShieldBattery): m_LootAppearance (+0x70),
        // or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* m_LootAppearance;        // +0x70
    };

    static_assert(sizeof(CShieldBatteryArchetype) == 0x74, "ShieldBattery sizeof 0x74");
    static_assert(offsetof(CShieldBatteryArchetype, m_LootAppearance) == 0x70,
                  "ShieldBattery+0x70 loot_appearance");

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

    static_assert(sizeof(CTradeLaneEquipArchetype) == 0x70, "CTradeLaneEquipArchetype sizeof 0x70");

    // sizeof 0x80. Base of Munition / Mine / CounterMeasure. listing read 0x96de0.
    struct COMMON_API CProjectileArchetype : public CEquipmentArchetype  // retail: Projectile
    {
    public:
        explicit CProjectileArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // Slot 7, 0x96f90: m_LootAppearance (+0x7c), or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        // Retail Archetype::Projectile::operator=. Not used by FUN_062f3ea0's dispatch
        // (Munition/Mine/CounterMeasure::operator= each inline it), but a real retail symbol.
        CProjectileArchetype& operator=(CProjectileArchetype const& other);

        float m_Lifetime;                   // +0x70
        float m_OwnerSafeTime;              // +0x74  default -1
        bool m_RequiresAmmo;               // +0x78
        bool m_ForceGunOri;                // +0x79
        CEquipmentArchetype* m_LootAppearance;        // +0x7c
    };

    static_assert(sizeof(CProjectileArchetype) == 0x80, "Projectile sizeof 0x80");
    static_assert(offsetof(CProjectileArchetype, m_Lifetime) == 0x70, "Projectile+0x70 lifetime");
    static_assert(offsetof(CProjectileArchetype, m_RequiresAmmo) == 0x78, "Projectile+0x78 requires_ammo");
    static_assert(offsetof(CProjectileArchetype, m_LootAppearance) == 0x7c, "Projectile+0x7c loot_appearance");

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

        bool IsGuided() const { return m_Seeker != SEEKER_NONE; }  // retail: is_guided

        // Retail Archetype::Munition::operator=, part of the "inherit=" shape-copy family;
        // see Equipment::InheritFrom.
        CMunitionArchetype& operator=(CMunitionArchetype const& other);

        float m_HullDamage;                 // +0x80  damage / hull_damage
        float m_EnergyDamage;               // +0x84
        IDString m_WeaponType;             // +0x88
        IDString m_Motor;                  // +0x8c
        unsigned m_Seeker;                  // +0x90  SEEKER_NONE / SEEKER_DUMB / SEEKER_LOCK
        float m_TimeToLock;                 // +0x94
        float m_SeekerRange;                // +0x98
        float m_SeekerFovCos;               // +0x9c  cos(deg * 0.01745329), default 1
        float m_MaxAngularVelocity;         // +0xa0  default 100
        float m_DetonationDistSq;           // +0xa4  dist * dist
        unsigned m_HPType;                  // +0xa8  PTR_s_hp_gun table, default 4
        bool m_CruiseDisruptor;            // +0xac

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

    static_assert(sizeof(CMunitionArchetype) == 0xb0, "Munition sizeof 0xb0");
    static_assert(offsetof(CMunitionArchetype, m_HullDamage) == 0x80, "Munition+0x80 hull_damage");
    static_assert(offsetof(CMunitionArchetype, m_Seeker) == 0x90, "Munition+0x90 seeker");
    static_assert(offsetof(CMunitionArchetype, m_HPType) == 0xa8, "Munition+0xa8 hp_type");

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

        float m_LinearDrag;                 // +0x80
        float m_DetonationDist;             // +0x84  not squared
        float m_SeekDist;                   // +0x88
        float m_Acceleration;               // +0x8c  default -1
        float m_TopSpeed;                   // +0x90  default 40
    };

    static_assert(sizeof(CMineArchetype) == 0x94, "Mine sizeof 0x94");
    static_assert(offsetof(CMineArchetype, m_LinearDrag) == 0x80, "Mine+0x80 linear_drag");
    static_assert(offsetof(CMineArchetype, m_TopSpeed) == 0x90, "Mine+0x90 top_speed");

    // retail: CounterMeasure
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

        float m_LinearDrag;                 // +0x80
        float m_Range;                      // +0x84
        int m_DiversionPctg;                // +0x88  _ftol of diversion_pctg
    };

    static_assert(sizeof(CCounterMeasureArchetype) == 0x8c, "CounterMeasure sizeof 0x8c");
    static_assert(offsetof(CCounterMeasureArchetype, m_LinearDrag) == 0x80, "CounterMeasure+0x80 linear_drag");
    static_assert(offsetof(CCounterMeasureArchetype, m_DiversionPctg) == 0x88,
                  "CounterMeasure+0x88 diversion_pctg");
}
