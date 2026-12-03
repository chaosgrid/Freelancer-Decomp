// CLoot, the cargo container dropped by destroyed ships and solars.
//
// Retail: Common.dll, class CLoot.

#pragma once

#include "Common/EquipmentArchetype.h"
#include "Common/Simple.h"

// CLoot: cargo container dropped by destroyed ships/solars.
// CLoot::init 0x4c460 / CLoot::CLoot 0x4c400 / CLoot::update 0x4c680.
// Size from the allocation site, operator_new(0x104) before CLoot::CLoot.
struct COMMON_API CLoot : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        unsigned ownerID;    // +0x5c → this+0xe4
        int nameID;          // +0x60 → this+0xe8  (IDS override; 0 → falls back to ContentsArch->IdsName)
        Archetype::CEquipmentArchetype const* contentsArch; // +0x64 → this+0xec (pre-resolved pointer, not an id)
        unsigned units;      // +0x68 → this+0xf0
        float contentsHitPts; // +0x6c → this+0xf4
        bool canAITractor;  // +0x70 → this+0xfc
        bool temporary;     // +0x71 → this+0xfd (+0x72/+0x73: alignment)
    };

    static_assert(offsetof(CreateParms, ownerID) == 0x5c, "CLoot::CreateParms+0x5c owner");
    static_assert(offsetof(CreateParms, nameID) == 0x60, "CLoot::CreateParms+0x60 name id");
    static_assert(offsetof(CreateParms, contentsArch) == 0x64, "CLoot::CreateParms+0x64 contents arch ptr");
    static_assert(offsetof(CreateParms, units) == 0x68, "CLoot::CreateParms+0x68 units");
    static_assert(offsetof(CreateParms, contentsHitPts) == 0x6c, "CLoot::CreateParms+0x6c hp");
    static_assert(offsetof(CreateParms, canAITractor) == 0x70, "CLoot::CreateParms+0x70 can_ai_tractor");
    static_assert(offsetof(CreateParms, temporary) == 0x71, "CLoot::CreateParms+0x71 temp flag");
    static_assert(sizeof(CreateParms) == 0x74, "CLoot::CreateParms sizeof 0x74");

    // Default argument: CLoot::`default constructor closure' (.text:0629d7f0) pushes 0x803.
    explicit CLoot(Class objectClass = CLASS_LOOT);
    // ??0CLoot@@QAE@ABU0@@Z (.text:0629d530): CSimple(Other) inlined, then CLoot's own fields.
    CLoot(CLoot const& other);
    virtual ~CLoot();

    CLoot& operator=(CLoot const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update
    virtual void SetHitPts(float newHitPts);  // retail: set_hit_pts
    virtual unsigned GetName() const;  // retail: get_name

protected:
    // Retail: ?init_physics@CLoot@@MAEXABVVector@@0@Z (M = protected virtual).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);

public:
    unsigned GetOwner() const;  // retail: get_owner
    unsigned GetUnits() const;  // retail: get_units
    float GetVolume() const;  // retail: get_volume
    float GetContentsHitPts() const;  // retail: get_contents_hit_pts
    void SetUnits(unsigned count);  // retail: set_units
    void SetContentsHitPts(float pts);  // retail: set_contents_hit_pts
    bool IsLootTemporary() const;  // retail: is_loot_temporary
    bool CanAITractor() const;  // retail: can_ai_tractor
    // Retail returns a non-const pointer from a const method:
    // ?contents_arch@CLoot@@QBEPAUEquipment@Archetype@@XZ (and container_arch alike).
    Archetype::CEquipmentArchetype* ContentsArch() const;  // retail: contents_arch
    Archetype::CEquipmentArchetype* ContainerArch() const;  // retail: container_arch

    unsigned m_OwnerID;             // +0xe4
    int m_NameID;                   // +0xe8  IDS override; 0 → falls back to ContentsArch->IdsName
    Archetype::CEquipmentArchetype const* m_ContentsArch; // +0xec  cached resolved pointer (not an id)
    unsigned m_Units;               // +0xf0
    float m_ContentsHitPts;         // +0xf4
    float m_OwnerSafeTime;          // +0xf8  counts down from LOOT_OWNER_SAFE_TIME while OwnerId != 0
    bool m_CanAITractor;           // +0xfc
    bool m_Temporary;              // +0xfd (+0xfe/+0xff: alignment, never written)
    unsigned Reserved100;         // +0x100  zeroed/copied by retail ctor/copy-ctor; not read anywhere in this module
};

static_assert(sizeof(CLoot) == 0x104, "CLoot sizeof 0x104 (retail operator_new(0x104) before CLoot::CLoot)");
static_assert(offsetof(CLoot, m_OwnerID) == 0xe4, "CLoot+0xe4 owner");
static_assert(offsetof(CLoot, m_NameID) == 0xe8, "CLoot+0xe8 name id");
static_assert(offsetof(CLoot, m_ContentsArch) == 0xec, "CLoot+0xec contents arch ptr");
static_assert(offsetof(CLoot, m_Units) == 0xf0, "CLoot+0xf0 units");
static_assert(offsetof(CLoot, m_ContentsHitPts) == 0xf4, "CLoot+0xf4 hp");
static_assert(offsetof(CLoot, m_OwnerSafeTime) == 0xf8, "CLoot+0xf8 owner safe time");
static_assert(offsetof(CLoot, m_CanAITractor) == 0xfc, "CLoot+0xfc can_ai_tractor");
static_assert(offsetof(CLoot, m_Temporary) == 0xfd, "CLoot+0xfd temp flag");
static_assert(offsetof(CLoot, Reserved100) == 0x100, "CLoot+0x100 reserved");
