// CServerFuse, CServerFuseAction and its subclasses: Server.dll's fuse database and the actions a
// fuse performs (ignite, destroy or damage the root, a group or a hardpoint attachment, impulse,
// tumble, make invincible, dump cargo).
//
// Common.dll owns only the CFuse and CFuseAction base classes and the list of fuse ini paths
// (FuseDB::s_FuseINIFiles). Server.dll reads those files itself into its own map of
// CServerFuse prototypes, creating one subclass per action section. A CSrvEqObj ignites a fuse
// by copy-constructing the prototype into its own burn list and binding itself as the owner.
// The freelancer.exe counterpart of this file is
// src/Freelancer/Client/Space/Effects/ClientFuse.h.
//
// Every damage Trigger builds its DamageList the same way: cause DamageCause::FUSE, inflictor
// = the source id, inflictor owner = the source object's owner player when the owner sits in a
// CStarSystem that knows the source as a ship.
//
// Retail: Server.dll, classes ServerFuse, ServerFuseAction and subclasses.

#pragma once

#include "Common/Archetype.h"
#include "Common/DamageList.h"
#include "Common/Fuse.h"
#include "Common/INIReader.h"

#include <map>

class CSrvEqObj;

// ---------------------------------------------------------------------------
// CServerFuse: a fuse prototype read from the fuse ini files, or a burning copy of one on
// its owning object.
// ---------------------------------------------------------------------------
class CServerFuse : public CFuse  // retail: ServerFuse
{
public:
    // No owner and no [destroy_root] section yet.
    CServerFuse(IDString const& nickname = IDString{CreateID("")}, float lifetime = -1.0f);
    // The CFuse copy constructor (which clones every action), then the owner and
    // m_HasDestroyRoot copied. CSrvEqObj::LightFuse uses it.
    CServerFuse(CServerFuse const& other);
    // CFuse's destructor only.
    ~CServerFuse() override;

    // Reads one [fuse] section and the action sections that follow it.
    bool Read(INIReader& reader);
    // Stores the owning object in the fuse and in every action.
    void SetOwner(CSrvEqObj* newOwner);

    bool HasDestroyRoot() const { return m_HasDestroyRoot; }

private:
    CSrvEqObj* m_Owner;
    // Set by Read when a [destroy_root] section is met; read by CSrvEqObj::LightFuse to
    // decide whether igniting this fuse kills the object.
    bool m_HasDestroyRoot;
};

// ---------------------------------------------------------------------------
// CServerFuseAction: a CFuseAction with the owning object. Abstract, like CFuseAction.
// ---------------------------------------------------------------------------
class CServerFuseAction : public CFuseAction  // retail: ServerFuseAction
{
public:
    // No owner yet.
    CServerFuseAction();
    // Only the CFuseAction teardown (the sub-object vector is freed).
    ~CServerFuseAction() override;

    CSrvEqObj* GetOwner() const { return m_Owner; }
    void SetOwner(CSrvEqObj* value) { m_Owner = value; }

private:
    CSrvEqObj* m_Owner;
};

// Every action subclass below except CDestroyRootAction adds a virtual CopyArchProperties
// overload that copies the archetype part of another instance of the same class
// (CFuseAction::CopyArchProperties + the subclass fields); Clone calls it on the fresh
// object. Its original name is not known.

// ---------------------------------------------------------------------------
// CIgniteFuseAction: [ignite_fuse], lights another fuse on the owner.
// ---------------------------------------------------------------------------
class CIgniteFuseAction : public CServerFuseAction  // retail: IgniteFuseAction
{
public:
    CIgniteFuseAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
    // The only UnTrigger override in the family.
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CIgniteFuseAction const& other);

private:
    IDString m_FuseID; // "fuse"
    float m_FuseT;      // "fuse_t"
};

// ---------------------------------------------------------------------------
// CDestroyRootAction: [destroy_root], destroys the owner. No overload of its own: the clone
// copies through CFuseAction::CopyArchProperties directly.
// ---------------------------------------------------------------------------
class CDestroyRootAction : public CServerFuseAction  // retail: DestroyRootAction
{
public:
    CDestroyRootAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
};

// ---------------------------------------------------------------------------
// CDamageRootAction: [damage_root], damages the owner's hull.
// ---------------------------------------------------------------------------
class CDamageRootAction : public CServerFuseAction  // retail: DamageRootAction
{
public:
    CDamageRootAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageRootAction const& other);

private:
    int m_Hitpoints;    // "hitpoints"
    // "damage_type": stricmp "absolute" -> 0, anything else -> 1; the canKill argument of
    // the damage call.
    bool m_CanKill;
};

// ---------------------------------------------------------------------------
// CDestroyGroupAction: [destroy_group], destroys a named (or random) group of the owner.
// ---------------------------------------------------------------------------
class CDestroyGroupAction : public CServerFuseAction  // retail: DestroyGroupAction
{
public:
    CDestroyGroupAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDestroyGroupAction const& other);

private:
    CacheString m_GroupName; // "group_name"
    DamageEntry::SubObjFate m_Fate; // "fate": "debris" -> SEPARATED, "disappear" -> DISAPPEAR
};

// ---------------------------------------------------------------------------
// CDamageGroupAction: [damage_group], damages a named group of the owner.
// ---------------------------------------------------------------------------
class CDamageGroupAction : public CServerFuseAction  // retail: DamageGroupAction
{
public:
    CDamageGroupAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageGroupAction const& other);

private:
    CacheString m_GroupName; // "group_name"
    int m_Hitpoints;         // "hitpoints"
    // "damage_type": exact "absolute" -> 0, anything else -> 1; the canKill argument of
    // the damage call.
    bool m_CanKill;
};

// ---------------------------------------------------------------------------
// CDestroyHardpointAttachmentAction: [destroy_hp_attachment], destroys the equip on a named
// (or random) hardpoint of the owner.
// ---------------------------------------------------------------------------
// retail: DestroyHardpointAttachmentAction
class CDestroyHardpointAttachmentAction : public CServerFuseAction
{
public:
    CDestroyHardpointAttachmentAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDestroyHardpointAttachmentAction const& other);

private:
    CacheString m_Hardpoint; // "hardpoint"
    DamageEntry::SubObjFate m_Fate; // "fate": "debris" -> SEPARATED, "disappear" -> DISAPPEAR,
                                    // "loot" -> FUSE_LOOT
};

// ---------------------------------------------------------------------------
// CDamageHardpointAttachmentAction: [damage_hp_attachment], damages the equip on a named
// hardpoint of the owner.
// ---------------------------------------------------------------------------
// retail: DamageHardpointAttachmentAction
class CDamageHardpointAttachmentAction : public CServerFuseAction
{
public:
    CDamageHardpointAttachmentAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDamageHardpointAttachmentAction const& other);

private:
    CacheString m_Hardpoint; // "hardpoint"
    int m_Hitpoints;         // "hitpoints"
    // "damage_type": exact "absolute" -> 0, anything else -> 1; the canKill argument of
    // the damage call.
    bool m_CanKill;
};

// ---------------------------------------------------------------------------
// CImpulseAction: [impulse], an explosion at a hardpoint of the owner.
// ---------------------------------------------------------------------------
class CImpulseAction : public CServerFuseAction  // retail: ImpulseAction
{
public:
    CImpulseAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CImpulseAction const& other);

private:
    CacheString m_Hardpoint; // "hardpoint"
    float m_Force;           // "force"
    float m_Radius;          // "radius"
    float m_Damage;          // "damage"
    Vector m_PosOffset;      // "pos_offset"
};

// ---------------------------------------------------------------------------
// CTumbleAction: [tumble], sets a non-player ship spinning with random throttles.
// ---------------------------------------------------------------------------
class CTumbleAction : public CServerFuseAction  // retail: TumbleAction
{
public:
    CTumbleAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CTumbleAction const& other);

private:
    float m_AngDragScale;      // "ang_drag_scale" (1.0f by default)
    // "turn_throttle_x/y/z": value 0 goes to m_TurnThrottleLow, value 1 to m_TurnThrottleHigh.
    Vector m_TurnThrottleLow;  // (0, 0, 0 by default)
    Vector m_TurnThrottleHigh; // (1, 1, 1 by default)
    float m_ThrottleLow;       // "throttle" value 0
    float m_ThrottleHigh;      // "throttle" value 1
    bool m_EngineKill;        // "engine_kill"
};

// ---------------------------------------------------------------------------
// CMakeInvincibleAction: [make_invincible], turns the owner's fuse invincibility on or off.
// ---------------------------------------------------------------------------
class CMakeInvincibleAction : public CServerFuseAction  // retail: MakeInvincibleAction
{
public:
    CMakeInvincibleAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CMakeInvincibleAction const& other);

private:
    bool m_TurnOn; // "turn_on" (1 by default)
};

// ---------------------------------------------------------------------------
// CDumpCargoAction: [dump_cargo], dumps the owner's cargo from a hardpoint.
// ---------------------------------------------------------------------------
class CDumpCargoAction : public CServerFuseAction  // retail: DumpCargoAction
{
public:
    CDumpCargoAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CDumpCargoAction const& other);

private:
    CacheString m_OriginHardpoint; // "origin_hardpoint"
};

// ---------------------------------------------------------------------------
// The server's fuse prototype database, keyed by the fuse nickname id. Derives from FuseDB
// to read the protected path list.
// ---------------------------------------------------------------------------
class ServerFuseDB : public FuseDB
{
public:
    static std::map<unsigned, CServerFuse*>& Get();
    static void Clear();
    static void LoadAll();

private:
    static void LoadFile(char const* path);

    static std::map<unsigned, CServerFuse*> s_Fuses;
};

// "random" interned once at load time: the group / hardpoint name the CDestroyGroupAction
// and CDestroyHardpointAttachmentAction Trigger bodies compare against with stricmp.
extern char const* g_RandomGroupName;
extern char const* g_RandomHardpointName;
