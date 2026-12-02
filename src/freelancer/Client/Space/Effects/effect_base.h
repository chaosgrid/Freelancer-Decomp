// The effect base class CEffectBase and the effect companion records.
//
// BeamEffect, ParticleEffect and CliEquipLight share the effect head through +0x68. An
// EffectCompanion bundles an effect (particle, beam or CliEquipLight) with its light.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

#include "common_goods.h"
#include "x86math.h"

#include <cstddef>

// The shared effect head is FUN_004f79f0.

struct EffectArch;
struct VisEffectArch;
struct CSpaceCamera;
struct CGameLight;   // Common/engine_light.h
struct ISoundSource; // soundmanager.h
class CClientGameobj; // Space/client_gameobj.h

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
    void Attach(void* watchableOwner, int engineIndex, Transform const* localXform);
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

    union
    {
        float Pad04;               // +0x04
        VisEffectArch* m_Vis;
    };
    unsigned char m_EffectFlags;     // // +0x08  bit0 live (light), bit1 deactivated
    unsigned char Pad09[3];
    float m_Priority;                // +0x0C  1.0, or the type info's priority
    Transform m_LocalXform;         // +0x10 … +0x3F
    int m_EngineIndex;               // +0x40  = -1
    BaseWatcher m_Watcher;           // +0x44 … +0x4B
    Vector m_FrozenVelocity;         // +0x4C … +0x57  the freeze stores the instance's velocity;
                                   //               added to the translation while EngineIndex
                                   //               is -1 (FUN_004f7810)
    unsigned m_RefCount;             // +0x58  FUN_004f7a80 / FUN_004f7a90
    unsigned m_EffectTypeID;         // +0x5C
    void* m_LinkPrev;                // +0x60
    void* m_LinkNext;                // +0x64
    void* m_LinkSelf;                // +0x68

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

    // The object the watcher holds (+0x44 minus 8), or null. Retail spells this inline
    // everywhere: `[+0x44] == 0 → null; [+0x44] - 8 == 0 → null`.
    IObjRW* WatchedObject() const;

    // FUN_004f7af0 — link the effect into g_EffectTypeBuckets[m_EffectTypeID] unless it is linked
    // (m_LinkSelf) or dead (m_EffectFlags bit 1); the link holds a reference (RefCount + 1).
    // Defined in effect_type_list.cpp.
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
static_assert(offsetof(CEffectBase, m_EngineIndex) == 0x40, "EngineIndex");
static_assert(offsetof(CEffectBase, m_FrozenVelocity) == 0x4c, "FrozenVelocity");
static_assert(offsetof(CEffectBase, m_RefCount) == 0x58, "RefCount");
static_assert(offsetof(CEffectBase, m_EffectTypeID) == 0x5c, "EffectTypeId");

// The 0x10-byte effect companion every client object keeps its live effects in (filled by
// FUN_005154a0, cleared by FUN_00502d90): the effect's arch, its sound, the effect itself (a
// particle, a beam or a CliEquipLight) and its light.
struct EffectCompanion
{
    union
    {
        struct
        {
            EffectArch* m_EffectArch; // +0x00
            ISoundSource* m_Sound;     // +0x04
            CEffectBase* m_Effect;     // +0x08
            CGameLight* m_Light;       // +0x0c
        };
        void* m_Slot[4]; // the same four words by index (the tractor wrapper's init loop)
    };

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
static_assert(sizeof(EffectCompanion) == 0x10, "effect companion 0x10");

// The 0x18-byte node of the GameObject+0x28 effect list (a VC6 std::list): the links and a copy
// of one companion (FUN_004fd480).
struct EffectListNode
{
    EffectListNode* next;      // +0x00
    EffectListNode* prev;      // +0x04
    EffectCompanion companion; // +0x08
};
static_assert(sizeof(EffectListNode) == 0x18, "effect list node 0x18");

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
