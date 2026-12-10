// The effect base class CEffectBase and the effect companion records.
//
// CBeamEffect, CParticleEffect and CCliEquipLight share the CEffectBase head. An
// EffectCompanion bundles an effect (particle, beam or CCliEquipLight) with its light.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

#include "Common/Watchable.h"
#include "X86Math/X86Math.h"
#include "EffectTypeBucket.h"

#include <cstddef>

struct EffectArch;
struct VisEffectArch;
struct CSpaceCamera;
struct CGameLight;   // Common/Graphics/GameLight.h
struct ISoundSource; // SoundManager.h
class CClientGameobj; // Space/Objects/GameObj.h

// CEffectBase::EffectFlags.
enum EffectFlag
{
    // CCliEquipLight: set by the owner's effect-list sweep (GameobjEffectList::Sweep), cleared
    // by UpdateVisibility; IsAlive is this bit.
    EFFECT_FLAG_LIVE = 0x1,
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

    // The translation moved by dt times the frozen velocity (the bucket walk
    // SpaceEffectsDrawFrame runs it while EngineIndex is -1). x87: the x and y products stay
    // unrounded; the z product is stored to a float first.
    void ApplyFrozenVelocity(float dt);

    // The unlink-and-release the original repeats at three sites: linked only;
    // TypeLink.Owner = null, node out of the bucket, count--, then RefCount-- and, at <= 0,
    // the deleting destructor. Defined in EffectTypeBucket.cpp.
    void UnlinkFromTypeListAndRelease();

    VisEffectArch* Vis;            // +0x04

    unsigned char EffectFlags;     // +0x08  bit0 live (light), bit1 deactivated

    float Priority;                // +0x0C  1.0, or the type info's priority
    Transform LocalXform;         // +0x10 … +0x3F

    int EngineIndex;               // +0x40  = -1
    BaseWatcher Watcher;           // +0x44 … +0x4B
    // The freeze stores the instance's velocity; added to the translation while EngineIndex
    // is -1 (SpaceEffectsDrawFrame).
    Vector FrozenVelocity;         // +0x4C … +0x57
    unsigned RefCount;             // +0x58  AddRef / Release

    unsigned EffectTypeID;         // +0x5C

    EffectTypeLink TypeLink;       // +0x60 … +0x6B  node of its type bucket's list

private:
    struct LayoutCheck;

public:
    // Detaches the effect from its engine instance and keeps it where it is. Nothing when
    // EngineIndex is -1. When the watcher is empty: link into the type bucket if needed, then
    // EffectFlags |= EFFECT_FLAG_DEACTIVATED (the original calls itself first and recurses
    // without end). Otherwise: FrozenVelocity = the velocity of the instance's CObject, or
    // zero; LocalXform = GetInstanceTransform(index) × local through
    // CI3DMathEngine::MulTransform; EngineIndex = -1.
    void FreezeToWorld();
    // The effect's own GetWorldPos (world position and radius), the camera's view transform
    // applied, then the camera's ClassifySphere with the view-space centre and the radius:
    // true when the class is SPHERE_STRADDLING or more (straddling or inside), a signed
    // compare.
    unsigned char InCameraView(CSpaceCamera* cam);

    // The world transform (instance × local when watched and attached, else the local
    // transform) copied into *out.
    void GetWorldTransform(Transform* out) const;

    // The object the watcher holds, or null. The original spells this out inline everywhere.
    IObjRW* WatchedObject() const;

    // Link the effect into g_EffectTypeBuckets[EffectTypeID] unless it is linked
    // (TypeLink.owner) or dead (EffectFlags bit 1); the link holds a reference (RefCount + 1).
    // Defined in EffectTypeBucket.cpp.
    void LinkToTypeList();

    // Points the owner watcher at owner's CWatchable (null stays null).
    void SetOwner(CClientGameobj* owner);

private:
    // The body FreezeToWorld runs once the index is set and the watcher holds an object;
    // CEffectBase::Kill and CParticleEffect::Kill run the same steps.
    void BakeInstance();
};
static_assert(sizeof(CEffectBase) == 0x6c, "EffectBase through +0x68");
struct CEffectBase::LayoutCheck
{
    static_assert(offsetof(CEffectBase, EngineIndex) == 0x40, "EngineIndex");
    static_assert(offsetof(CEffectBase, FrozenVelocity) == 0x4c, "FrozenVelocity");
    static_assert(offsetof(CEffectBase, RefCount) == 0x58, "RefCount");
    static_assert(offsetof(CEffectBase, EffectTypeID) == 0x5c, "EffectTypeId");
};

// The effect companion every client object keeps its live effects in (filled by Init,
// cleared by Clear): the effect's arch, its sound, the effect itself (a particle, a beam or a
// CCliEquipLight) and its light.
struct EffectCompanion
{
    EffectArch* EffectArchetype;
    ISoundSource* Sound;
    CEffectBase* Effect;
    CGameLight* Light;

    // Stores the arch, the sound, the effect and the light (the arguments come in the order
    // arch, particle, sound, light) and adds a reference to each non-null one. Callers: the
    // beam activation and the effect paths.
    void Init(EffectArch* arch, CEffectBase* particle, ISoundSource* newSound, CGameLight* newLight);
    // Releases the effect, the sound and the light, and clears the arch.
    void Clear();
    // The stop sequence of CliEffectCompanionArmStop, then Clear's.
    void StopAndClear();
};

// The node of the game object's effect list (a std::list node): the links and a copy of one
// companion.
struct EffectListNode
{
    EffectListNode* Next;
    EffectListNode* Prev;
    EffectCompanion Companion;
};

// Size 0x84 from the effect pool; any other size from malloc.
void* EffectAlloc(unsigned size);

// Matching free.
void EffectFree(void* ptr, unsigned size);

// Client teardown: kill and release every live effect (EffectTypeListKillAll), release the
// FLFxMeshFactory, clear g_EffectShapeDB, shrink both effect heaps.
void EffectSystemShutdown();

struct CSpaceCamera;
