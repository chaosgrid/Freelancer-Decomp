// The method bodies of CGenericFXObjectBase (shared COM and tree machinery) and the trivial
// FxNode leaf. The field and emitter leaves are in Fields.cpp and Emitters.cpp, the appearance
// leaves in one file each (FXBillboardAppearance.cpp and the files it names), the property sets
// in NodePropertySet.cpp and FXTextureWrapper in FXTextureWrapper.cpp.
//
// Retail: alchemy.dll, Src\ALIL\ImpFxNode.cpp and ImpFxAppearance.cpp.

#include "GenericFXObjectBase.h"
#include "AlDrawContext.h"
#include "Port/BitCast.h"

#include "Shared.h"

#include <cmath>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // DAT_062573a8 / DAT_06257368 / DAT_062573c4 (ImpFxNode.cpp); declared in Shared.h.
    const char g_ImpFXNodeCppPath[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ALIL\\ImpFxNode.cpp";

    // Types and helpers local to this file.
    namespace
    {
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
    } // namespace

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
    Genresult CGenericFXObjectBase::InitializeFromFactory(const Aggdesc* desc)
    {
        CreatePropertySet();
        if (desc == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_ImpFXNodeCppPath, 0xb3,
                  "you should set DACOMDESC for create FxNode\n");
        }
        else
        {
            m_PropertySet->m_ClassName.Assign(desc->interfaceName);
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
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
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
        // inline; EmitOneParticle (AppearancePool.cpp) only sees an opaque owner.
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
