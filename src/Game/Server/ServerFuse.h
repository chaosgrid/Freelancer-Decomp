// ServerFuse, ServerFuseAction and its subclasses: Server.dll's fuse database and the actions a
// fuse performs (ignite, destroy or damage the root, a group or a hardpoint attachment, impulse,
// tumble, make invincible, dump cargo).
//
// Common.dll owns only the Fuse and FuseAction base classes and the list of fuse ini paths
// (FuseDB::m_FuseINIFiles). Server.dll reads those files itself into its own map of ServerFuse
// prototypes, creating one subclass per action section. An EqObj ignites a fuse by
// copy-constructing the prototype into its own burn list.
//
// Retail: Server.dll, classes ServerFuse, ServerFuseAction and subclasses (06cfc650..06cffc97).

#pragma once

// Server.dll fuse database and fuse-action classes -- retail .text:06cfc650-06cffc97
// (RTTI: ServerFuse, ServerFuseAction, IgniteFuseAction, DestroyRootAction,
// DamageRootAction, DestroyGroupAction, DamageGroupAction,
// DestroyHardpointAttachmentAction, DamageHardpointAttachmentAction, ImpulseAction,
// TumbleAction, MakeInvincibleAction, DumpCargoAction -- .data:06d886c8 .. 06d88a68).
//
// Common.dll owns only the Fuse / FuseAction base classes and the list of fuse INI paths
// (FuseDB::m_FuseINIFiles). Server.dll reads those files itself (FUN_06cfd4b0) into its own
// map of ServerFuse prototypes (DAT_06d8d870), creating one Server FuseAction subclass per
// action section. An EqObj ignites a fuse by copy-constructing the prototype into its own burn
// list (EqObj LightFuse, .text:06cec4d0, vtable +0x1e4) and binding itself as the owner
// (FUN_06cfd1e0). The freelancer.exe counterpart of this file is
// src/Freelancer/Client/Space/Effects/ClientFuse.h.
//
// Port status: the database (load / teardown / accessor), the INI reader, the owner binding,
// every constructor / clone / Read / slot-12 copy and every Trigger / UnTrigger override follow
// the listing.
//
// Every damage Trigger builds its DamageList the same way (retail inlines the DamageList
// constructor): cause 0x15, inflictor = the source id, inflictor owner = the source object's
// CSimple+0xb4 when the owner sits in a StarSystem that knows the source (FUN_06d0c8d0, mask
// 0x7f0000). The EqObj / GameObject slots they call (+0x188, +0x194, +0x1c0 .. +0x1e8) are
// declared in SrvGameObject.h.

#include "Common/Archetype.h" // CacheString
#include "Common/Fuse.h"
#include "Common/INIReader.h"       // INI_Reader, Vector

#include <map>

class CSrvEqObj;

// ---------------------------------------------------------------------------
// ServerFuse -- vftable .rdata:06d65724: [.text:06cec7c0 scalar deleting dtor (Fuse::~Fuse +
// delete), Fuse::FreeActions]. sizeof 0x3c = Fuse (0x34) + Owner +0x34 + m_HasDestroyRoot +0x38.
// ---------------------------------------------------------------------------
class CServerFuse : public CFuse  // retail: ServerFuse
{
public:
    // FUN_06cfd4e0 .text:06cfd583-06cfd5aa: Fuse(ID_String{CreateID("")}, -1.0f), +0x34 = 0,
    // +0x38 = 0.
    CServerFuse(IDString const& nickname = IDString{CreateID("")}, float lifetime = -1.0f);
    // EqObj LightFuse .text:06cec59c-06cec5b9 (inlined): the Common copy constructor (which
    // clones every action through FuseAction slot 1), then +0x34 and +0x38 copied.
    CServerFuse(CServerFuse const& other);
    // .text:06cec7c0: Fuse::~Fuse only.
    ~CServerFuse() override;

    // FUN_06cfc650 -- reads one [fuse] section and the action sections that follow it.
    bool Read(INIReader& reader);
    // FUN_06cfd1e0 -- stores the owning object in the fuse and in every action.
    void SetOwner(CSrvEqObj* newOwner);

    bool HasDestroyRoot() const { return m_HasDestroyRoot; }

private:
    CSrvEqObj* m_Owner;                   // +0x34
    // +0x38. Set by Read when a [destroy_root] section is met (.text:06cfc711); read by EqObj
    // LightFuse (.text:06cec61c) to decide whether igniting this fuse kills the object.
    bool m_HasDestroyRoot;
};

// ---------------------------------------------------------------------------
// ServerFuseAction -- vftable .rdata:06d66ea8, 12 slots: FUN_06cfcf40 scalar deleting dtor,
// _purecall x2, every other slot the Common.dll FuseAction body. Only adds the owner pointer at
// +0x24. Abstract, like FuseAction.
// ---------------------------------------------------------------------------
class CServerFuseAction : public CFuseAction  // retail: ServerFuseAction
{
public:
    // Inlined at every construction site (e.g. .text:06cfc6cd-06cfc6d8): FuseAction(),
    // +0x24 = 0.
    CServerFuseAction();
    // FUN_06cfd1b0: the inlined ~FuseAction (restore the Common vftable, free the sub-object
    // vector, zero its three pointers). FUN_06cfcf40 is its scalar deleting wrapper, shared by
    // every subclass vftable.
    ~CServerFuseAction() override;

    CSrvEqObj* GetOwner() const { return m_Owner; }
    void SetOwner(CSrvEqObj* value) { m_Owner = value; }

private:
    CSrvEqObj* m_Owner; // +0x24
};

// Slot 12 (+0x30) of every action subclass below except DestroyRootAction is a new virtual
// that copies the archetype part of another instance of the same class
// (FuseAction::CopyArchProperties + the subclass fields); the slot-1 clones call it on the fresh
// object. Its retail name is unknown, hence Slot30 (the same convention as ClientFuse.h).

// ---------------------------------------------------------------------------
// IgniteFuseAction -- vftable .rdata:06d66e70, sizeof 0x30 ([ignite_fuse]).
// ---------------------------------------------------------------------------
class CIgniteFuseAction : public CServerFuseAction  // retail: IgniteFuseAction
{
public:
    CIgniteFuseAction();

    CFuseAction* Clone() const override;       // FUN_06cfcea0
    bool Read(INIReader& reader) override;  // FUN_06cfefd0
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // FUN_06cff050
    // LAB_06cff0e0 -- the only UnTrigger override in the family (slot 8).
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CIgniteFuseAction const& other); // FUN_06cff150

private:
    IDString m_FuseID; // +0x28 "fuse"
    float m_FuseT;      // +0x2c "fuse_t"
};

// ---------------------------------------------------------------------------
// DestroyRootAction -- vftable .rdata:06d66e2c, sizeof 0x28 ([destroy_root]). No slot 12: the
// clone copies through CopyArchProperties (slot 11) directly.
// ---------------------------------------------------------------------------
class CDestroyRootAction : public CServerFuseAction  // retail: DestroyRootAction
{
public:
    CDestroyRootAction();

    CFuseAction* Clone() const override;                          // LAB_06cfcb30
    bool Read(INIReader& reader) override;                     // FUN_06cfe040
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // FUN_06cfe070
};

// ---------------------------------------------------------------------------
// DamageRootAction -- vftable .rdata:06d66de8, sizeof 0x30 ([damage_root]).
// ---------------------------------------------------------------------------
class CDamageRootAction : public CServerFuseAction  // retail: DamageRootAction
{
public:
    CDamageRootAction();

    CFuseAction* Clone() const override;       // LAB_06cfcb90
    bool Read(INIReader& reader) override;  // FUN_06cfe0f0
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cfe180

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageRootAction const& other); // FUN_06cfe330

private:
    int m_Hitpoints;    // +0x28 "hitpoints"
    bool m_CanKill;   // +0x2c "damage_type": stricmp "absolute" -> 0, anything else -> 1; the m_CanKill of EqObj +0x1c0/+0x1c4/+0x1cc
};

// ---------------------------------------------------------------------------
// DestroyGroupAction -- vftable .rdata:06d66da0, sizeof 0x30 ([DestroyGroup]).
// ---------------------------------------------------------------------------
class CDestroyGroupAction : public CServerFuseAction  // retail: DestroyGroupAction
{
public:
    CDestroyGroupAction();

    CFuseAction* Clone() const override;       // FUN_06cfcc00
    bool Read(INIReader& reader) override;  // FUN_06cfe370
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cfe490

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDestroyGroupAction const& other); // FUN_06cff150 (ICF)

private:
    CacheString m_GroupName; // +0x28 "group_name"
    int m_Fate;              // +0x2c "fate": "debris" -> 2, "disappear" -> 3
};

// ---------------------------------------------------------------------------
// DamageGroupAction -- vftable .rdata:06d66d58, sizeof 0x34 ([DamageGroup]).
// ---------------------------------------------------------------------------
class CDamageGroupAction : public CServerFuseAction  // retail: DamageGroupAction
{
public:
    CDamageGroupAction();

    CFuseAction* Clone() const override;       // FUN_06cfcca0
    bool Read(INIReader& reader) override;  // FUN_06cfe6c0
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cfe7d0

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageGroupAction const& other); // FUN_06cfe950

private:
    CacheString m_GroupName; // +0x28 "group_name"
    int m_Hitpoints;         // +0x2c "hitpoints"
    bool m_CanKill;        // +0x30 "damage_type": exact "absolute" -> 0, anything else -> 1; the m_CanKill of EqObj +0x1c0/+0x1c4/+0x1cc
};

// ---------------------------------------------------------------------------
// DestroyHardpointAttachmentAction -- vftable .rdata:06d66d08, sizeof 0x30
// ([destroy_hp_attachment]).
// ---------------------------------------------------------------------------
// retail: DestroyHardpointAttachmentAction
class CDestroyHardpointAttachmentAction : public CServerFuseAction
{
public:
    CDestroyHardpointAttachmentAction();

    CFuseAction* Clone() const override;       // FUN_06cfcd50
    bool Read(INIReader& reader) override;  // FUN_06cfe9a0
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cfeae0

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDestroyHardpointAttachmentAction const& other); // FUN_06cff150 (ICF)

private:
    CacheString m_Hardpoint; // +0x28 "hardpoint"
    int m_Fate;              // +0x2c "fate": "debris" -> 2, "disappear" -> 3, "loot" -> 5
};

// ---------------------------------------------------------------------------
// DamageHardpointAttachmentAction -- vftable .rdata:06d66cb8, sizeof 0x34
// ([damage_hp_attachment]).
// ---------------------------------------------------------------------------
// retail: DamageHardpointAttachmentAction
class CDamageHardpointAttachmentAction : public CServerFuseAction
{
public:
    CDamageHardpointAttachmentAction();

    CFuseAction* Clone() const override;       // FUN_06cfcdf0
    bool Read(INIReader& reader) override;  // FUN_06cfed40
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cfee50

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageHardpointAttachmentAction const& other); // FUN_06cfe950 (ICF)

private:
    CacheString m_Hardpoint; // +0x28 "hardpoint"
    int m_Hitpoints;         // +0x2c "hitpoints"
    bool m_CanKill;        // +0x30 "damage_type": exact "absolute" -> 0, anything else -> 1; the m_CanKill of EqObj +0x1c0/+0x1c4/+0x1cc
};

// ---------------------------------------------------------------------------
// ImpulseAction -- vftable .rdata:06d66c78, sizeof 0x44 ([impulse]).
// ---------------------------------------------------------------------------
class CImpulseAction : public CServerFuseAction  // retail: ImpulseAction
{
public:
    CImpulseAction();

    CFuseAction* Clone() const override;       // FUN_06cfcf60
    bool Read(INIReader& reader) override;  // FUN_06cff170
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cff290

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CImpulseAction const& other); // FUN_06cff550

private:
    CacheString m_Hardpoint; // +0x28 "hardpoint"
    float m_Force;           // +0x2c "force"
    float m_Radius;          // +0x30 "radius"
    float m_Damage;          // +0x34 "damage"
    Vector m_PosOffset;      // +0x38 "pos_offset"
};

// ---------------------------------------------------------------------------
// TumbleAction -- vftable .rdata:06d66c38, sizeof 0x50 ([tumble]).
// ---------------------------------------------------------------------------
class CTumbleAction : public CServerFuseAction  // retail: TumbleAction
{
public:
    CTumbleAction();

    CFuseAction* Clone() const override;       // LAB_06cfd010
    bool Read(INIReader& reader) override;  // FUN_06cff5a0
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cff6c0

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CTumbleAction const& other); // FUN_06cff940

private:
    float m_AngDragScale;      // +0x28 "ang_drag_scale" (1.0f by default)
    // "turn_throttle_x/y/z": value 0 goes to m_TurnThrottleLow, value 1 to m_TurnThrottleHigh.
    Vector m_TurnThrottleLow;  // +0x2c (0, 0, 0 by default)
    Vector m_TurnThrottleHigh; // +0x38 (1, 1, 1 by default)
    float m_ThrottleLow;       // +0x44 "throttle" value 0
    float m_ThrottleHigh;      // +0x48 "throttle" value 1
    bool m_EngineKill;        // +0x4c "engine_kill"
};

// ---------------------------------------------------------------------------
// MakeInvincibleAction -- vftable .rdata:06d66bf0, sizeof 0x2c ([make_invincible]).
// ---------------------------------------------------------------------------
class CMakeInvincibleAction : public CServerFuseAction  // retail: MakeInvincibleAction
{
public:
    CMakeInvincibleAction();

    CFuseAction* Clone() const override;       // LAB_06cfd0a0
    bool Read(INIReader& reader) override;  // FUN_06cff970
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cff9d0

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CMakeInvincibleAction const& other); // FUN_06cffa80

private:
    bool m_TurnOn; // +0x28 "turn_on" (1 by default)
};

// ---------------------------------------------------------------------------
// DumpCargoAction -- vftable .rdata:06d66bac, sizeof 0x2c ([DumpCargo]).
// ---------------------------------------------------------------------------
class CDumpCargoAction : public CServerFuseAction  // retail: DumpCargoAction
{
public:
    CDumpCargoAction();

    CFuseAction* Clone() const override;       // FUN_06cfd110
    bool Read(INIReader& reader) override;  // FUN_06cffaa0
    void Trigger(unsigned sourceID, unsigned short subObjID) override; // LAB_06cffb10

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDumpCargoAction const& other); // FUN_06cffc80

private:
    CacheString m_OriginHardpoint; // +0x28 "origin_hardpoint"
};

// ---------------------------------------------------------------------------
// The Server fuse prototype database: std::map<unsigned, ServerFuse*> at .data:DAT_06d8d870,
// keyed by the fuse nickname id. Derives from FuseDB to read the protected path list.
// ---------------------------------------------------------------------------
class ServerFuseDB : public FuseDB
{
public:
    static std::map<unsigned, CServerFuse*>& Get(); // FUN_06cfd390
    static void Clear();                           // FUN_06cfd3a0
    static void LoadAll();                         // FUN_06cfd4b0

private:
    static void LoadFile(char const* path);        // FUN_06cfd4e0 (thiscall on the map)

    static std::map<unsigned, CServerFuse*> s_Fuses;  // DAT_06d8d870
};

// "random" (.rdata:06d66f18) interned once at load time: the group / hardpoint name the
// DestroyGroupAction (LAB_06cfe350 -> DAT_06d8d8ac) and DestroyHardpointAttachmentAction
// (LAB_06cfe980 -> DAT_06d8d8a8) Trigger bodies compare against with stricmp.
extern char const* g_RandomGroupName;     // DAT_06d8d8ac
extern char const* g_RandomHardpointName; // DAT_06d8d8a8
