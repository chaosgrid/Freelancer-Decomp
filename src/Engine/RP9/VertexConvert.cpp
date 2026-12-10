// The vertex converters of CDirectX9::CopyVertexData: the FVF jump tables, the generic
// sequential and indexed converters and the hard-coded paths, and CopyVertexData itself.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\dx8_vertex_buffer.h.

#include "RP9Internal.h"

#include <cstdio>
#include <cstring>

// Types and helpers local to this file.
namespace
{
    // Conversion callbacks read the canonical source-stream descriptor.

    typedef void (*RpVertexConvFn)(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                   unsigned int startVertex, unsigned int count);

    unsigned int Rp9TexelByteSize(unsigned int code)
    {
        switch (code & 3)
        {
        case D3DFVF_TEXTUREFORMAT2: return 8;
        case D3DFVF_TEXTUREFORMAT3: return 0xC;
        case D3DFVF_TEXTUREFORMAT4: return 0x10;
        default: return 4;
        }
    }

    // The empty no-op jump-table target.
    // Retail: 0x06d1f5fd
    void ConvNoOp(unsigned char*, unsigned int, const RpVertexSrcDesc*, unsigned int, unsigned int)
    {
    }

    // Copy sequential position/normal/UV channels using their fixed source strides.
    void ConvSeqPosNormTex1_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        const unsigned char* posPtr = src->Position.Base + startVertex * 0xC;
        const unsigned char* normPtr = src->Normal.Base + startVertex * 0xC;
        const unsigned char* texPtr = src->Tex[0].Base + startVertex * 8;
        unsigned char* out = dst + startVertex * 0x20;
        for (unsigned int index = 0; index < count; ++index)
        {
            std::memcpy(out, posPtr, 0xC);
            std::memcpy(out + 0xC, normPtr, 0xC);
            std::memcpy(out + 0x18, texPtr, 8);
            out += 0x20;
            posPtr += 0xC;
            normPtr += 0xC;
            texPtr += 8;
        }
    }

    // Indexed converters retain fixed per-channel source strides.

    // Retail: 0x06d1f602
    void ConvIndexedPosNorm_S18(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x18 (pos+normal, exact fit, no gap).
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x18;
        for (unsigned int i = 0; i < count; ++i, out += 0x18, ++posIdx, ++normIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
        }
    }

    // Retail: 0x06d1f818
    void ConvIndexedPosNorm_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x28; only pos+normal (0x18 bytes) populated, bytes
        // [0x18,0x28) of every record are left untouched.
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x28;
        for (unsigned int i = 0; i < count; ++i, out += 0x28, ++posIdx, ++normIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
        }
    }

    // Retail: 0x06d1fa33
    void ConvIndexedPosNorm_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x2C; pos+normal populated, rest left untouched.
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, ++posIdx, ++normIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
        }
    }

    // Retail: 0x06d1fc57
    void ConvIndexedPosNorm_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x20; pos+normal populated, rest left untouched.
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x20;
        for (unsigned int i = 0; i < count; ++i, out += 0x20, ++posIdx, ++normIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
        }
    }

    // Retail: 0x06d1fe6f
    void ConvIndexedPosNormTex1_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x28: pos[0x0], normal[0xC], tex0[0x18] (no gap).
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x28;
        for (unsigned int i = 0; i < count; ++i, out += 0x28, ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->Tex[0].Base + (*texIdx) * 8, 8);
        }
    }

    // Retail: 0x06d20138
    void ConvIndexedPosNormTex1_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x2C: pos[0x0], normal[0xC], 4-byte gap at [0x18,0x1C),
        // tex0[0x1C]. Bytes [0x24,0x2C) left untouched.
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x1C, src->Tex[0].Base + (*texIdx) * 8, 8);
        }
    }

    // Retail: 0x06d20409
    void ConvIndexedPosNormDiffTex1S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                        unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x2C: pos[0x0], normal[0xC], diffuse[0x18] (1 dword),
        // tex0[0x1C]. Bytes [0x24,0x2C) left untouched.
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* diffIdx = src->Diffuse.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, ++posIdx, ++normIdx, ++diffIdx, ++texIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->Diffuse.Base + (*diffIdx) * 4, 4);
            std::memcpy(out + 0x1C, src->Tex[0].Base + (*texIdx) * 8, 8);
        }
    }

    // Retail: 0x06d20754
    void ConvIndexedPosNormTex2S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x2C: pos[0x0], normal[0xC], 4-byte gap at [0x18,0x1C),
        // tex0[0x1C], tex1[0x24].
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* tex0Idx = src->Tex[0].IndexArray + startVertex;
        const unsigned long* tex1Idx = src->Tex[1].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, ++posIdx, ++normIdx, ++tex0Idx, ++tex1Idx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x1C, src->Tex[0].Base + (*tex0Idx) * 8, 8);
            std::memcpy(out + 0x24, src->Tex[1].Base + (*tex1Idx) * 8, 8);
        }
    }

    // Retail: 0x06d20ad2
    void ConvIndexedPosNormTex1_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x20: pos[0x0], normal[0xC], tex0[0x18] (exact fit).
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x20;
        for (unsigned int i = 0; i < count; ++i, out += 0x20, ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->Tex[0].Base + (*texIdx) * 8, 8);
        }
    }

    // Retail: 0x06d20d92
    void ConvIndexedPosNormDiffTex1S24(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                        unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x24: pos[0x0], normal[0xC], diffuse[0x18], tex0[0x1C]
        // (exact fit, no gap).
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* diffIdx = src->Diffuse.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x24;
        for (unsigned int i = 0; i < count; ++i, out += 0x24, ++posIdx, ++normIdx, ++diffIdx, ++texIdx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->Diffuse.Base + (*diffIdx) * 4, 4);
            std::memcpy(out + 0x1C, src->Tex[0].Base + (*texIdx) * 8, 8);
        }
    }

    // Retail: 0x06d210dd
    void ConvIndexedPosNormTex2S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x28: pos[0x0], normal[0xC], tex0[0x18], tex1[0x20]
        // (exact fit, no gap).
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* tex0Idx = src->Tex[0].IndexArray + startVertex;
        const unsigned long* tex1Idx = src->Tex[1].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x28;
        for (unsigned int i = 0; i < count; ++i, out += 0x28, ++posIdx, ++normIdx, ++tex0Idx, ++tex1Idx)
        {
            std::memcpy(out, src->Position.Base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->Normal.Base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->Tex[0].Base + (*tex0Idx) * 8, 8);
            std::memcpy(out + 0x20, src->Tex[1].Base + (*tex1Idx) * 8, 8);
        }
    }

    // ---- Fixed-shape sequential (family-A) converters: source streams are already in
    // vertex order (no per-channel index arrays); source strides are again the original's
    // literal constants (0xC pos/normal, 8 per texcoord), advanced directly by startVertex /
    // vertex.

    // Retail: 0x06d21be9
    void ConvSeqPosNormTex2S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x2C: pos[0x0], normal[0xC], 4-byte gap at [0x18,0x1C),
        // tex0[0x1C], tex1[0x24].
        const unsigned char* posPtr = src->Position.Base + startVertex * 0xC;
        const unsigned char* normPtr = src->Normal.Base + startVertex * 0xC;
        const unsigned char* tex0Ptr = src->Tex[0].Base + startVertex * 8;
        const unsigned char* tex1Ptr = src->Tex[1].Base + startVertex * 8;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, posPtr += 0xC, normPtr += 0xC,
                                 tex0Ptr += 8, tex1Ptr += 8)
        {
            std::memcpy(out, posPtr, 0xC);
            std::memcpy(out + 0xC, normPtr, 0xC);
            std::memcpy(out + 0x1C, tex0Ptr, 8);
            std::memcpy(out + 0x24, tex1Ptr, 8);
        }
    }

    // Retail: 0x06d21ea6
    void ConvSeqPosNormTex1_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x2C: pos[0x0], normal[0xC], 4-byte gap at [0x18,0x1C),
        // tex0[0x1C]. Bytes [0x24,0x2C) left untouched (only 1 of 2 possible texcoord slots
        // populated here).
        const unsigned char* posPtr = src->Position.Base + startVertex * 0xC;
        const unsigned char* normPtr = src->Normal.Base + startVertex * 0xC;
        const unsigned char* texPtr = src->Tex[0].Base + startVertex * 8;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, posPtr += 0xC, normPtr += 0xC, texPtr += 8)
        {
            std::memcpy(out, posPtr, 0xC);
            std::memcpy(out + 0xC, normPtr, 0xC);
            std::memcpy(out + 0x1C, texPtr, 8);
        }
    }

    // Retail: 0x06d220df
    void ConvSeqPosNormTex1_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        // Dest stride 0x28: pos[0x0], normal[0xC], tex0[0x18] (no gap). Bytes
        // [0x20,0x28) left untouched.
        const unsigned char* posPtr = src->Position.Base + startVertex * 0xC;
        const unsigned char* normPtr = src->Normal.Base + startVertex * 0xC;
        const unsigned char* texPtr = src->Tex[0].Base + startVertex * 8;
        unsigned char* out = dst + startVertex * 0x28;
        for (unsigned int i = 0; i < count; ++i, out += 0x28, posPtr += 0xC, normPtr += 0xC, texPtr += 8)
        {
            std::memcpy(out, posPtr, 0xC);
            std::memcpy(out + 0xC, normPtr, 0xC);
            std::memcpy(out + 0x18, texPtr, 8);
        }
    }

    // The static buffers the generic converters sprintf their "SLOOOW" message into; nothing
    // reads them back.
    char g_ConvSeqMessage[0x100];
    char g_ConvIndexedMessage[0x100];

    // Generic conversions retain the unchecked byte walk for texture channels.

    // Retail: 0x06d21450
    void ConvIndexedGeneric(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                            unsigned int startVertex, unsigned int count)
    {
        // Family-B (indexed) generic FVF conversion fallback. The message only goes into the
        // static buffer g_ConvIndexedMessage; nothing prints it.
        sprintf(g_ConvIndexedMessage,
                "VertexBufferManager: Using SLOOOW indexed copy. src_fmt=0x%x dst_fmt=0x%x\n",
                src->SrcFvf, dstFvf);

        const unsigned char* base = (const unsigned char*)(src);
        const unsigned int srcFvf = src->SrcFvf;

        const unsigned int posStride = src->Position.Stride;
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;

        const bool srcHasNormal = (srcFvf & D3DFVF_NORMAL) != 0;
        const unsigned int normStride = src->Normal.Stride;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;

        const bool srcHasDiffuse = (srcFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int diffStride = src->Diffuse.Stride;
        const unsigned long* diffIdx = src->Diffuse.IndexArray + startVertex;

        const unsigned int srcTexCount = (srcFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        const unsigned char* texBase[8] = {};
        unsigned int texStride[8] = {};
        unsigned int texByteSize[8] = {};
        const unsigned long* texIdx[8] = {};
        for (unsigned int index = 0; index < srcTexCount && index < 8; ++index)
        {
            const RpVertexStream* set = reinterpret_cast<const RpVertexStream*>(base + 0x40 + index * 0x14);
            texBase[index] = set->Base;
            texByteSize[index] = set->ByteSize;
            texStride[index] = set->Stride;
            texIdx[index] = set->IndexArray + startVertex;
        }

        const bool dstHasNormal = (dstFvf & D3DFVF_NORMAL) != 0;
        const bool dstHasDiffuse = (dstFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int dstTexCount = (dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        unsigned int dstTexByteSize[8] = {};
        for (unsigned int index = 0; index < dstTexCount && index < 8; ++index)
            dstTexByteSize[index] = Rp9TexelByteSize(dstFvf >> (index * 2 + 0x10));

        const unsigned int dstStride = CDirectX9::FvfStride(dstFvf);

        for (unsigned int vertexIndex = 0; vertexIndex < count; ++vertexIndex)
        {
            unsigned char* out = dst + (startVertex + vertexIndex) * dstStride;

            std::memcpy(out, src->Position.Base + (*posIdx) * posStride, 0xC);
            ++posIdx;
            unsigned char* cursor = out + 0xC;

            if (dstHasNormal)
            {
                if (srcHasNormal)
                {
                    std::memcpy(cursor, src->Normal.Base + (*normIdx) * normStride, 0xC);
                    ++normIdx;
                }
                cursor += 0xC;
            }
            if (dstHasDiffuse)
            {
                if (srcHasDiffuse)
                {
                    std::memcpy(cursor, src->Diffuse.Base + (*diffIdx) * diffStride, 4);
                    ++diffIdx;
                }
                cursor += 4;
            }
            for (unsigned int index = 0; index < dstTexCount && index < 8; ++index)
            {
                if (index < srcTexCount)
                {
                    std::memcpy(cursor, texBase[index] + (*texIdx[index]) * texStride[index], texByteSize[index]);
                    ++texIdx[index];
                }
                cursor += dstTexByteSize[index];
            }
        }
    }

    // Retail: 0x06d2230f
    void ConvSeqGeneric(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                        unsigned int startVertex, unsigned int count)
    {
        // Family-A (sequential) generic FVF conversion fallback. The message only goes into the
        // static buffer g_ConvSeqMessage; nothing prints it.
        sprintf(g_ConvSeqMessage,
                "VertexBufferManager: Using SLOOOW unindexed copy. src_fmt=0x%x dst_fmt=0x%x\n",
                src->SrcFvf, dstFvf);

        const unsigned char* base = (const unsigned char*)(src);
        const unsigned int srcFvf = src->SrcFvf;

        const unsigned int posStride = src->Position.Stride;
        const unsigned char* posPtr = src->Position.Base + startVertex * posStride;

        const bool srcHasNormal = (srcFvf & D3DFVF_NORMAL) != 0;
        const unsigned int normStride = src->Normal.Stride;
        const unsigned char* normPtr = src->Normal.Base + startVertex * normStride;

        const bool srcHasDiffuse = (srcFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int diffStride = src->Diffuse.Stride;
        const unsigned char* diffPtr = src->Diffuse.Base + startVertex * diffStride;

        const unsigned int srcTexCount = (srcFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        const unsigned char* texPtr[8] = {};
        unsigned int texStride[8] = {};
        unsigned int texByteSize[8] = {};
        for (unsigned int index = 0; index < srcTexCount && index < 8; ++index)
        {
            const RpVertexStream* set = reinterpret_cast<const RpVertexStream*>(base + 0x40 + index * 0x14);
            texByteSize[index] = set->ByteSize;
            texStride[index] = set->Stride;
            const unsigned char* setBase = set->Base;
            texPtr[index] = setBase + startVertex * texStride[index];
        }

        const bool dstHasNormal = (dstFvf & D3DFVF_NORMAL) != 0;
        const bool dstHasDiffuse = (dstFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int dstTexCount = (dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        unsigned int dstTexByteSize[8] = {};
        for (unsigned int index = 0; index < dstTexCount && index < 8; ++index)
            dstTexByteSize[index] = Rp9TexelByteSize(dstFvf >> (index * 2 + 0x10));

        const unsigned int dstStride = CDirectX9::FvfStride(dstFvf);

        for (unsigned int vertexIndex = 0; vertexIndex < count; ++vertexIndex)
        {
            unsigned char* out = dst + (startVertex + vertexIndex) * dstStride;

            std::memcpy(out, posPtr, 0xC);
            posPtr += posStride;
            unsigned char* cursor = out + 0xC;

            if (dstHasNormal)
            {
                if (srcHasNormal)
                {
                    std::memcpy(cursor, normPtr, 0xC);
                    normPtr += normStride;
                }
                cursor += 0xC;
            }
            if (dstHasDiffuse)
            {
                if (srcHasDiffuse)
                {
                    std::memcpy(cursor, diffPtr, 4);
                    diffPtr += diffStride;
                }
                cursor += 4;
            }
            for (unsigned int index = 0; index < dstTexCount && index < 8; ++index)
            {
                if (index < srcTexCount)
                {
                    std::memcpy(cursor, texPtr[index], texByteSize[index]);
                    texPtr[index] += texStride[index];
                }
                cursor += dstTexByteSize[index];
            }
        }
    }

    // The two 0x41-entry jump tables. Index 0x40 in each is the "3+ texcoords, non-direct"
    // fallback slot.
    const RpVertexConvFn g_FamilyASeqJumpTable[0x41] = {
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqPosNormTex1_S20, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric,
    };

    const RpVertexConvFn g_FamilyBIndexedJumpTable[0x41] = {
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNorm_S18, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormTex1_S20, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormDiffTex1S24, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormTex2S28, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvIndexedGeneric,
    };

    unsigned int Rp9FvfJumpIndex(unsigned int fvf)
    {
        // The original's index formula (the same for both jump tables).
        unsigned int texBucket = (fvf >> 8) & 3;
        unsigned int high = texBucket << 4;
        if (texBucket == 2)
            high = 0x30;
        return high | (((fvf >> 6) & 3) << 2) | (((fvf >> 4) & 1) << 1) | ((fvf >> 2) & 1);
    }

    unsigned int Rp9JumpTableIndex(unsigned int dstFvf)
    {
        if (((dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) < 3 || (dstFvf & D3DFVF_XYZRHW) != 0)
            return Rp9FvfJumpIndex(dstFvf);
        return 0x40;
    }

    // The layouts the hard-coded converters below are specialised for (Pos = XYZ, Norm = NORMAL,
    // Diff = DIFFUSE; the TexN suffix is the texture-coordinate count).
    const unsigned int FVF_POS_NORM = D3DFVF_XYZ | D3DFVF_NORMAL;
    const unsigned int FVF_POS_NORM_TEX1 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
    const unsigned int FVF_POS_NORM_DIFF_TEX1 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    const unsigned int FVF_POS_NORM_TEX2 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX2;
    const unsigned int FVF_POS_NORM_DIFF_TEX2 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2;

    // The RP_VERTEX_SRC_INDEXED case of the dispatch, a nested if/goto chain in the original,
    // flattened into an equivalent truth table.
    void DispatchFamilyBHardcoded(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                  unsigned int startVertex, unsigned int count, unsigned int srcFvf)
    {
        if (srcFvf == FVF_POS_NORM)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNorm_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvIndexedPosNorm_S28(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX1) { ConvIndexedPosNorm_S20(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormTex1_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvIndexedPosNormTex1_S28(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_DIFF_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormDiffTex1S2C(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX2)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormTex2S2C(dst, dstFvf, src, startVertex, count); return; }
        }
        ConvIndexedGeneric(dst, dstFvf, src, startVertex, count);
    }

    // The case-0 chain of the dispatch, flattened the same way.
    void DispatchFamilyASeqHardcoded(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                     unsigned int startVertex, unsigned int count, unsigned int srcFvf)
    {
        if (srcFvf == FVF_POS_NORM_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvSeqPosNormTex1_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvSeqPosNormTex1_S28(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX2 && dstFvf == FVF_POS_NORM_DIFF_TEX2)
        {
            ConvSeqPosNormTex2S2C(dst, dstFvf, src, startVertex, count);
            return;
        }
        ConvSeqGeneric(dst, dstFvf, src, startVertex, count);
    }
} // namespace

// Retail: 0x06d114c5
Genresult DACOM_API CDirectX9::CopyVertexData(void* destination, unsigned int dstFvf,
                                           const RpVertexSrcDesc* src,
                                           unsigned int startVertex, unsigned int count)
{
    // The FVF conversion dispatch; always returns GR_OK.
    unsigned char* dst = (unsigned char*)destination;

    // No test of destination, src or count (a zero count reaches the converters, which copy
    // nothing).
    const unsigned int srcFvf = src->SrcFvf;
    // Bit 0 of the selector: the source has the destination's FVF.
    const unsigned int SELECT_SAME_FVF = 1;
    const unsigned int selector = (unsigned int)(srcFvf == dstFvf) | (src->Flags & (RP_VERTEX_SRC_INTERLEAVED | RP_VERTEX_SRC_INDEXED));

    switch (selector)
    {
    case 0:
        DispatchFamilyASeqHardcoded(dst, dstFvf, src, startVertex, count, srcFvf);
        break;
    case SELECT_SAME_FVF:
        g_FamilyASeqJumpTable[Rp9JumpTableIndex(dstFvf)](dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INTERLEAVED:
        ConvSeqGeneric(dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INTERLEAVED | SELECT_SAME_FVF:
    {
        // Direct/interleaved source, matching layout: byte-for-byte copy.
        const unsigned int stride = FvfStride(dstFvf);
        const unsigned char* srcBuf = src->Position.Base + startVertex * src->Position.Stride;
        std::memcpy(dst + startVertex * stride, srcBuf, (size_t)(stride) * count);
        break;
    }
    case RP_VERTEX_SRC_INDEXED:
        DispatchFamilyBHardcoded(dst, dstFvf, src, startVertex, count, srcFvf);
        break;
    case RP_VERTEX_SRC_INDEXED | SELECT_SAME_FVF:
        g_FamilyBIndexedJumpTable[Rp9JumpTableIndex(dstFvf)](dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INDEXED | RP_VERTEX_SRC_INTERLEAVED | SELECT_SAME_FVF:
        ConvIndexedGeneric(dst, dstFvf, src, startVertex, count);
        break;
    default:
        // Indexed and interleaved with another FVF: the original's switch has no case for this value,
        // so nothing is copied.
        break;
    }
    return GR_OK;
}
