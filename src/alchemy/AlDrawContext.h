// The draw side of the effects: the batch lists, AlDrawContext and the particle vertex
// AlchemyVertex.
//
// Not standalone: included from alchemy_types.h, whose includes and earlier declarations it
// relies on.
//
// Retail: alchemy.dll.

#pragma once

namespace AlchemyImpl
{
    // DAT_062578b4: four {head, tail, count} records, stride 0xc. The list is intrusive:
    // FUN_06201c70 / LAB_06202480 link the appearance itself through its outer +4 (prev)
    // and +8 (next) -- CGenericFXObjectBase::m_BatchPrev / m_BatchNext here -- with no
    // AddRef. The records are zeroed at load (LAB_06201030) and by BeginDraw when the
    // batcher is on, never by the flush.
    struct BatchList
    {
        IGenericFx* head;
        IGenericFx* tail;
        unsigned long count;
    };

    // The draw context FUN_06240f50 (begin) / FUN_06241070 (end) / FUN_06241180 (draw) take in
    // ECX. Retail has six of them, one per billboard class, in .data (see g_BeamDrawContext and
    // siblings in alchemy_common.h); fields in retail order:
    //   +0x00 primitive type, +0x04 / +0x06 vertex / index counters (u16), +0x08 in-begin
    //   flag (byte), +0x0a / +0x0c u16 counters (+0x0c = primitives written: quad stores add 2,
    //   triangle stores 1; both are zeroed by each class's per-frame update and by the
    //   __xc initializer FUN_06240f40 -- neither has a reader in alchemy.dll), +0x10 / +0x14
    //   locked vertex / index write pointers, +0x18 / +0x1c requested vertex / index counts,
    //   +0x20 / +0x24 the offsets the VB and IB Lock calls return (Draw hands the VB offset to
    //   SelectIB as the base vertex and the IB offset to DrawIndexedPrimitive as the start
    //   index). The VB handle Begin fetches is NOT per context: it is the module global
    //   DAT_06257bd4 (g_DrawVBHandle), shared by all six.
    struct AlchemyVertex;

    struct AlDrawContext
    {
        unsigned long m_Prim;          // +0x00
        unsigned short m_VertCount;    // +0x04
        unsigned short m_IndexCount;   // +0x06
        unsigned char m_InBegin;      // +0x08
        unsigned short Field_0xA;    // +0x0a zeroed with m_PrimCount by each per-frame update and the __xc init
                                     // FUN_06240f40; never read
        unsigned short m_PrimCount;    // +0x0c
        AlchemyVertex* m_LockedVerts;    // +0x10
        unsigned short* m_LockedIndices;  // +0x14
        unsigned long m_RequestedVerts;   // +0x18
        unsigned long m_RequestedIndices; // +0x1c
        unsigned int m_VBOffset;       // +0x20
        unsigned int m_IBOffset;       // +0x24

        // FUN_06240f50 (thiscall, RET 0xc).
        bool Begin(unsigned long primitive, unsigned long verts, unsigned long indices);
        // FUN_06241070 (thiscall).
        unsigned long End();
        // FUN_06241180 (thiscall).
        Genresult Draw();
        // FUN_06208aa0 (thiscall, RET 0x18).
        unsigned short SubmitVertex(float x, float y, float z, unsigned long diffuse, float u, float v);
        // FUN_06208b50 (thiscall, RET 0x10).
        void SubmitQuadIndices(unsigned short i0, unsigned short i1, unsigned short i2, unsigned short i3);
        // FUN_06208b00 (thiscall, RET 0xc).
        void SubmitTriangleIndices(unsigned short i0, unsigned short i1, unsigned short i2);
    };

    struct AlchemyVertex
    {
        float x;
        float y;
        float z;
        unsigned long diffuse;
        float u;
        float v;
    };
}
