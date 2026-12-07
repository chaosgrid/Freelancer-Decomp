// The client mesh holder and the .3db load: ObjectHandle (the 0x10-byte engine-instance holder)
// and Object3D, which derives from it.
//
// HUD panels (steer, targetable, alerts, WinControl icons) embed a 0x28-byte holder and load a
// mesh by path with an optional material path. The floats at +0x14 are the context of the
// compound-instance analysis callback, which stores user data on the engine instance.
//
// Retail: freelancer.exe, class ObjectHandle (RTTI .?AUObjectHandle@@) and its load functions.

#pragma once

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include <cstddef>
#include "Common/CliArch.h"

struct IEngine;

// Retail FUN_00420d40 (ObjectHandle ctor) / FUN_0059ec80 (the load, called as path, material
// path or 0, 1) / FUN_0059f0d0; the analysis callback is FUN_0059ec60.

struct IEngine;

// Retail `ObjectHandle` (RTTI .?AUObjectHandle@@, COL 0x005e8300): the object FUN_00420d40
// constructs, exactly 0x10 bytes (vtable PTR_LAB_005c9694, instance -1, two material-cache
// slots). Its only virtual is the scalar deleting destructor LAB_00420d20; the destructor
// FUN_00420d10 just resets the vptr -- it does NOT release the instance, so owners release
// explicitly (the star sphere FUN_00552c70, the Ship's +0x108). The first-person camera embeds
// one bare at +0x190; Object3D below derives from it.
struct CMeshHolder
{
    CMeshHolder() = default;
    virtual ~CMeshHolder(); // FUN_00420d10; scalar deleting wrapper LAB_00420d20

    InstanceIndex GetEngineInstance() const { return m_EngineInstance; }
    void SetEngineInstance(InstanceIndex value) { m_EngineInstance = value; }

protected:
    InstanceIndex m_EngineInstance = INVALID_INSTANCE_INDEX;   // +0x04
    Archetype::CliMaterialEntry* m_MaterialEntry = nullptr;    // +0x08
    Archetype::CliMaterialEntry* m_AuxMaterialEntry = nullptr; // +0x0c

public:
    // FUN_00420d40 itself: the four stores and nothing else.
    void Construct();

    // FUN_00420d60 — instance bound?
    bool HasInstance() const;

    // FUN_00420f70 — destroy the instance and release both material-cache slots.
    void Release();

    // FUN_00420dd0 (thiscall on the holder, RET 8) - open Path as a DALib::g_Data FileSystem,
    // resolve the material-cache entries for Path/AuxPath into +0x08/+0x0c, Archetype::Load the
    // FileSystem and, on success, replace the bound instance with CreateInstance(handle, 0).
    // Returns Archetype::Load's result. Caller: the star sphere layer load FUN_00552fd0.
    bool Load(char const* path, char const* auxPath);

    // FUN_00420f30 (thiscall on the holder, RET 8) - a non-null Path resolves its material-cache
    // entry into +0x08 (FUN_0041aa50(Path, 1, -1)), a non-null AuxPath into +0x0c. What was there
    // before is not released. Caller: FUN_004c9a80 (the engine-character accessory material).
    void SetMaterials(char const* path, char const* auxPath);

    // FUN_00420d70 (thiscall on the holder, RET 4) - a bound instance is destroyed and BOTH
    // material-cache slots released (FUN_0041b030); then CreateInstance(ArchHandle, 0). True when
    // that is not -1. Callers: FLFxMeshFactory, FUN_0059ec80.
    bool BindInstance(ArchetypeIndex archHandle);

    // FUN_00421030 (thiscall on the holder) - IEngine GetInstanceTransform.
    const Transform* GetTransform() const;

    // FUN_00421090 (thiscall on the holder, RET 4) - the instance's bounding sphere in world space
    // (the centre through the instance transform). The math engine is cached in DAT_00616870.
    // Returns the radius. Caller: the first-person cockpit pass.
    float GetBoundingSphere(Vector* outCenter) const;

    // FUN_00421050 (thiscall on the holder, RET 4) - IEngine SetInstanceMatrix.
    void SetMatrix(const Transform* xform);

    // FUN_00421120 (thiscall on the holder, RET 8) - IRenderer2 slot 7 at lod 1.0.
    void Render(void* camera, unsigned long flags);

    // FUN_00420fd0 (thiscall on the holder, RET 4) - IEngine SetInstancePosition.
    void SetPosition(Vector const* position);

    // FUN_00420fb0 (thiscall on the holder) - IEngine GetInstancePosition.
    const Vector* GetPosition() const;

    // FUN_00420ff0 (thiscall on the holder) - IEngine GetInstanceOrientation: nine floats,
    // row-major.
    const Matrix* GetOrientation() const;

    // FUN_00421010 (thiscall on the holder, RET 4) - IEngine SetInstanceOrientation.
    void SetOrientation(Matrix const* orientation);

    // FUN_00421070 (thiscall on the holder) - IEngine UpdateInstance(instance, 0, 0).
    void Update();
};

// Retail `Object3D : ObjectHandle` (RTTI .?AUObject3D@@, COL 0x005eb5e8), 0x28 bytes, vftable
// 0x005d2efc whose one slot is the scalar deleting destructor FUN_0048dd20. The constructor is
// always inlined: FUN_00420d40, FUN_00492250 on +0x14 (five floats 1.0f), the Object3D vptr,
// +0x10 = -1. The destructor FUN_0059ef20 is FUN_0059eee0's body -- close the animation script,
// release a bound instance -- then ~ObjectHandle; it runs as the member dtor of every owner
// (21 call sites, most of them EH unwind funclets), so the port holds it as a real destructor.
// Copying is deleted: two holders would release one instance twice.
struct ClientMeshAABB;

struct CClientMeshHolder : CMeshHolder
{
    CClientMeshHolder() = default;
    ~CClientMeshHolder() override; // FUN_0059ef20
    CClientMeshHolder(CClientMeshHolder const&) = delete;
    CClientMeshHolder& operator=(CClientMeshHolder const&) = delete;

    void SetAnimOrArchIndex(int value) { m_AnimOrArchIndex = value; }
    void SetUserFloat(int index, float value) { m_UserFloats[index] = value; }
    // The engine keeps the address as the instance's user data; the nav map writes the colour
    // through it.
    float* GetMutableUserFloats() { return m_UserFloats; }

private:
    // Inlined three times in FUN_0059ec80: the floats +0x14 are the context.
    void AnalyzeBoundInstance();


    int m_AnimOrArchIndex = -1;                             // +0x10
    float m_UserFloats[5] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f}; // +0x14..+0x24 (FUN_00492250)

public:
    // FUN_00420d40 + the inlined Object3D part — construct an empty holder.
    void Construct();

    // FUN_0059eee0 — close the animation script, then release a bound mesh holder.
    void ReleaseWithAnim();

    // FUN_004a1af0 (thiscall on the holder, RET 4) - the RGBA byte quad at Rgba scaled by 1/255
    // into m_UserFloats[0..2] and [4]; +0x20 is left alone. Callers: HUD_DamageIndicator::Draw, the
    // nav map, HUD_Comm and ScrollControl.
    void SetColor(unsigned char const* rgba);

    // FUN_0059ec80 (thiscall on the holder, RET 0xc) -- bind RelPath's archetype to Holder.
    // FindArchetype hit: FUN_00420d70 + CompoundInstanceAnalyze, then the handle is released.
    // Miss: RelPath is opened as a DALib::g_Data FileSystem, FUN_00420f30(Holder, RelPath,
    // MaterialPath) resolves both material-cache entries (MaterialPath may be null), then
    // Archetype::Load; with bRegisterCache the handle is kept in the Win3D model cache
    // (DAT_0067dcf4) instead of being released. Returns FUN_00420d60 (instance bound).
    bool LoadFromPath(char const* relPath, char const* materialPath, bool registerCache);

    // FUN_0059f0d0 (thiscall on the holder, RET 4) — false when the instance is -1, else
    // IRenderer2 slot 4 into OutAabb and true whatever it answered. OutAabb is not cleared on the
    // false path.
    bool QueryAABB(ClientMeshAABB* outAABB);

    // FUN_0059efa0 — thiscall on the holder (its instance at +0x04). bDepthTested non-zero: ZFUNC
    // LESSEQUAL with z write off; zero: ZFUNC ALWAYS with z write on (RS 0x17 / 0x0e, not restored).
    void SubmitWin3DEngineInstance(void* archAnchor, unsigned char depthTested, float scale,
                                   unsigned long flags);
};

// IRenderer2 slot 4 / FUN_0059f0d0 out — 6 floats (AABB max/min XYZ, per RendComp slot 13).
struct ClientMeshAABB
{
    float Values[6] = {};
};


// The Win3D model cache DAT_0067dcf4 (a vector, element stride 0xc; FUN_0059ebf0 builds
// {handle, 0, 0}). It keeps an archetype handle -- and for a preloaded model its two
// material-cache entries -- alive until the Win3D manager shuts down.
struct Win3DModelCacheEntry
{
    ArchetypeIndex ArchHandle;                          // +0x00
    Archetype::CliMaterialEntry* MaterialEntry;        // +0x04
    Archetype::CliMaterialEntry* AuxMaterialEntry;     // +0x08
};

// FUN_0059e980 (thiscall on DAT_0067dcf4, RET 8) -- preload Path into the model cache.
// Caller: HUD_ContactList::Create (the 16 icon meshes, AuxPath 0).
bool Win3DModelCachePreload(char const* path, char const* auxPath);

// FUN_0059e8d0 (thiscall on DAT_0067dcf4) -- release every cached handle and both
// material-cache slots of each entry, then empty the vector. Caller: the Win3D manager
// shutdown FUN_0059d6d0.
void Win3DModelCacheClear();

