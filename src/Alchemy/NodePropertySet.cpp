// The method bodies of the node property sets: FXHashedName, CFXNodePropertySet with the base
// set's property table and protocol, CFXAppearancePropertySet, CAppearanceRampDescriptor and the
// constructors of the particle and mesh appearance sets.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxNode.cpp and ImpFxAppearance.cpp.

#include "GenericFXObjectBase.h"
#include "Appearances.h"

#include "Shared.h"
#include "Ramp.h"

#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Types and helpers local to this file.
    namespace
    {
        // The base set's hashes (.data 0x062572b0 table below).
        const unsigned long NODE_NAME_HASH = 0xEFA8CE01;
        const unsigned long NODE_LIFE_SPAN_HASH = 0xF27FDE7D;
        const unsigned long NODE_TRANSFORM_HASH = 0xE13A59A1;
        const unsigned long APPEARANCE_LOD_CURVE_HASH = 0x0C53B008;

        // The base set's property table, .data 0x062572b0 (walked by FUN_0623f960).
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
            InterfaceType*& m_Slot;
            bool m_Active;

            explicit PointerCleanup(InterfaceType*& inSlot) : m_Slot(inSlot), m_Active(true) {}
            ~PointerCleanup() noexcept(false)
            {
                if (m_Active)
                    ReleaseDescriptorSlot(m_Slot);
            }
            void Dismiss() { m_Active = false; }
            PointerCleanup(const PointerCleanup&) = delete;
            PointerCleanup& operator=(const PointerCleanup&) = delete;
        };
    } // namespace

    // ---- FXHashedName ----

    FXHashedName::FXHashedName() : m_Hash(HashNameCRC(nullptr)), m_Buffer(nullptr), m_Length(0), m_Capacity(0)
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
            delete[] m_Buffer;
            m_BufferReleased = true;
        }
    }

    // FUN_0623f9e0 (= FUN_06209c50). The port's buffer is always owned once allocated,
    // so the owned flag (+0x34 / +0x0c) is implied by Buffer.
    void FXHashedName::Assign(const char* text)
    {
        if (text == nullptr)
        {
            delete[] m_Buffer;
            m_Buffer = nullptr;
            m_Capacity = 0;
            m_Length = 0;
        }
        else if (text != m_Buffer)
        {
            // Reuse only when length < capacity (signed compare).
            m_Length = (unsigned long)std::strlen(text);
            if (!((long)m_Length < (long)m_Capacity))
            {
                delete[] m_Buffer;
                m_Buffer = new char[m_Length + 1];
                m_Capacity = m_Length;
            }
            std::memcpy(m_Buffer, text, m_Length + 1);
        }
        m_Hash = HashNameCRC(m_Buffer);
    }

    // ---- Property sets ----

    // FUN_0623f7b0: +0x48 m_LifeSpan = 3.0f; a new FxAnimatedTransform (operator_new(0x34),
    // vtable 0x0624bbb8) stored with AddRef and its creation reference released, then
    // Reset; last, the name cleared and its CRC taken.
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

    // FUN_06212ec0 and the inlined base teardown in Gravity 062242d0: Node_Name
    // buffer, Transform, ClassName buffer. Release Name storage here so automatic
    // member destruction cannot defer it past Transform; ClassName still unwinds last.
    CFXNodePropertySet::~CFXNodePropertySet() noexcept(false)
    {
        m_Name.ReleaseBuffer();
        ReleaseDescriptorSlot(m_Transform);
    }

    // Outer +0x08 (sphere 0623cde0; the same body per class): the count drops only while
    // non-zero; at zero it is set to 1 around the destructor, then the object is freed.
    unsigned long DACOM_API CFXNodePropertySet::Release()
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        // Retail frees storage only after the virtual destructor returns successfully.
        this->~CFXNodePropertySet();
        ::operator delete(this);
        return 0;
    }

    // Basic 06218670 (table 0x0624ca9c); FxNode's 06240c50 is the same code over
    // 0x0624f8c0. Both tables have offset 0 in every row, so a hit returns this.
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

    // Table 0x0624f8c0: {"1.11_IFxNode", 0}, {"1.11_IDAComponent", 0}.
    const char* CFXNodeOwnPropertySet::PrimaryIID() const
    {
        return Iids::g_FXNode;
    }

    // FUN_0623f8d0.
    Genresult CFXNodePropertySet::Initialize(const Aggdesc* /*Desc*/)
    {
        m_Transform->Reset();
        m_Name.Assign(nullptr);
        return GR_OK;
    }

    // FUN_06243ff0: after FUN_0623f7b0, +0x4c the list's allocator byte (uninitialised),
    // +0x50 a new self-linked 0xc head, +0x54 = 0, then +0x58 an FxRampSingleRamp holding
    // one FxRampSingle key 1.0 at time 0.
    CFXAppearancePropertySet::CFXAppearancePropertySet()
        : m_EffectScaleRamp(nullptr)
    {
        PointerCleanup<INestedSingleRamp> publishedScope(m_EffectScaleRamp);
        CRampSingleRamp* const ramp = new CRampSingleRamp();
        IRampSingle* temporaryChild = nullptr;
        PointerCleanup<IRampSingle> childScope(temporaryChild);
        const float value = 1.0f;
        CRampSingle* const child = new CRampSingle();
        child->SetMode(4);
        child->AddKey(0.0f, &value);
        temporaryChild = child;
        ramp->AddKey(0.0f, child);
        m_EffectScaleRamp = ramp;
        childScope.Dismiss();
        child->Release();
        publishedScope.Dismiss();
    }

    CFXAppearancePropertySet::~CFXAppearancePropertySet()
    {
        ReleaseDescriptorSlot(m_EffectScaleRamp);
    }

    // The billboard builders zero +0x60 (Flags) and +0x64 (m_TextureCRC) and seed the blend
    // pair {5, 2}; each class's builder in Appearances.cpp then builds its ramps.
    CAppearanceRampDescriptor::CAppearanceRampDescriptor()
        : m_Flags(0), m_TextureCRC(0), m_SizeRamp(nullptr), m_ColorRamp(nullptr),
          m_PrimarySizeRamp(nullptr), m_TexFrameRamp(nullptr), m_AxisOverrideRamp(nullptr),
          m_FrameRamp(nullptr), m_CommonTexFrameRamp(nullptr), m_LocalTransform(nullptr)
    {
        m_BlendInfo[0] = D3DBLEND_SRCALPHA;
        m_BlendInfo[1] = D3DBLEND_ONE;
    }

    // The ramps and the transform are smart-pointer members in retail; their teardown
    // releases each one (FUN_0620a010 / FUN_06209ff0 / FUN_0620a030 / FUN_0620a0d0).
    CAppearanceRampDescriptor::~CAppearanceRampDescriptor()
    {
        ReleaseDescriptorSlot(m_SizeRamp);
        ReleaseDescriptorSlot(m_ColorRamp);
        ReleaseDescriptorSlot(m_PrimarySizeRamp);
        ReleaseDescriptorSlot(m_TexFrameRamp);
        ReleaseDescriptorSlot(m_AxisOverrideRamp);
        ReleaseDescriptorSlot(m_FrameRamp);
        ReleaseDescriptorSlot(m_CommonTexFrameRamp);
        ReleaseDescriptorSlot(m_LocalTransform);
    }

    // FUN_0622f550: both names assigned "" (DAT_06257a70) and hashed, +0x9c = 0.
    CFXParticleAppearancePropertySet::CFXParticleAppearancePropertySet() : m_Flags(0)
    {
        m_LifeName.Assign("");
        m_DeathName.Assign("");
    }

    // FUN_06224710: +0x84 a new FxAnimatedTransform stored with AddRef, the creation
    // reference released; no Reset, unlike the base set's.
    CFXMeshAppearancePropertySet::CFXMeshAppearancePropertySet()
        : m_MeshID(0), m_UseParticleTransform(0), m_ParticleTransform(nullptr)
    {
        m_MeshName.Assign("");
        CFXAnimatedTransform* const created = new CFXAnimatedTransform();
        m_ParticleTransform = created;
        m_ParticleTransform->AddRef();
        created->Release();
    }

    CFXMeshAppearancePropertySet::~CFXMeshAppearancePropertySet()
    {
        ReleaseDescriptorSlot(m_ParticleTransform);
    }

    // ---- The base set's property protocol (vtable 0x0624f8d8; FxNode's 0x0624f9e0 has
    // the same bodies at 0x06240590..0x06240800) ----

    // +0x04 06212e60 / +0x08 06212e70 / +0x0c 06209bc0 / +0x10 06209bd0: -8.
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

    // +0x14 FUN_0623faf0 (a dword copy, no x87 load).
    Genresult DACOM_API CFXNodePropertySet::GetPropFloat(unsigned long hash, float* out)
    {
        if (hash != NODE_LIFE_SPAN_HASH)
            return GR_ALE_CREATE_FAIL;
        BitCopy(*out, m_LifeSpan);
        return GR_OK;
    }

    // +0x18 FUN_0623fb20.
    Genresult DACOM_API CFXNodePropertySet::SetPropFloat(unsigned long hash, float value)
    {
        if (hash != NODE_LIFE_SPAN_HASH)
            return GR_ALE_CREATE_FAIL;
        m_LifeSpan = value;
        return GR_OK;
    }

    // +0x1c 06212e80 / +0x20 06212e90: -8.
    Genresult DACOM_API CFXNodePropertySet::GetPropPair(unsigned long /*Hash*/, unsigned long* /*Out2*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXNodePropertySet::SetPropPair(unsigned long /*Hash*/,
                                                const unsigned long* /*In2*/)
    {
        return GR_ALE_CREATE_FAIL;
    }

    // +0x24 06209be0 / +0x28 06209bf0 / +0x2c 06209c00: -8 in every set class.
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

    // +0x30 FUN_0623f9a0.
    Genresult DACOM_API CFXNodePropertySet::GetPropName(unsigned long hash, const char** out)
    {
        if (hash == NODE_NAME_HASH)
        {
            *out = m_Name.m_Buffer;
            return GR_OK;
        }
        if (hash == NODE_CLASS_NAME_HASH)
        {
            *out = m_ClassName.m_Buffer;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // +0x34 FUN_0623f9e0.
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

    // +0x38 06212ea0 / +0x3c 06212eb0 / +0x40 06225930: -8.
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

    // +0x50 FUN_0623fb50.
    Genresult DACOM_API CFXNodePropertySet::GetPropTransform(unsigned long hash, IAnimatedTransform** out)
    {
        if (hash != NODE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_Transform;
        (*out)->AddRef();
        return GR_OK;
    }

    // +0x54 FUN_0623f960: the base table.
    int DACOM_API CFXNodePropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                     void* context)
    {
        return WalkPropertyRows(g_NodePropertyRows, callback, context);
    }

    // The outer +0x0c / +0x10 / +0x14 (FxNode 06240450 / 06240520 / 06240540, basic
    // 062189c0 / 06218a90 / 06218ab0): Node_Name's assignment, buffer and CRC.
    Genresult DACOM_API CFXNodePropertySet::SetInstanceName(const char* text)
    {
        m_Name.Assign(text);
        return GR_OK;
    }

    Genresult DACOM_API CFXNodePropertySet::GetInstanceName(const char** out)
    {
        *out = m_Name.m_Buffer;
        return GR_OK;
    }

    Genresult DACOM_API CFXNodePropertySet::GetInstanceNameHash(unsigned long* out)
    {
        *out = m_Name.m_Hash;
        return GR_OK;
    }

    // FUN_0623f920.
    int CFXNodePropertySet::WalkPropertyRows(const NodePropertyRow* rows,
                                               NodePropertyRowCallback callback, void* context)
    {
        const NodePropertyRow* row = rows;
        while (row->hash != 0)
        {
            const int result = callback(row, context);
            if (result != 0)
                return result;
            row += 1;
        }
        return 0;
    }

    // FUN_06244330.
    Genresult DACOM_API CFXAppearancePropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                        INestedSingleRamp** out)
    {
        if (hash != APPEARANCE_LOD_CURVE_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_EffectScaleRamp;
        (*out)->AddRef();
        return GR_OK;
    }
} // namespace AlchemyImpl
