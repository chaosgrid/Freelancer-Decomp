// The client fuse database and fuse-action classes: CClientFuse, CClientFuseAction,
// CStartExplosionAction, CStartCameraParticlesAction, CStartEffectAction, CClientImpulseAction
// and CClientIgniteFuseAction.
//
// Retail: freelancer.exe, Client\Space.

#pragma once

// Common.dll only owns the CFuse / CFuseAction base classes and the list of fuse INI paths
// (FuseDB::s_FuseINIFiles, filled by FuseDB::AddFuseINIFile). The exe reads those files itself
// (ClientFuseDB::LoadAll) into its own map of CClientFuse prototypes, creating one exe
// CFuseAction subclass per action section. A ship ignites a fuse by copy-constructing the
// prototype into its own burn list (CClientEquippedObj::LightFuse, ClientEquipFX.cpp).
//
// Virtual functions a class here does not override fall through to the Common.dll CFuseAction
// bodies.

#include "Common/Archetype.h"
#include "Common/Explosion.h"
#include "EffectBase.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"

#include <map>
#include <vector>

class CClientGameobj;
class INIReader;
struct EffectArch; // VisEffectArch.h

// ---------------------------------------------------------------------------
// CClientFuse: a fuse prototype or a burning copy of one, with the host game object it burns
// on.
// ---------------------------------------------------------------------------
class CClientFuse : public CFuse  // retail: ClientFuse
{
public:
    CClientFuse(IDString const& nickname = IDString{CreateID("")}, float lifetime = -1.0f);
    // The Common copy constructor (which clones every action through CFuseAction::Clone), then
    // m_Host copied.
    CClientFuse(CClientFuse const& other);
    // CFuse::~CFuse only.
    ~CClientFuse() override;

    // Reads one [fuse] section and the action sections that follow it.
    bool Read(INIReader& reader);
    // Stores the host game object in the fuse and in every action.
    void BindHost(CClientGameobj* newHost);

private:
    CClientGameobj* m_Host;
};

// ---------------------------------------------------------------------------
// CClientFuseAction: the base of the exe's fuse actions. Only adds the host pointer; abstract,
// like CFuseAction.
// ---------------------------------------------------------------------------
class CClientFuseAction : public CFuseAction  // retail: ClientFuseAction
{
public:
    CClientFuseAction();
    // Nothing beyond ~CFuseAction (which frees the sub-object vector).
    ~CClientFuseAction() override;

    CClientGameobj* GetHost() const { return m_Host; }
    void SetHost(CClientGameobj* value) { m_Host = value; }

private:
    CClientGameobj* m_Host;

protected:
    // The UnTrigger body CStartExplosionAction and CStartCameraParticlesAction share. Unlike
    // Common's CFuseAction::UnTrigger it also clears m_Triggered once the sub-object list is
    // empty.
    void UnTriggerAndSettle(unsigned short subObjID);
};

// Every action subclass below adds a virtual CopyArchProperties overload that copies the
// archetype part of another instance of the same class (CFuseAction::CopyArchProperties + the
// subclass fields); Clone calls it on the fresh object. Its original name is not known.

// ---------------------------------------------------------------------------
// CStartExplosionAction: the [start_explosion] action.
// ---------------------------------------------------------------------------
class CStartExplosionAction : public CClientFuseAction  // retail: StartExplosionAction
{
public:
    CStartExplosionAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    // The explosion archetype resolved into m_ExplosionArch and AddRef'd
    // (ExplosionArchAddRef), then CFuseAction::Load.
    int Load() override;
    // The archetype released (ExplosionArchRelease) when set, then CFuseAction::UnLoad.
    int UnLoad() override;
    // Unless already triggered, a PROCESS_NONE explosion starts at the host's hardpoint plus
    // pos_offset as a CAction_Explode on the host's action list; then the CFuseAction::Trigger
    // tail.
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CStartExplosionAction const& other);

private:
    IDString m_Explosion;                      // "explosion"
    CacheString m_Hardpoint;                    // "hardpoint"
    Vector m_PosOffset;                         // "pos_offset"
    Archetype::Explosion* m_ExplosionArch;      // set by Load
};

// ---------------------------------------------------------------------------
// CStartCameraParticlesAction: the [start_cam_particles] action.
// ---------------------------------------------------------------------------
class CStartCameraParticlesAction : public CClientFuseAction  // retail: StartCameraParticlesAction
{
public:
    CStartCameraParticlesAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    // m_EffectArch = FindEffectArch(m_Effect), a found arch referenced (AddRef(0)); then
    // CFuseAction::Load.
    int Load() override;
    // m_EffectArch released when set, the pointer left as it is; then CFuseAction::UnLoad.
    int UnLoad() override;
    // Unless already triggered, a named effect is started as a world one-shot on the camera
    // particles factory at the host's transform; then the CFuseAction::Trigger tail.
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CStartCameraParticlesAction const& other);

private:
    IDString m_Effect;         // "effect"
    EffectArch* m_EffectArch;  // set by Load; Trigger looks the id up again
};

// One [start_effect] "hardpoint" entry of CStartEffectAction::m_Hardpoints.
struct StartEffectHardpoint
{
    CacheString Hardpoint;
    Matrix Orientation;    // "ori_offset" (identity by default)
    Vector PosOffset;      // "pos_offset"
};

// ---------------------------------------------------------------------------
// CStartEffectAction: the [start_effect] action.
// ---------------------------------------------------------------------------
class CStartEffectAction : public CClientFuseAction  // retail: StartEffectAction
{
public:
    CStartEffectAction();
    // The effect companion released (twice: the class body's release, then the companion
    // member's own destructor), the hardpoint vector freed, then ~CFuseAction.
    ~CStartEffectAction() override;

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    // m_EffectArch = FindEffectArch(m_Effect), a found arch referenced (AddRef(0)); then
    // CFuseAction::Load.
    int Load() override;
    // m_EffectArch released when set, the pointer left as it is; then CFuseAction::UnLoad.
    int UnLoad() override;
    // Unless already triggered, the effect starts at the host's root or at one of the listed
    // hardpoints (random start, first that resolves) -- attached to the host's effect list
    // (CliCreateEffectOneShot) or as a world one-shot (CliCreateEffectWorldOneShot); then the
    // CFuseAction::Trigger tail.
    void Trigger(unsigned sourceID, unsigned short subObjID) override;
    void UnTrigger(unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CStartEffectAction const& other);

private:
    IDString m_Effect;                               // "effect"
    bool m_Attached;                                 // "attached"
    std::vector<StartEffectHardpoint> m_Hardpoints;
    EffectArch* m_EffectArch;                        // set by Load
    // The effect companion {archetype, sound, effect, light} that CliCreateEffectOneShot fills
    // and the host's RemoveEffect / EffectCompanion::Clear release. Constructed zero.
    EffectCompanion m_Companion;
};

// ---------------------------------------------------------------------------
// CClientImpulseAction: the [impulse] action.
// ---------------------------------------------------------------------------
class CClientImpulseAction : public CClientFuseAction  // retail: ClientImpulseAction
{
public:
    CClientImpulseAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    // Unless already triggered, every Debris game object within radius of the host's
    // hardpoint (+ pos_offset) gets a linear impulse (PhySys::LinearImpulse); then the
    // CFuseAction::Trigger tail.
    void Trigger(unsigned sourceID, unsigned short subObjID) override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CClientImpulseAction const& other);

private:
    // "hardpoint" (NOT copied by CopyArchProperties, as in the original)
    CacheString m_Hardpoint;
    float m_Force;           // "force"
    float m_Radius;          // "radius"
    Vector m_PosOffset;      // "pos_offset"
};

// ---------------------------------------------------------------------------
// CClientIgniteFuseAction: the [ignite_fuse] action.
// ---------------------------------------------------------------------------
class CClientIgniteFuseAction : public CClientFuseAction  // retail: ClientIgniteFuseAction
{
public:
    CClientIgniteFuseAction();

    CFuseAction* Clone() const override;
    bool Read(INIReader& reader) override;
    int Load() override;
    int UnLoad() override;

protected:
    using CFuseAction::CopyArchProperties;
    virtual void CopyArchProperties(CClientIgniteFuseAction const& other);

private:
    IDString m_FuseID;  // "fuse"
    bool m_FuseLoaded;
};

// ---------------------------------------------------------------------------
// The exe's fuse prototype database: CClientFuse prototypes keyed by the fuse nickname id.
// Derives from FuseDB to read the protected path list.
// ---------------------------------------------------------------------------
class ClientFuseDB : public FuseDB
{
public:
    static std::map<unsigned, CClientFuse*>& Get();
    static void Clear();
    static void LoadAll();

    // The `find` + `->second` every caller needs. On a miss the original reads the
    // value slot of the tree's head node, which is never initialised; here a miss returns
    // nullptr, and every caller tests the pointer for null before use.
    static CClientFuse* Find(unsigned fuseID);

private:
    static void LoadFile(char const* path);

    static std::map<unsigned, CClientFuse*> s_Fuses;
};

// One node of the host game object's burning-fuse list (CClientEquippedObj::Fuses, a std::list
// of CClientFuse in the original).
struct FuseBurnNode
{
    FuseBurnNode* Next;
    FuseBurnNode* Prev;
    CClientFuse Live;
};
