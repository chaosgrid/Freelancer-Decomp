// DeformPart, one drawable part of a character (LOD selection, bounding sphere, live drawing),
// and the drawing half of CMeshArchetype: skinning, index buffer fill and FaceGroup::Draw,
// which submits a face group to its material.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformablePart.cpp.

#include "Deformable2Internal.h"
#include "Port/BitCast.h"
#include "Render/Slots.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h"

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

static void NegateVec3(const Vector* source, Vector* dest);
static void Transpose3X3(const Matrix* source, Matrix* dest);
static int FvfTexcoordBytes(unsigned long fvf);
static int FvfColorBytes(unsigned long fvf);

// FUN_065f6720. No test.
void DeformPart::Construct()
{
    std::memset(this, 0, sizeof(DeformPart));
    m_Flags = 1;
}

// FUN_065f6760, the part dtor.
void DeformPart::Reset()
{
    g_VertexBuffer->DestroyVB(&m_VB.listing.vertexBuffer);
    m_VB.capacity = 0;
    g_IndexBuffer->DestroyIB(&m_IB.scratch.indexBuffer);
    m_IB.capacity = 0;

    // FUN_065f17e0 on +0 with no null test.
    if (m_LOD != nullptr)
        m_LOD->Release();
    // The counted mesh array (header at -4), last to first.
    if (m_Meshes != nullptr)
    {
        int* header = (int*)m_Meshes - 1;
        int index = *header - 1;
        while (index >= 0)
        {
            if (m_Meshes[index] != nullptr)
            {
                m_Meshes[index]->Release();
                m_Meshes[index] = nullptr;
            }
            index -= 1;
        }
        delete[] (unsigned char*)header;
    }
    // +0 is released a second time when still set. The holder carries two references for the
    // part -- FUN_065f36c0 creates it at 1 and FUN_065f67f0 AddRefs it -- so this is not a
    // double free.
    if (m_LOD != nullptr)
    {
        m_LOD->Release();
        m_LOD = nullptr;
    }
}

// FUN_065f67f0 (thiscall on the part: Holder, Meshes, Count). Returns 1.
unsigned char DeformPart::BindMeshes(FLODHolder* holder, CDeformMesh** inMeshes, int count)
{
    if (m_LOD != holder)
    {
        if (m_LOD != nullptr)
        {
            m_LOD->Release();
            m_LOD = nullptr;
        }
        m_LOD = holder;
        if (holder != nullptr)
            holder->AddRef();
    }

    m_MeshCount = count;
    int* block = (int*)new unsigned char[(size_t)count * 4 + 4];
    *block = count;
    CDeformMesh** array = reinterpret_cast<CDeformMesh**>((block + 1));
    int index = 0;
    while (index < count)
    {
        array[index] = nullptr;
        index += 1;
    }
    m_Meshes = array;

    int maxVertexCapacity = 0;
    int maxIndexCount = 0;
    index = 0;
    while (index < m_MeshCount)
    {
        m_Meshes[index] = inMeshes[index];
        const int vertexCapacity = m_Meshes[index]->GetVertexCapacity();
        if (vertexCapacity > maxVertexCapacity)
            maxVertexCapacity = vertexCapacity;
        const int indexCount = m_Meshes[index]->GetIndexCount();
        if (indexCount > maxIndexCount)
            maxIndexCount = indexCount;
        index += 1;
    }
    if (maxVertexCapacity > 0)
        m_VB.capacity = maxVertexCapacity;
    if (maxIndexCount > 0)
        m_IB.capacity = maxIndexCount;
    return 1;
}

// FUN_065f68c0 (thiscall on the part: OutRadius, OutCenter): the first mesh's slot 4.
unsigned char DeformPart::BoundSphere(float* outRadius, Vector* outCenter)
{
    const unsigned char ok = m_Meshes[0]->GetBoundSphere(outRadius, outCenter);
    if (ok == 0)
        return ok;

    CI3DMathEngine* math = AcquireMathEngine();
    Transform* boneAtC = &m_LOD->m_BoneSlots[0].m_LocalTransform;
    Vector transformed;
    math->TransformXform(transformed,
                         *boneAtC,
                         *outCenter); // +0x28
    *outCenter = transformed;
    return ok;
}

// FUN_065f6930.
bool DeformPart::SelectLOD(int lodIndex)
{
    CDeformMesh* old = m_Current;
    if (lodIndex < 0 || m_MeshCount <= lodIndex)
    {
        m_Current = nullptr;
        this->m_LODIndex = lodIndex;
        return old != m_Current;
    }
    CDeformMesh* next = m_Meshes[lodIndex];
    m_Current = next;
    if ((m_Flags & DEFORM_PART_LOD_CHANGED) == 0 && old == next)
    {
        m_Flags = (unsigned char)(m_Flags & (unsigned char)(~DEFORM_PART_LOD_CHANGED));
        this->m_LODIndex = lodIndex;
        return old != m_Current;
    }
    // Retail's XOR/AND/XOR sets bit 0 whatever it was (it does not toggle).
    m_Flags = (unsigned char)(m_Flags | DEFORM_PART_LOD_CHANGED);
    this->m_LODIndex = lodIndex;
    return old != m_Current;
}

// FUN_065f69c0 (thiscall; its one argument is never read). Retail returns AL = 1.
void DeformPart::MarkSkinDirty()
{
    m_Flags = (unsigned char)(m_Flags | DEFORM_PART_SKIN_STALE);
}

// FUN_065f69d0 (thiscall on the part: Camera, Unused).
unsigned char DeformPart::DrawLive(ICamera* camera, void* /*Unused*/)
{
    if (m_Current == nullptr)
        return 1;
    const bool vbSelected = g_VertexBuffer->SelectVB(m_VB.listing.vertexBuffer) >= 0;
    const unsigned char flags = this->m_Flags;
    const unsigned char rebuild = ((flags & DEFORM_PART_LOD_CHANGED) != 0 || !vbSelected) ? 1 : 0;
    if ((flags & DEFORM_PART_SKIN_STALE) != 0 || rebuild != 0)
    {
        if (m_Current->Skin(m_LOD, &m_VB, rebuild) == 0)
            return 0;
        if (g_VertexBuffer->SelectVB(m_VB.listing.vertexBuffer) < 0)
            return 0;
    }
    const bool ibSelected =
        g_IndexBuffer->SelectIB(m_IB.scratch.indexBuffer,
                                (unsigned int)(m_VB.listing.baseVertex), 0, 0) >= 0;
    if ((this->m_Flags & DEFORM_PART_LOD_CHANGED) != 0 || !ibSelected)
    {
        if (m_Current->FillIndexBuffer(&m_IB) == 0)
            return 0;
        if (g_IndexBuffer->SelectIB(m_IB.scratch.indexBuffer,
                                    (unsigned int)(m_VB.listing.baseVertex), 0,
                                    0) < 0)
            return 0;
    }
    m_Current->Draw(camera, this);
    this->m_Flags = (unsigned char)(this->m_Flags & (unsigned char)~(DEFORM_PART_LOD_CHANGED | DEFORM_PART_SKIN_STALE));
    return 1;
}

// FUN_065f6ad0: out[i] = weight * matrix[i] (12 floats).
static void ScaleBoneMatrix(Transform* out, const Transform* bone, float weight)
{
    float* const outFloats = &out->rotation.e[0][0];
    const float* const boneFloats = &bone->rotation.e[0][0];
    int index = 0;
    while (index < 12)
    {
        outFloats[index] = weight * boneFloats[index];
        index += 1;
    }
}

// FUN_065f6b00: out[i] += weight * matrix[i], one float rounding per element.
static void AccumulateBoneMatrix(Transform* out, const Transform* bone, float weight)
{
    float* const outFloats = &out->rotation.e[0][0];
    const float* const boneFloats = &bone->rotation.e[0][0];
    int index = 0;
    while (index < 12)
    {
        outFloats[index] = (float)((double)weight * boneFloats[index] +
                                        (double)outFloats[index]);
        index += 1;
    }
}

// FUN_065f6b30: out = M3x4 * point (translation m[9..11]).
static void TransformPoint(float* out, const Transform* xform, const float* point)
{
    // Point is re-read per row, as retail does (matters only if Out aliases it).
    out[0] = (float)((((double)xform->rotation.e[0][2] * point[2] +
                                  (double)xform->rotation.e[0][1] * point[1]) +
                                 (double)xform->rotation.e[0][0] * point[0]) +
                                xform->translation.x);
    out[1] = (float)((((double)xform->rotation.e[1][2] * point[2] +
                                  (double)xform->rotation.e[1][0] * point[0]) +
                                 (double)xform->rotation.e[1][1] * point[1]) +
                                xform->translation.y);
    out[2] = (float)((((double)xform->rotation.e[2][2] * point[2] +
                                  (double)xform->rotation.e[2][0] * point[0]) +
                                 (double)xform->rotation.e[2][1] * point[1]) +
                                xform->translation.z);
}

// FUN_065f6b90: out = M3x3 * direction; FUN_065f6b30 without the translation, same summation
// order.
static void TransformDirection(float* out, const Transform* xform, const float* direction)
{
    out[0] = (float)(((double)xform->rotation.e[0][2] * direction[2] +
                                 (double)xform->rotation.e[0][1] * direction[1]) +
                                (double)xform->rotation.e[0][0] * direction[0]);
    out[1] = (float)(((double)xform->rotation.e[1][2] * direction[2] +
                                 (double)xform->rotation.e[1][0] * direction[0]) +
                                (double)xform->rotation.e[1][1] * direction[1]);
    out[2] = (float)(((double)xform->rotation.e[2][2] * direction[2] +
                                 (double)xform->rotation.e[2][0] * direction[0]) +
                                (double)xform->rotation.e[2][1] * direction[1]);
}

// LAB_065f6bf0 FVF stride. m_ParseTag 0x112 → xyz 0xC + nrm 0xC + uv0 8 = 0x20.
static int ComputeFvfStride(unsigned long fvf)
{
    int position = 0;
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        position = 0x1C;
    else if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        position = 0x10;
    else if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
        position = 0xC;
    int normal = ((fvf & D3DFVF_NORMAL) != 0) ? 0xC : 0;
    return position + normal + FvfColorBytes(fvf) + FvfTexcoordBytes(fvf);
}

static const char* const g_FdumpFileDeformablePart =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Deformable2\\DeformablePart.cpp";

// Reuse a valid VB or recreate it at the descriptor capacity.
static unsigned char EnsurePartVertexBuffer(DeformVBDesc* vb, IRPVertexBuffer* vertexBuffer,
                                            unsigned long fvf, int /*Count*/)
{
    vb->listing.fvf = fvf;
    vb->listing.baseVertex = 0;
    if (vertexBuffer->IsVBValid(vb->listing.vertexBuffer) != 0)
        return 1;
    vertexBuffer->DestroyVB(&vb->listing.vertexBuffer);
    return vertexBuffer->CreateVB((unsigned int)(vb->listing.fvf),
                                  (unsigned int)vb->capacity,
                                  (unsigned int**)(&vb->listing.vertexBuffer),
                                  0) >= 0
               ? 1
               : 0;
}

// LAB_065f6bf0, the DFM mesh's slot 3 (Holder, &part+0x14, bForce).
unsigned char CMeshArchetype::Skin(FLODHolder* holder, DeformVBDesc* vb, unsigned char force)
{
    const Transform* const root =
        &holder->m_BoneSlots[0].m_LocalTransform;
    Vector rootPos;
    MathTransformVec3(&rootPos, &root->rotation, &root->translation);
    Transform inverseRoot;
    NegateVec3(&rootPos, &inverseRoot.translation);
    Transpose3X3(&root->rotation, &inverseRoot.rotation);

    m_SkinnedVertexCount = 0;
    m_SkinnedBoneCount = 0;
    int boneIndex = 0;
    while (boneIndex < holder->m_BindCursor)
    {
        CBoneRuntime* const bone = &holder->m_BoneSlots[boneIndex];
        const BoneVertexList* const list = &m_BoneVerts[boneIndex];
        const unsigned char boneFlags = bone->m_Flags;
        if ((boneFlags & BONE_FLAG_POSE_CHANGED) != 0 || force != 0)
        {
            bone->m_Flags = (unsigned char)(boneFlags & (unsigned char)~BONE_FLAG_POSE_CHANGED);
            if (list->m_Start != nullptr && (list->m_Finish - list->m_Start) != 0)
            {
                m_SkinnedBoneCount += 1;
                if (m_Skinned == 0)
                {
                    TransformSetIdentity(bone->m_WorldMatrix); // the rotation through FUN_065f1660
                }
                else
                {
                    bone->ComposeWorldMatrix(&inverseRoot);
                    unsigned char* const dirty = m_FaceFlags;
                    const unsigned short* cursor = list->m_Start;
                    while (list->m_Finish != cursor)
                    {
                        dirty[*cursor] = 1;
                        cursor += 1;
                    }
                }
            }
        }
        boneIndex += 1;
    }

    const int stride = ComputeFvfStride(m_ParseTag);
    const VertexRemapList* const remap = m_RemapStart;
    unsigned char* locked = nullptr;
    const int capacity = GetVertexCapacity();
    IRPVertexBuffer* const vertexBuffer = g_VertexBuffer;
    if (EnsurePartVertexBuffer(vb, vertexBuffer, m_ParseTag, capacity) == 0)
        return 0;
    vb->listing.baseVertex = 0;
    if (vertexBuffer->LockVB(vb->listing.vertexBuffer,
                             (unsigned int*)(&vb->listing.baseVertex),
                             (void**)(&locked),
                             (unsigned int)capacity) < 0)
        return 0;

    if (force != 0)
    {
        RpVertexSrcDesc streamDesc;
        FillStreamDesc(&streamDesc);
        if (g_VertexBuffer->CopyVertices(
                vb->listing.vertexBuffer, (unsigned int*)&vb->listing.baseVertex, &streamDesc, 0,
                (unsigned int)m_PointIndexCount) < 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformablePart, 0x134,
                  "failed to copy deformable verts during update_verts");
            g_VertexBuffer->UnlockVB(vb->listing.vertexBuffer);
            return 0;
        }
    }

    unsigned char* const dirty = m_FaceFlags;
    const unsigned char* const positions = (const unsigned char*)m_Vertices;
    unsigned int vertex = 0;
    while (vertex < (unsigned int)m_VertexCount)
    {
        if (dirty[vertex] != 0)
        {
            dirty[vertex] = 0;
            m_SkinnedVertexCount += 1;
            const SkinVertex* const skinVertex = &m_SkinTable[vertex];
            const SkinPair* const pairs = skinVertex->pairs;
            const float* const source =
                (const float*)(positions + (size_t)vertex * 0x18);
            const Transform* const first = &holder->m_BoneSlots[pairs[0].boneID].m_WorldMatrix;
            float out[6];
            const int count = skinVertex->boneCount;
            if (count == 1)
            {
                TransformPoint(out, first, source);
                TransformDirection(out + 3, first, source + 3);
            }
            else
            {
                Transform blend;
                ScaleBoneMatrix(&blend, first, pairs[0].weight);
                if (count == 4)
                    AccumulateBoneMatrix(&blend, &holder->m_BoneSlots[pairs[3].boneID].m_WorldMatrix,
                                         pairs[3].weight);
                if (count == 4 || count == 3)
                    AccumulateBoneMatrix(&blend, &holder->m_BoneSlots[pairs[2].boneID].m_WorldMatrix,
                                         pairs[2].weight);
                if (count == 4 || count == 3 || count == 2)
                    AccumulateBoneMatrix(&blend, &holder->m_BoneSlots[pairs[1].boneID].m_WorldMatrix,
                                         pairs[1].weight);
                TransformPoint(out, &blend, source);
                TransformDirection(out + 3, &blend, source + 3);
                const float lenSq = (float)(
                    ((double)out[4] * out[4] + (double)out[5] * out[5]) +
                    (double)out[3] * out[3]);
                const int bits = (int)(0x5F3759DF - (unsigned int)(BitCast<int>(lenSq) >> 1));
                const float estimate = BitCast<float>(bits);
                const double y0 = (double)estimate;
                const double invLen =
                    (1.5 - y0 * y0 * (double)lenSq * 0.5) * y0;
                out[3] = (float)((double)out[3] * invLen);
                out[4] = (float)((double)out[4] * invLen);
                out[5] = (float)((double)out[5] * invLen);
            }
            const unsigned int* cursor = remap[vertex].m_Start;
            const unsigned int* const end = remap[vertex].m_Finish;
            while (cursor != end)
            {
                std::memcpy(locked + (size_t)(*cursor) * (size_t)stride,
                            out, 6 * sizeof(float));
                cursor += 1;
            }
        }
        vertex += 1;
    }
    g_VertexBuffer->UnlockVB(vb->listing.vertexBuffer);
    return 1;
}

// FUN_065f70b0 (thiscall): dest = -this[0..2].
static void NegateVec3(const Vector* source, Vector* dest)
{
    dest->x = -source->x;
    dest->y = -source->y;
    dest->z = -source->z;
}

// FUN_065f70d0 (thiscall): 3x3 transpose. Retail loads every element before the first store,
// so an in-place transpose works; the copy keeps that.
static void Transpose3X3(const Matrix* source, Matrix* dest)
{
    Matrix copy = *source;
    dest->e[0][0] = copy.e[0][0];
    dest->e[0][1] = copy.e[1][0];
    dest->e[0][2] = copy.e[2][0];
    dest->e[1][0] = copy.e[0][1];
    dest->e[1][1] = copy.e[1][1];
    dest->e[1][2] = copy.e[2][1];
    dest->e[2][0] = copy.e[0][2];
    dest->e[2][1] = copy.e[1][2];
    dest->e[2][2] = copy.e[2][2];
}

// FUN_065f7120: math (DAT_066031a4) +0x38 into a temp, copied to Dest. No tests.
void MathTransformVec3(Vector* dest, const Matrix* rotation, const Vector* in)
{
    CI3DMathEngine* math = AcquireMathEngine();
    Vector tmp;
    math->TransposeTransform(tmp,
                                                          *rotation,
                                                          *in); // +0x38
    *dest = tmp;
}

// FUN_065f71c0: texcoord extra from FVF bits 8–11 count, sizes at bit 16+.
static int FvfTexcoordBytes(unsigned long fvf)
{
    int bytes = 0;
    unsigned int setCount = (fvf >> 8) & 0xF;
    unsigned int bit = 0x10;
    while (setCount != 0)
    {
        switch ((fvf >> (bit & 31)) & 3)
        {
        case D3DFVF_TEXTUREFORMAT2:
            bytes += 8;
            break;
        case D3DFVF_TEXTUREFORMAT3:
            bytes += 0xC;
            break;
        case D3DFVF_TEXTUREFORMAT4:
            bytes += 0x10;
            break;
        default:
            bytes += 4;
            break;
        }
        bit += 2;
        setCount -= 1;
    }
    return bytes;
}

// FUN_065f7220: D3DFVF_DIFFUSE / D3DFVF_SPECULAR byte count.
static int FvfColorBytes(unsigned long fvf)
{
    int bytes = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        bytes += 4;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        bytes += 4;
    return bytes;
}

// LAB_065f7240, the DFM mesh's slot 2 (&part+0x24).
unsigned char CMeshArchetype::FillIndexBuffer(DeformIBDesc* ib)
{
    const int indexCount = GetIndexCount();
    IRPIndexBuffer* const indexBuffer = g_IndexBuffer;
    unsigned short* locked = nullptr;
    if (indexBuffer->IsIBValid(ib->scratch.indexBuffer) == 0)
    {
        indexBuffer->DestroyIB(&ib->scratch.indexBuffer);
        if (indexBuffer->CreateIB((unsigned int)ib->capacity,
                                  (unsigned int**)(&ib->scratch.indexBuffer),
                                  0) < 0)
            return 0;
    }
    ib->scratch.bias = 0;
    if (indexBuffer->LockIB(ib->scratch.indexBuffer,
                            (unsigned int*)(&ib->scratch.bias),
                            (void**)(&locked),
                            (unsigned int)indexCount) < 0)
        return 0;
    int groupIndex = 0;
    while (groupIndex < m_FaceGroupCount)
    {
        const FaceGroup* const group = &m_FaceGroups[groupIndex];
        unsigned long index = 0;
        while (index < group->m_IndexCount)
        {
            *locked = (unsigned short)(group->m_Indices[index] +
                                                  (unsigned short)group->m_IndexMin);
            locked += 1;
            index += 1;
        }
        groupIndex += 1;
    }
    g_IndexBuffer->UnlockIB(ib->scratch.indexBuffer);
    return 1;
}

// FUN_065f7340 (thiscall on the face group: context, accumulated IB start). No tests of the
// context or the material.
int FaceGroup::Draw(MaterialSubmitContext* context, int startIndex)
{
    if (m_IndexCount == 0)
        return 0;
    const int numVerts =
        (int)m_IndexMax - (int)m_IndexMin + 1;
    context->materialContext = m_UVBinding;
    IMaterial* material = this->m_Material;
    material->Bind(context);
    material->Submit(context, m_Kind, m_IndexMin, (unsigned long)numVerts,
                     (unsigned long)startIndex, m_IndexCount, 0x100);
    material->Teardown(context);
    return numVerts;
}

// LAB_065f73a0, the DFM mesh's slot 5 (Camera, Part).
unsigned char CMeshArchetype::Draw(ICamera* camera, DeformPart* part)
{
    CBoneRuntime* const boneSlots = part->m_LOD->m_BoneSlots;
    const Transform* const root =
        &boneSlots[0].m_LocalTransform;
    const Transform* const view = camera->GetViewTransform();
    int haveView = 1;
    g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &haveView);
    if (haveView != 0)
    {
        Transform composed;
        AcquireMathEngine()->MulTransform(composed,
                                          *view,
                                          *root); // +0x1C
        Transform modelview = composed;
        g_Pipeline->SetModelview(&modelview);
    }
    else
    {
        Transform identity;
        TransformSetIdentity(identity);
        g_Pipeline->SetWorld(&identity);
    }

    MaterialSubmitContext context;
    context.inst = boneSlots[0].m_Instance;
    context.world = root;
    context.view = view;
    context.sourceVertices = nullptr;
    context.indices = nullptr;
    context.vbListing = &part->m_VB.listing;
    context.ibScratch = &part->m_IB.scratch;
    // Retail leaves +0x1C as stack garbage; the port cannot reproduce that and stores 0.
    context.replacedMaterial = nullptr;
    context.materialContext = nullptr;

    UVDeformBinding binding;
    binding.record = nullptr;
    binding.bone = nullptr;
    binding.eyeUVTransformCount = 0;
    unsigned long start = 0;
    int groupIndex = 0;
    while (groupIndex < m_FaceGroupCount)
    {
        FaceGroup* const group = &m_FaceGroups[groupIndex];
        if (m_UVDeformCount != 0 && (long)group->m_UVBoneIndex >= 0)
        {
            UVDeformRecord* const record = &m_UVDeform[group->m_UVBoneIndex];
            binding.record = record;
            binding.bone = &part->m_LOD->m_BoneSlots[record->boneID];
            group->m_UVBinding = &binding;
        }
        group->Draw(&context, (int)start);
        start += group->m_IndexCount;
        groupIndex += 1;
    }
    m_EyeUVTransformCount = binding.eyeUVTransformCount;
    return 1;
}

// FUN_065f7590: a face group whose material's ClassName (slot 20) is "EyeMaterial"
// (.data:06602790) gets m_UVBoneIndex (+0x20) = 0. Retail returns AL = 1.
void BindUVBoneIDsToFaceGroups(CMeshArchetype* arch)
{
    for (int index = 0; index < arch->m_FaceGroupCount; ++index)
    {
        FaceGroup* group = &arch->m_FaceGroups[index];
        if (group->m_Material == nullptr)
            continue;
        const char* name = group->m_Material->ClassName();
        // strncmp over 12 == REPE CMPSB over 12 here: the 12th byte of "EyeMaterial" is its
        // NUL, so both stop at the same first difference.
        if (std::strncmp(name, g_EyeMaterialName, 12) == 0)
            group->m_UVBoneIndex = 0;
    }
}

static void RemapListPush(VertexRemapList* list, unsigned int pointIndex)
{
    if (list == nullptr)
        return;
    int used = 0;
    int cap = 0;
    if (list->m_Start != nullptr && list->m_Finish != nullptr)
        used = (int)(list->m_Finish - list->m_Start);
    if (list->m_Start != nullptr && list->m_CapacityEnd != nullptr)
        cap = (int)(list->m_CapacityEnd - list->m_Start);
    if (used >= cap)
    {
        int newCap = (cap <= 0) ? 4 : cap * 2;
        unsigned int* newBuf = (unsigned int*)new (std::nothrow) unsigned char[(size_t)newCap * sizeof(unsigned int)];
        if (newBuf == nullptr)
            return;
        if (list->m_Start != nullptr && used > 0)
            std::memcpy(newBuf, list->m_Start, (size_t)used * sizeof(unsigned int));
        if (list->m_Start != nullptr)
            delete[] (unsigned char*)list->m_Start;
        list->m_Start = newBuf;
        list->m_Finish = newBuf + used;
        list->m_CapacityEnd = newBuf + newCap;
    }
    if (list->m_Finish == nullptr)
        return;
    *list->m_Finish = pointIndex;
    list->m_Finish += 1;
}

// FUN_065f75f0: remap[PointIndices[i]].push(i). vector<uint> @ mesh+0x64.
void BuildVertexRemap(CMeshArchetype* arch)
{
    if (arch->m_VertexCount == 0)
        return;

    const size_t vertexCount = (size_t)((unsigned int)arch->m_VertexCount);
    VertexRemapList* lists =
        reinterpret_cast<VertexRemapList*>(new unsigned char[vertexCount * sizeof(VertexRemapList)]);
    std::memset(lists, 0, vertexCount * sizeof(VertexRemapList));
    arch->m_RemapStart = lists;
    arch->m_RemapFinish = lists + vertexCount;
    arch->m_RemapCapacity = arch->m_RemapFinish;

    const unsigned long* indices = arch->m_PointIndices;
    const unsigned int count = (unsigned int)arch->m_PointIndexCount;
    for (unsigned int index = 0; index < count; ++index)
    {
        const unsigned int vertex = indices[index];
        if (vertex < (unsigned int)arch->m_VertexCount)
            RemapListPush(&lists[vertex], index);
    }
}
