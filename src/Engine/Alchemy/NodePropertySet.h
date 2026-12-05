// The node property sets: the property kinds and rows, IFxNodePropertySet, FXHashedName
// and the node, own and appearance property sets.
//
// Not standalone: included from AlchemyInternal.h, whose includes and earlier declarations it
// relies on.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"

namespace AlchemyImpl
{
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
        // at 0x06240450..0x06240800). See NodePropertySet.cpp.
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

        // Not GetClassName: <windows.h> defines that name as a macro.
        const FXHashedName& GetNodeClassName() const { return m_ClassName; }
        void AssignNodeClassName(const char* text) { m_ClassName.Assign(text); }
        IAnimatedTransform* GetTransform() const { return m_Transform; }
        float GetLifeSpan() const { return m_LifeSpan; }

    private:
        FXHashedName m_ClassName;      // +0x04: Node_ClassName 0xF54EF296 (read-only)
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
}
