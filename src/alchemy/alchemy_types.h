// Internal types of the effects module: particle pools and draw context, the particle vertex,
// node property sets and their interfaces, the ALE file chunk, IGenericFx (the node interface
// of emitters, fields and appearances), the keyed ramp interfaces, and effect node records.
//
// The cross-DLL contracts are in src/include/alchemy.h.
//
// Retail: alchemy.dll.

#pragma once

#include "dacom.h"
#include "alchemy.h"
#include "readfile.h"
#include "render/IRenderPipeline.h"
#include "render/shading.h"
#include "x86math.h"
#include "luaprofile.h"

#include <cstddef>
#include <cstdint>
#include <list>

namespace AlchemyImpl
{
    // Declared at global scope in src/include/alchemy.h so that DALib's exported
    // ::IAlchemy* / ::IFxRuntime* / ::IFxEffectLibrary* mean the same type as these.
    using ::ALERec16;
    using ::ALERec8;
    using ::IFxEffectArchetype;
    using ::IAlchemy;
    using ::IFxRuntime;
    using ::IFxEffectLibrary;
    using ::IFxEffect;

    struct AggDesc8
    {
        unsigned long size;
        const char* nameAt4;
    };

    struct AggDesc14
    {
        unsigned long size;
        const char* nameAt4;
        void* outerUnknown;
        void** innerUnknown;
    };

    // FxEffect initialization is not a DACOM aggregation descriptor.
    struct FXEffectCreateDesc
    {
        unsigned long size;
        const char* nameAt4;
        IFxEffectArchetype* archetype;
        IDAComponent* rootParent;
    };

    struct AlchemyDefaults
    {
        unsigned long basicPoolSize;
        unsigned long particlePoolSize;
        unsigned long rectPoolSize;
        unsigned long perpPoolSize;
        unsigned long meshPoolSize;
        unsigned long orientedPoolSize;
        unsigned long dustPoolSize;
        unsigned long beamPoolSize;
        unsigned char useMaterialBatcher;
    };

    // FUN_0623ebc0 pool: +0 Items, +4 FreeNodes (count*{Next,Prev}), +8 stride,
    // +0xC capacity, +0x10 free count, +0x14/+0x18 used head/tail,
    // +0x1C/+0x20 free head/tail. Alloc/free only — no particle update.
    struct PoolLink
    {
        PoolLink* next;
        PoolLink* prev;
    };

    struct AppearancePool
    {
        void* m_Items;
        PoolLink* m_FreeNodes;
        unsigned long m_Stride;
        unsigned long m_Capacity;
        unsigned long m_FreeCount;
        PoolLink* m_UsedHead;
        PoolLink* m_UsedTail;
        PoolLink* m_FreeHead;
        PoolLink* m_FreeTail;

        // FUN_0623ec90 (thiscall): takes a node off the free chain, returns its item or null.
        void* AllocItem();
        // FUN_0623ecf0 (thiscall, RET 4): gives the item's node back to the free chain.
        void FreeItem(void* item);
        // FUN_0623eb40 (thiscall): frees the item and node buffers and zeroes the pool (the
        // original also unlinks every node first; see the definition).
        void Free();
        // The counters and chain heads zeroed (inline in retail).
        void ResetLists();
    };

    struct IGenericFx;
    class CGenericFXObjectBase;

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

    // Pool item: FUN_0620be90 / FUN_06215f40. Stride Basic 0x30; Beam/Mesh 0x34
    // Extra2 +0x30 = COM (FUN_062257b0), not a 3x3.
    //
    // STRIDE_PARTICLE (0x74, g_PoolParticle / CFXParticleAppearance only): the tail
    // past these 0x30 bytes is ParticleAppRecord (alchemy_appearances.h) -- +0x30
    // and +0x4c float triples, +0x3c / +0x58 quaternions, +0x68 blend, and at
    // +0x6c / +0x70 the record's life and death child EFFECTS (IFxEffect from
    // IFxEffectLibrary::CreateEffect, keyed by ParticleApp_LifeName / m_DeathName). The
    // spawn FUN_0622f6a0 (CFXParticleAppearance::SpawnParticle) builds them; the record
    // teardown FUN_06230600 (ReleaseAppearancePoolItem's g_PoolParticle branch) calls IFxEffect
    // slot 13(7) on each and releases them.
    struct PooledParticle
    {
        PooledParticle* next;
        PooledParticle* prev;
        CGenericFXObjectBase* appearance;
        Vector pos;
        Vector vel;
        float age;
        float duration;
        float invDuration;
    };

    static_assert(sizeof(PooledParticle) == 0x30,
                  "FPooledParticle must match Basic/Rect stride 0x30");

    // A g_PoolPerp record (stride STRIDE_PERP 0x3C): the billboard axis CFXPerpAppearance
    // seeds at spawn (FUN_06235db0) and carries from frame to frame (FUN_06233330).
    struct PooledPerpParticle
    {
        PooledParticle base;
        Vector axis;            // +0x30
    };
    static_assert(offsetof(PooledPerpParticle, axis) == 0x30, "perp record Axis");
    static_assert(sizeof(PooledPerpParticle) == 0x3C, "perp record stride 0x3C");

    // A g_PoolDust record (stride STRIDE_DUST 0x3C): the camera-space position CFLDustAppearance
    // stores at spawn (FUN_06212700) and on every draw (FUN_0620fcb0), where a streak starts.
    struct PooledDustParticle
    {
        PooledParticle base;
        Vector lastViewPos;     // +0x30
    };
    static_assert(offsetof(PooledDustParticle, lastViewPos) == 0x30, "dust record LastViewPos");
    static_assert(sizeof(PooledDustParticle) == 0x3C, "dust record stride 0x3C");

    // A g_PoolMesh record (stride STRIDE_MESH 0x34): the particle's own mesh, a counted copy
    // FUN_06224c20 stores through FUN_062257b0; updated, drawn and destroyed with the record.
    struct PooledMeshParticle
    {
        PooledParticle base;
        IFxMesh* mesh;          // +0x30
    };
    static_assert(offsetof(PooledMeshParticle, mesh) == 0x30, "mesh record Mesh");
    static_assert(sizeof(PooledMeshParticle) == 0x34, "mesh record stride 0x34");

    // A g_PoolBeam record (stride STRIDE_BEAM 0x34): the spawn FUN_0620e430 copies node+0xdc
    // (zero from the node ctors) into +0x30; the shared emit and release treat the word as a
    // COM slot (FUN_062257b0 / Release).
    struct PooledBeamParticle
    {
        PooledParticle base;
        IDAComponent* Field_0x30;   // +0x30 always null for beams: spawn FUN_0620e430 stores 0, the shared emit/release
                                    // only reset or Release it
    };
    static_assert(offsetof(PooledBeamParticle, Field_0x30) == 0x30, "beam record +0x30");
    static_assert(sizeof(PooledBeamParticle) == 0x34, "beam record stride 0x34");

    struct IAnimatedTransform;
    struct INestedSingleRamp;
    struct IRampColorRamp;
    struct IRampSingle;
    struct IRampColor;
    struct IFxAnimatedSingle;

    // ---- Node property sets ---------------------------------------------------------------
    //
    // Retail keeps a node's authored properties in a separate refcounted object, the
    // property set ("descriptor"): an outer COM object (QI / AddRef / Release, refcount at
    // its end) with the set proper at +4. Every node class has its own set class, created
    // by the node's slot +0x48 (sphere FUN_0623bb80, cone FUN_0621b7b0, basic FUN_06215e80,
    // ...), which the node's Initialize FUN_0623fde0 calls on every factory creation. The
    // node holds the outer in +0x7c (AddRef'd) and the set in +0x80 (emitters / fields also
    // in +0x9c, appearances in +0xa8 / +0xf0); the clone base FUN_0623fc30 copies both
    // pointers, so the archetype and all its clones share ONE set. The .ale reader
    // (FUN_062291a0) writes into it, the per-frame updates read from it.
    //
    // The set's inner vtable (base 0x0624f8d8) is the property protocol:
    //   +0x04 GetBool / +0x08 SetBool (byte), +0x0c GetInt / +0x10 SetInt,
    //   +0x14 GetFloat / +0x18 SetFloat, +0x1c GetPair / +0x20 SetPair (two dwords),
    //   +0x24 kind 0x101 / +0x28 kind 0x100 / +0x2c kind 0x102 getters (-8 in every class),
    //   +0x30 GetName / +0x34 SetName, +0x38 kind 0x201 / +0x3c 0x200 / +0x40 0x202 ramp
    //   getters (AddRef'd), +0x44 name CRC, +0x48 name, +0x4c set name, +0x50 kind 0x105
    //   transform getter (AddRef'd), +0x54 enumerate the class's property table.
    // Every accessor returns 0 on a hash it owns and -8 (0xfffffff8) on any other. The
    // inner +0x00 is the set's Initialize (base FUN_0623f8d0), called only by the set
    // factories (the live "g_FXNodePropertySet" one, CreateInstance FUN_06240ad0).
    //
    // The outer vtable (IFxNodePropertySet below) is what the rest of alchemy.dll sees:
    // node outer +0x80 hands it out AddRef'd (FxNode FUN_06202880) and the .ale reader /
    // writer call the protocol through it. Its slots are this+4 thunks into the inner
    // vtable or copies of the inner bodies.
    //
    // The port has one C++ object per set (CFXNodePropertySet and its derived classes,
    // one per retail set class): the outer's interface is its IFxNodePropertySet base,
    // the inner vtable's bodies are its virtual overrides, the data its members.

    // The kind of a node property (NodePropertyRow::Kind), which is also the type word of a
    // property in an ALE node-library stream (FUN_062291a0, LAB_06228350): the getter / setter
    // pair of IFxNodePropertySet it selects is in the name. 0x100..0x102 are the stream's
    // version 1.0 spellings of 0x200..0x202 (LAB_06228da0).
    enum FXPropKind : unsigned long
    {
        FX_PROP_BOOL = 0x1,                 // GetPropBool / SetPropBool
        FX_PROP_INT = 0x2,                  // GetPropInt / SetPropInt
        FX_PROP_FLOAT = 0x3,                // GetPropFloat / SetPropFloat
        FX_PROP_SINGLE_RAMP = 0x100,         // GetPropSingleRamp
        FX_PROP_COLOR_RAMP = 0x101,          // GetPropColorRamp
        FX_PROP_ANIMATED_SINGLE = 0x102,     // GetPropAnimatedSingle
        FX_PROP_NAME = 0x103,               // GetPropName / SetPropName
        FX_PROP_PAIR = 0x104,               // GetPropPair / SetPropPair
        FX_PROP_TRANSFORM = 0x105,          // GetPropTransform
        FX_PROP_SINGLE_RAMP_RAMP = 0x200,     // GetPropSingleRampRamp
        FX_PROP_COLOR_RAMP_RAMP = 0x201,      // GetPropColorRampRamp
        FX_PROP_ANIMATED_SINGLE_RAMP = 0x202  // GetPropAnimatedSingleRamp
    };

    // One row of a property-set table in .data (0x14 bytes: name, hash, kind, min, max).
    // Declared ahead of the interface, which enumerates rows.
    struct NodePropertyRow;

    // The enumeration callback (cdecl (Row, Context)): a non-zero return stops the walk and
    // is what the walk returns (FUN_0623f920, FUN_0623f960).
    typedef int (*NodePropertyRowCallback)(const NodePropertyRow* row, void* context);

    // "1.11_IFxNodePropertySet", the set's outer vtable (basic 0x0624cd20, sphere
    // 0x0624f450, FxNode 0x0624f980, particle 0x0624e730, ...). Private to alchemy.dll:
    // nothing outside it names the interface. Offsets are the outer's; the inner slot
    // each one reaches is in parentheses.
    struct IFxNodePropertySet : IDAComponent
    {
        // +0x0C basic 062189c0 (inner +0x4c, FUN_06209c50).
        virtual Genresult DACOM_API SetInstanceName(const char* name) = 0;
        // +0x10 basic 06218a90 (inner +0x48).
        virtual Genresult DACOM_API GetInstanceName(const char** out) = 0;
        // +0x14 basic 06218ab0 (inner +0x44): the Node_Name CRC.
        virtual Genresult DACOM_API GetInstanceNameHash(unsigned long* out) = 0;
        // +0x18 (inner +0x50): kind 0x105, the transform AddRef'd.
        virtual Genresult DACOM_API GetPropTransform(unsigned long hash,
                                                     IAnimatedTransform** out) = 0;
        virtual Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) = 0;   // +0x1C (+0x04)
        virtual Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) = 0;  // +0x20 (+0x08)
        virtual Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) = 0;    // +0x24 (+0x0c)
        virtual Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) = 0;   // +0x28 (+0x10)
        virtual Genresult DACOM_API GetPropFloat(unsigned long hash, float* out) = 0;          // +0x2C (+0x14)
        virtual Genresult DACOM_API SetPropFloat(unsigned long hash, float value) = 0;         // +0x30 (+0x18)
        virtual Genresult DACOM_API GetPropPair(unsigned long hash, unsigned long* out2) = 0;  // +0x34 (+0x1c)
        virtual Genresult DACOM_API SetPropPair(unsigned long hash,
                                                const unsigned long* in2) = 0;                 // +0x38 (+0x20)
        // +0x3C / +0x40 / +0x44 (+0x24 / +0x28 / +0x2c): kinds 0x101 / 0x100 / 0x102, -8 in
        // every set class.
        virtual Genresult DACOM_API GetPropColorRamp(unsigned long hash, IRampColor** out) = 0;
        virtual Genresult DACOM_API GetPropSingleRamp(unsigned long hash, IRampSingle** out) = 0;
        virtual Genresult DACOM_API GetPropAnimatedSingle(unsigned long hash,
                                                          IFxAnimatedSingle** out) = 0;
        virtual Genresult DACOM_API GetPropName(unsigned long hash, const char** out) = 0;     // +0x48 (+0x30)
        virtual Genresult DACOM_API SetPropName(unsigned long hash, const char* name) = 0;     // +0x4C (+0x34)
        // +0x50 / +0x54 / +0x58 (+0x38 / +0x3c / +0x40): kinds 0x201 / 0x200 / 0x202, the
        // set's own ramp AddRef'd into *Out (the reader Resets it and fills it in place).
        virtual Genresult DACOM_API GetPropColorRampRamp(unsigned long hash,
                                                         IRampColorRamp** out) = 0;
        virtual Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                          INestedSingleRamp** out) = 0;
        virtual Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                              INestedSingleRamp** out) = 0;
        // +0x5C (+0x54): the class's rows, base table first.
        virtual int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) = 0;
    };

    // One row of a property-set table in .data (0x14 bytes: name, hash, kind, min, max).
    // The base table is 0x062572b0; each class appends its own (FUN_0623f920 walks one
    // table, FUN_0623f960 the base's). Min / Max are authoring bounds, not defaults.
    struct NodePropertyRow
    {
        const char* name;
        unsigned long hash;
        unsigned long kind;
        float minimum;
        float maximum;
    };

    // The unbounded row limit the tables hold (0x7f7fffff = FLT_MAX; its negation
    // 0xff7fffff for signed rows).
    const float NODE_PROPERTY_ROW_MAX = 3.40282347e+38f;

    // A retail hashed string (vtable 0x0624bd84: {vt, hash, string {..., owned, buffer,
    // length, capacity}}): the set's Node_ClassName (+0x04) and Node_Name (+0x28), the
    // particle set's life / death names, the mesh set's mesh name. Assign is FUN_06209c50
    // (inlined in FUN_0623f9e0); length == capacity reallocates. Every path ends with
    // Hash = FUN_0623ef70(buffer).
    struct FXHashedName
    {
        unsigned long m_Hash;
        char* m_Buffer;
        unsigned long m_Length;
        unsigned long m_Capacity;

        FXHashedName();
        ~FXHashedName();
        void Assign(const char* text);
        void ReleaseBuffer();

    private:
        bool m_BufferReleased = false;

        FXHashedName(const FXHashedName&) = delete;
        FXHashedName& operator=(const FXHashedName&) = delete;
    };

    // The base set, FUN_0623f7b0 (inner vtable 0x0624f8d8). The beam field's set (inner
    // 0x0624fda8, outer 0x0624fcf0) is this class as it stands; FxNode's own set (inner
    // 0x0624f9e0, outer 0x0624f980) is CFXNodeOwnPropertySet below.
    class CFXNodePropertySet : public IFxNodePropertySet
    {
    public:
        // FUN_0623f7b0.
        CFXNodePropertySet();
        virtual ~CFXNodePropertySet() noexcept(false);

        // Outer +0x00, the table QI every set class has (basic 06218670, sphere 0623cd20,
        // beam field 062452c0, particle 062310c0, FxNode 06240c50). The tables hold the
        // class's IID (PrimaryIid) then "1.11_IDAComponent", all at offset 0.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        // Outer +0x04 / +0x08 (e.g. sphere 0623cdd0 / 0623cde0): the count lives at the end
        // of the outer object; Release decrements only while non-zero and destroys at 0.
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        // The base set's bodies (inner 0x0624f8d8; the FxNode outer 0x0624f980 has copies
        // at 0x06240450..0x06240800). See alchemy_genericfx.cpp.
        Genresult DACOM_API SetInstanceName(const char* text) override;
        Genresult DACOM_API GetInstanceName(const char** out) override;
        Genresult DACOM_API GetInstanceNameHash(unsigned long* out) override;
        Genresult DACOM_API GetPropTransform(unsigned long hash, IAnimatedTransform** out) override;
        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropFloat(unsigned long hash, float* out) override;
        Genresult DACOM_API SetPropFloat(unsigned long hash, float value) override;
        Genresult DACOM_API GetPropPair(unsigned long hash, unsigned long* out2) override;
        Genresult DACOM_API SetPropPair(unsigned long hash, const unsigned long* in2) override;
        Genresult DACOM_API GetPropColorRamp(unsigned long hash, IRampColor** out) override;
        Genresult DACOM_API GetPropSingleRamp(unsigned long hash, IRampSingle** out) override;
        Genresult DACOM_API GetPropAnimatedSingle(unsigned long hash,
                                                  IFxAnimatedSingle** out) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        Genresult DACOM_API GetPropColorRampRamp(unsigned long hash, IRampColorRamp** out) override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        // Inner +0x00, FUN_0623f8d0 (the descriptor is not read): Transform Reset, Node_Name
        // emptied. Called by the set factories only (CreateInstance FUN_06240ad0).
        virtual Genresult Initialize(const Aggdesc* desc);

        FXHashedName m_ClassName;       // +0x04: Node_ClassName 0xF54EF296 (read-only)
        IAnimatedTransform* m_Transform; // +0x24: Node_Transform 0xE13A59A1
        FXHashedName m_Name;            // +0x28: Node_Name 0xEFA8CE01 (hash +0x2c)
        float m_LifeSpan;                // +0x48: Node_LifeSpan 0xF27FDE7D, 3.0f

    protected:
        // The first IID of the class's QI table: "1.11_IFxNodePropertySet" in every set
        // class but FxNode's own.
        virtual const char* PrimaryIID() const;

        // FUN_0623f920: stops at the row whose hash is 0 or at the first non-zero result.
        // FUN_0623f960 is the same walk over the base table.
        static int WalkPropertyRows(const NodePropertyRow* rows, NodePropertyRowCallback callback,
                                    void* context);

    private:
        unsigned long m_RefCount;

        void CleanupFailedConstruction();
        CFXNodePropertySet(const CFXNodePropertySet&) = delete;
        CFXNodePropertySet& operator=(const CFXNodePropertySet&) = delete;
    };

    // FxNode's own set: created by FxNode's slot +0x48 FUN_0623ff00 and by the
    // "g_FXNodePropertySet" factory's CreateInstance FUN_06240ad0 (operator_new(0x54), inner
    // vtable 0x0624f9e0, outer 0x0624f980). Its bodies are the base set's; its QI
    // (06240c50) walks the table 0x0624f8c0 =
    // {"1.11_IFxNode", "1.11_IDAComponent"} -- a set that does not answer to
    // "1.11_IFxNodePropertySet", as retail has it.
    class CFXNodeOwnPropertySet final : public CFXNodePropertySet
    {
    protected:
        const char* PrimaryIID() const override;
    };

    // The appearance base set, FUN_06243ff0 (vtable 0x0624fb78), under all eight appearance
    // sets: +0x4c/+0x50/+0x54 an empty std::list (allocator byte, 0xc-byte self-linked
    // head, size 0) and +0x58 Appearance_LODCurve 0x0C53B008, an FxRampSingleRamp with one
    // FxRampSingle key 1.0, handed out by FUN_06244330.
    class CFXAppearancePropertySet : public CFXNodePropertySet
    {
    public:
        CFXAppearancePropertySet();
        ~CFXAppearancePropertySet() override;

        // Inner +0x3c FUN_06244330: Appearance_LODCurve. Every appearance set's 0x200
        // getter ends here (particle and mesh have it as the slot itself). Inner +0x54
        // FUN_06244320 jumps to the base walk, so it is not overridden.
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;

        // +0x4c..+0x54: a list nothing in alchemy.dll populates or reads.
        std::list<std::uint32_t> m_UnusedValues;
        INestedSingleRamp* m_EffectScaleRamp; // +0x58: Appearance_LODCurve
    };

    // The six billboard appearance sets (basic FUN_06215570 inner / FUN_06215e80 create,
    // rect FUN_06237840, perp FUN_062323a0, oriented FUN_0622b3e0, dust FUN_0620ef80, beam
    // FUN_06204670). Offsets are the outer object's, as the draws read them through
    // node+0xf0 (dust +0xe8): Flags +0x60, m_TextureCRC +0x64, m_BlendInfo +0x68 / +0x6c,
    // m_SizeRamp +0x70 (BasicApp_Alpha), m_ColorRamp +0x74, m_PrimarySizeRamp +0x78, m_TexFrameRamp
    // +0x7c, m_AxisOverrideRamp +0x80, m_FrameRamp +0x84, m_CommonTexFrameRamp +0x88,
    // m_LocalTransform +0x8c (oriented, beam). Each class maps its own hashes onto these
    // fields (alchemy_appearances.cpp); the ramp kinds differ per class.
    // CAppearanceRampDescriptor::Flags: the bits the bool properties of the six billboard
    // classes set (the kFlags tables of alchemy_appearances.cpp); the names are the property
    // names. A bit is only meaningful in the classes whose table lists it.
    enum AppearanceFlag : unsigned long
    {
        APP_FLAG_TRI_TEXTURE = 0x1,                  // BasicApp_TriTexture (basic)
        APP_FLAG_CENTER_ON_POS = 0x1,                 // RectApp_CenterOnPos (rect)
        APP_FLAG_QUAD_TEXTURE = 0x2,                 // BasicApp_QuadTexture (basic, beam)
        APP_FLAG_MOTION_BLUR = 0x4,                  // BasicApp_MotionBlur (basic, rect)
        APP_FLAG_USE_COMMON_TEX_FRAME = 0x8,           // BasicApp_UseCommonTexFrame
        APP_FLAG_VIEWING_ANGLE_FADE = 0x10,           // RectApp_ViewingAngleFade (rect, perp)
        APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE = 0x40,   // RectApp_ViewingAngleFade (oriented)
        APP_FLAG_BEAM_DUPE_FIRST_PARTICLE = 0x100,     // BeamApp_DupeFirstParticle
        APP_FLAG_BEAM_DISABLE_PLACE_HOLDER = 0x200,    // BeamApp_DisablePlaceHolder
        APP_FLAG_BEAM_LINE_APPEARANCE = 0x400,        // BeamApp_LineAppearance
        APP_FLAG_FLIP_TEX_U = 0x1000,                 // BasicApp_FlipTexU
        APP_FLAG_FLIP_TEX_V = 0x2000                  // BasicApp_FlipTexV
    };

    // CFXParticleAppearancePropertySet::Flags (+0x9c).
    enum ParticleAppearanceFlag : unsigned long
    {
        PARTICLE_FLAG_USE_DYNAMIC_ROTATION = 0x1, // ParticleApp_UseDynamicRotation
        PARTICLE_FLAG_SMOOTH_ROTATION = 0x2      // ParticleApp_SmoothRotation
    };

    class CAppearanceRampDescriptor : public CFXAppearancePropertySet
    {
    public:
        CAppearanceRampDescriptor();
        ~CAppearanceRampDescriptor() override;

        unsigned long m_Flags;
        // BasicApp_TexName 0x1BA23359: the set stores DACOM_CRC::GetCRC32(name) only
        // (basic FUN_06218c90 and its five twins); the getter hands out "???".
        unsigned long m_TextureCRC;
        // BasicApp_BlendInfo 0x1506EB6C: {5, 2} (D3DBLEND_SRCALPHA, D3DBLEND_ONE) from every
        // builder; no property overrides it.
        unsigned long m_BlendInfo[2];
        INestedSingleRamp* m_SizeRamp;
        IRampColorRamp* m_ColorRamp;
        INestedSingleRamp* m_PrimarySizeRamp;
        INestedSingleRamp* m_TexFrameRamp;
        INestedSingleRamp* m_AxisOverrideRamp;
        INestedSingleRamp* m_FrameRamp;
        INestedSingleRamp* m_CommonTexFrameRamp;
        IAnimatedTransform* m_LocalTransform;
    };

    // CFXParticleAppearance's set (create FUN_0622f550, 0xa8 bytes, inner vtable
    // 0x0624e790): two hashed strings assigned "" -- ParticleApp_LifeName 0x0EC7A290 (inner +0x5c) and
    // ParticleApp_DeathName 0x03B76E6C (+0x7c) -- and the flags dword +0x9c = 0:
    // ParticleApp_UseDynamicRotation 0xE34C3C55 bit 0, ParticleApp_SmoothRotation
    // 0x049A6DBE bit 1 (FUN_06231930 / FUN_06231980).
    class CFXParticleAppearancePropertySet : public CFXAppearancePropertySet
    {
    public:
        CFXParticleAppearancePropertySet();

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        FXHashedName m_LifeName;
        FXHashedName m_DeathName;
        unsigned long m_Flags;
    };

    // CFXMeshAppearance's set (inner ctor FUN_06224710, create FUN_06224b60, 0x90 bytes,
    // inner vtable 0x0624dff0): MeshApp_MeshId 0x0B7EE41C int +0x5c = 0, MeshApp_MeshName
    // 0x18DADCA8 hashed string +0x60 = "", MeshApp_UseParticleTransform 0x001FC112 byte
    // +0x80 = 0, MeshApp_ParticleTransform 0xF0004D58 +0x84 = a default FxAnimatedTransform.
    class CFXMeshAppearancePropertySet : public CFXAppearancePropertySet
    {
    public:
        CFXMeshAppearancePropertySet();
        ~CFXMeshAppearancePropertySet() override;

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        Genresult DACOM_API GetPropTransform(unsigned long hash, IAnimatedTransform** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        unsigned long m_MeshID;
        FXHashedName m_MeshName;
        unsigned char m_UseParticleTransform;
        IAnimatedTransform* m_ParticleTransform;
    };

    // Owning effect record: its node reference has observable copy/assignment calls.
    struct FXEffectNodeRec
    {
        IDAComponent* node;
        // Retail list record +4: the archetype rec16's first dword (Rec.A). 0 = node
        // looked up through Alchemy+0x2C, non-zero = "FxNode" group.
        // FUN_0621eed0 0621f52b gates the child-duration pass on Kind == 1.
        unsigned long kind;
        unsigned long id;
        unsigned long parent;

        FXEffectNodeRec(IDAComponent* initialNode, unsigned long initialKind,
                         unsigned long initialID, unsigned long initialParent)
            : node(initialNode)
        {
            // 062209e0: the reference is published before AddRef.
            if (node != nullptr)
                node->AddRef();
            kind = initialKind;
            id = initialID;
            parent = initialParent;
        }

        FXEffectNodeRec(const FXEffectNodeRec& other) : node(other.node)
        {
            // 06222af0: read the scalar fields after the AddRef callback.
            if (node != nullptr)
                node->AddRef();
            kind = other.kind;
            id = other.id;
            parent = other.parent;
        }

        FXEffectNodeRec& operator=(const FXEffectNodeRec& other)
        {
            // 06222d70 has no self-assignment guard and releases before acquiring.
            if (node != nullptr)
            {
                node->Release();
                node = nullptr;
            }
            node = other.node;
            if (node != nullptr)
                node->AddRef();
            kind = other.kind;
            id = other.id;
            parent = other.parent;
            return *this;
        }

        ~FXEffectNodeRec() noexcept(false)
        {
            // 0621f5f0: clear only after Release returns.
            if (node != nullptr)
            {
                node->Release();
                node = nullptr;
            }
        }
    };

    // No QI: the caller supplies its live FileSystem interface.
    struct ALEChunk
    {
        IFileSystem* m_Filesys;
        unsigned long m_Handle;

        ALEChunk() : m_Filesys(nullptr), m_Handle(0xFFFFFFFF) {}
        ~ALEChunk() { CloseChunk(); }

        int OpenNode(const char* name);

        void CreateNode(const char* name);

        bool OpenChunk(IFileSystem* fs, const char* name, unsigned char write);

        void CloseChunk();

        int ReadBytes(void* buffer, unsigned long size);

        int WriteBytes(const void* buffer, unsigned long size);

        // FUN_06223070: uint16 length + bytes; odd length gets 1 pad byte. < 0 on failure.
        int ReadString(char* buffer, unsigned long maxChars);

        // FUN_06222f80: uint16 (strlen+1 or 0) + bytes + odd pad.
        int WriteString(const char* text);
    };

    // IGenericFx::GetNodeFlags / SetNodeFlags (the node flags, node-base +0x4).
    enum FXNodeFlag : unsigned long
    {
        NODE_FLAG_LIFETIME_OVER = 0x1,   // TickLifetime: Age_ > Duration_
        NODE_FLAG_SKIP_NODE_ANIM = 0x2,   // skip the Node_Transform animation in the compose
        NODE_FLAG_LOCAL_XFORM_SET = 0x4,  // the raw transform was set from outside
        NODE_FLAG_WORLD_XFORM_SET = 0x8,  // the composed transform was set from outside
        NODE_FLAG_DEAD = 0x80000000    // IsNodeDead
    };

    // IFxNode returned by QI. The property protocol (retail IFxNodePropertySet, the set
    // reached through outer +0x80) is not on this interface: see CFXNodePropertySet above
    // and CGenericFXObjectBase's GetProp* / SetProp* (alchemy_genericfx.h).
    struct IGenericFx : IDAComponent
    {
        // +0x0C -- clone this node: every outer vtable thunks it into the class's clone
        // (FxNode FUN_0623fc90, cone FUN_0621b890, basic FUN_06215d80, gravity FUN_062234e0,
        // ...): operator_new, the class's constructor inline, the class's copy base
        // (FUN_0623fc30 and the per-family FUN_06245b30 / FUN_06244f90 / FUN_06244120), the
        // class's set cache. The property set is shared with this node, not created.
        // Caller: the node library's FUN_06227710.
        virtual Genresult DACOM_API CloneNode(IDAComponent** out) = 0;               // +0x0C
        // +0x10 -- the node-transform compose, forwarded to the node sub-object's slot 2
        // (FxNode FUN_06202640 this+4, mesh FUN_06226e60 this+0xc) into FUN_062401a0 or a
        // class override (the mesh's FUN_06225240). The caller, IAlchemy LAB_062016c0 /
        // FUN_06201620, pushes (A, &DAT_06257880); FUN_062401a0 never reads A.
        virtual Genresult DACOM_API ComposeNodeTransform(void* unused,
                                                         const Transform* parent) = 0;  // +0x10
        // +0x14 -- the per-node update, forwarded to the node sub-object's slot 3. The shared
        // default is FUN_06240180 (TickLifetime through the vtable); FxNode's outer thunk
        // FUN_06202660 lands there. Overrides: the mesh FUN_06225470, CFLBeamAppearance
        // FUN_0620de30, the emitters LAB_0621b9d0 cone / LAB_0621d360 cube / LAB_0623bcf0
        // sphere (each ends in the shared emitter body FUN_06245bf0). Caller: IAlchemy
        // LAB_06201870 / FUN_06201810, every frame from IFxEffect slot 8 (FUN_0621f730).
        virtual Genresult DACOM_API UpdateNode(float dt) = 0;                        // +0x14
        // +0x18 -- the per-node draw (IAlchemy LAB_06201910). Shared default FUN_062403f0
        // returns 0 (FxNode's thunk FUN_06202680). Each appearance's draw sits on the outer
        // vtable's +0x18 adjustor thunk (this+0xc -> node vt+0x10): basic FUN_06218dc0
        // @0624cc58 -> FUN_06217640, rect LAB_0623ac50 @0624f020 -> FUN_062388b0, oriented
        // FUN_0622e9d0 @0624e2f0 -> FUN_0622c500, beam FUN_0620dee0 @0624b7e8 ->
        // FUN_06205620, perp FUN_06235700 @0624e9e8 -> FUN_06233170, dust FUN_06212240
        // @0624c1d0 -> FUN_0620fcb0; the particle appearance's is FUN_06231de0 (return 0).
        virtual Genresult DACOM_API DrawOrEnqueue() = 0;                            // +0x18
        // +0x1C -- the sign bit of the node flags, i.e. "this node is dead". Identical on
        // every outer vtable (FxNode LAB_062026a0, cone emitter LAB_0621c180, basic
        // appearance LAB_06218de0, field LAB_0620ea00, ...). Callers test AL: the effect
        // walks skip a dead node, the emitter body FUN_06245bf0 drops a dead appearance.
        virtual Genresult DACOM_API IsNodeDead() = 0;                                // +0x1C
        // +0x20 -- node+4 (FxNode LAB_062026d0, cone LAB_0621c1b0, basic appearance
        // FUN_06218e10, field LAB_0620ea30). IAlchemy's update walk (FUN_06201810) reads
        // bit 0 (lifetime expired) through it.
        virtual Genresult DACOM_API GetNodeFlags(unsigned long* out) = 0;            // +0x20
        // +0x24 (FxNode LAB_062026f0, basic appearance FUN_06218e30, field LAB_0620ea50).
        // The emitters override it with FUN_06245bb0, which first tells a bound appearance
        // to drop its emitter count (appearance +0xc8) when the new flags are negative.
        virtual Genresult DACOM_API SetNodeFlags(unsigned long flags) = 0;           // +0x24
        virtual IDAComponent* DACOM_API GetAttachParent() = 0;                       // +0x28 FUN_06201e90 RET 4
        virtual IDAComponent* DACOM_API GetFirstChild() = 0;                         // +0x2C FUN_06201e00 RET 4
        virtual IDAComponent* DACOM_API GetPrevSibling() = 0;                        // +0x30 FUN_06201f00 RET 4
        virtual IDAComponent* DACOM_API GetNextSibling() = 0;                        // +0x34 FUN_06201e00 RET 4
        virtual int DACOM_API GetSortKey() = 0;                                      // +0x38 FUN_06201e00 RET 4
        // +0x3C / +0x40 -- the node-transform cache accessors. The outer slots are this+N
        // adjustor thunks (mesh FUN_06226f80 / FUN_06226f70, both this+0xc) into the
        // shared node-base bodies FUN_062400f0 (set) and FUN_062400b0 (get):
        //   Index 0 = the composed world transform (node+0x4c; set ORs flag 0x8, which
        //             makes the next compose keep it instead of recomputing),
        //   Index 1 = the raw local transform (node+0x1c; set ORs flag 0x4),
        //   any other Index -> 0xfffffffe, nothing written.
        // The setter copies 12 floats in; the getter hands out the slot's address.
        virtual Genresult DACOM_API SetNodeTransform(unsigned long index,
                                                     const Transform* source) = 0;  // +0x3C
        virtual Genresult DACOM_API GetNodeTransform(unsigned long index,
                                                     Transform** outSlot) = 0;      // +0x40
        // LAB_06240150, shared by every node class: Age (+0x84) += Dt; flag bit 0 once
        // Age > Duration (+0x88), strictly. It is slot 17 (+0x44) of the NODE sub-object's
        // vtable (e.g. 0624d3c8+0x44 for the cone emitter), which the port folds into this
        // interface. The OUTER vtable's +0x44 is a this+N thunk into FUN_0623ffb0 (FxNode
        // LAB_06202770, cone LAB_0621c250, basic appearance FUN_06218eb0) --
        // CGenericFXObjectBase::ComputeRelativeTransform. Nothing outside a node calls this
        // slot through the interface.
        virtual Genresult DACOM_API TickLifetime(float dt) = 0;                      // +0x44 LAB_06240150 (this in ECX)
        virtual Genresult DACOM_API SetParent(IDAComponent* parent) = 0;             // +0x48 FUN_06201e00 RET 8
        virtual Genresult DACOM_API SetFirstChild(IDAComponent* child) = 0;          // +0x4C FUN_06201e00 RET 8
        virtual Genresult DACOM_API SetPrevSibling(IDAComponent* prev) = 0;          // +0x50 FUN_06201e00 RET 8
        virtual Genresult DACOM_API SetNextSibling(IDAComponent* next) = 0;          // +0x54 FUN_06201e00 RET 8
        // +0x58..+0x6C are three float get/set pairs on the node block, identical on every
        // outer vtable (node at outer+4 for FxNode/emitters/fields, outer+0xc for the
        // appearances): +0x58/+0x5C node+0x8c (the ramp "outer" time every property
        // evaluation passes first), +0x60/+0x64 node+0x84 (Age), +0x68/+0x6C node+0x88
        // (Duration) (FxNode LAB_062027c0..LAB_06202860, cone emitter LAB_0621c2a0..
        // LAB_0621c340, basic appearance LAB_06219190..LAB_06219230, field LAB_0620eb20..
        // LAB_0620ebc0). The setters take the float by value; CFXEffectObject's walks
        // (slot 6 -> +0x5C, slot 5 -> +0x64, slot 14 -> +0x88) forward it to every node.
        virtual Genresult DACOM_API GetNodeOuterTime(float* out) = 0;                // +0x58
        virtual Genresult DACOM_API SetNodeOuterTime(float outerTime) = 0;          // +0x5C
        virtual Genresult DACOM_API GetNodeAge(float* out) = 0;                      // +0x60
        virtual Genresult DACOM_API SetNodeAge(float age) = 0;                      // +0x64
        // +0x68 -- node+0x88 (Duration). Both retail call sites (0x0621ee6b, 0x0621f555)
        // push one out-argument and FLD it afterwards.
        virtual Genresult DACOM_API GetSubtreeDuration(float* outSeconds) = 0;
        // +0x6C -- stores node+0x88. Callers push FLT_MAX (0x0620156b) or the accumulator of
        // the GetSubtreeDuration loop (0x0621f5c1).
        virtual Genresult DACOM_API SetNodeDuration(float value) = 0;
        // +0x70, __thiscall, no arguments: the factory name, [[node+0x80]+0x14] (appearance
        // outers LAB_0620def0 (beam) / 0x06218dd0 / ..., field outer LAB_0620e9f0). The beam
        // fill FUN_06205720 compares it against "CFLBeamField".
        virtual const char* DACOM_API GetFXFactoryName() = 0;
        // +0x74 / +0x78 / +0x7C -- the node's instance name. Every outer forwards them to its
        // property set's +0x14 / +0x10 / +0xC (dust LAB_06212470/490/4b0, particle
        // LAB_06232010/030/050, FxNode LAB_062028b0/LAB_062028d0/FUN_062028f0). Readers:
        // FindNode FUN_06202180 (+0x74) and the node-by-name search FUN_062274b0 (+0x78).
        virtual Genresult DACOM_API GetInstanceNameHash(unsigned long* out) = 0;     // +0x74
        virtual Genresult DACOM_API GetInstanceName(const char** out) = 0;           // +0x78
        virtual Genresult DACOM_API SetInstanceName(const char* name) = 0;           // +0x7C
        // +0x80 -- the node's property set (node+0x7c, the set's outer), AddRef'd. The same
        // body in all fifteen outer vtables (FxNode 06202880, cone 0621c360, cube 0621db40,
        // sphere 0623c560, the appearances 0620e0e0 / 06212440 / 06219250 / 062270a0 /
        // 0622ebd0 / 06231fe0 / 06235900 / 0623ae50, the fields 0620ebe0 / 062139c0 /
        // 06236c50). Callers: the .ale reader and writer.
        virtual Genresult DACOM_API GetPropertySet(IFxNodePropertySet** out) = 0;  // +0x80
        // +0x84 / +0x88 -- node+0x90, seeded to 1.0 by FUN_0623fb80 (FxNode LAB_06202910 /
        // LAB_06202930, cone emitter LAB_0621c3f0 / LAB_0621c410, basic appearance
        // LAB_062192e0 / FUN_06219300, field LAB_0620ec70 / LAB_0620ec90). The only known
        // reader is the emitter body FUN_06245bf0, which evaluates Emitter_LODCurve at
        // (node+0x8c, node+0x90) -- hence the name. Setter reached from IFxEffect slot 14
        // (LAB_0621f850).
        virtual Genresult DACOM_API GetNodeLODInput(float* out) = 0;                 // +0x84
        virtual Genresult DACOM_API SetNodeLODInput(float lodInput) = 0;            // +0x88
        // +0x8C -- one out-parameter (callers 0x0621f8a7 / 0x0621f8c7).
        // TODO: the port's CFXEffectObject reads four floats out of it (x, y, z, radius),
        // which is consistent but not proven -- retail only reads the first.
        virtual Genresult DACOM_API GetBoundingSphere(float* outSphere) = 0;
        // +0x90 / +0x94 / +0x98 -- "is an appearance / emitter / field": byte node+0x94 /
        // +0x95 / +0x96 (FxNode LAB_06202960/980/9a0, cone LAB_0621c440/460/480, basic
        // appearance FUN_06219330/350/370, field LAB_0620ecc0/ce0/d00). FUN_0623fb80 zeroes
        // all three; the shared appearance init, the three emitter constructors and the
        // seven field constructors each set one. The effect's Slot11/Slot13 flag bits
        // 4/1/2 select them.
        virtual Genresult DACOM_API GetIsAppearance(unsigned char* out) = 0;          // +0x90
        virtual Genresult DACOM_API GetIsEmitter(unsigned char* out) = 0;             // +0x94
        virtual Genresult DACOM_API GetIsField(unsigned char* out) = 0;               // +0x98
        virtual Genresult DACOM_API AssociateAppearance(IDAComponent* appearance) = 0; // +0x9C FUN_06245b50
        // +0xA0 on a field: the closing call of a field pass, after Begin (+0x9C) and the
        // per-particle Apply (+0xA4). Every field's body returns 0 (gravity 06224290, air
        // 06214ce0, radial 06236f80, beam field 0620ed40). Callers: EndFields
        // (FUN_06244660) and the appearances' field walks (FUN_06218780).
        virtual Genresult DACOM_API EndField() = 0;                                  // +0xA0
        // +0xA4 on an appearance: fill this appearance's particles into the draw context
        // the batch flush FUN_06201cc0 has already begun (called for every appearance in a
        // batch list, between the head's +0x9C begin and +0xA0 draw). CFXBasicAppearance:
        // LAB_062194b0 -> LAB_06217a60 = ++g_DrawCounters[3], then FUN_06216550 or
        // FUN_06216f20 by descriptor flag 2.
        virtual Genresult DACOM_API FillBatchedGeometry() = 0;
        // +0xA8 on an appearance: all eight bodies are `mov eax, 0xfffffff9; ret 4` (basic
        // 062194f0, rect 0623b2c0, oriented 0622ed40, beam 0620e2a0, perp 06235b60, dust
        // 062125b0, particle 06232150, mesh 06227210) and alchemy.dll has no caller.
        // TODO: purpose unknown.
        virtual Genresult DACOM_API Pad42() = 0;                                     // +0xA8
        virtual Genresult DACOM_API AssociateField(IDAComponent* field) = 0;         // +0xAC FUN_062443b0
        // +0xB0 -- erase one entry of the associated-field vector (FUN_06244430).
        virtual Genresult DACOM_API RemoveField(IDAComponent* field) = 0;            // +0xB0
        // +0xB4 -- on every appearance a this+0xc thunk into FUN_06244580: Begin every
        // associated field. Bracketed with +0xC0 (FUN_06244660) around the emitter's spawn
        // loop in FUN_06245bf0.
        virtual Genresult DACOM_API BeginFields() = 0;                               // +0xB4
        // +0xB8 -- on every appearance a this+0xc thunk into FUN_062445c0 (basic
        // LAB_062195b0). The emitter samplers call it with the same (Six, Age, Duration) they
        // then pass to +0xBC, and skip +0xBC when it returns negative.
        virtual Genresult DACOM_API TestParticleSpawn(const float* six, float age,
                                                      float duration) = 0;           // +0xB8
        // +0xBC -- the spawn (rect FUN_0623b410). Six = 6 floats (pos+vel); Age lands at
        // item+0x24 and Duration at +0x28, so the caller can seed a non-zero initial Age.
        virtual Genresult DACOM_API SpawnParticle(const float* six, float age,
                                                  float duration) = 0;               // +0xBC
        // +0xC0 -- appearance this+0xc thunk into FUN_06244660, the closing half of the
        // +0xB4 field pass: EndField on every associated field.
        virtual Genresult DACOM_API EndFields() = 0;                                 // +0xC0
        // +0xC4 / +0xC8 -- increment / decrement node+0xb0, identical on all eight
        // appearance vtables (basic LAB_062195e0 / LAB_06219600, beam LAB_0620e3d0 /
        // LAB_0620e3f0, rect LAB_0623b3b0 / LAB_0623b3d0 ...). The emitter increments it
        // when it binds the appearance (FUN_06245b50) and decrements it when the emitter
        // dies (FUN_06245bb0); the appearance update only lets the appearance expire once
        // this count and its particle list are both empty.
        virtual Genresult DACOM_API AddEmitterRef() = 0;                             // +0xC4
        virtual Genresult DACOM_API ReleaseEmitterRef() = 0;                         // +0xC8
        virtual Genresult DACOM_API GetLiveInstanceCount(unsigned long* out) = 0;    // +0xCC LAB_06219500
        virtual Genresult DACOM_API GetQueuedVertCount(unsigned long* out) = 0;      // +0xD0 (each appearance's own body; basic LAB_06219520)
        virtual Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) = 0;     // +0xD4 (each appearance's own body; basic LAB_06219540)
        // IFxAppearance +0xD8 / +0xDC (node +0x84 / +0x88): count and indexed
        // field getter. FUN_06244510 takes Index and Out; success writes the field
        // and AddRefs it, an invalid index reports -1 without changing Out.
        virtual Genresult DACOM_API GetAssociatedFieldCount(unsigned long* out) = 0;
        virtual Genresult DACOM_API GetAssociatedFieldAt(unsigned long index,
                                                        IDAComponent** out) = 0;
        // Port-only: after +0xDC. Kind 2/3/0x103/0x104 setters are IFxNodePropertySet,
        // not IFxNode +0x30/+0x38/+0x4C (those are prev / sort key / first-child).
        virtual Genresult DACOM_API SetLiveInstanceCount(unsigned long count) = 0;
        // Port-only: IFxField +0x9C Begin (LAB_062241a0 / LAB_06214bf0 / LAB_06236ea0).
        // Appearance is the appearance whose particles this field is about to act on
        // (retail Begin's one stack argument, RET 8). The Begin bodies that need a
        // transform take this field's transform relative to it through node slot 7,
        // FUN_0623ffb0 (Gravity LAB_062241a0 0x06224219, Air 0x06214c69, Radial
        // 0x06236f19, Collide 0x0621ab3d) -- CGenericFXObjectBase::ComputeRelativeTransform.
        virtual void DACOM_API BeginField(IDAComponent* appearance) = 0;
        // Port-only: FUN_06230370 +0xa4(field, pos+0xC, age+0x24).
        virtual void DACOM_API ApplyFieldToVel(float* posVel6, float* age) = 0;
        virtual IDAComponent* DACOM_API GetAssociatedField() = 0;
        // Port-only: the billboard property set the draws read through node+0xf0 (dust
        // +0xe8) -- the node's shared CAppearanceRampDescriptor. Only the six billboard
        // appearances have one; every other node returns nullptr. No reference is added.
        virtual const CAppearanceRampDescriptor* DACOM_API GetAppearanceRampDescriptor() = 0;

        // Port-only: node+0x8c, the "OuterTime" every appearance ramp Eval passes first;
        // the same storage as Get/SetNodeOuterTime (+0x58 / +0x5C).
        virtual float DACOM_API GetAppearanceOuterTime() = 0;
        virtual Genresult DACOM_API SetAppearanceOuterTime(float time) = 0;

        // Port-only position. Retail has this method -- FUN_06215f40 / FUN_0620e430 /
        // FUN_0620be90 are its three bodies -- but its real slot is not known (not +0x68).
        virtual Genresult DACOM_API EmitOne(const float* six, float age,
                                            float duration) = 0;

        // Retail +0x9C / +0xA0 on the four batched appearances' outer vtables (basic
        // FUN_06219390 / FUN_062193b0, rect, perp FUN_06235a40 / FUN_06235a60, beam
        // LAB_062069c0 / LAB_062069e0). The batch flush FUN_06201cc0 calls them on the head
        // of each list: begin with the list's summed vertex and index counts, then +0xA4 on
        // every member, then end-and-draw. The same two offsets mean AssociateAppearance /
        // BeginField on emitters and fields, so the appearance meaning is parked here (slot
        // order is not an ABI constraint: no retail DLL is loaded).
        // BeginBatchedDraw is FUN_06240f50(ctx, 4, Verts, Indices) folded to 0 / -1 in all
        // four bodies. EndBatchedDraw differs per kind.
        virtual Genresult DACOM_API BeginBatchedDraw(unsigned long verts,
                                                     unsigned long indices) = 0;
        virtual Genresult DACOM_API EndBatchedDraw() = 0;
    };

    // ---- Keyed ramps ----------------------------------------------------------------------
    // Retail has five keyed-ramp classes, each with its own vtable (RTTI COL at [-4]) and
    // its own key type. Every one embeds the same key container at +8: {vptr, Data,
    // ?, LastIndex (count - 1, -1 when empty), Capacity}, holding 8-byte {float Time;
    // T Value} keys sorted by Time; AddKey inserts after keys of equal time.
    //   "FxRampSingle"         0x0624bbf0  IRampSingle          T = float
    //   "FxRampColor"          0x0624bc40  IRampColor           T = 0x00RRGGBB
    //   "FxRampSingleRamp"     0x0624bb18  IRampSingleRamp      T = IRampSingle*
    //   "FxRampColorRamp"      0x0624bb68  IRampColorRamp       T = IRampColor*
    //   "FxAnimatedSingleRamp" 0x0624bac8  IAnimatedSingleRamp  T = IFxAnimatedSingle*
    // Slot order is retail's (a verification convention: no retail DLL is loaded). The
    // float evaluators return x87 ST0 unrounded (the process runs at 53-bit precision
    // control) and callers keep computing on it, so those slots return double. Retail
    // declares a few of these slots __thiscall (Initialize on the flat ramps, +0x3C/+0x44
    // on the nested ones); caller and callee are both ours, so every slot is DACOM_API.
    // The concrete classes are in alchemy_ramp.h.

    // FxRampSingle, vtable 0x0624bbf0, object 0x2C: +4 Mode, +8 keys, +0x1C InvSpan,
    // +0x20 cached segment, +0x24 interpolator, +0x28 RefCount.
    struct IRampSingle : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;                                      // +0x0C 06208c50
        virtual Genresult DACOM_API CopyFrom(IRampSingle* other) = 0;                 // +0x10 06242810
        virtual int DACOM_API AddKey(float time, const float* value) = 0;             // +0x14 06208c90
        virtual Genresult DACOM_API RemoveKey(int index) = 0;                         // +0x18 06208d80
        virtual double DACOM_API Eval(float time) = 0;                                // +0x1C 06242b10 (ST0)
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;            // +0x20 06208e00
        virtual Genresult DACOM_API GetKeyValue(int index, float* out) = 0;           // +0x24 06208e20
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;                 // +0x28 06208e40
        virtual Genresult DACOM_API SetKeyValue(int index, const float* value) = 0;   // +0x2C 062090f0
        virtual unsigned long DACOM_API GetMode() = 0;                                // +0x30 06209110
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;                  // +0x34 06242880
        virtual int DACOM_API GetKeyCount() = 0;                                      // +0x38 06209120
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;          // +0x3C 06209130
        virtual Genresult DACOM_API Initialize(Aggdesc* desc) = 0;                    // +0x40 06209210
    };

    // FxRampColor, vtable 0x0624bc40: the FxRampSingle layout with a packed 0x00RRGGBB
    // value (bytes: B at +0, G at +1, R at +2, the top byte 0).
    struct IRampColor : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;                                      // +0x0C 062092d0
        virtual Genresult DACOM_API CopyFrom(IRampColor* other) = 0;                  // +0x10 06241ae0
        virtual int DACOM_API AddKey(float time, const float* rgb) = 0;               // +0x14 062098e0
        virtual Genresult DACOM_API RemoveKey(int index) = 0;                         // +0x18 06209400
        virtual float* DACOM_API EvalRGB(float* out, float time) = 0;                 // +0x1C 06242410
        virtual unsigned long DACOM_API EvalPacked(float time) = 0;                   // +0x20 062424b0
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;            // +0x24 06209480
        virtual Genresult DACOM_API GetKeyRGB(int index, float* out) = 0;             // +0x28 062099f0
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;                 // +0x2C 062094c0
        virtual Genresult DACOM_API SetKeyRGB(int index, const float* rgb) = 0;       // +0x30 06209a70
        virtual unsigned long DACOM_API GetMode() = 0;                                // +0x34 06209790
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;                  // +0x38 06241b50
        virtual int DACOM_API GetKeyCount() = 0;                                      // +0x3C 062097a0
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;          // +0x40 062097b0
        virtual int DACOM_API AddKeyPacked(float time, const unsigned long* packed) = 0; // +0x44 06209310
        virtual Genresult DACOM_API GetKeyPacked(int index, unsigned long* out) = 0;  // +0x48 062094a0
        virtual Genresult DACOM_API SetKeyPacked(int index,
                                                 const unsigned long* packed) = 0;    // +0x4C 06209770
        virtual Genresult DACOM_API Initialize(Aggdesc* desc) = 0;                    // +0x50 06209890
    };

    // Port-only name for the slot shape FxRampSingleRamp (0x0624bb18) and
    // FxAnimatedSingleRamp (0x0624bac8) share: object 0x20, +4 Mode, +8 keys of
    // {float Time; child*}, +0x1C RefCount. The two differ only in the child class and in
    // the child slot Eval calls (IRampSingle::Eval at child +0x1C, IFxAnimatedSingle::Eval
    // at child +0x28). The appearance descriptors hold either kind in the same field
    // (FUN_062323a0 builds +0x7C with FUN_06210900, FUN_06237840 builds +0x88 with it),
    // and the draw fills only call +0x1C on them, so the field type is this base. The
    // child travels as IDAComponent*; each class casts it to its own child type.
    struct INestedSingleRamp : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;                                      // +0x0C
        virtual Genresult DACOM_API CopyFrom(INestedSingleRamp* other) = 0;           // +0x10
        virtual int DACOM_API AddKey(float time, IDAComponent* child) = 0;            // +0x14
        virtual Genresult DACOM_API RemoveKey(int index) = 0;                         // +0x18
        virtual double DACOM_API Eval(float outerTime, float innerTime) = 0;          // +0x1C (ST0)
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;            // +0x20
        virtual Genresult DACOM_API GetKeyValue(int index, IDAComponent** out) = 0;   // +0x24 AddRefs
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;                 // +0x28
        virtual Genresult DACOM_API SetKeyValue(int index, IDAComponent* child) = 0;  // +0x2C
        virtual unsigned long DACOM_API GetMode() = 0;                                // +0x30
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;                  // +0x34
        virtual int DACOM_API GetKeyCount() = 0;                                      // +0x38
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;          // +0x3C
        virtual Genresult DACOM_API Initialize(Aggdesc* desc) = 0;                    // +0x40
        virtual Genresult DACOM_API CreateKeyValue(IDAComponent** out) = 0;           // +0x44
    };

    // FxRampSingleRamp, vtable 0x0624bb18: Reset 062074f0, CopyFrom 06207530, AddKey
    // 06207650, RemoveKey 062076f0, Eval 06207740, GetKeyTime 06207880, GetKeyValue
    // 062078a0, SetKeyTime 062078c0, SetKeyValue 06207b70, GetMode 06207bb0, SetMode
    // 06207bc0, GetKeyCount 06207bd0, GetKeyFactoryName 06209b40 ("FxRampSingle"),
    // Initialize 062074e0, CreateKeyValue 06207be0.
    struct IRampSingleRamp : INestedSingleRamp
    {
    };

    // FxAnimatedSingleRamp, vtable 0x0624bac8: Reset 06206d40, CopyFrom 06206d80, AddKey
    // 06206ea0, RemoveKey 06206f40, Eval 06206f90, GetKeyTime 062070d0, GetKeyValue
    // 062070f0, SetKeyTime 06207110, SetKeyValue 062073c0, GetMode 06207400, SetMode
    // 06207410, GetKeyCount 06207420, GetKeyFactoryName 06209b60 ("FxAnimatedSingle"),
    // Initialize 06206d30, CreateKeyValue 06207430.
    struct IAnimatedSingleRamp : INestedSingleRamp
    {
    };

    // FxRampColorRamp, vtable 0x0624bb68 (object 0x20, the FxRampSingleRamp layout with
    // IRampColor* children). Two evaluators: EvalRGB blends the children's RGB floats,
    // EvalPacked blends their packed colours (weighting by InnerTime, see the class).
    struct IRampColorRamp : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;                                      // +0x0C 06207ca0
        virtual Genresult DACOM_API CopyFrom(IRampColorRamp* other) = 0;              // +0x10 06207ce0
        virtual int DACOM_API AddKey(float time, IRampColor* child) = 0;              // +0x14 06207e00
        virtual Genresult DACOM_API RemoveKey(int index) = 0;                         // +0x18 06207ea0
        virtual float* DACOM_API EvalRGB(float* out, float outerTime,
                                         float innerTime) = 0;                        // +0x1C 06207ef0
        virtual unsigned long DACOM_API EvalPacked(float outerTime, float innerTime) = 0; // +0x20 06241320
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;            // +0x24 062080f0
        virtual Genresult DACOM_API GetKeyValue(int index, IRampColor** out) = 0;     // +0x28 06208110 AddRefs
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;                 // +0x2C 06208130
        virtual Genresult DACOM_API SetKeyValue(int index, IRampColor* child) = 0;    // +0x30 062083e0
        virtual unsigned long DACOM_API GetMode() = 0;                                // +0x34 06208420
        virtual Genresult DACOM_API SetMode(unsigned long mode) = 0;                  // +0x38 06208430
        virtual int DACOM_API GetKeyCount() = 0;                                      // +0x3C 06208440
        virtual Genresult DACOM_API GetKeyFactoryName(const char** out) = 0;          // +0x40 06209b50
        virtual Genresult DACOM_API Initialize(Aggdesc* desc) = 0;                    // +0x44 06207c90
        virtual Genresult DACOM_API CreateKeyValue(IDAComponent** out) = 0;           // +0x48 06208450
    };

    // FxAnimatedSingle track LoopType (CFXAnimatedSingle::Track::Eval): the low nibble is the
    // behaviour before the first key, the high nibble the behaviour after the last one.
    // Repeat wraps the time, RepeatOffset also adds the first-to-last value difference per
    // wrap, Oscillate mirrors every other wrap, Linear extends the end slope; 0 holds the
    // end value.
    enum AnimatedSingleLoop : unsigned long
    {
        LOOP_BEFORE_MASK = 0xF,
        LOOP_BEFORE_REPEAT = 0x1,
        LOOP_BEFORE_REPEAT_OFFSET = 0x2,
        LOOP_BEFORE_OSCILLATE = 0x3,
        LOOP_BEFORE_LINEAR = 0x4,
        LOOP_AFTER_MASK = 0xF0,
        LOOP_AFTER_REPEAT = 0x10,
        LOOP_AFTER_REPEAT_OFFSET = 0x20,
        LOOP_AFTER_OSCILLATE = 0x30,
        LOOP_AFTER_LINEAR = 0x40
    };

    // IAnimatedTransform::GetChannelFlags: one bit per child ramp (0..2 translate X/Y/Z,
    // 3..5 rotate X/Y/Z, 6..8 scale X/Y/Z), set while the channel is left at its identity
    // value (CFXAnimatedTransform::Evaluate skips the group whose bits are all set).
    enum AnimatedTransformChannel : unsigned long
    {
        CHANNEL_TRANSLATE_MASK = 0x7,
        CHANNEL_ROTATE_MASK = 0x38,
        CHANNEL_SCALE_MASK = 0x1C0,
        CHANNEL_ALL_IDENTITY = 0x1FF
    };

    // FxAnimatedSingle ("1.11_IAnimatedSingle", vtable 0x0624bca0; its abstract base's
    // vtable 0x0624fab0 holds the same bodies with _purecall in the IDAComponent slots).
    // Object 0x10: +4 Weight (the value while no key exists, 1.0f at construction),
    // +8 a lazily allocated key track (FUN_06243280, 0x14 bytes: +0 LoopType, then a
    // std::vector of 16-byte keys {float Value; float Time; float inSlope; float outSlope}
    // sorted by Time), +0xC RefCount. Created by the factory 06243390 (runs Initialize),
    // by FUN_06209ad0 (SetWeight) and inline by FUN_06227c70. The "value triple" the key
    // slots take and return is {Value, inSlope, outSlope}. Slot order is retail's (a
    // verification convention: no retail DLL is loaded); +0x48 is the scalar deleting
    // destructor (06209b10), which Release reaches as `delete this`.
    struct IFxAnimatedSingle : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;                                   // +0x0C 06242ec0
        virtual Genresult DACOM_API CopyFrom(IFxAnimatedSingle* other) = 0;        // +0x10 06242f30
        virtual int DACOM_API GetKeyCount() = 0;                                   // +0x14 06243000
        virtual Genresult DACOM_API SetWeight(float weight) = 0;                   // +0x18 06242fd0
        virtual Genresult DACOM_API GetWeight(float* out) = 0;                     // +0x1C 06242fe0
        virtual int DACOM_API AddKey(float time, const float* value) = 0;          // +0x20 06243030
        virtual Genresult DACOM_API RemoveKey(int index) = 0;                      // +0x24 06243080
        virtual double DACOM_API Eval(float time) = 0;                             // +0x28 062430e0 (ST0)
        virtual Genresult DACOM_API GetKeyTime(int index, float* out) = 0;         // +0x2C 06243100
        virtual Genresult DACOM_API GetKeyValue(int index, float* out) = 0;        // +0x30 06243130
        virtual Genresult DACOM_API SetKeyTime(int index, float time,
                                               int* outNewIndex) = 0;              // +0x34 062431a0
        virtual Genresult DACOM_API SetKeyValue(int index, const float* value) = 0; // +0x38 062431d0
        // "Failed to set non-zero loop type" (FUN_06227a20's FDUMP) names this slot.
        virtual Genresult DACOM_API SetLoopType(unsigned long loopType) = 0;       // +0x3C 06243210
        virtual Genresult DACOM_API GetLoopType(unsigned long* out) = 0;           // +0x40 06243230
        // Recomputes every key's slopes for a mode 0..6 and zeroes LoopType (06246550).
        virtual Genresult DACOM_API ComputeSlopes(unsigned long mode) = 0;         // +0x44 06243260
        // +0x48 in retail is the scalar deleting destructor (06209b10); the port's Release
        // deletes directly, so Initialize sits one slot earlier here.
        virtual Genresult DACOM_API Initialize(Aggdesc* desc) = 0;                 // +0x4C 06242f20
    };

    // IAnimatedTransform (retail vtable 0x0624bbb8, "1.11_IAnimatedTransform"): composes an
    // animated Translate(3)+Rotate(3)+Scale(3) into a 3x4 transform (Out12[0..8] rows,
    // Out12[9..11] translation). The concrete class is CFXAnimatedTransform
    // (alchemy_ramp.h/.cpp). Retail storage: +0x4 PackedModes (3 nibbles, default 0x435),
    // +0x8 ChannelFlags (bit i = channel i still at its default; 0x1FF = IsIdentity),
    // +0xC nine FxAnimatedSingleRamp children ([0..2] Translate X/Y/Z, [3..5] Rotate X/Y/Z
    // in degrees, [6..8] Scale X/Y/Z), defaults DAT_062575e8 = {0,0,0, 0,0,0, 1,1,1}.
    // SetPackedModes does not mask its inputs, as in retail.
    struct IAnimatedTransform : IDAComponent
    {
        virtual Genresult DACOM_API Reset() = 0;                                     // +0x0C
        virtual Genresult DACOM_API CopyFrom(IAnimatedTransform* other) = 0;          // +0x10
        virtual Genresult DACOM_API GetChild(unsigned long index,
                                             IDAComponent** out) = 0;                // +0x14
        virtual Genresult DACOM_API UpdateChannelFlags() = 0;                        // +0x18
        virtual Genresult DACOM_API GetChannelFlags(unsigned long* out) = 0;         // +0x1C
        virtual unsigned char DACOM_API IsIdentity() = 0;                            // +0x20
        virtual Genresult DACOM_API SetPackedModes(unsigned long a, unsigned long b,
                                                   unsigned long c) = 0;             // +0x24
        virtual Genresult DACOM_API GetPackedModes(unsigned long* a, unsigned long* b,
                                                   unsigned long* c) = 0;            // +0x28
        virtual void DACOM_API Evaluate(float timeA, float timeB,
                                        Transform* out) = 0;                        // +0x2C
        // +0x30 LAB_06243690: a shared one-argument "return 0" filler.
        virtual Genresult DACOM_API Slot0x30(unsigned long arg) = 0;
    };

    struct IFxEffect;

} // namespace AlchemyImpl
