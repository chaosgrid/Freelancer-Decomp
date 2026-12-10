// The equipment archetypes: CEquipmentArchetype and its subclasses, from the loot crate and
// the launchers to the projectile, munition, mine and counter-measure archetypes.
//
// Retail: Common.dll, class Archetype::Equipment and its subclasses.

#pragma once

#include "Common/Archetype.h"

namespace Archetype
{
    // Base archetype of every equipment item: the root archetype plus the volume, container and
    // loot values.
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
        // The base returns HP_TYPE_NONE. Many subclasses override it.
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // The base returns this: the item is its own loot.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        // The base returns null: no cargo pod.
        virtual CCargoPodArchetype* GetPodAppearance();  // retail: get_pod_appearance
        // The base returns false; CAttachedEquipmentArchetype returns true.
        virtual bool IsAttached() const;  // retail: is_attached

        float Volume;
        bool UseCount;               // default true
        int UnitsPerContainer;        // default 1
        IDString TractoredExplosion; // tractored_explosion
        bool Lootable;               // lootable, default true
    };

    // Archetype of a loot crate: a plain equipment archetype with its own class type.
    struct COMMON_API CLootCrateArchetype : public CEquipmentArchetype  // retail: LootCrate
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CLootCrateArchetype& operator=(CLootCrateArchetype const&) = default;

        explicit CLootCrateArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    // Base archetype of equipment mounted on a hardpoint: separation explosion, debris, impulses,
    // child hardpoint and toughness.
    // retail: AttachedEquipment
    struct COMMON_API CAttachedEquipmentArchetype : public CEquipmentArchetype
    {
    public:
        explicit CAttachedEquipmentArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual bool IsAttached() const;  // retail: is_attached

        // Used by the "inherit=" donor copy in CEquipmentArchetype::Read.
        CAttachedEquipmentArchetype& operator=(CAttachedEquipmentArchetype const& other);

        IDString SeparationExplosion;
        IDString DebrisType;
        float ChildImpulse;
        float ParentImpulse;
        CacheString HPChild;           // INI HP_child string; not an engine binding
        int Toughness;
    };

    // Base archetype of the launchers: CGunArchetype, CMineDropperArchetype and
    // CCounterMeasureDropperArchetype.
    struct COMMON_API CLauncherArchetype : public CAttachedEquipmentArchetype  // retail: Launcher
    {
    public:
        explicit CLauncherArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Used by the "inherit=" donor copy in CEquipmentArchetype::Read.
        CLauncherArchetype& operator=(CLauncherArchetype const& other);

        float DamagePerFire;
        float PowerUsage;
        float RefireDelay;
        float MuzzleVelocity;
        IDString ProjectileArchetype;    // CELauncher looks it up with GetEquipment
        CacheString UseAnimation;
    };

    // Archetype of a power plant (CEPower).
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

        float Capacity;
        float ChargeRate;
        float ThrustCapacity;
        float ThrustChargeRate;
    };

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

        // INI keys from Read.
        float ThrustMultiplier;           // max_force; GetThrust multiplies by this
        float LinearDrag;                 // GetLinearDrag returns this; GetCruiseDrag adds g_CruiseDrag
        float PowerDrawFactor;            // power_usage; GetPowerDraw multiplies abs(throttle) by this
        float CruisePowerUsage;           // cruise_power_usage; GetCruisePowerDraw returns this
        float CruiseChargeTime;           // cruise_charge_time; EngageCruise seeds the charge timer
        bool Indestructible;             // indestructible
        float ReverseFraction;            // reverse_fraction; GetThrust uses ONLY when throttle < 0
    };

    struct COMMON_API CArmorArchetype : public CEquipmentArchetype  // retail: Armor
    {
    public:
        explicit CArmorArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Used by the "inherit=" donor copy in CEquipmentArchetype::Read, also for
        // CRepairDroidArchetype, CRepairKitArchetype and CShieldBatteryArchetype (the same
        // shape: one field after the equipment base).
        CArmorArchetype& operator=(CArmorArchetype const& other);

        float HitPtsScale;   // hit_pts_scale, default 1
    };

    struct COMMON_API CShieldArchetype : public CAttachedEquipmentArchetype  // retail: Shield
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CShieldArchetype& operator=(CShieldArchetype const&) = default;

        explicit CShieldArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    // Archetype of a shield generator.
    // retail: ShieldGenerator
    struct COMMON_API CShieldGeneratorArchetype : public CAttachedEquipmentArchetype
    {
    public:
        explicit CShieldGeneratorArchetype(ICliObj* companion = nullptr);
        // Memberwise; the hp_shield_type array is copied into a block of exactly its size.
        CShieldGeneratorArchetype(CShieldGeneratorArchetype const& other);
        // CRootArchetype::operator= and every scalar, then a vector assignment of the
        // hp_shield_type array (capacity kept when it suffices).
        CShieldGeneratorArchetype& operator=(CShieldGeneratorArchetype const& other);
        virtual ~CShieldGeneratorArchetype();
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        int GetNumberOfHPTypes() const;  // retail: get_number_of_hp_types
        HPAttachmentType GetHPTypeByIndex(int index) const;  // retail: get_hp_type_by_index

        unsigned HPType;              // hp_type (single), default HP_TYPE_SHIELD_GENERATOR
        IDString ShieldType;         // shield_type
        float RegenerationRate;
        float MaxCapacity;
        float ConstantPowerDraw;
        float RebuildPowerDraw;
        float OfflineThreshold;
        float OfflineRebuildTime;
        // The allocator byte of the original's hp_shield_type vector; the copy constructor
        // copies it. Zero in the port.
        unsigned char HPShieldTypesAllocator;
        // malloc'd [begin, end, cap) array of hp_shield_type ids, growing by doubling. The
        // destructor frees HPShieldTypesBegin.
        unsigned* HPShieldTypesBegin;
        unsigned* HPShieldTypesEnd;
        unsigned* HPShieldTypesCap;
    };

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

        float PowerUsage;
        float MaxThrust;
    };

    struct COMMON_API CGunArchetype : public CLauncherArchetype  // retail: Gun
    {
    public:
        explicit CGunArchetype(ICliObj* companion = nullptr);
        // Memberwise; the hp_gun_type array is copied into a block of exactly its size.
        CGunArchetype(CGunArchetype const& other);
        // CRootArchetype::operator= and every scalar, then a vector assignment of the
        // hp_gun_type array (capacity kept when it suffices), then RangeCached and
        // CachedMunitionRange.
        CGunArchetype& operator=(CGunArchetype const& other);
        ~CGunArchetype();
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float GetMunitionRange() const;  // retail: get_munition_range
        int GetNumberOfHPTypes() const;  // retail: get_number_of_hp_types

        float DispersionAngle;            // radians (degrees * 0.01745329)
        float TurnRate;                   // radians, default 15 degrees
        float AzimuthMin;
        float AzimuthMax;
        float ElevationMin;
        float ElevationMax;
        bool AzimuthValid;
        bool ElevationValid;
        bool AutoTurret;
        // The allocator byte of the original's hp_gun_type vector; the copy constructor copies
        // it. Zero in the port. Aligned to 4 like the vector object it stands for.
        alignas(4) unsigned char HPGunTypesAllocator;
        // malloc'd [begin, end, cap) array of hp_gun_type ids, growing by doubling. The
        // destructor frees HPGunTypesBegin.
        unsigned* HPGunTypesBegin;
        unsigned* HPGunTypesEnd;
        unsigned* HPGunTypesCap;
        mutable bool RangeCached;              // GetMunitionRange() memoized flag
        mutable float CachedMunitionRange;      // GetMunitionRange() cached result

        HPAttachmentType GetHPTypeByIndex(int index) const;  // retail: get_hp_type_by_index
    };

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

    // Archetype of a counter-measure dropper.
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

        float AIRangeSq;   // ai_range, squared on read; default 0
    };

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

        float PowerThreshold;         // power_usage, cargo scan power check
        float RadarRange;             // range, GetRadarRange scan range multiplier
        float CargoScanRange;         // cargo_scan_range, GetCargoScanRange
    };

    struct COMMON_API CLightArchetype : public CEquipmentArchetype  // retail: Light
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CLightArchetype& operator=(CLightArchetype const&) = default;

        explicit CLightArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type

        bool AlwaysOn;       // always_on, default true
        bool DockingLight;   // docking_light, default false
    };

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

        float MaxLength;   // max_length, default 0
        float ReachSpeed;  // reach_speed, default 100.0
    };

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

    // Archetype of attached effect equipment: a plain equipment archetype with its own class type.
    // retail: AttachedFXEquip
    struct COMMON_API CAttachedFXEquipArchetype : public CEquipmentArchetype
    {
    public:
        explicit CAttachedFXEquipArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Used by the "inherit=" donor copy in CEquipmentArchetype::Read, also for
        // CLootCrateArchetype (the same bare equipment shape).
        CAttachedFXEquipArchetype& operator=(CAttachedFXEquipArchetype const& other);
    };

    // Archetype of internal effect equipment, with a use animation.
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

        CacheString UseAnimation;   // use_animation
    };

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

        float RepairRate;   // repair_rate, default 0
    };

    // Archetype of a cloaking device.
    // retail: CloakingDevice
    struct COMMON_API CCloakingDeviceArchetype : public CAttachedEquipmentArchetype
    {
    public:
        explicit CCloakingDeviceArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Used by the "inherit=" donor copy in CEquipmentArchetype::Read.
        CCloakingDeviceArchetype& operator=(CCloakingDeviceArchetype const& other);

        float PowerUsage;      // power_usage
        float CloakInTime;     // cloakin_time
        float CloakOutTime;    // cloakout_time
        unsigned CloakInFX;    // cloakin_fx, CreateID
        unsigned CloakOutFX;   // cloakout_fx, CreateID
    };

    // Archetype of a commodity: the decay rate and the loot and cargo pod appearances.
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
        // LootAppearance, or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        // PodAppearance as stored.
        virtual CCargoPodArchetype* GetPodAppearance();  // retail: get_pod_appearance

        float DecayPerSecond;
        CEquipmentArchetype* LootAppearance;        // GetEquipmentByName; null on a miss
        CCargoPodArchetype* PodAppearance;          // set only to an A_CLASS_CARGO_POD archetype
    };

    // Archetype of a repair kit.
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
        // LootAppearance, or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* LootAppearance;
    };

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
        // LootAppearance, or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* LootAppearance;
    };

    // Archetype of trade lane equipment: a plain equipment archetype with its own class type.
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

    // Base archetype of the projectiles: CMunitionArchetype, CMineArchetype and
    // CCounterMeasureArchetype.
    struct COMMON_API CProjectileArchetype : public CEquipmentArchetype  // retail: Projectile
    {
    public:
        explicit CProjectileArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // LootAppearance, or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        // The "inherit=" donor copy does not use it (the munition, mine and counter-measure
        // assignments do its work themselves); the original exports it.
        CProjectileArchetype& operator=(CProjectileArchetype const& other);

        float Lifetime;
        float OwnerSafeTime;              // default -1
        bool RequiresAmmo;
        bool ForceGunOri;
        CEquipmentArchetype* LootAppearance;
    };

    // Archetype of a munition. Load falls back to the "BEAM_ARCH" archetype when DA_archetype
    // is empty.
    struct COMMON_API CMunitionArchetype : public CProjectileArchetype  // retail: Munition
    {
    public:
        explicit CMunitionArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual bool Load();  // retail: load
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // s_BeamArchIndex (protected, below; initially -1) is the lazily filled cache of the
        // "BEAM_ARCH" compound archetype handle that these load and free.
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

        // Used by the "inherit=" donor copy in CEquipmentArchetype::Read.
        CMunitionArchetype& operator=(CMunitionArchetype const& other);

        float HullDamage;                 // damage / hull_damage
        float EnergyDamage;
        IDString WeaponType;
        IDString Motor;
        unsigned Seeker;                  // SEEKER_NONE / SEEKER_DUMB / SEEKER_LOCK
        float TimeToLock;
        float SeekerRange;
        float SeekerFovCos;               // cos(deg * 0.01745329), default 1
        float MaxAngularVelocity;         // default 100
        float DetonationDistSq;           // dist * dist
        unsigned HPType;                  // looked up in the hp_gun type-name table, default 4
        bool CruiseDisruptor;

    protected:
        // Protected, as in the original.
        virtual void FreeResources();  // retail: free_resources
        static long s_BeamArchIndex;  // retail: BEAM_ARCH_INDEX

        // CShieldGeneratorArchetype::GetHPTypeByIndex reads its default table up to index 34,
        // one past the 34-entry table; that entry is s_BeamArchIndex, which the original
        // returns as the hp type.
        friend struct CShieldGeneratorArchetype;
    };

    struct COMMON_API CMineArchetype : public CProjectileArchetype  // retail: Mine
    {
    public:
        explicit CMineArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Used by the "inherit=" donor copy in CEquipmentArchetype::Read.
        CMineArchetype& operator=(CMineArchetype const& other);

        float LinearDrag;
        float DetonationDist;             // not squared
        float SeekDist;
        float Acceleration;               // default -1
        float TopSpeed;                   // default 40
    };

    // Archetype of a counter-measure.
    // retail: CounterMeasure
    struct COMMON_API CCounterMeasureArchetype : public CProjectileArchetype
    {
    public:
        explicit CCounterMeasureArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Used by the "inherit=" donor copy in CEquipmentArchetype::Read.
        CCounterMeasureArchetype& operator=(CCounterMeasureArchetype const& other);

        float LinearDrag;
        float Range;
        int DiversionPctg;                // diversion_pctg, truncated to int
    };
}
