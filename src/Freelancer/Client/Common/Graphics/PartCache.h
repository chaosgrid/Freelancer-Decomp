// The client's per-object part cache: merged CPU vertex (16 bytes, XYZ and a tag) and 16-bit
// index buffers built per engine instance hierarchy, for the wireframe and damage-hide
// consumers.
//
// The only caller of Build is the HUD's target view, which draws the target's wireframe.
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

// One part vertex (position and tag colour) and one part record, packed as in the original.
#pragma pack(push, 1)
struct PartCacheVertex
{
    float x;
    float y;
    float z;
    unsigned Tag;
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
    unsigned char m_Active;          // +0x19  Construct and ActivatePart set 1
    unsigned char m_Field1A;          // +0x1A  Construct sets 0; never read
    unsigned char m_SkipWeightTest;  // +0x1B  IMesh path weight cull gate

public:
    // Zero-init one entry (Build runs it on every element of a new array).
    void Construct();

    // Free one entry's vertex/index buffers.
    void Destroy();

    // g_VMeshWire path: weld part verts through TransformXform.
    void BuildFromWire(IVMeshWire* wire, Transform const* xform);

    // IMesh path: walk groups, weld positions (channel 0x100).
    unsigned BuildFromMesh(IMesh* mesh, Transform const* xform);

    // Call BuildFromMesh twice; store the first return in m_IndexCount.
    void BuildFromMeshTwice(IMesh* mesh, Transform const* xform);

    // ActivatePart's per-record body: m_Active set; for a new tag, the tag stored and written
    // into every vertex (m_VertexCount compared signed and re-read per pass).
    void Activate(unsigned tag);
};
#pragma pack(pop)

static_assert(sizeof(PartCacheEntry) == 0x1C, "FPartCacheEntry 0x1C");
static_assert(sizeof(PartCacheVertex) == 0x10, "FPartCacheVertex 0x10");

// The cache of one object's part hierarchy, held by the HUD's target view.
struct PartCache
{
private:
    PartCacheEntry* m_Entries;       // points past the array's count prefix
    unsigned m_PartCount;
    unsigned m_TotalIndices;
    unsigned m_TotalVertices;
    unsigned short* m_MergedIndices;

public:
    // Destroy all entries and the merged index buffer.
    void Clear();

    // Rebuild whole hierarchy cache for Instance with Tag color.
    // Returns true on success (m_TotalIndices <= 16000); false on invalid instance or overflow.
    bool Build(InstanceIndex instance, unsigned tag);

    // Mark part (and optional children) hidden.
    void MarkHidden(InstanceIndex instance, bool recurseChildren);

    // Clear m_Active on non-root parts that are hidden.
    void ClearHiddenActive();

    // Activate part, optionally retag vertices; recurse children if asked.
    // Returns true if the instance was found in the cache.
    bool ActivatePart(InstanceIndex instance, bool recurseChildren, unsigned tag);

    // Draw the active parts as one line list (XYZ + diffuse tag), untextured and unlit. Caller:
    // the HUD's target view (its view camera, the object's transform).
    void Draw(ICamera* camera, Transform const* xform);

private:
    // The record search MarkHidden and ActivatePart inline for the instance and for every
    // child: m_PartCount compared signed and re-read per pass.
    PartCacheEntry* FindRecord(InstanceIndex instance);
};

// Byte size of packed FVF texcoord block.
int FvfTexcoordBlockBytes(unsigned fvf);

// Copy 12 dwords (Transform / instance matrix).
void CopyTransform12(Transform* dest, Transform const* source);

// The instance -> saved LOD map BindRendererLods fills and ApplyRendererDetailQueue replays.
typedef std::map<long, int> RendererLODMap;

// An invalid instance returns 0. Otherwise: when saved is given, record the current LOD of
// instance, clamp preferredLOD to [.., lodCount-1] and set it; then every child the same,
// except the child's clamp is lodCount (max index + 1). Returns the largest max LOD index seen
// (0 when none is positive). Callers: the HUD's target view (with a map) and one other site.
int BindRendererLods(InstanceIndex instance, int preferredLOD, RendererLODMap* saved);

// Replay every saved (instance, LOD) pair through IRenderer2, the LOD clamped to
// lodCount - 1. The first argument is never read.
void ApplyRendererDetailQueue(InstanceIndex unusedInstance, RendererLODMap const* saved);
