// The shield: CEShieldGenerator, CEShieldIntruderChecker and CEShield.
//
// Retail: Common.dll, classes CEShieldGenerator, CEShieldIntruderChecker and CEShield.

#pragma once

#include "Common/Equip.h"
#include "Common/PhySys.h"

class CEShield;

// Listing CEShieldGenerator operator_new(0x60). Type 0x200. CAttachedEquip + m_LinkedShield +0x4c.
class COMMON_API CEShieldGenerator : public CAttachedEquip
{
public:
    CEShieldGenerator(CEqObj* ownerObj, unsigned short equipID,
                      Archetype::CShieldGeneratorArchetype const* arch, bool missionFlag);
    // 0x3bc50: memberwise copy, then m_LinkedShield as a raw pointer (not re-linked: the
    // shield's generator list still points at the original, as in CEShield's copy ctor)
    // plus m_Opaque50Value/LastUpdateTime; the +0x54 gap is not copied.
    CEShieldGenerator(CEShieldGenerator const& other);
    virtual ~CEShieldGenerator();

    virtual bool IsFunctioning() const override;
    virtual bool Update(float dt, unsigned flags) override;
    virtual void Destroy() override;

    void LinkShield(CEShield* shield);
    bool IsLinked() const;
    // 0x3cf70. Inverse of LinkShield: if still linked, removes this
    // generator from the CEShield's generator list, then clears m_LinkedShield.
    void UnLinkShield();
    static CEShieldGenerator* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEShieldGenerator const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CShieldGeneratorArchetype const* ShieldGenArch() const;

    CEShield* m_LinkedShield;            // +0x4c
    float m_Opaque50Value;               // +0x50: zeroed at construction, never read in retail
    double m_LastUpdateTime;             // +0x58: Timing::GetGlobalTime() snapshot; Update()
                                        // computes its OWN Dt from (Now - LastUpdateTime)
                                        // instead of trusting the Dt parameter it's passed.
};

static_assert(sizeof(CEShieldGenerator) == 0x60, "CEShieldGenerator sizeof 0x60");
static_assert(offsetof(CEShieldGenerator, m_LinkedShield) == 0x4c, "CEShieldGenerator+0x4c");
static_assert(offsetof(CEShieldGenerator, m_Opaque50Value) == 0x50, "CEShieldGenerator+0x50");
static_assert(offsetof(CEShieldGenerator, m_LastUpdateTime) == 0x58, "CEShieldGenerator+0x58");

// Listing CEShield operator_new(0x88). Type 0x100. Built in link_shields, not alloc_equip.
// Base is CAttachedEquip: the ctor (0x3bd70) calls CAttachedEquip::CAttachedEquip, the copy
// ctor (0x3ba70) stamps the CEquip/CExternalEquip/CAttachedEquip tables in turn, and the
// dtor and Update/Connect/Disconnect call the CAttachedEquip versions. Vtable .rdata
// 0x0639d50c; its +0x44 slot is CEquip::GetRelativeHealth.
//
// CEShieldIntruderChecker: RTTI .?AVCEShieldIntruderChecker@@ (COL .rdata:063a7dc0, bases
// itself + PhySys::CObjectCB), vftable .rdata:0639d6a8 with two slots. Not exported. Retail
// code only ever destroys one (the vptr store at 0629bf7e/0629c160 is the inlined destructor
// in ~CEShield/CEShield::Destroy); no constructor or other writer of CEShield+0x80 exists in
// Common.dll (the ctor zeroes it, the copy ctor copies it), so the checker is never created
// in retail and every path below is dead there. Ported 1:1 anyway.
class CEShieldIntruderChecker : public PhySys::CObjectCB
{
public:
    // .text:0629cd10: INC [this+0xc] (an intruder entered the phantom).
    virtual void Added(CObject* obj) override;
    // .text:0629cd20: DEC [this+0xc] (an intruder left it).
    virtual void Deleted(CObject* obj) override;
    // FUN_0629cb70 (thiscall, RET 4): (re)build the phantom on the shield's geometry.
    void Attach(CEShield* shield);

    unsigned m_Field04;   // +0x04  no instruction in common.dll reads or writes it (class never built)
    void* m_Phantom;      // +0x08  PhySys phantom handle
    int m_IntruderCount;  // +0x0c  -1 while torn down, 0 after Attach, +1/-1 per intruder
};

static_assert(sizeof(CEShieldIntruderChecker) == 0x10, "CEShieldIntruderChecker 0x10");

class COMMON_API CEShield : public CAttachedEquip
{
public:
    CEShield(CEqObj* ownerObj, unsigned short equipID, Archetype::CShieldArchetype const* arch,
             bool missionFlag);
    // 0x3ba70. Memberwise copy, base level first.
    CEShield(CEShield const& other);
    virtual ~CEShield();

    virtual bool GetEquipDesc(EquipDesc& desc) const;
    // 0x3bfe0: IsActive() && !IsDisabled() && !IsDestroyed() && m_Online.
    virtual bool IsFunctioning() const override;
    // 0x3c020. If not currently functioning but active and CanActivate() holds,
    // fires INotify::SHIELD_CAN_REACTIVATE and brings the shield back online via
    // Activate_Internal(true), then forwards to CAttachedEquip::Update.
    virtual bool Update(float dt, unsigned flags) override;
    virtual void Destroy() override;
    // 0x3c190. CEquip::Activate(bOn) first; if now active, tries
    // CanActivate()/Activate_Internal(true); if now inactive and still online, deactivates via
    // Activate_Internal(false).
    virtual bool Activate(bool on) override;
    // 0x3c2d0. Clamps to m_MaxHitPoints, sets m_CurrentHitPoints, then either fires
    // SHIELD_WENT_OFFLINE + Activate_Internal(false) (a functioning shield's relative health
    // dropped to/below m_OfflineThreshold; also arms the m_OfflineEndTime cooldown) or
    // SHIELD_CAN_REACTIVATE + Activate_Internal(true) (an inactive-but-active shield recovered
    // above m_OfflineThreshold) -- the same online/offline pattern as Update/Activate.
    virtual void SetHitPoints(float hit) override;
    // Returns m_CurrentHitPoints (COMDAT-folded with CEEngine::GetCruiseChargeTimeElapsed).
    virtual float GetHitPoints() const override;
    // 0x3c470. CAttachedEquip::Connect(), then flag_part_as_shield on the owner's part for
    // the root instance, sync the Attachment's collisions to m_Online, and publish the
    // shield's physical sphere as the root instance's engine extent
    // (IEngine::SetInstanceExtent, with the rounded Radius local).
    virtual bool Connect(char const* hpName) override;
    // Listing 0x3ba00 (ICF-shared "xor al,al; ret"): a shield is never lootable.
    virtual bool IsLootable() const override;
    // Listing 0x8d730 (ICF-shared bare "ret 4"): a shield ignores sub-object fate.
    virtual void SetFate(DamageEntry::SubObjFate fateValue) override;
    static CEShield* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEShield const* __cdecl Cast(CEquip const* equip);  // retail: cast
    virtual float GetMaxHitPoints() const override;
    float GetOfflineThreshold() const;
    float GetOfflineRebuildTime() const;  // 0x3ba50
    Archetype::CShieldGeneratorArchetype const* ShieldGenArch() const;  // 0x3ba60
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CShieldArchetype const* ShieldArch() const;
    // 0x3c9b0: average, over Gens, of WeaponModDBGetShieldMod(WeaponType.Id,
    // Gen->Arch->m_ShieldType.Id) -- see Fuse.h. Defaults to 1.0 with no generators.
    // Returns double: retail leaves the average unrounded in ST0 (.text:0629ca29 FDIVR; RET).
    double GetWeaponModifier(IDString const& weaponType) const;

protected:
    // CEShieldGenerator::LinkShield/UnLinkShield/Destroy maintain the generator list through
    // the protected AddGen/RemGen below.
    friend class CEShieldGenerator;

    virtual void Disconnect() override;
    // ?AddGen@CEShield@@IAEXPAVCEShieldGenerator@@@Z / ?RemGen@... (protected).
    void AddGen(CEShieldGenerator* gen);
    void RemGen(CEShieldGenerator* gen);
    // 0x3ca50 (?CanActivate@CEShield@@IBE_NXZ). Out-of-line twin of the identical
    // condition inlined into the ctor/Update/Activate/SetHitPoints: not in the post-damage
    // cooldown window, relative health above m_OfflineThreshold, and (if ever allocated) the
    // intruder-checker phantom idle.
    bool CanActivate() const;
    // 0x3cad0 (?Activate_Internal@CEShield@@IAE_N_N@Z). Flips m_Online via
    // Attachment->EnableCollisions(bOn) + Notify(SHIELD_OFFLINE_STATE_CHANGED, &m_Online); a no-op
    // if m_Online already equals bOn. Warns (does not crash) when called with no Attachment.
    bool ActivateInternal(bool on);  // retail: Activate_Internal

public:
    // Listing 0x3c950: if the checker exists, Attach(this) and set its phantom's collision
    // state to !m_Online.
    void AttachIntruderChecker();
    // Listing 0x3c980: if the checker exists, count = -1, destroy its phantom, phantom = 0.
    void DestroyIntruderChecker();
    // 0x3caa0 (?ShieldBatteryBoost@CEShield@@QAEXM@Z). If m_MaxHitPoints > 0, clears
    // the post-damage cooldown window (m_OfflineEndTime = 0) and adds Amount to m_CurrentHitPoints
    // via SetHitPoints (vtable+0x40), re-running the online/offline check.
    void ShieldBatteryBoost(float amount);

    unsigned char m_Online;          // +0x4c (+0x4d..+0x4f: alignment)
    float m_CurrentHitPoints;         // +0x50 (CEShield::GetHitPoints() override)
    unsigned char m_Opaque54[4];      // +0x54 .. +0x57: gap, never touched
    double m_OfflineEndTime;          // +0x58, compared against Timing::GetGlobalTime()
    unsigned char m_MissionFlagCopy;  // +0x60: ctor's bMissionFlag argument, never read
    unsigned char m_Opaque61[3];
    std::vector<CEShieldGenerator*>* m_Gens; // +0x64 heap; retail VC6 vector at +0x64
    unsigned char m_Opaque68[8];      // +0x68 .. +0x6f: rest of retail's inline vector block
    // AddGen (0x3c5e0): the linked generator with the highest
    // Arch->Toughness (Archetype::AttachedEquipment+0x84). Retail stores the WINNING
    // GENERATOR'S ARCHETYPE pointer here, not the CEShieldGenerator* itself.
    Archetype::CShieldGeneratorArchetype* m_DominantGenArch; // +0x70
    float m_OfflineThreshold;       // +0x74
    float m_OfflineRebuildTime;     // +0x78
    float m_MaxHitPoints;           // +0x7c
    // See CEShieldIntruderChecker above (never created by retail code).
    CEShieldIntruderChecker* m_IntruderChecker; // +0x80
};

static_assert(sizeof(CEShield) == 0x88, "CEShield sizeof 0x88");
static_assert(offsetof(CEShield, m_Online) == 0x4c, "CEShield+0x4c online flag");
static_assert(offsetof(CEShield, m_CurrentHitPoints) == 0x50, "CEShield+0x50 hit points");
static_assert(offsetof(CEShield, m_OfflineEndTime) == 0x58, "CEShield+0x58 offline end time");
static_assert(offsetof(CEShield, m_MissionFlagCopy) == 0x60, "CEShield+0x60 mission flag copy");
static_assert(offsetof(CEShield, m_Gens) == 0x64, "CEShield+0x64 gens vector");
static_assert(offsetof(CEShield, m_DominantGenArch) == 0x70, "CEShield+0x70 dominant gen arch");
static_assert(offsetof(CEShield, m_OfflineThreshold) == 0x74, "CEShield+0x74 offline threshold");
static_assert(offsetof(CEShield, m_OfflineRebuildTime) == 0x78, "CEShield+0x78 offline rebuild");
static_assert(offsetof(CEShield, m_MaxHitPoints) == 0x7c, "CEShield+0x7c max hit points");
static_assert(offsetof(CEShield, m_IntruderChecker) == 0x80, "CEShield+0x80 intruder checker");
