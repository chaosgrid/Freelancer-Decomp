// The method bodies of the node property sets: FXHashedName, CFXNodePropertySet with the base
// set's property table and protocol, CFXAppearancePropertySet, CAppearanceRampDescriptor and the
// constructors of the particle and mesh appearance sets.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxNode.cpp and ImpFxAppearance.cpp.

#include "GenericFXObjectBase.h"

#include "Shared.h"
#include "Ramp.h"

#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Types and helpers local to this file.
    namespace
    {
        // The base set's hashes (the table below); NODE_CLASS_NAME_HASH and NODE_NAME_HASH
        // are in Shared.h.
        const unsigned long NODE_LIFE_SPAN_HASH = 0xF27FDE7D;
        const unsigned long NODE_TRANSFORM_HASH = 0xE13A59A1;
        const unsigned long APPEARANCE_LOD_CURVE_HASH = 0x0C53B008;

        // The base set's property table (walked by EnumerateProps).
        const NodePropertyRow g_NodePropertyRows[] = {
            {"Node_ClassName", NODE_CLASS_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"Node_Name", NODE_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"Node_LifeSpan", NODE_LIFE_SPAN_HASH, FX_PROP_FLOAT, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"Node_Transform", NODE_TRANSFORM_HASH, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };

        template <typename InterfaceType>
        struct PointerCleanup
        {
            InterfaceType*& Slot;
            bool Active;

            explicit PointerCleanup(InterfaceType*& inSlot) : Slot(inSlot), Active(true) {}
            ~PointerCleanup() noexcept(false)
            {
                if (Active)
                    ReleaseDescriptorSlot(Slot);
            }
            void Dismiss() { Active = false; }
            PointerCleanup(const PointerCleanup&) = delete;
            PointerCleanup& operator=(const PointerCleanup&) = delete;
        };
    } // namespace

    // ---- FXHashedName ----

    FXHashedName::FXHashedName() : Hash(HashNameCRC(nullptr)), Buffer(nullptr), Length(0), Capacity(0)
    {
    }

    FXHashedName::~FXHashedName()
    {
        ReleaseBuffer();
    }

    void FXHashedName::ReleaseBuffer()
    {
        // Retail name teardown leaves its pointer and scalar fields untouched before
        // Transform::Release. Only disarm the later automatic member destructor.
        if (!m_BufferReleased)
        {
            delete[] Buffer;
            m_BufferReleased = true;
        }
    }

    // The buffer is always owned once allocated, so the original's owned flag is implied
    // by Buffer.
    // Retail: 0x06209c50
    void FXHashedName::Assign(const char* text)
    {
        if (text == nullptr)
        {
            delete[] Buffer;
            Buffer = nullptr;
            Capacity = 0;
            Length = 0;
        }
        else if (text != Buffer)
        {
            // Reuse only when length < capacity (signed compare).
            Length = (unsigned long)std::strlen(text);
            if (!((long)Length < (long)Capacity))
            {
                delete[] Buffer;
                Buffer = new char[Length + 1];
                Capacity = Length;
            }
            std::memcpy(Buffer, text, Length + 1);
        }
        Hash = HashNameCRC(Buffer);
    }

    // ---- Property sets ----

    // m_LifeSpan = 3.0f; a new CFXAnimatedTransform stored with AddRef and its creation
    // reference released, then Reset; last, the name cleared and its CRC taken.
    // Retail: 0x0623f7b0
    CFXNodePropertySet::CFXNodePropertySet() : m_Transform(nullptr), m_LifeSpan(3.0f), m_RefCount(1)
    {
        MemberCleanup<CFXNodePropertySet> constructionScope(this,
            &CFXNodePropertySet::CleanupFailedConstruction);
        CFXAnimatedTransform* const created = new (std::nothrow) CFXAnimatedTransform();
        m_Transform = created;
        if (m_Transform != nullptr)
            m_Transform->AddRef();
        created->Release();
        m_Transform->Reset();
        m_Name.Assign(nullptr);
        constructionScope.Dismiss();
    }

    void CFXNodePropertySet::CleanupFailedConstruction()
    {
        m_Name.ReleaseBuffer();
        ReleaseDescriptorSlot(m_Transform);
    }

    // Node_Name buffer, transform, class name buffer. The name storage is released here
    // so automatic member destruction cannot defer it past the transform; the class name
    // still unwinds last.
    // Retail: 0x06212ec0
    CFXNodePropertySet::~CFXNodePropertySet() noexcept(false)
    {
        m_Name.ReleaseBuffer();
        ReleaseDescriptorSlot(m_Transform);
    }

    // The same body in every set class: the count drops only while non-zero; at zero it is set to 1 around the destructor, then the object is freed.
    unsigned long DACOM_API CFXNodePropertySet::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        // Retail frees storage only after the virtual destructor returns successfully.
        this->~CFXNodePropertySet();
        ::operator delete(this);
        return 0;
    }

    // The same table walk in every set class; every row's offset is 0, so a hit returns
    // this.
    Genresult DACOM_API CFXNodePropertySet::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, PrimaryIID()) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IFxNodePropertySet*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    const char* CFXNodePropertySet::PrimaryIID() const
    {
        return Iids::g_FXNodePropertySet;
    }

    // FxNode's own set answers to "1.11_IFxNode" and "1.11_IDAComponent".
    const char* CFXNodeOwnPropertySet::PrimaryIID() const
    {
        return Iids::g_FXNode;
    }

    // Retail: 0x0623f8d0
    Genresult CFXNodePropertySet::Initialize(const ComponentDesc* /*Desc*/)
    {
        m_Transform->Reset();
        m_Name.Assign(nullptr);
        return GR_OK;
    }

    // After the base set: an empty list, then EffectScaleRamp, a CRampSingleRamp holding
    // one CRampSingle with the key 1.0 at time 0.
    // Retail: 0x06243ff0
    CFXAppearancePropertySet::CFXAppearancePropertySet()
        : EffectScaleRamp(nullptr)
    {
        PointerCleanup<INestedSingleRamp> publishedScope(EffectScaleRamp);
        CRampSingleRamp* const ramp = new CRampSingleRamp();
        IRampSingle* temporaryChild = nullptr;
        PointerCleanup<IRampSingle> childScope(temporaryChild);
        const float value = 1.0f;
        CRampSingle* const child = new CRampSingle();
        child->SetMode(4);
        child->AddKey(0.0f, &value);
        temporaryChild = child;
        ramp->AddKey(0.0f, child);
        EffectScaleRamp = ramp;
        childScope.Dismiss();
        child->Release();
        publishedScope.Dismiss();
    }

    CFXAppearancePropertySet::~CFXAppearancePropertySet()
    {
        ReleaseDescriptorSlot(EffectScaleRamp);
    }

    // The billboard builders zero Flags and TextureCRC and seed the blend pair
    // {D3DBLEND_SRCALPHA, D3DBLEND_ONE}; each class's builder in FXBillboardAppearance.cpp then builds its ramps.
    CAppearanceRampDescriptor::CAppearanceRampDescriptor()
        : Flags(0), TextureCRC(0), SizeRamp(nullptr), ColorRamp(nullptr),
          PrimarySizeRamp(nullptr), TexFrameRamp(nullptr), AxisOverrideRamp(nullptr),
          FrameRamp(nullptr), CommonTexFrameRamp(nullptr), LocalTransform(nullptr)
    {
        BlendInfo[0] = D3DBLEND_SRCALPHA;
        BlendInfo[1] = D3DBLEND_ONE;
    }

    // The ramps and the transform are smart-pointer members in the original; their
    // teardown releases each one.
    CAppearanceRampDescriptor::~CAppearanceRampDescriptor()
    {
        ReleaseDescriptorSlot(SizeRamp);
        ReleaseDescriptorSlot(ColorRamp);
        ReleaseDescriptorSlot(PrimarySizeRamp);
        ReleaseDescriptorSlot(TexFrameRamp);
        ReleaseDescriptorSlot(AxisOverrideRamp);
        ReleaseDescriptorSlot(FrameRamp);
        ReleaseDescriptorSlot(CommonTexFrameRamp);
        ReleaseDescriptorSlot(LocalTransform);
    }

    // Both names assigned "" and hashed, m_Flags = 0.
    // Retail: 0x0622f550
    CFXParticleAppearancePropertySet::CFXParticleAppearancePropertySet() : m_Flags(0)
    {
        m_LifeName.Assign("");
        m_DeathName.Assign("");
    }

    // ParticleTransform: a new CFXAnimatedTransform stored with AddRef, the creation
    // reference released; no Reset, unlike the base set's.
    // Retail: 0x06224710
    CFXMeshAppearancePropertySet::CFXMeshAppearancePropertySet()
        : MeshID(0), UseParticleTransform(0), ParticleTransform(nullptr)
    {
        MeshName.Assign("");
        CFXAnimatedTransform* const created = new CFXAnimatedTransform();
        ParticleTransform = created;
        ParticleTransform->AddRef();
        created->Release();
    }

    CFXMeshAppearancePropertySet::~CFXMeshAppearancePropertySet()
    {
        ReleaseDescriptorSlot(ParticleTransform);
    }

    // ---- The base set's property protocol (FxNode's own set has the same bodies) ----

    // GR_ALE_CREATE_FAIL: the base set has no bool or int property.
    Genresult DACOM_API CFXNodePropertySet::GetPropBool(unsigned long /*Hash*/, unsigned char* /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::SetPropBool(unsigned long /*Hash*/, unsigned char /*Value*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropInt(unsigned long /*Hash*/, unsigned long* /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::SetPropInt(unsigned long /*Hash*/, unsigned long /*Value*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    // A bit copy, no x87 load.
    // Retail: 0x0623faf0
    Genresult DACOM_API CFXNodePropertySet::GetPropFloat(unsigned long hash, float* out)
    {
        if (hash != NODE_LIFE_SPAN_HASH)
            return GR_ALE_CREATE_FAIL;
        BitCopy(*out, m_LifeSpan);
        return GR_OK;
    }

    // Retail: 0x0623fb20
    Genresult DACOM_API CFXNodePropertySet::SetPropFloat(unsigned long hash, float value)
    {
        if (hash != NODE_LIFE_SPAN_HASH)
            return GR_ALE_CREATE_FAIL;
        m_LifeSpan = value;
        return GR_OK;
    }

    // GR_ALE_CREATE_FAIL: the base set has no pair property.
    Genresult DACOM_API CFXNodePropertySet::GetPropPair(unsigned long /*Hash*/, unsigned long* /*Out2*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::SetPropPair(unsigned long /*Hash*/,
                                                const unsigned long* /*In2*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    // GR_ALE_CREATE_FAIL in every set class.
    Genresult DACOM_API CFXNodePropertySet::GetPropColorRamp(unsigned long /*Hash*/, IRampColor** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropSingleRamp(unsigned long /*Hash*/,
                                                      IRampSingle** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropAnimatedSingle(unsigned long /*Hash*/,
                                                          IFxAnimatedSingle** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x0623f9a0
    Genresult DACOM_API CFXNodePropertySet::GetPropName(unsigned long hash, const char** out)
    {
        if (hash == NODE_NAME_HASH)
        {
            *out = m_Name.Buffer;
            return GR_OK;
        }
        if (hash == NODE_CLASS_NAME_HASH)
        {
            *out = m_ClassName.Buffer;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x0623f9e0
    Genresult DACOM_API CFXNodePropertySet::SetPropName(unsigned long hash, const char* text)
    {
        if (hash == NODE_NAME_HASH)
        {
            m_Name.Assign(text);
            return GR_OK;
        }
        if (hash == NODE_CLASS_NAME_HASH)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_ImpFXNodeCppPath, 0x65,
                  "You can't set class name!!\n");
            return GR_GENERIC;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // GR_ALE_CREATE_FAIL: the base set has no nested ramp.
    Genresult DACOM_API CFXNodePropertySet::GetPropColorRampRamp(unsigned long /*Hash*/,
                                                         IRampColorRamp** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropSingleRampRamp(unsigned long /*Hash*/,
                                                          INestedSingleRamp** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::GetPropAnimatedSingleRamp(unsigned long /*Hash*/,
                                                              INestedSingleRamp** /*Out*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x0623fb50
    Genresult DACOM_API CFXNodePropertySet::GetPropTransform(unsigned long hash, IAnimatedTransform** out)
    {
        if (hash != NODE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_Transform;
        (*out)->AddRef();
        return GR_OK;
    }

    // The base table.
    // Retail: 0x0623f960
    int DACOM_API CFXNodePropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                     void* context)
    {
        return WalkPropertyRows(g_NodePropertyRows, callback, context);
    }

    // Node_Name's assignment, buffer and CRC.
    Genresult DACOM_API CFXNodePropertySet::SetInstanceName(const char* text)
    {
        m_Name.Assign(text);
        return GR_OK;
    }

    Genresult DACOM_API CFXNodePropertySet::GetInstanceName(const char** out)
    {
        *out = m_Name.Buffer;
        return GR_OK;
    }

    Genresult DACOM_API CFXNodePropertySet::GetInstanceNameHash(unsigned long* out)
    {
        *out = m_Name.Hash;
        return GR_OK;
    }

    // Retail: 0x0623f920
    int CFXNodePropertySet::WalkPropertyRows(const NodePropertyRow* rows,
                                               NodePropertyRowCallback callback, void* context)
    {
        const NodePropertyRow* row = rows;
        while (row->Hash != 0)
        {
            const int result = callback(row, context);
            if (result != 0)
                return result;
            row += 1;
        }
        return 0;
    }

    // Retail: 0x06244330
    Genresult DACOM_API CFXAppearancePropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                        INestedSingleRamp** out)
    {
        if (hash != APPEARANCE_LOD_CURVE_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = EffectScaleRamp;
        (*out)->AddRef();
        return GR_OK;
    }
} // namespace AlchemyImpl
