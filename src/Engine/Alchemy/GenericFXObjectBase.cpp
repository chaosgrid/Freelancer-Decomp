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
    // The source path the FDUMP messages of ImpFxNode.cpp name; declared in Shared.h.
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
        // Divide before the copies, store its float result last.
        // Retail: 0x06234ab0
        __declspec(noinline) void InitializeListParticle(PooledParticle& particle,
            CGenericFXObjectBase* owner, const ParticleSpawn* spawn, const float& age, const float& duration)
        {
            const double reciprocal = 1.0 / (double)duration;
            particle.Pos = spawn->Pos;
            particle.Vel = spawn->Vel;
            particle.Age = age;
            particle.Appearance = owner;
            particle.Duration = duration;
            particle.InvDuration = (float)reciprocal;
        }
#pragma float_control(pop)
#pragma optimize("", on)

        // AssociateField's by-value COM argument: one reference for the call, released on
        // every exit, an exception included.
        struct ScopedFieldReference
        {
            explicit ScopedFieldReference(IDAComponent* fieldIn) : Field(fieldIn)
            {
                if (Field != nullptr)
                    Field->AddRef();
            }
            ~ScopedFieldReference()
            {
                if (Field != nullptr)
                    Field->Release();
            }

            ScopedFieldReference(const ScopedFieldReference&) = delete;
            ScopedFieldReference& operator=(const ScopedFieldReference&) = delete;
            IDAComponent* Field;
        };
    } // namespace

    // ---- CGenericFXObjectBase ----

    CGenericFXObjectBase::CGenericFXObjectBase(const char* primaryIID, const char* factoryName)
        : m_RefCount(1),
          // The node base members.
          m_NodeFlags(0), m_PrimaryIID(primaryIID), m_FactoryName(factoryName),
          m_PropertySet(nullptr),
          m_AssociatedAppearance(nullptr),
          m_AssociatedFields(nullptr), m_FieldCount(0), m_FieldCapacity(0),
          m_AttachParent(nullptr), m_FirstChild(nullptr), m_PrevSibling(nullptr),
          m_NextSibling(nullptr), m_LiveInstanceCount(0),
          m_LODInput(1.0f), m_IsAppearanceNode(0), m_IsEmitterNode(0), m_IsFieldNode(0),
          // The appearance members.
          m_EmitterRefCount(0),
          m_InstanceListHead(nullptr), m_InstanceListTail(nullptr),
          m_Age(0.0f), m_Duration(100.0f), m_AppearanceOuterTime(0.0f),
          m_Descriptor(nullptr)
    {
        // The raw and the composed transform both start as identity.
        TransformSetIdentity(m_NodeLocalXform);
        TransformSetIdentity(m_NodeWorldXform);
        // The original sets the appearance tag in the shared appearance initialisation and
        // the field tag in each of the seven field constructors. Here there is no
        // appearance or field base class, so the tag follows the primary interface;
        // CFXEmitterBase sets m_IsEmitterNode.
        if (Iids::EqualNoNullTest(m_PrimaryIID, Iids::g_FXAppearance))
            m_IsAppearanceNode = 1;
        if (Iids::EqualNoNullTest(m_PrimaryIID, Iids::g_FXField))
            m_IsFieldNode = 1;
    }

    // Retail: 0x06219070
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
        // The first action erases this instance's particle list: each node's next pointer
        // is fetched before the node is unlinked, the live count dropped and the node
        // freed to its pool. Particles that aged out earlier were already freed by IntegratePool and are no
        // longer on the list.
        if (m_InstanceListHead != nullptr)
        {
            AppearancePool* instancePool = PoolForAppearanceFactory(m_FactoryName);
            PooledParticle* node = m_InstanceListHead;
            while (node != nullptr)
            {
                PooledParticle* next = node->Next;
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
        // The texture is released after the list and before the field array.
        m_Texture.ReleaseHandle();
        if (m_AssociatedAppearance != nullptr)
            m_AssociatedAppearance->Release();
        ReleaseAssociatedFields();
        // The node base releases its property set reference: the set dies with its
        // last node (archetype and clones share it).
        m_Descriptor = nullptr;
        ReleaseDescriptorSlot(m_PropertySet);
    }

    // CFLBeamField's set creator: a base set whose QueryInterface answers
    // "1.11_IFxNodePropertySet". Every other node class overrides this.
    // Retail: 0x06244fb0
    void CGenericFXObjectBase::CreatePropertySet()
    {
        AdoptPropertySet(new CFXNodePropertySet());
    }

    // FxNode's set creator: the same base set, answering to FxNode's interfaces
    // (CFXNodeOwnPropertySet).
    // Retail: 0x0623ff00
    void CFXNode::CreatePropertySet()
    {
        AdoptPropertySet(new (std::nothrow) CFXNodeOwnPropertySet());
    }

    // The tail every creator shares: Release the old set, store the new one with AddRef,
    // Release the creation reference, cache the set.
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

    // Called by every node factory right after construction (a non-zero
    // result destroys the node). CreatePropertySet creates the set.
    // Retail: 0x0623fde0
    Genresult CGenericFXObjectBase::InitializeFromFactory(const ComponentDesc* desc)
    {
        CreatePropertySet();
        if (desc == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_ImpFXNodeCppPath, 0xb3,
                  "you should set DACOMDESC for create FxNode\n");
        }
        else
        {
            m_PropertySet->AssignNodeClassName(desc->InterfaceName);
        }
        BitCopy(m_Duration, m_PropertySet->GetLifeSpan()); // a bit copy, as in the original
        return GR_OK;
    }

    // Every node class's QueryInterface is the same table walk (e.g. the gravity field's
    // over "1.11_IFxField", "1.11_IFxNode", "1.11_IDAComponent"). As in the original, out
    // is not tested for null.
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
        // Conditional decrement, store 1 at zero, destroy, then free the storage only
        // when the destructor returns.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        this->~CGenericFXObjectBase();
        ::operator delete(this);
        return 0;
    }

    // Calls the virtual TickLifetime.
    // Retail: 0x06240180
    Genresult DACOM_API CGenericFXObjectBase::UpdateNode(float dt)
    {
        TickLifetime(dt);
        return GR_OK;
    }

    // Index 0 -> world transform, 1 -> local transform.
    // Retail: 0x062400b0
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

    // Retail: 0x062400f0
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

    // The first argument is never read; every branch takes the parent from the second.
    // anim is the property set's Node_Transform; Mul is CI3DMathEngine::MulTransform.
    //   NODE_FLAG_WORLD_XFORM_SET set              -> clear it, keep the world transform set
    //                                                 from outside.
    //   NODE_FLAG_LOCAL_XFORM_SET clear, skipped   -> local = identity, world = *parent.
    //   NODE_FLAG_LOCAL_XFORM_SET clear, animated  -> local = Evaluate(...),
    //                                                 world = Mul(parent, local).
    //   NODE_FLAG_LOCAL_XFORM_SET set, skipped     -> world = Mul(parent, local).
    //   NODE_FLAG_LOCAL_XFORM_SET set, animated    -> world = Mul(Mul(parent, local), Evaluate(...)).
    // Skipped means NODE_FLAG_SKIP_NODE_ANIM is set or the animation is identity; as in the
    // original, IsIdentity is not called when NODE_FLAG_SKIP_NODE_ANIM is set.
    // Retail: 0x062401a0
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
                TransformSetIdentity(m_NodeLocalXform);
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

    // *out = inverse(other's world transform) * this world transform.
    // Retail: 0x0623ffb0
    Genresult CGenericFXObjectBase::ComputeRelativeTransform(IDAComponent* other, Transform* out)
    {
        Transform* otherWorld = nullptr;
        AsFXNode(other)->GetNodeTransform(0, &otherWorld);
        Transform inverse;
        float w;
        NodeTransformMath()->GeneralInverse(inverse, w,
                                            *otherWorld);
        Transform rel;
        NodeTransformMath()->MulTransform(rel,
                                          inverse,
                                          m_NodeWorldXform);
        *out = rel;
        return GR_OK;
    }

    // The appearance clone constructors then copy the set cache, which
    // OnPropertySetChanged does here.
    // Retail: 0x0623fc30
    void CGenericFXObjectBase::InitNodeFromArchetype(CGenericFXObjectBase* archetype)
    {
        // Retail copies the float's bits without an x87 load/store.
        BitCopy(m_Duration, archetype->m_PropertySet->GetLifeSpan());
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

    // InitNodeFromArchetype, then the field array assigned.
    // Retail: 0x06244120
    void CGenericFXObjectBase::InitAppearanceFromArchetype(CGenericFXObjectBase* archetype)
    {
        InitNodeFromArchetype(archetype);
        CopyAssociatedFieldsFrom(archetype);
    }

    // A new FxNode initialised from this archetype.
    // Retail: 0x0623fc90
    Genresult DACOM_API CFXNode::CloneNode(IDAComponent** out)
    {
        CFXNode* const node = new CFXNode(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // The lifetime bit is set only when Age > Duration (equal skips).
    // Retail: 0x06240150
    Genresult DACOM_API CGenericFXObjectBase::TickLifetime(float dt)
    {
        m_Age += dt;
        if (m_Age > m_Duration)
        {
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        }
        return GR_OK;
    }

    Genresult DACOM_API CGenericFXObjectBase::EmitOne(const ParticleSpawn* spawn, float age,
                                                        float duration)
    {
        AppearancePool* pool = PoolForAppearanceFactory(m_FactoryName);
        if (pool == nullptr || spawn == nullptr || duration == 0.0f)
            return GR_GENERIC;
        void* poolItem = EmitOneParticle(pool, this, spawn, age, duration);
        if (poolItem == nullptr)
            return GR_GENERIC;
        // Link onto this instance's list, which the original does inside the spawn;
        // EmitOneParticle (AppearancePool.cpp) only sees an opaque owner.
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

    // In the original, emitters, fields and FxNode have no such methods, and no caller
    // reaches these bodies. Each of the eight appearances has its own pair.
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

    // Retail: 0x062443b0
    Genresult DACOM_API CGenericFXObjectBase::AssociateField(IDAComponent* field)
    {
        // The argument is a by-value smart pointer, inserted at the end of the field
        // array, then the copy is Released. A null field is stored as a null slot; as in
        // the original, there is no early return. Growth is size + max(size, 1).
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

    // Each field's BeginField with the appearance alone. (The radial blend that needs dt
    // is in CFXRadialField::UpdateNode.)
    // Retail: 0x06244580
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

    // The emitter calls it before SpawnParticle and spawns only when it is not negative.
    // duration < 0.01 returns GR_GENERIC; unordered continues. One spawn/age copy lives
    // across the whole field walk; the fields are borrowed from the array, no
    // QueryInterface. ApplyFieldToVel takes the position and the age.
    // Retail: 0x062445c0
    Genresult DACOM_API CGenericFXObjectBase::TestParticleSpawn(const ParticleSpawn* spawn, float age, float duration)
    {
        if ((double)duration < 0.01)
            return GR_GENERIC;

        ParticleSpawn spawnCopy = *spawn;

        float ageCopy = age;
        for (unsigned long fieldIndex = 0; fieldIndex < m_FieldCount; ++fieldIndex)
        {
            AsFXNode(m_AssociatedFields[fieldIndex])->ApplyFieldToVel(&spawnCopy.Pos.x, &ageCopy);
            if (ageCopy != age && ageCopy > duration)
                return GR_GENERIC;
        }
        return GR_OK;
    }

    // Borrowed field End calls over a captured vector range.
    // Retail: 0x06244660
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

    // Cache the successor, unlink, decrement the item's owning node count when present,
    // and return the item to its pool.
    // Retail: 0x0620b7d0
    PooledParticle* CGenericFXObjectBase::EraseListParticle(AppearancePool* pool,
                                                            PooledParticle* particle)
    {
        PooledParticle* const next = particle->Next;
        UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        CGenericFXObjectBase* const owner =
            particle->Appearance;
        if (owner != nullptr)
            --owner->m_LiveInstanceCount;
        ReleaseAppearancePoolItem(pool, particle);
        return next;
    }

    // The pool's oldest used link identifies an item whose owner performs the list erase; the caller tests FreeCount.
    void CGenericFXObjectBase::EvictOldestListParticle(AppearancePool* pool)
    {
        const unsigned long index =
            (unsigned long)(pool->UsedHead - pool->FreeNodes);
        PooledParticle* const particle = reinterpret_cast<PooledParticle*>(
            static_cast<unsigned char*>(pool->Items) + index * pool->Stride);
        CGenericFXObjectBase* const owner =
            particle->Appearance;
        owner->EraseListParticle(pool, particle);
    }

    // Shared body of the four billboard spawns (basic, rect, perp and oriented), the same
    // code against each one's own pool. A full pool evicts its oldest used item from that
    // item's owner's list. 1.0 / duration has no zero check. As in the original, an
    // allocation failure faults on the append; after the eviction that only happens with
    // an unallocated pool.
    // Retail: 0x06215f40
    PooledParticle* CGenericFXObjectBase::SpawnListParticle(AppearancePool* pool,
                                                             const ParticleSpawn* spawn, const float& age,
                                                             const float& duration)
    {
        if (pool->FreeCount == 0)
        {
            const unsigned long oldestIndex =
                (unsigned long)(pool->UsedHead - pool->FreeNodes);
            PooledParticle* oldest = reinterpret_cast<PooledParticle*>(
                static_cast<unsigned char*>(pool->Items) + oldestIndex * pool->Stride);
            CGenericFXObjectBase* oldestOwner =
                oldest->Appearance;
            UnlinkParticleNode(&oldestOwner->m_InstanceListHead, &oldestOwner->m_InstanceListTail,
                               oldest);
            if (oldestOwner != nullptr)
                --oldestOwner->m_LiveInstanceCount;
            ReleaseAppearancePoolItem(pool, oldest);
        }

        PooledParticle* particle = static_cast<PooledParticle*>(pool->AllocItem());
        if (particle != nullptr)
        {
            InitializeListParticle(*particle, this, spawn, age, duration);
            ++m_LiveInstanceCount;
        }
        AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        return particle;
    }

    // The first associated field, borrowed (no AddRef); separate from GetAssociatedFieldAt.
    IDAComponent* DACOM_API CGenericFXObjectBase::GetAssociatedField()
    {
        if (m_FieldCount == 0 || m_AssociatedFields == nullptr)
            return nullptr;
        return m_AssociatedFields[0];
    }

    // The error branch does not write out; the valid branch writes before AddRef and has no null-field guard.
    // Retail: 0x06244510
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

    // The original erases at the address of its by-value argument as if it were an
    // iterator into the field array: it shifts from the caller's stack towards the array's
    // end, which it never meets. Here the slot that holds field is erased: each later slot
    // moves down one (Released, then assigned and AddRef'd), the last one is Released, and
    // the count drops by one. A field that is not associated leaves the array alone. Every
    // path returns GR_OK. Nothing calls it.
    // Retail: 0x06244430
    Genresult DACOM_API CGenericFXObjectBase::RemoveField(IDAComponent* field)
    {
        // Keeps field alive across the shift, as the original's by-value smart pointer does.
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

    // Captured shift end, freshly read tail end, then live end decrement.
    // Retail: 0x06226600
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

    // The field array assignment of InitAppearanceFromArchetype (skipped for the same
    // object). Every path ends with the archetype's fields, each AddRef'd once, and the old ones Released.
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
            m_InstanceListHead = particle->Next;
            particle->Next = nullptr;
            particle->Prev = nullptr;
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
        // The per-instance count, not a pool-wide one. The appearances read it raw for
        // the count and multiply it by 4 and 6 for their queued vertex and index counts.
        return m_LiveInstanceCount;
    }

} // namespace AlchemyImpl
