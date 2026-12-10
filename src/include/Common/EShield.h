// The shield: CEShieldGenerator, CEShieldIntruderChecker and CEShield.
//
// Retail: Common.dll, classes CEShieldGenerator, CEShieldIntruderChecker and CEShield.

#pragma once

#include "Common/Equip.h"
#include "Common/PhySys.h"

class CEShield;

// A shield generator: attached equipment that adds its capacity to a linked CEShield and
// recharges it from the owner's power.
class COMMON_API CEShieldGenerator : public CAttachedEquip
{
public:
    CEShieldGenerator(CEqObj* ownerObj, unsigned short equipID,
                      Archetype::CShieldGeneratorArchetype const* arch, bool missionFlag);
    // Memberwise copy, then m_LinkedShield as a raw pointer (not re-linked: the shield's
    // generator list still points at the original, as in CEShield's copy ctor) plus
    // m_LastUpdateTime.
    CEShieldGenerator(CEShieldGenerator const& other);
    virtual ~CEShieldGenerator();

    virtual bool IsFunctioning() const override;
    virtual bool Update(float dt, unsigned flags) override;
    virtual void Destroy() override;

    void LinkShield(CEShield* shield);
    bool IsLinked() const;
    // Inverse of LinkShield: if still linked, removes this
    // generator from the CEShield's generator list, then clears m_LinkedShield.
    void UnLinkShield();
    static CEShieldGenerator* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEShieldGenerator const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CShieldGeneratorArchetype const* ShieldGenArch() const;
    CEShield* GetLinkedShield() const { return m_LinkedShield; }
    void SetLinkedShield(CEShield* shield) { m_LinkedShield = shield; }

private:
    CEShield* m_LinkedShield;
    // The original has a float here that the constructor zeroes and the copy
    // constructor copies; nothing reads it.
    // Timing::GetGlobalTime() snapshot; Update() computes its own dt from the time since then
    // instead of using its dt parameter.
    double m_LastUpdateTime;
};

// CEShieldIntruderChecker: a phantom callback that counts the objects inside a shield. Not
// exported. Common.dll only ever destroys one; nothing creates it (the CEShield ctor zeroes
// m_IntruderChecker, the copy ctor copies it), so every path below is dead in the original.
// Kept anyway.
class CEShieldIntruderChecker : public PhySys::CObjectCB
{
public:
    // An intruder entered the phantom: IntruderCount + 1.
    virtual void Added(CObject* obj) override;
    // An intruder left it: IntruderCount - 1.
    virtual void Deleted(CObject* obj) override;
    // (re)build the phantom on the shield's geometry.
    void Attach(CEShield* shield);

    void* GetPhantom() const { return m_Phantom; }
    void SetPhantom(void* value) { m_Phantom = value; }

private:
    // The original has 4 bytes here that nothing writes or reads.
    void* m_Phantom;      // PhySys phantom handle
public:
    int IntruderCount;  // -1 while torn down, 0 after Attach, +1/-1 per intruder
};

// The shield: its hit points and limits come from the linked CEShieldGenerators; it goes
// offline at a health threshold and comes back after a rebuild time. Built in LinkShields.
class COMMON_API CEShield : public CAttachedEquip
{
public:
    CEShield(CEqObj* ownerObj, unsigned short equipID, Archetype::CShieldArchetype const* arch,
             bool missionFlag);
    // Memberwise copy, base level first.
    CEShield(CEShield const& other);
    virtual ~CEShield();

    virtual bool GetEquipDesc(EquipDesc& desc) const;
    // IsActive() && !IsDisabled() && !IsDestroyed() && m_Online.
    virtual bool IsFunctioning() const override;
    // If not currently functioning but active and CanActivate() holds,
    // fires INotify::SHIELD_CAN_REACTIVATE and brings the shield back online via
    // ActivateInternal(true), then forwards to CAttachedEquip::Update.
    virtual bool Update(float dt, unsigned flags) override;
    virtual void Destroy() override;
    // CEquip::Activate(on) first; if now active, tries
    // CanActivate()/ActivateInternal(true); if now inactive and still online, deactivates via
    // ActivateInternal(false).
    virtual bool Activate(bool on) override;
    // Clamps to m_MaxHitPoints, sets m_CurrentHitPoints, then either fires
    // SHIELD_WENT_OFFLINE + ActivateInternal(false) (a functioning shield's relative health
    // dropped to/below m_OfflineThreshold; also arms the m_OfflineEndTime cooldown) or
    // SHIELD_CAN_REACTIVATE + ActivateInternal(true) (an inactive-but-active shield recovered
    // above m_OfflineThreshold) -- the same online/offline pattern as Update/Activate.
    virtual void SetHitPoints(float hit) override;
    // Returns m_CurrentHitPoints.
    virtual float GetHitPoints() const override;
    // CAttachedEquip::Connect(), then FlagPartAsShield on the owner's part for
    // the root instance, sync the attachment's collisions to m_Online, and publish the
    // shield's physical sphere as the root instance's engine extent
    // (IEngine::SetInstanceExtent, with the radius rounded to float).
    virtual bool Connect(char const* hpName) override;
    // A shield is never lootable.
    virtual bool IsLootable() const override;
    // A shield ignores sub-object fate.
    virtual void SetFate(DamageEntry::SubObjFate fateValue) override;
    static CEShield* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEShield const* __cdecl Cast(CEquip const* equip);  // retail: cast
    virtual float GetMaxHitPoints() const override;
    float GetOfflineThreshold() const;
    float GetOfflineRebuildTime() const;
    Archetype::CShieldGeneratorArchetype const* ShieldGenArch() const;
    Archetype::CShieldArchetype const* ShieldArch() const;
    // Average, over m_Gens, of WeaponModDBGetShieldMod(weaponType.ID, the generator
    // archetype's ShieldType.ID) -- see Fuse.h. Defaults to 1.0 with no generators.
    // Returns double: the average is left unrounded.
    double GetWeaponModifier(IDString const& weaponType) const;

protected:
    // CEShieldGenerator::LinkShield/UnLinkShield/Destroy maintain the generator list through
    // the protected AddGen/RemGen below.
    friend class CEShieldGenerator;

    virtual void Disconnect() override;
    void AddGen(CEShieldGenerator* gen);
    void RemGen(CEShieldGenerator* gen);
    // Not in the post-damage cooldown window, relative health above m_OfflineThreshold, and
    // (if ever allocated) the intruder-checker phantom idle.
    bool CanActivate() const;
    // Flips m_Online via GetAttachment()->EnableCollisions(on) +
    // Notify(SHIELD_OFFLINE_STATE_CHANGED, &m_Online); a no-op if m_Online already equals on.
    // Warns (does not crash) when called with no attachment.
    bool ActivateInternal(bool on);  // retail: Activate_Internal

public:
    // If the checker exists, Attach(this) and set its phantom's collision state to !m_Online.
    void AttachIntruderChecker();
    // If the checker exists, count = -1, destroy its phantom, phantom = 0.
    void DestroyIntruderChecker();
    // If m_MaxHitPoints > 0, clears the post-damage cooldown window (m_OfflineEndTime = 0) and
    // sets the hit points to amount (an absolute value, not an increment) via SetHitPoints,
    // re-running the online/offline check.
    void ShieldBatteryBoost(float amount);
    Archetype::CShieldGeneratorArchetype* GetDominantGenArch() const { return m_DominantGenArch; }

private:
    unsigned char m_Online;
    float m_CurrentHitPoints;         // returned by GetHitPoints()
    double m_OfflineEndTime;          // compared against Timing::GetGlobalTime()
    unsigned char m_MissionFlagCopy;  // the ctor's missionFlag argument, never read
    // Heap-allocated. The original's member is a whole vector, whose last 8 bytes nothing
    // reads; they are left out.
    std::vector<CEShieldGenerator*>* m_Gens;
    // Set by AddGen: the archetype of the linked generator with the highest Toughness (the
    // archetype, not the CEShieldGenerator itself).
    Archetype::CShieldGeneratorArchetype* m_DominantGenArch;
    float m_OfflineThreshold;
    float m_OfflineRebuildTime;
    float m_MaxHitPoints;
    // See CEShieldIntruderChecker above (never created).
    CEShieldIntruderChecker* m_IntruderChecker;
};
