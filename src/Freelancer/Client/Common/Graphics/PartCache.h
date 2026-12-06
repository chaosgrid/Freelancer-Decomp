// The client's per-object part cache: merged CPU vertex (16 bytes, XYZ and a tag) and 16-bit
// index buffers built per engine instance hierarchy, for the wireframe and damage-hide
// consumers.
//
// The only caller of Build is HUD_Target_Base (this+0x3a0), which draws the target's wireframe.
//
// Retail: freelancer.exe, Client\cmn\cached_wire.cpp (the part cache).

#pragma once

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "X86Math/X86Math.h"

#include <cstddef>
#include <map>

struct IVMeshWire;
struct IMesh;
struct ICamera;

// One part record — retail size 0x1c (LAB_00405f80 ctor).
#pragma pack(push, 1)
struct PartCacheVertex
{
    float x;
    float y;
    float z;
    unsigned tag;
};

struct PartCacheEntry
{
private:
    // The cache builds, searches, hides and draws its entries.
    friend struct PartCache;

    unsigned m_VertexCount;           // +0x00
    PartCacheVertex* m_Vertices;     // +0x04
    unsigned m_IndexCount;            // +0x08
    unsigned short* m_Indices;        // +0x0C
    InstanceIndex m_InstanceID;       // +0x10  (-1 = unset)
    unsigned m_Tag;                   // +0x14  packed color written into vertex.Tag
    unsigned char m_Hidden;          // +0x18  set by MarkHidden
    unsigned char m_Active;          // +0x19  ctor=1; ActivatePart sets 1
    unsigned char m_Field1A;          // +0x1A  ctor (LAB_00405f80) 0; never read
    unsigned char m_SkipWeightTest;  // +0x1B  IMesh path weight cull gate

public:
    // LAB_00405f80 — zero-init one entry (the constructor FUN_00405b10's vector constructor
    // iterator runs on each element).
    void Construct();

    // FUN_004058b0 — free one entry's vertex/index buffers.
    void Destroy();

    // FUN_00405fb0 — g_VMeshWire path: weld part verts through TransformXform.
    void BuildFromWire(IVMeshWire* wire, Transform const* xform);

    // FUN_00406230 — IMesh path: walk groups, weld positions (channel 0x100).
    unsigned BuildFromMesh(IMesh* mesh, Transform const* xform);

    // FUN_00406200 — call BuildFromMesh twice; store first return in Entry->IndexCount.
    void BuildFromMeshTwice(IMesh* mesh, Transform const* xform);

    // FUN_00405a00's per-record body (inlined twice): m_Active set; for a new tag, the tag
    // stored and written into every vertex (VertexCount compared signed and re-read per pass).
    void Activate(unsigned tag);
};
#pragma pack(pop)

static_assert(sizeof(PartCacheEntry) == 0x1C, "FPartCacheEntry 0x1C");
static_assert(sizeof(PartCacheVertex) == 0x10, "FPartCacheVertex 0x10");

// Root cache object — retail layout at consumer+0x3a0.
struct PartCache
{
private:
    PartCacheEntry* m_Entries;       // +0x00  points past VC6 array count prefix
    unsigned m_PartCount;             // +0x04
    unsigned m_TotalIndices;          // +0x08
    unsigned m_TotalVertices;         // +0x0C
    unsigned short* m_MergedIndices;  // +0x10

public:
    // FUN_004058e0 — destroy all entries + merged IB.
    void Clear();

    // FUN_00405b10 — rebuild whole hierarchy cache for Instance with Tag color.
    // Returns true on success (m_TotalIndices <= 16000); false on invalid instance or overflow.
    bool Build(InstanceIndex instance, unsigned tag);

    // FUN_00405930 — mark part (and optional children) hidden.
    void MarkHidden(InstanceIndex instance, bool recurseChildren);

    // FUN_004059d0 — clear bActive on non-root parts that are hidden.
    void ClearHiddenActive();

    // FUN_00405a00 — activate part, optionally retag vertices; recurse children if asked.
    // Returns true if the instance was found in the cache.
    bool ActivatePart(InstanceIndex instance, bool recurseChildren, unsigned tag);
    void Draw(ICamera* camera, Transform const* xform);

private:
    // The record search FUN_00405930 / FUN_00405a00 inline for the instance and for every
    // child: m_PartCount compared signed and re-read per pass.
    PartCacheEntry* FindRecord(InstanceIndex instance);
};

// FUN_004061a0 — byte size of packed FVF texcoord block.
int FvfTexcoordBlockBytes(unsigned fvf);

// FUN_00406880 — copy 12 dwords (Transform / instance matrix).
void CopyTransform12(Transform* dest, Transform const* source);

// FUN_00406510 (thiscall on the cache, RET 8) — draw the active parts as one line list (FVF
// 0x42, XYZ + diffuse tag), untextured and unlit. Caller: HUD_Target's target view (the view
// camera +0x3b8, the object's transform).
// The instance -> saved LOD map FUN_00402580 fills and FUN_00402720 replays (retail VC6
// std::map<long,int>, 0x18-byte nodes: key +0xc, value +0x10; ctor FUN_004e7f60, destroy
// FUN_004e7e70 / FUN_004e7f20, insert FUN_00402790, iterator ++ FUN_0052afa0).
typedef std::map<long, int> RendererLODMap;

// FUN_00402580 (cdecl Instance, PreferredLod, Saved). Instance -1 returns 0. Otherwise: when
// Saved is given, record the current LOD of Instance, clamp PreferredLod to [.., LodCount-1]
// and set it; then every child the same, except the child's clamp is LodCount (max index + 1).
// Returns the largest max LOD index seen (0 when none is positive). Callers: HUD_Target_Base
// (with a map) and one site at 0x00539a1e.
int BindRendererLods(InstanceIndex instance, int preferredLOD, RendererLODMap* saved);

// FUN_00402720 (cdecl UnusedInstance, Saved) -- replay every saved (instance, LOD) pair through
// IRenderer2, the LOD clamped to LodCount - 1. The first argument is pushed by the caller but
// never read.
void ApplyRendererDetailQueue(InstanceIndex unusedInstance, RendererLODMap const* saved);
