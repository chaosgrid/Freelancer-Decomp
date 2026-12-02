// The method bodies of CGenericFXObjectBase (shared COM and tree machinery, the property sets
// and the base set's protocol) and the trivial FxNode leaf. The field, emitter and appearance
// leaves are in alchemy_fields.cpp, alchemy_emitters.cpp and alchemy_appearances.cpp.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxNode.cpp, ImpFxTexInfo.cpp and ImpFxAppearance.cpp.

#include "alchemy_genericfx.h"
#include "Port/BitCast.h"

#include "alchemy_common.h"
#include "alchemy_ramp.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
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

        // DAT_062573a8 / DAT_06257368 / DAT_062573c4 (ImpFxNode.cpp).
        const char g_ImpFXNodeCppPath[] =
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ALIL\\ImpFxNode.cpp";

        CI3DMathEngine* NodeTransformMath()
        {
            return Shared3DMath();
        }

#pragma optimize("", off)
#pragma float_control(except, on, push)
        // FUN_06234ab0: divide before the raw copies, store its float result last.
        __declspec(noinline) void InitializeListParticle(PooledParticle& particle,
            CGenericFXObjectBase* owner, const float* six, const float& age, const float& duration)
        {
            const double reciprocal = 1.0 / (double)duration;
            std::memcpy(&particle.pos.x, six, sizeof(float) * 6);
            particle.age = age;
            particle.appearance = owner;
            particle.duration = duration;
            particle.invDuration = (float)reciprocal;
        }
#pragma float_control(pop)
#pragma optimize("", on)

        // FUN_062443b0's by-value COM argument, including its EH unwind release.
        struct ScopedFieldReference
        {
            explicit ScopedFieldReference(IDAComponent* fieldIn) : field(fieldIn)
            {
                if (field != nullptr)
                    field->AddRef();
            }
            ~ScopedFieldReference()
            {
                if (field != nullptr)
                    field->Release();
            }

            ScopedFieldReference(const ScopedFieldReference&) = delete;
            ScopedFieldReference& operator=(const ScopedFieldReference&) = delete;
            IDAComponent* field;
        };

        template <typename OwnerType>
        struct MemberCleanup
        {
            OwnerType* m_Owner;
            void (OwnerType::*m_Action)();
            bool m_Active;

            MemberCleanup(OwnerType* inOwner, void (OwnerType::*inAction)())
                : m_Owner(inOwner), m_Action(inAction), m_Active(true) {}
            ~MemberCleanup() noexcept(false)
            {
                if (m_Active)
                    (m_Owner->*m_Action)();
            }
            void Dismiss() { m_Active = false; }
            MemberCleanup(const MemberCleanup&) = delete;
            MemberCleanup& operator=(const MemberCleanup&) = delete;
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
        if (m_RefCount != 0)
            --m_RefCount;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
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
    // pair {5, 2}; each class's builder in alchemy_appearances.cpp then builds its ramps.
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

    // ---- CGenericFXObjectBase ----

    CGenericFXObjectBase::CGenericFXObjectBase(const char* primaryIID, const char* factoryName)
        : m_RefCount(1),
          // Node base init FUN_0623fb80.
          m_NodeFlags(0), m_PrimaryIID(primaryIID), m_FactoryName(factoryName),
          m_PropertySet(nullptr),
          m_AssociatedAppearance(nullptr),
          m_AssociatedFields(nullptr), m_FieldCount(0), m_FieldCapacity(0),
          m_AttachParent(nullptr), m_FirstChild(nullptr), m_PrevSibling(nullptr),
          m_NextSibling(nullptr), m_LiveInstanceCount(0),
          m_LODInput(1.0f), m_IsAppearanceNode(0), m_IsEmitterNode(0), m_IsFieldNode(0),
          // Appearance init FUN_06244360: node+0xb0 = 0.
          m_EmitterRefCount(0),
          m_InstanceListHead(nullptr), m_InstanceListTail(nullptr),
          m_Age(0.0f), m_Duration(100.0f), m_AppearanceOuterTime(0.0f),
          m_Descriptor(nullptr)
    {
        // +0x1c (raw) and +0x4c (composed) both start as identity.
        float* const localWords = reinterpret_cast<float*>(&m_NodeLocalXform);
        float* const worldWords = reinterpret_cast<float*>(&m_NodeWorldXform);
        unsigned long index = 0;
        for (index = 0; index < 12; ++index)
        {
            const float value = (index == 0 || index == 4 || index == 8) ? 1.0f : 0.0f;
            localWords[index] = value;
            worldWords[index] = value;
        }
        // Retail sets the appearance tag (+0x94) in the shared appearance init FUN_06244360
        // and the field tag (+0x96) in each of the seven field constructors. The port has
        // no appearance or field base class, so the tag follows the primary interface
        // here; the emitter tag (+0x95) is set by CFXEmitterBase.
        if (Iids::EqualNoNullTest(m_PrimaryIID, Iids::g_FXAppearance))
            m_IsAppearanceNode = 1;
        if (Iids::EqualNoNullTest(m_PrimaryIID, Iids::g_FXField))
            m_IsFieldNode = 1;
    }

    namespace
    {
        // DAT_06255804: the name every texture key carries.
        const char g_TexInfoKeyName[] = "???";
        // DAT_06257698 / DAT_062576dc.
        const char g_TexInfoCppPath[] =
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ALIL\\ImpFxTexInfo.cpp";
        const char g_TexInfoResolveFailFmt[] = "couldnt get effect texture %s";

        ITextureLibrary2* TexInfoLibrary()
        {
            return g_TextureLibrary;
        }

        // FUN_06244f60 (cdecl): _vsnprintf(Buffer, 0x2000, Format, args); returns Buffer.
        // Retail's MSVCRT _vsnprintf leaves the buffer unterminated on truncation; the
        // one caller formats "???" into a 30-character message, far below 0x2000.
        char* FormatTexInfoMessage(char* buffer, const char* format, ...)
        {
            va_list args;
            va_start(args, format);
            _vsnprintf(buffer, 0x2000, format, args);
            va_end(args);
            return buffer;
        }
    } // namespace

    // FUN_06244b20.
    FXTextureWrapper::FXTextureWrapper()
        : m_TexCRC(0), m_Handle(-1), m_FrameCount(0), m_Flags(0)
    {
        m_Frame[0] = 0.0f;
        m_Frame[1] = 0.0f;
        m_Frame[2] = 0.0f;
        m_Frame[3] = 0.0f;
        m_Frame[4] = 0.0f;
    }

    // FUN_06244b50 (DAT_06257bbc = g_TextureLibrary).
    void FXTextureWrapper::ReleaseHandle()
    {
        if (m_Handle != -1 && g_TextureLibrary != nullptr)
        {
            TexInfoLibrary()->DecRefByID(m_Handle);
            m_Handle = -1;
        }
        m_TexCRC = 0;
    }

    // FUN_06244b80 (returns 0): FUN_06244b50 inlined.
    void FXTextureWrapper::SetTexture(const FXTextureKey* key)
    {
        if (m_TexCRC == key->crc)
            return;
        if (m_Handle != -1 && g_TextureLibrary != nullptr)
        {
            TexInfoLibrary()->DecRefByID(m_Handle);
            m_Handle = -1;
        }
        m_TexCRC = 0;
        m_TexCRC = key->crc;
    }

    // FUN_06244df0. Unlike ReleaseHandle, retail does not test the library for null here.
    void FXTextureWrapper::Resolve()
    {
        int id = -1;
        if (m_Handle != -1)
            return;
        if (m_TexCRC == 0)
            return;
        FXTextureKey key;
        key.crc = m_TexCRC;
        key.name = g_TexInfoKeyName;
        void* record = nullptr;
        if (TexInfoLibrary()->FindTextureByCRC(&key, &record) < 0)
        {
            char message[0x2000];
            g_Fdump(FDUMP_WARNING, g_FdumpWarningFmt, g_TexInfoCppPath, 0x63,
                  FormatTexInfoMessage(message, g_TexInfoResolveFailFmt, g_TexInfoKeyName));
            return;
        }
        TexInfoLibrary()->CreatePlaybackGroup(record, &id);
        TexInfoLibrary()->GetFrameCount(record, &m_FrameCount);
        TexInfoLibrary()->ReleaseTextureRecord(record);
        m_Handle = id;
        m_Frame[0] = 0.0f;
        TexInfoLibrary()->SetWrapMode(id, TEXTURE_WRAP_CLAMP);
        TexInfoLibrary()->GetFrame(m_Handle, TEXTURE_FRAME_CURRENT, reinterpret_cast<unsigned long*>(m_Frame));
    }

    // FUN_06244f30.
    void FXTextureWrapper::LookupFrame(int frameIndex, float* out)
    {
        if (m_Handle == -1)
            return;
        TexInfoLibrary()->GetFrame(m_Handle, frameIndex, reinterpret_cast<unsigned long*>(out));
    }

    CGenericFXObjectBase::~CGenericFXObjectBase() noexcept(false)
    {
        if (NameEqual(m_FactoryName, "FxRectAppearance"))
        {
            DestroyListAppearance(&g_PoolRect);
            return;
        }
        if (NameEqual(m_FactoryName, "FxBasicAppearance"))
        {
            DestroyListAppearance(&g_PoolBasic);
            return;
        }
        // FUN_06219070: the first action is to erase the particle list at +0xd8/+0xdc
        // (FUN_062184c0), fetching each node's next pointer before FUN_06217ae0 unlinks it,
        // drops the live count and frees it to the pool (FUN_0623ecf0 = AppearancePool::FreeItem).
        // Particles that aged out earlier were already freed by IntegratePool and are no
        // longer on the list.
        if (m_InstanceListHead != nullptr)
        {
            AppearancePool* instancePool = PoolForAppearanceFactory(m_FactoryName);
            PooledParticle* node = m_InstanceListHead;
            while (node != nullptr)
            {
                PooledParticle* next = node->next;
                if (instancePool == &g_PoolRect || instancePool == &g_PoolPerp)
                {
                    next = EraseListParticle(instancePool, node);
                }
                else
                {
                    UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, node);
                    if (m_LiveInstanceCount != 0)
                        --m_LiveInstanceCount;
                    ReleaseAppearancePoolItem(instancePool, node);
                }
                node = next;
            }
        }
        // Texture wrapper (+0xb4) released after the list and before the field array
        // (+0x9c/+0xa0).
        m_Texture.ReleaseHandle();
        if (m_AssociatedAppearance != nullptr)
            m_AssociatedAppearance->Release();
        ReleaseAssociatedFields();
        // The node-base destructor releases +0x7c, the set's outer: the set dies with its
        // last node (archetype and clones share it).
        m_Descriptor = nullptr;
        ReleaseDescriptorSlot(m_PropertySet);
    }

    // CFLBeamField's set creator FUN_06244fb0: a base set (FUN_0623f7b0) under the field
    // vtables 0x0624fda8 / 0x0624fcf0, whose QI answers "1.11_IFxNodePropertySet". Every
    // other node class overrides this.
    void CGenericFXObjectBase::CreatePropertySet()
    {
        AdoptPropertySet(new CFXNodePropertySet());
    }

    // FxNode's set creator FUN_0623ff00 (node vtable 0x0624f930 slot +0x48): the same base
    // set under FxNode's vtables 0x0624f9e0 / 0x0624f980.
    void CFXNode::CreatePropertySet()
    {
        AdoptPropertySet(new (std::nothrow) CFXNodeOwnPropertySet());
    }

    // The tail every creator shares (inlined in FxNode's and sphere's creators): Release
    // the old +0x7c, store the new one with AddRef, Release the creation reference, cache
    // the set.
    void CGenericFXObjectBase::AdoptPropertySet(CFXNodePropertySet* set)
    {
        if (m_PropertySet != set)
        {
            if (m_PropertySet != nullptr)
                m_PropertySet->Release();
            m_PropertySet = set;
            if (m_PropertySet != nullptr)
                m_PropertySet->AddRef();
        }
        set->Release();
        OnPropertySetChanged();
    }

    void CGenericFXObjectBase::OnPropertySetChanged()
    {
    }

    // FUN_0623fde0, called by every node factory right after construction (a non-zero
    // result destroys the node). Node slot +0x48 creates the set.
    Genresult CGenericFXObjectBase::InitializeFromFactory(const AggDesc8* desc)
    {
        CreatePropertySet();
        if (desc == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_ImpFXNodeCppPath, 0xb3,
                  "you should set DACOMDESC for create FxNode\n");
        }
        else
        {
            m_PropertySet->m_ClassName.Assign(desc->nameAt4);
        }
        BitCopy(m_Duration, m_PropertySet->m_LifeSpan); // a dword move, as retail
        return GR_OK;
    }

    // Every node class's outer QI is the same table walk (e.g. Gravity 06223bb0 over
    // 0624dcd8 {"1.11_IFxField", 0}, {"1.11_IFxNode", 0}, {"1.11_IDAComponent", 0}).
    // Retail does not test Out for null.
    Genresult DACOM_API CGenericFXObjectBase::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, m_PrimaryIID) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent) ||
            Iids::EqualNoNullTest(iid, Iids::g_FXNode))
        {
            AddRef();
            *out = static_cast<IGenericFx*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CGenericFXObjectBase::Release()
    {
        // FUN_0623a190 / FUN_0623cce0 / FUN_0623dc80: conditional decrement,
        // store 1 at zero, destroy, then free storage only on successful return.
        if (m_RefCount != 0)
            --m_RefCount;
        const unsigned long next = m_RefCount;
        if (next != 0)
            return next;

        m_RefCount = 1;
        this->~CGenericFXObjectBase();
        ::operator delete(this);
        return 0;
    }

    // FUN_06240180: TickLifetime through the object's own vtable (+0x44).
    Genresult DACOM_API CGenericFXObjectBase::UpdateNode(float dt)
    {
        TickLifetime(dt);
        return GR_OK;
    }

    // FUN_062400b0: index 0 -> world (+0x4c), 1 -> local (+0x1c).
    Genresult DACOM_API CGenericFXObjectBase::GetNodeTransform(unsigned long index,
                                                               Transform** outSlot)
    {
        if (index == 0)
        {
            *outSlot = &m_NodeWorldXform;
            return GR_OK;
        }
        if (index == 1)
        {
            *outSlot = &m_NodeLocalXform;
            return GR_OK;
        }
        return GR_INVALID_PARMS;
    }

    // FUN_062400f0.
    Genresult DACOM_API CGenericFXObjectBase::SetNodeTransform(unsigned long index,
                                                               const Transform* source)
    {
        if (index == 0)
        {
            m_NodeWorldXform = *source;
            m_NodeFlags |= NODE_FLAG_WORLD_XFORM_SET;
            return GR_OK;
        }
        if (index == 1)
        {
            m_NodeLocalXform = *source;
            m_NodeFlags |= NODE_FLAG_LOCAL_XFORM_SET;
            return GR_OK;
        }
        return GR_INVALID_PARMS;
    }

    // FUN_062401a0. The first argument is never read; every branch takes the parent from
    // the second. anim = [[this+0x80]+0x24]; Mul is CI3DMathEngine +0x1c (DAT_06257bd0,
    // cached independently).
    //   flag 0x8 set                  -> clear it, keep the world transform set from outside.
    //   flag 0x4 clear, 0x2 or ident. -> raw = identity, world = *Parent.
    //   flag 0x4 clear, animated      -> raw = Evaluate(...), world = Mul(Parent, raw).
    //   flag 0x4 set,   0x2 or ident. -> world = Mul(Parent, raw).
    //   flag 0x4 set,   animated      -> world = Mul(Mul(Parent, raw), Evaluate(...)).
    // The IsIdentity call (anim+0x20) is skipped when flag 0x2 is set, as in retail.
    Genresult DACOM_API CGenericFXObjectBase::ComposeNodeTransform(void* /*Unused*/,
                                                                   const Transform* parent)
    {
        const unsigned long flags = m_NodeFlags;
        if ((flags & NODE_FLAG_WORLD_XFORM_SET) != 0)
        {
            m_NodeFlags = flags & ~(unsigned long)NODE_FLAG_WORLD_XFORM_SET;
            return GR_OK;
        }

        const bool skipAnim = (flags & NODE_FLAG_SKIP_NODE_ANIM) != 0 || FindNodeAnimatedTransform()->IsIdentity() != 0;

        if ((flags & NODE_FLAG_LOCAL_XFORM_SET) == 0)
        {
            if (skipAnim)
            {
                unsigned long index = 0;
                for (index = 0; index < 12; ++index)
                    reinterpret_cast<float*>(&m_NodeLocalXform)[index] =
                        (index == 0 || index == 4 || index == 8) ? 1.0f : 0.0f;
                m_NodeWorldXform = *parent;
                return GR_OK;
            }
            IAnimatedTransform* const anim = FindNodeAnimatedTransform();
            anim->Evaluate(m_AppearanceOuterTime, m_Age, &m_NodeLocalXform);
            Transform composed;
            NodeTransformMath()->MulTransform(composed, *parent,
                                              m_NodeLocalXform);
            m_NodeWorldXform = composed;
            return GR_OK;
        }

        if (skipAnim)
        {
            Transform composed;
            NodeTransformMath()->MulTransform(composed, *parent,
                                              m_NodeLocalXform);
            m_NodeWorldXform = composed;
            return GR_OK;
        }

        Transform local = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f), { 0.0f, 0.0f, 0.0f } };
        IAnimatedTransform* const anim = FindNodeAnimatedTransform();
        anim->Evaluate(m_AppearanceOuterTime, m_Age, &local);
        Transform composed;
        NodeTransformMath()->MulTransform(composed, *parent,
                                          m_NodeLocalXform);
        m_NodeWorldXform = composed;
        NodeTransformMath()->MulTransform(composed, m_NodeWorldXform,
                                          local);
        m_NodeWorldXform = composed;
        return GR_OK;
    }

    // FUN_0623ffb0: *Out12 = inverse(Other world) * this world.
    Genresult CGenericFXObjectBase::ComputeRelativeTransform(IDAComponent* other, Transform* out)
    {
        Transform* otherWorld = nullptr;
        AsFXNode(other)->GetNodeTransform(0, &otherWorld);
        Transform inverse;
        float w;
        NodeTransformMath()->GeneralInverse(inverse, w,
                                            *otherWorld); // +0x5C
        Transform rel;
        NodeTransformMath()->MulTransform(rel,
                                          inverse,
                                          m_NodeWorldXform); // +0x1C
        *out = rel;
        return GR_OK;
    }

    // FUN_0623fc30. The appearance clone ctors then copy the set cache (basic
    // FUN_06215d80), which OnPropertySetChanged does here.
    void CGenericFXObjectBase::InitNodeFromArchetype(CGenericFXObjectBase* archetype)
    {
        // Retail copies the float's bits without an x87 load/store.
        BitCopy(m_Duration, archetype->m_PropertySet->m_LifeSpan);
        if (m_PropertySet != nullptr)
        {
            m_PropertySet->Release();
            m_PropertySet = nullptr;
        }
        // Retail reloads the archetype's reference after the Release callback.
        m_PropertySet = archetype->m_PropertySet;
        if (m_PropertySet != nullptr)
            m_PropertySet->AddRef();
        OnPropertySetChanged();
    }

    // FUN_06244120: FUN_0623fc30, the appearance set cache +0xa8 (the same set as +0x80)
    // copied, then the field vector +0x98 assigned.
    void CGenericFXObjectBase::InitAppearanceFromArchetype(CGenericFXObjectBase* archetype)
    {
        InitNodeFromArchetype(archetype);
        CopyAssociatedFieldsFrom(archetype);
    }

    // FUN_0623fc90: operator_new(0xa0), FxNode's constructor (vtables 0x0624b190 /
    // 0x0624b230) and FUN_0623fc30, both inlined.
    Genresult DACOM_API CFXNode::CloneNode(IDAComponent** out)
    {
        CFXNode* const node = new CFXNode(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // LAB_06240150: the lifetime bit is set only when Age > Duration (equal skips).
    Genresult DACOM_API CGenericFXObjectBase::TickLifetime(float dt)
    {
        m_Age += dt;
        if (m_Age > m_Duration)
        {
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        }
        return GR_OK;
    }

    Genresult DACOM_API CGenericFXObjectBase::EmitOne(const float* six, float age,
                                                        float duration)
    {
        AppearancePool* pool = PoolForAppearanceFactory(m_FactoryName);
        if (pool == nullptr || six == nullptr || duration == 0.0f)
            return GR_GENERIC;
        void* poolItem = EmitOneParticle(pool, this, six, age, duration);
        if (poolItem == nullptr)
            return GR_GENERIC;
        // Link onto this instance's list (+0xd8/+0xdc), which retail FUN_06215f40 does
        // inline; EmitOneParticle (alchemy_common.cpp) only sees an opaque owner.
        PooledParticle* particle = static_cast<PooledParticle*>(poolItem);
        AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        ++m_LiveInstanceCount;
        return GR_OK;
    }

    Genresult DACOM_API CGenericFXObjectBase::GetLiveInstanceCount(unsigned long* out)
    {
        *out = ResolveLiveInstanceCount();
        return GR_OK;
    }

    // No retail slot: emitters, fields and FxNode have no +0xD0/+0xD4 (their outer vtables
    // end at +0xA0), and no caller reaches these bodies. Each of the eight appearances has
    // its own pair (basic LAB_06219520 / LAB_06219540).
    Genresult DACOM_API CGenericFXObjectBase::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    Genresult DACOM_API CGenericFXObjectBase::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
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

    Genresult DACOM_API CGenericFXObjectBase::AssociateAppearance(IDAComponent* appearance)
    {
        if (m_AssociatedAppearance == appearance)
            return GR_OK;
        if (m_AssociatedAppearance != nullptr)
            m_AssociatedAppearance->Release();
        m_AssociatedAppearance = appearance;
        if (m_AssociatedAppearance != nullptr)
            m_AssociatedAppearance->AddRef();
        return GR_OK;
    }

    Genresult DACOM_API CGenericFXObjectBase::AssociateField(IDAComponent* field)
    {
        // FUN_062443b0: the argument is a by-value smart pointer, inserted at end through
        // FUN_062447b0 (vector insert), then the copy is Released. A null field is stored
        // as a null slot; retail has no early return. Growth is size + max(size, 1).
        ScopedFieldReference argument(field);
        IDAComponent** next = nullptr;
        unsigned long capacity = 0;
        unsigned long index = 0;
        if (m_FieldCount == m_FieldCapacity)
        {
            capacity = m_FieldCount + (m_FieldCount > 1 ? m_FieldCount : 1);
            next = new IDAComponent*[capacity];
            for (index = 0; index < m_FieldCount; ++index)
            {
                next[index] = m_AssociatedFields[index];
                if (next[index] != nullptr)
                    next[index]->AddRef();
            }
            next[m_FieldCount] = field;
            if (field != nullptr)
                field->AddRef();
            for (index = 0; index < m_FieldCount; ++index)
            {
                if (m_AssociatedFields[index] != nullptr)
                {
                    m_AssociatedFields[index]->Release();
                    m_AssociatedFields[index] = nullptr;
                }
            }
            delete[] m_AssociatedFields;
            m_AssociatedFields = next;
            m_FieldCapacity = capacity;
        }
        else
        {
            m_AssociatedFields[m_FieldCount] = field;
            if (field != nullptr)
                field->AddRef();
        }
        m_FieldCount += 1;
        return GR_OK;
    }

    // FUN_06244580 (appearance +0xB4, through a this+0xc thunk): each field's +0x9c
    // (BeginField) with the appearance alone. (The radial blend that needs Dt is in
    // CFXRadialField::UpdateNode = LAB_06236450.)
    Genresult DACOM_API CGenericFXObjectBase::BeginFields()
    {
        IDAComponent** position = m_AssociatedFields;
        IDAComponent** end = position;
        if (m_FieldCount != 0)
            end += m_FieldCount;
        while (position != end)
        {
            AsFXNode(*position)->BeginField(static_cast<IGenericFx*>(this));
            ++position;
        }
        return GR_OK;
    }

    // FUN_062445c0 (appearance +0xB8, the same this+0xc thunk on all eight appearance
    // vtables). The emitter calls it before the spawn (+0xBC) and spawns only when it is
    // not negative. Duration < 0.01 (DAT_0624fc60) returns -1; unordered continues.
    // One Six/Age copy lives across the whole field walk; the fields are borrowed from the
    // vector, no QueryInterface. Field +0xa4 is ApplyFieldToVel (position and age).
    Genresult DACOM_API CGenericFXObjectBase::TestParticleSpawn(const float* six, float age, float duration)
    {
        if ((double)duration < 0.01)
            return GR_GENERIC;

        float sixCopy[6];
        for (unsigned long copyIndex = 0; copyIndex < 6; ++copyIndex)
            sixCopy[copyIndex] = six[copyIndex];

        float ageCopy = age;
        for (unsigned long fieldIndex = 0; fieldIndex < m_FieldCount; ++fieldIndex)
        {
            AsFXNode(m_AssociatedFields[fieldIndex])->ApplyFieldToVel(sixCopy, &ageCopy);
            if (ageCopy != age && ageCopy > duration)
                return GR_GENERIC;
        }
        return GR_OK;
    }

    // FUN_06244660: borrowed field End calls over a captured vector range.
    Genresult DACOM_API CGenericFXObjectBase::EndFields()
    {
        IDAComponent** position = m_AssociatedFields;
        IDAComponent** end = position;
        if (m_FieldCount != 0)
            end += m_FieldCount;
        while (position != end)
        {
            AsFXNode(*position)->EndField();
            ++position;
        }
        return GR_OK;
    }

    // Beam FUN_0620b7d0 / Dust FUN_062110e0: cache the successor, unlink, decrement
    // the item's owning node count when present, and return the item to its pool.
    PooledParticle* CGenericFXObjectBase::EraseListParticle(AppearancePool* pool,
                                                            PooledParticle* particle)
    {
        PooledParticle* const next = particle->next;
        UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        CGenericFXObjectBase* const owner =
            particle->appearance;
        if (owner != nullptr)
            --owner->m_LiveInstanceCount;
        ReleaseAppearancePoolItem(pool, particle);
        return next;
    }

    // Beam FUN_0620e430 / Dust FUN_06212700: the pool's oldest used link identifies
    // an item whose owner performs the list erase; the caller tests FreeCount.
    void CGenericFXObjectBase::EvictOldestListParticle(AppearancePool* pool)
    {
        const unsigned long index =
            (unsigned long)(pool->m_UsedHead - pool->m_FreeNodes);
        PooledParticle* const particle = reinterpret_cast<PooledParticle*>(
            static_cast<unsigned char*>(pool->m_Items) + index * pool->m_Stride);
        CGenericFXObjectBase* const owner =
            particle->appearance;
        owner->EraseListParticle(pool, particle);
    }

    // Shared body of the four billboard spawns (see the header): basic FUN_06215f40;
    // rect FUN_0623b410/FUN_0623a2e0, perp FUN_06235db0/FUN_06234ab0 and oriented
    // FUN_0622bd80 are the same code against their own pool globals.
    // A full pool evicts its oldest used item from that item's owner's list (FUN_06217ae0;
    // rect FUN_0623abe0 -> FUN_06239f80, perp FUN_06235690 -> FUN_06234750, oriented
    // FUN_0622d1a0). 1.0 / Duration has no zero check. An alloc failure faults in retail
    // on the append; after the eviction that only happens with an unallocated pool.
    PooledParticle* CGenericFXObjectBase::SpawnListParticle(AppearancePool* pool,
                                                             const float* six, const float& age,
                                                             const float& duration)
    {
        if (pool->m_FreeCount == 0)
        {
            const unsigned long oldestIndex =
                (unsigned long)(pool->m_UsedHead - pool->m_FreeNodes);
            PooledParticle* oldest = reinterpret_cast<PooledParticle*>(
                static_cast<unsigned char*>(pool->m_Items) + oldestIndex * pool->m_Stride);
            CGenericFXObjectBase* oldestOwner =
                oldest->appearance;
            UnlinkParticleNode(&oldestOwner->m_InstanceListHead, &oldestOwner->m_InstanceListTail,
                               oldest);
            if (oldestOwner != nullptr)
                --oldestOwner->m_LiveInstanceCount;
            ReleaseAppearancePoolItem(pool, oldest);
        }

        PooledParticle* particle = static_cast<PooledParticle*>(pool->AllocItem());
        if (particle != nullptr)
        {
            InitializeListParticle(*particle, this, six, age, duration);
            ++m_LiveInstanceCount;
        }
        AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        return particle;
    }

    // Internal borrowed first-entry convenience, separate from IFxAppearance+0xDC.
    IDAComponent* DACOM_API CGenericFXObjectBase::GetAssociatedField()
    {
        if (m_FieldCount == 0 || m_AssociatedFields == nullptr)
            return nullptr;
        return m_AssociatedFields[0];
    }

    // FUN_06244510, node+0x88 / IFxAppearance+0xDC. The error branch does not
    // write Out; the valid branch writes before AddRef and has no null-field guard.
    Genresult DACOM_API CGenericFXObjectBase::GetAssociatedFieldAt(unsigned long index,
                                                                IDAComponent** out)
    {
        if ((long)index < 0 || m_AssociatedFields == nullptr || index >= m_FieldCount)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ALIL\\ImpFxAppearance.cpp",
                  0x5c, "Index range over.\n");
            return GR_GENERIC;
        }
        IDAComponent* field = m_AssociatedFields[index];
        *out = field;
        field->AddRef();
        return GR_OK;
    }

    IDAComponent* CGenericFXObjectBase::BorrowAssociatedFieldAt(unsigned long index)
    {
        if (index >= m_FieldCount || m_AssociatedFields == nullptr)
            return nullptr;
        return m_AssociatedFields[index];
    }

    // FUN_06244430 (IFxAppearance +0xB0) is the vector erase with the address of its by-value
    // argument as the iterator: it shifts from the caller's stack towards the field array's end,
    // which it never meets. The port erases the slot that holds Field: each later slot moves down
    // one (Released, then assigned and AddRef'd, as retail's shift), the last one is Released, and
    // the count drops by one. A field that is not associated leaves the array alone. Retail
    // returns GR_OK on every path; so does the port. Nothing calls it.
    Genresult DACOM_API CGenericFXObjectBase::RemoveField(IDAComponent* field)
    {
        // The by-value smart pointer of retail keeps Field alive across the shift.
        if (field != nullptr)
            field->AddRef();
        IDAComponent** const end = m_AssociatedFields != nullptr ? m_AssociatedFields + m_FieldCount : nullptr;
        IDAComponent** cursor = m_AssociatedFields;
        while (cursor != end && *cursor != field)
            ++cursor;
        if (cursor != end)
        {
            while (cursor + 1 != end)
            {
                if (*cursor != nullptr)
                    (*cursor)->Release();
                *cursor = cursor[1];
                if (*cursor != nullptr)
                    (*cursor)->AddRef();
                ++cursor;
            }
            if (*cursor != nullptr)
            {
                (*cursor)->Release();
                *cursor = nullptr;
            }
            m_FieldCount -= 1;
        }
        if (field != nullptr)
            field->Release();
        return GR_OK;
    }

    // FUN_06226600: captured shift end, freshly read tail end, then live end decrement.
    IDAComponent** CGenericFXObjectBase::EraseAssociatedField(IDAComponent** position)
    {
        IDAComponent** const shiftEnd = m_AssociatedFields + m_FieldCount;
        IDAComponent** destination = position;
        IDAComponent** source = position + 1;
        while (source != shiftEnd)
        {
            if (*destination != nullptr)
            {
                (*destination)->Release();
                *destination = nullptr;
            }
            *destination = *source;
            if (*destination != nullptr)
                (*destination)->AddRef();
            destination = source;
            source = destination + 1;
        }
        IDAComponent** const tailEnd = m_AssociatedFields + m_FieldCount;
        destination = tailEnd - 1;
        while (destination != tailEnd)
        {
            if (*destination != nullptr)
            {
                (*destination)->Release();
                *destination = nullptr;
            }
            ++destination;
        }
        --m_FieldCount;
        return position;
    }

    // FUN_06244120's vector assignment (skipped for the same object): element-wise
    // smart-pointer assignment (FUN_0620d690) plus surplus Release (FUN_06244af0), or a
    // copy into new storage (FUN_06244aa0; operator_new not null-tested). Every path
    // ends with the archetype's fields, each AddRef'd once, and the old ones Released.
    void CGenericFXObjectBase::CopyAssociatedFieldsFrom(CGenericFXObjectBase* source)
    {
        IDAComponent** next = nullptr;
        unsigned long index = 0;
        if (source == this)
            return;
        if (source->m_FieldCount > m_FieldCapacity)
            next = new IDAComponent*[source->m_FieldCount];
        for (index = 0; index < source->m_FieldCount; ++index)
        {
            if (source->m_AssociatedFields[index] != nullptr)
                source->m_AssociatedFields[index]->AddRef();
        }
        for (index = 0; index < m_FieldCount; ++index)
        {
            if (m_AssociatedFields[index] != nullptr)
                m_AssociatedFields[index]->Release();
        }
        if (next != nullptr)
        {
            delete[] m_AssociatedFields;
            m_AssociatedFields = next;
            m_FieldCapacity = source->m_FieldCount;
        }
        for (index = 0; index < source->m_FieldCount; ++index)
            m_AssociatedFields[index] = source->m_AssociatedFields[index];
        m_FieldCount = source->m_FieldCount;
    }

    void CGenericFXObjectBase::DetachRectList()
    {
        while (m_InstanceListHead != nullptr)
        {
            PooledParticle* particle = m_InstanceListHead;
            m_InstanceListHead = particle->next;
            particle->next = nullptr;
            particle->prev = nullptr;
        }
        m_InstanceListHead = nullptr;
        m_InstanceListTail = nullptr;
    }

    void CGenericFXObjectBase::ReleaseRectFields()
    {
        IDAComponent** position = m_AssociatedFields;
        IDAComponent** end = position;
        if (m_FieldCount != 0)
            end += m_FieldCount;
        while (position != end)
        {
            ReleaseDescriptorSlot(*position);
            ++position;
        }
        delete[] m_AssociatedFields;
        m_AssociatedFields = nullptr;
        m_FieldCount = 0;
        m_FieldCapacity = 0;
    }

    void CGenericFXObjectBase::ReleaseRectPropertySet()
    {
        ReleaseDescriptorSlot(m_PropertySet);
        m_Descriptor = nullptr;
    }

    void CGenericFXObjectBase::DestroyListAppearance(AppearancePool* pool)
    {
        MemberCleanup<CGenericFXObjectBase> propertyScope(this,
            &CGenericFXObjectBase::ReleaseRectPropertySet);
        MemberCleanup<CGenericFXObjectBase> fieldsScope(this,
            &CGenericFXObjectBase::ReleaseRectFields);
        MemberCleanup<FXTextureWrapper> textureScope(&m_Texture, &FXTextureWrapper::ReleaseHandle);
        MemberCleanup<CGenericFXObjectBase> listScope(this, &CGenericFXObjectBase::DetachRectList);
        PooledParticle* particle = m_InstanceListHead;
        while (particle != nullptr)
            particle = EraseListParticle(pool, particle);
        listScope.Dismiss();
        DetachRectList();
        textureScope.Dismiss();
        m_Texture.ReleaseHandle();
        fieldsScope.Dismiss();
        ReleaseRectFields();
        propertyScope.Dismiss();
        ReleaseRectPropertySet();
    }

    void CGenericFXObjectBase::ReleaseAssociatedFields()
    {
        unsigned long index = 0;
        for (index = 0; index < m_FieldCount; ++index)
        {
            if (m_AssociatedFields[index] != nullptr)
                m_AssociatedFields[index]->Release();
        }
        delete[] m_AssociatedFields;
        m_AssociatedFields = nullptr;
        m_FieldCount = 0;
        m_FieldCapacity = 0;
    }

    unsigned long CGenericFXObjectBase::ResolveLiveInstanceCount() const
    {
        // Per-instance count (node+0xe4), not a pool-wide count. The appearance
        // slots read it raw: basic LAB_06219500 (count), LAB_06219520 (<< 2), LAB_06219540
        // (* 6).
        return m_LiveInstanceCount;
    }

} // namespace AlchemyImpl
