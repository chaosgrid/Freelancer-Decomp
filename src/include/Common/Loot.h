// CLoot, the cargo container dropped by destroyed ships and solars.
//
// Retail: Common.dll, class CLoot.

#pragma once

#include "Common/EquipmentArchetype.h"
#include "Common/Simple.h"

// CLoot: cargo container dropped by destroyed ships/solars.
struct COMMON_API CLoot : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        unsigned OwnerID;    // -> m_OwnerID
        int NameID;          // -> m_NameID (IDS override; 0 -> falls back to ContentsArch->IDsName)
        Archetype::CEquipmentArchetype const* ContentsArch; // -> m_ContentsArch (pre-resolved pointer, not an id)
        unsigned Units;      // -> m_Units
        float ContentsHitPts; // -> m_ContentsHitPts
        bool CanAITractor;  // -> m_CanAITractor
        bool Temporary;     // -> m_Temporary
    };

    // The original's default-constructor closure passes CLASS_LOOT.
    explicit CLoot(Class objectClass = CLASS_LOOT);
    // CSimple's copy, then CLoot's own fields.
    CLoot(CLoot const& other);
    virtual ~CLoot();

    CLoot& operator=(CLoot const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update
    virtual void SetHitPts(float newHitPts);  // retail: set_hit_pts
    virtual unsigned GetName() const;  // retail: get_name

protected:
    // A protected virtual in the original.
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
    // A non-const pointer from a const method, as in the original (ContainerArch alike).
    Archetype::CEquipmentArchetype* ContentsArch() const;  // retail: contents_arch
    Archetype::CEquipmentArchetype* ContainerArch() const;  // retail: container_arch
    void RemoveUnits(unsigned count) { m_Units = m_Units - count; }

private:
    unsigned m_OwnerID;
    int m_NameID;                   // IDS override; 0 -> falls back to m_ContentsArch->IDsName
    Archetype::CEquipmentArchetype const* m_ContentsArch; // cached resolved pointer (not an id)
    unsigned m_Units;
    float m_ContentsHitPts;
    float m_OwnerSafeTime;          // counts down from g_LootOwnerSafeTime while m_OwnerID != 0
    bool m_CanAITractor;
    bool m_Temporary;
    unsigned Reserved100;         // zeroed and copied by the constructors; nothing in this module reads it
};
