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
    // A node's authored properties live in a separate refcounted object, the property set
    // ("descriptor"). Every node class has its own set class, created by the node's
    // CreatePropertySet, which InitializeFromFactory calls on every factory creation. The
    // clone base (InitNodeFromArchetype) copies the pointer, so the archetype and all its
    // clones share ONE set. The .ale reader writes into it, the per-frame updates read
    // from it.
    //
    // IFxNodePropertySet is the property protocol: typed get / set pairs keyed by the
    // property hash, the instance name, and an enumeration of the class's property table.
    // Every accessor returns GR_OK on a hash it owns and GR_ALE_CREATE_FAIL on any other.
    // The set's Initialize is called only by the set factories (the live
    // "FxNodePropertySet" one). GetPropertySet hands the set out AddRef'd, and the .ale
    // reader / writer call the protocol through it.
    //
    // The original splits each set into an outer COM object and an inner set; here there
    // is one C++ object per set (CFXNodePropertySet and its derived classes, one per
    // original set class): the interface is its IFxNodePropertySet base, the inner bodies
    // are its virtual overrides, the data its members.

    // The kind of a node property (NodePropertyRow::Kind), which is also the type word of a
    // property in an ALE node-library stream (ReadNodeLibProperties, WriteNodeLibProperties):
    // the getter / setter pair of IFxNodePropertySet it selects is in the name.
    // FX_PROP_SINGLE_RAMP..FX_PROP_ANIMATED_SINGLE are also the stream's version 1.0
    // spellings of FX_PROP_SINGLE_RAMP_RAMP..FX_PROP_ANIMATED_SINGLE_RAMP (RemapNodeLibKind).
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

    // One row of a property-set table (name, hash, kind, min, max).
    // Declared ahead of the interface, which enumerates rows.
    struct NodePropertyRow;

    // The enumeration callback: a non-zero return stops the walk and is what the walk
    // returns.
    typedef int (*NodePropertyRowCallback)(const NodePropertyRow* row, void* context);

    // "1.11_IFxNodePropertySet". Private to alchemy.dll: nothing outside it names the
    // interface.
    struct IFxNodePropertySet : IDAComponent
    {
        virtual Genresult DACOM_API SetInstanceName(const char* name) = 0;
        virtual Genresult DACOM_API GetInstanceName(const char** out) = 0;
        // The Node_Name CRC.
        virtual Genresult DACOM_API GetInstanceNameHash(unsigned long* out) = 0;
        // FX_PROP_TRANSFORM, the transform AddRef'd.
        virtual Genresult DACOM_API GetPropTransform(unsigned long hash,
                                                     IAnimatedTransform** out) = 0;
        virtual Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) = 0;
        virtual Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) = 0;
        virtual Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) = 0;
        virtual Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) = 0;
        virtual Genresult DACOM_API GetPropFloat(unsigned long hash, float* out) = 0;
        virtual Genresult DACOM_API SetPropFloat(unsigned long hash, float value) = 0;
        virtual Genresult DACOM_API GetPropPair(unsigned long hash, unsigned long* out2) = 0;
        virtual Genresult DACOM_API SetPropPair(unsigned long hash,
                                                const unsigned long* in2) = 0;
        // FX_PROP_COLOR_RAMP / FX_PROP_SINGLE_RAMP / FX_PROP_ANIMATED_SINGLE:
        // GR_ALE_CREATE_FAIL in every set class.
        virtual Genresult DACOM_API GetPropColorRamp(unsigned long hash, IRampColor** out) = 0;
        virtual Genresult DACOM_API GetPropSingleRamp(unsigned long hash, IRampSingle** out) = 0;
        virtual Genresult DACOM_API GetPropAnimatedSingle(unsigned long hash,
                                                          IFxAnimatedSingle** out) = 0;
        virtual Genresult DACOM_API GetPropName(unsigned long hash, const char** out) = 0;
        virtual Genresult DACOM_API SetPropName(unsigned long hash, const char* name) = 0;
        // FX_PROP_COLOR_RAMP_RAMP / FX_PROP_SINGLE_RAMP_RAMP / FX_PROP_ANIMATED_SINGLE_RAMP:
        // the set's own ramp AddRef'd into *out (the reader Resets it and fills it in place).
        virtual Genresult DACOM_API GetPropColorRampRamp(unsigned long hash,
                                                         IRampColorRamp** out) = 0;
        virtual Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                          INestedSingleRamp** out) = 0;
        virtual Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                              INestedSingleRamp** out) = 0;
        // The class's rows, base table first.
        virtual int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) = 0;
    };

    // One row of a property-set table (name, hash, kind, min, max). Each class appends its
    // own table to the base set's. Minimum / Maximum are authoring bounds, not defaults.
    struct NodePropertyRow
    {
        const char* Name;
        unsigned long Hash;
        unsigned long Kind;
        float Minimum;
        float Maximum;
    };

    // The unbounded row limit the tables hold (FLT_MAX; its negation for signed rows).
    const float NODE_PROPERTY_ROW_MAX = 3.40282347e+38f;

    // A string with its name CRC: the set's Node_ClassName and Node_Name, the particle
    // set's life / death names, the mesh set's mesh name. In Assign, length == capacity
    // reallocates, and every path ends with Hash = HashNameCRC(Buffer).
    struct FXHashedName
    {
        unsigned long Hash;
        char* Buffer;
        unsigned long Length;
        unsigned long Capacity;

        FXHashedName();
        ~FXHashedName();
        void Assign(const char* text);
        void ReleaseBuffer();

    private:
        bool m_BufferReleased = false;

        FXHashedName(const FXHashedName&) = delete;
        FXHashedName& operator=(const FXHashedName&) = delete;
    };

    // The base set. The beam field's set is this class as it stands; FxNode's own set is
    // CFXNodeOwnPropertySet below.
    class CFXNodePropertySet : public IFxNodePropertySet
    {
    public:
        CFXNodePropertySet();
        virtual ~CFXNodePropertySet() noexcept(false);

        // The table QueryInterface every set class has. The tables hold the class's IID
        // (PrimaryIID) then "1.11_IDAComponent", all at offset 0.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        // Release decrements only while non-zero and destroys at 0.
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        // The base set's bodies. See NodePropertySet.cpp.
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

        // The descriptor is not read: transform Reset, Node_Name emptied. Called by the set
        // factories only.
        virtual Genresult Initialize(const ComponentDesc* desc);

        // Not GetClassName: <windows.h> defines that name as a macro.
        const FXHashedName& GetNodeClassName() const { return m_ClassName; }
        void AssignNodeClassName(const char* text) { m_ClassName.Assign(text); }
        IAnimatedTransform* GetTransform() const { return m_Transform; }
        float GetLifeSpan() const { return m_LifeSpan; }

    private:
        FXHashedName m_ClassName;      // Node_ClassName (read-only)
        IAnimatedTransform* m_Transform; // Node_Transform
        FXHashedName m_Name;            // Node_Name
        float m_LifeSpan;                // Node_LifeSpan, 3.0f at construction

    protected:
        // The first IID of the class's QI table: "1.11_IFxNodePropertySet" in every set
        // class but FxNode's own.
        virtual const char* PrimaryIID() const;

        // Stops at the row whose hash is 0 or at the first non-zero result. EnumerateProps is
        // the same walk over the base table.
        static int WalkPropertyRows(const NodePropertyRow* rows, NodePropertyRowCallback callback,
                                    void* context);

    private:
        unsigned long m_RefCount;

        void CleanupFailedConstruction();
        CFXNodePropertySet(const CFXNodePropertySet&) = delete;
        CFXNodePropertySet& operator=(const CFXNodePropertySet&) = delete;
    };

    // FxNode's own set: created by CFXNode::CreatePropertySet and by the
    // "FxNodePropertySet" factory. Its bodies are the base set's; its QueryInterface
    // answers to "1.11_IFxNode" and "1.11_IDAComponent" -- a set that does not answer to
    // "1.11_IFxNodePropertySet", as in the original.
    class CFXNodeOwnPropertySet final : public CFXNodePropertySet
    {
    protected:
        const char* PrimaryIID() const override;
    };

    // The appearance base set, under all eight appearance sets: an empty list and
    // Appearance_LODCurve, a CRampSingleRamp with one CRampSingle key 1.0, handed out by
    // GetPropSingleRampRamp.
    class CFXAppearancePropertySet : public CFXNodePropertySet
    {
    public:
        CFXAppearancePropertySet();
        ~CFXAppearancePropertySet() override;

        // Appearance_LODCurve. Every appearance set's FX_PROP_SINGLE_RAMP_RAMP getter ends
        // here. The appearance set's EnumerateProps is the base walk, so it is not
        // overridden.
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;

        // The original also holds a list here that nothing in alchemy.dll populates or
        // reads; it is left out.
        INestedSingleRamp* EffectScaleRamp; // Appearance_LODCurve
    };
}
