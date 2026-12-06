// The effect base class CEffectBase and the effect companion records.
//
// BeamEffect, ParticleEffect and CliEquipLight share the effect head through +0x68. An
// EffectCompanion bundles an effect (particle, beam or CliEquipLight) with its light.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

#include "Common/Watchable.h"
#include "X86Math/X86Math.h"
#include "EffectTypeBucket.h" // EffectTypeLink

#include <cstddef>

// The shared effect head is FUN_004f79f0.

struct EffectArch;
struct VisEffectArch;
struct CSpaceCamera;
struct CGameLight;   // Common/Graphics/GameLight.h
struct ISoundSource; // SoundManager.h
class CClientGameobj; // Space/Objects/GameObj.h

// CEffectBase::m_EffectFlags (+0x08).
enum EffectFlag
{
    EFFECT_FLAG_LIVE = 0x1,        // CCliEquipLight: set by the owner's effect-list sweep (FUN_004fd040), cleared by UpdateVisibility; IsAlive is this bit
    EFFECT_FLAG_DEACTIVATED = 0x2  // the effect is dead: Start failed, the run time elapsed, or it was frozen to the world
};

struct CEffectBase
{
    explicit CEffectBase(unsigned typeID);
    void AddRef();
    int Release();
    void Attach(IObjRW* owner, int engineIndex, Transform const* localXform);
    virtual unsigned char Start(EffectArch* arch);
    virtual void Kill();
    virtual float GetWorldPos(Vector* out) = 0;
    virtual void SetIntensity(float intensity);
    virtual unsigned char IsAlive() = 0;
    virtual unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) = 0;
    virtual unsigned char TickDraw(float dt, CSpaceCamera* cam) = 0;
    virtual unsigned char BuildGeometry(CSpaceCamera* cam) = 0;
    virtual ~CEffectBase();
    static void operator delete(void* memory, size_t size);

    unsigned char GetEffectFlags() const { return m_EffectFlags; }
    void SetEffectFlags(unsigned char value) { m_EffectFlags = value; }
    void AddEffectFlags(unsigned flags) { m_EffectFlags = (unsigned char)(m_EffectFlags | flags); }
    void RemoveEffectFlags(unsigned flags) { m_EffectFlags = (unsigned char)(m_EffectFlags & ~flags); }
    Transform const& GetLocalXform() const { return m_LocalXform; }
    void SetLocalXform(Transform const& value) { m_LocalXform = value; }
    int GetEngineIndex() const { return m_EngineIndex; }
    void SetFrozenVelocity(Vector const& value) { m_FrozenVelocity = value; }
    unsigned GetEffectTypeID() const { return m_EffectTypeID; }

    // The translation moved by Dt times the frozen velocity (the bucket walk FUN_004f7810 runs
    // it while EngineIndex is -1). x87: the x and y products stay unrounded; the z product is
    // stored to a float first.
    void ApplyFrozenVelocity(float dt);

    // The retail unlink-and-release, inlined at three sites: linked only;
    // +0x68 = 0, node out of the bucket, count--, then RefCount-- and, at <= 0, slot +0x20 (1).
    // Defined in EffectTypeBucket.cpp.
    void UnlinkFromTypeListAndRelease();

protected:
    VisEffectArch* m_Vis;            // +0x04

private:
    unsigned char m_EffectFlags;     // +0x08  bit0 live (light), bit1 deactivated

protected:
    float m_Priority;                // +0x0C  1.0, or the type info's priority
    Transform m_LocalXform;         // +0x10 … +0x3F

private:
    int m_EngineIndex;               // +0x40  = -1
    BaseWatcher m_Watcher;           // +0x44 … +0x4B
    Vector m_FrozenVelocity;         // +0x4C … +0x57  the freeze stores the instance's velocity;
                                   //               added to the translation while EngineIndex
                                   //               is -1 (FUN_004f7810)
    unsigned m_RefCount;             // +0x58  FUN_004f7a80 / FUN_004f7a90

protected:
    unsigned m_EffectTypeID;         // +0x5C

private:
    EffectTypeLink m_TypeLink;       // +0x60 … +0x6B  node of its type bucket's list

    struct LayoutCheck;

public:
    // FUN_004f7db0 — detach the effect from its engine instance and keep it where it is. Nothing
    // when EngineIndex is -1. When the watcher is empty: link into the type bucket if needed, call
    // ITSELF (with the index still set and the watcher still empty that recurses without end;
    // kept as retail), then m_EffectFlags |= 2. Otherwise: +0x4c = CObject::get_velocity() of the instance's user data (IEngine +0x80,
    // CObject vt+0x54), or zero; +0x10 = GetInstanceTransform(index) × local through
    // CI3DMathEngine::MulTransform (DAT_00674f50); EngineIndex = -1.
    void FreezeToWorld();
    unsigned char InCameraView(CSpaceCamera* cam);

    // FUN_004f7ef0 — the world transform (instance × local through
    // DAT_00674f50 when watched and attached, else the local transform) copied into *Out.
    void GetWorldTransform(Transform* out) const;

    // The object the watcher holds, or null. Retail spells this inline everywhere.
    IObjRW* WatchedObject() const;

    // FUN_004f7af0 — link the effect into g_EffectTypeBuckets[m_EffectTypeID] unless it is linked
    // (m_TypeLink.owner) or dead (m_EffectFlags bit 1); the link holds a reference (RefCount + 1).
    // Defined in EffectTypeBucket.cpp.
    void LinkToTypeList();

    // FUN_004f7d80 — point the owner watcher (+0x44) at Owner's Watchable (Gameobj+8; null
    // stays null). The compare-then-set_pointer is BaseWatcher::set.
    void SetOwner(CClientGameobj* owner);

private:
    // The body FUN_004f7db0 runs once the index is set and the watcher holds an object;
    // FUN_004f7bd0 and LAB_004f84d0 carry the same instructions inlined.
    void BakeInstance();
};
static_assert(sizeof(CEffectBase) == 0x6c, "EffectBase through +0x68");
struct CEffectBase::LayoutCheck
{
    static_assert(offsetof(CEffectBase, m_EngineIndex) == 0x40, "EngineIndex");
    static_assert(offsetof(CEffectBase, m_FrozenVelocity) == 0x4c, "FrozenVelocity");
    static_assert(offsetof(CEffectBase, m_RefCount) == 0x58, "RefCount");
    static_assert(offsetof(CEffectBase, m_EffectTypeID) == 0x5c, "EffectTypeId");
};

// The 0x10-byte effect companion every client object keeps its live effects in (filled by
// FUN_005154a0, cleared by FUN_00502d90): the effect's arch, its sound, the effect itself (a
// particle, a beam or a CliEquipLight) and its light.
struct EffectCompanion
{
    EffectArch* m_EffectArch; // +0x00
    ISoundSource* m_Sound;     // +0x04
    CEffectBase* m_Effect;     // +0x08
    CGameLight* m_Light;       // +0x0c

    // FUN_005154a0 -- +0x00 Arch, +0x04 Sound, +0x08 Particle, +0x0c Light (retail argument
    // order: Arch, Particle, Sound, Light), AddRef each non-null one. Callers: Beam activate
    // FUN_0053f340 (Beam +0xc0) and the effect paths.
    void Init(EffectArch* arch, CEffectBase* particle, ISoundSource* newSound, CGameLight* newLight);
    // FUN_00502d90 -- release particle (+8), sound (+4) and light (+0xc), zero the arch.
    void Clear();
    // FUN_00515640 -- the stop sequence of CliEffectCompanionArmStop, then Clear's, both
    // inlined.
    void StopAndClear();
};

// The 0x18-byte node of the GameObject+0x28 effect list (a VC6 std::list): the links and a copy
// of one companion (FUN_004fd480).
// Retail size 0x18.
struct EffectListNode
{
    EffectListNode* next;      // +0x00
    EffectListNode* prev;      // +0x04
    EffectCompanion companion; // +0x08
};

// FUN_004f79a0 — size==0x84 → Heap::Malloc on the pool DAT_00674ccc; else malloc.
void* EffectAlloc(unsigned size);

// FUN_004f79c0 — matching free.
void EffectFree(void* ptr, unsigned size);

// FUN_004f7140 — client teardown: kill and release every live effect (EffectTypeListKillAll),
// release the FLFxMeshFactory DAT_00674cdc, clear g_EffectShapeDB, Shrink both effect Heaps
// (DAT_00674ccc, DAT_00674cbc).
void EffectSystemShutdown();

// FUN_004f7b50 (callers 0x0050c484 and the tractor beam's slot +0x14 LAB_005133f0) — the
// effect's own slot +8 (world position and radius), the camera's view transform (slot +0x40) applied through CI3DMathEngine +0x28
// (DAT_00674f50), then the camera's ClassifySphere (slot +0x3c) with the view-space centre and
// the radius: true when the class is 3 or more (straddling or inside), SETGE on a signed int.
struct CSpaceCamera;
