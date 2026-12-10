// The appearance particle pools: the pool and particle lists, the COM-pointer helpers,
// particle emission, integration and release, pool allocation, the alchemy.ini pool
// configuration and ApplyFieldsToPool.
// Declared in AppearancePool.h.
//
// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp.

#include "Shared.h"
#include "AlDrawContext.h"
#include "AppearancePool.h"
#include "Port/BitCast.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

// CGenericFXObjectBase's definition, for IntegratePool / ApplyFieldsToPool (its friends);
// included here rather than in AppearancePool.h to avoid an include cycle.
#include "GenericFXObjectBase.h"
#include "FXParticleAppearance.h"
#include "FXEffectObject.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <intrin.h>
#include <xmmintrin.h>

namespace AlchemyImpl
{
    const char g_AlchemySection[] = "Alchemy";
    const unsigned long ALCHEMY_VERTEX_STRIDE = 0x18; // the step of AlDrawContext::SubmitVertex
    // The defaults when the key or the parser is missing.
    const unsigned long DEFAULT_POOL_SIZE = 1000;
    const unsigned long DEFAULT_USE_MATERIAL_BATCHER = 1;

    // The item size of each appearance pool (AllocateAppearancePool's stride).
    const unsigned long STRIDE_BASIC = 0x30;
    const unsigned long STRIDE_PARTICLE = 0x74;
    const unsigned long STRIDE_RECT = 0x30;
    const unsigned long STRIDE_PERP = 0x3C;
    const unsigned long STRIDE_MESH = 0x34;
    const unsigned long STRIDE_ORIENTED = 0x30;
    const unsigned long STRIDE_DUST = 0x3C;
    const unsigned long STRIDE_BEAM = 0x34;

    const char g_CharsetValue[] = "0123456789truefalsynoxTRUEFALSYNOX+-";
    const char g_CharsetDigits[] = "0123456789+-";

    AlchemyDefaults g_Defaults = {DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  0}; // retail: off; SpaceEffectsDrawFrame sets it from BATCH_PARTICLES

    AppearancePool g_PoolBasic = {};
    AppearancePool g_PoolParticle = {};
    AppearancePool g_PoolRect = {};
    AppearancePool g_PoolPerp = {};
    AppearancePool g_PoolMesh = {};
    AppearancePool g_PoolOriented = {};
    AppearancePool g_PoolDust = {};
    AppearancePool g_PoolBeam = {};

    // AlchemyRand01's state and call counter.
    unsigned long g_AlchemyRandState = 0;
    unsigned long g_AlchemyRandCounter = 0;
    // 1/255 as a float.
    const float ALCHEMY_RAND_SCALE = 0.003921568859368563f;

    void UnlinkPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node)
    {
        PoolLink* prev = node->Prev;
        PoolLink* next = node->Next;
        if (prev != nullptr)
            prev->Next = next;
        else
            *head = next;
        if (next != nullptr)
            next->Prev = prev;
        else
            *tail = prev;
        node->Next = nullptr;
        node->Prev = nullptr;
    }

    void AppendPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node)
    {
        node->Next = nullptr;
        node->Prev = *tail;
        if (*tail != nullptr)
            (*tail)->Next = node;
        else
            *head = node;
        *tail = node;
    }

    // As UnlinkPoolNode/AppendPoolNode, on PooledParticle's own Next/Prev (the per-node
    // particle list).
    void UnlinkParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        PooledParticle* prev = node->Prev;
        PooledParticle* next = node->Next;
        if (prev != nullptr)
            prev->Next = next;
        else
            *head = next;
        if (next != nullptr)
            next->Prev = prev;
        else
            *tail = prev;
        node->Next = nullptr;
        node->Prev = nullptr;
    }

    void AppendParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        node->Next = nullptr;
        node->Prev = *tail;
        if (*tail != nullptr)
            (*tail)->Next = node;
        else
            *head = node;
        *tail = node;
    }

    // The link-in half of the beam's EmitOne: prev = null, next = head, the old head's
    // prev = node, head = node, and tail = node when the tail was empty. The beam spawn
    // prepends; everything else appends.
    void PrependParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        node->Prev = nullptr;
        node->Next = *head;
        if (*head != nullptr)
            (*head)->Prev = node;
        PooledParticle* oldTail = *tail;
        *head = node;
        if (oldTail == nullptr)
            *tail = node;
    }

    void AppearancePool::ResetLists()
    {
        FreeCount = 0;
        UsedHead = nullptr;
        UsedTail = nullptr;
        FreeHead = nullptr;
        FreeTail = nullptr;
    }

    void ReleaseComPtr(IDAComponent** slot);

    // Retail: 0x0623eb40
    void AppearancePool::Free()
    {
        // The original (like the start of AllocateAppearancePool) first unlinks every node of
        // the used and free chains one by one; here the chains are not walked: the item and
        // node buffers are freed (the nodes live in the latter), stride and capacity are
        // zeroed, and ResetLists zeroes the free count and the four chain ends.
        // No COM release of any live item: the per-item teardown (IFxMesh::Destroy, the
        // particle record's child effects) belongs to the erasers. On the perp and dust pools
        // the member after PooledParticle is a float triple, not a COM pointer.
        ::operator delete(Items);
        ::operator delete(FreeNodes);
        Items = nullptr;
        FreeNodes = nullptr;
        Stride = 0;
        Capacity = 0;
        ResetLists();
    }

    AppearancePool* PoolForAppearanceFactory(const char* factory)
    {
        if (factory == nullptr)
            return nullptr;
        if (_stricmp(factory, "FxBasicAppearance") == 0)
            return &g_PoolBasic;
        if (_stricmp(factory, "FxParticleAppearance") == 0)
            return &g_PoolParticle;
        if (_stricmp(factory, "FxRectAppearance") == 0)
            return &g_PoolRect;
        if (_stricmp(factory, "FxPerpAppearance") == 0)
            return &g_PoolPerp;
        if (_stricmp(factory, "FxMeshAppearance") == 0)
            return &g_PoolMesh;
        if (_stricmp(factory, "FxOrientedAppearance") == 0)
            return &g_PoolOriented;
        if (_stricmp(factory, "FLDustAppearance") == 0)
            return &g_PoolDust;
        if (_stricmp(factory, "FLBeamAppearance") == 0)
            return &g_PoolBeam;
        return nullptr;
    }


    // *slot = value, and AddRef when value is set. No QI, no Release of the previous
    // pointer.
    // Retail: 0x062257b0
    IDAComponent** AssignComPtr(IDAComponent** slot, IDAComponent* value)
    {
        *slot = value;
        if (value != nullptr)
            value->AddRef();
        return slot;
    }

    // Release *slot when it is set, then null it.
    // Retail: 0x062257d0
    void ReleaseComPtr(IDAComponent** slot)
    {
        if (*slot == nullptr)
            return;
        (*slot)->Release();
        *slot = nullptr;
    }

    PooledParticle* ParticleFromUsedLink(AppearancePool* pool, PoolLink* link)
    {
        if (pool == nullptr || link == nullptr || pool->Items == nullptr ||
            pool->FreeNodes == nullptr || pool->Stride < sizeof(PooledParticle))
            return nullptr;
        const unsigned long index = (unsigned long)(link - pool->FreeNodes);
        if (index >= pool->Capacity)
            return nullptr;
        return reinterpret_cast<PooledParticle*>(static_cast<unsigned char*>(pool->Items) +
                                                  index * pool->Stride);
    }

    // The shared body of the beam and basic EmitOne: AllocItem, then the spawn values and
    // 1/duration.
    void* EmitOneParticle(AppearancePool* pool, CGenericFXObjectBase* appearance, const ParticleSpawn* spawn, float age,
                          float duration)
    {
        if (pool == nullptr || spawn == nullptr || duration == 0.0f)
            return nullptr;
        unsigned char* item = static_cast<unsigned char*>(pool->AllocItem());
        if (item == nullptr)
            return nullptr;
        PooledParticle* particle = reinterpret_cast<PooledParticle*>(item);
        particle->Appearance = appearance;
        particle->Pos = spawn->Pos;
        particle->Vel = spawn->Vel;
        particle->Age = age;
        particle->Duration = duration;
        particle->InvDuration = 1.0f / duration;
        // Mesh particles never come through here: CFXMeshAppearance overrides EmitOne
        // (FXMeshAppearance.cpp), which asks the mesh factory and fills
        // PooledMeshParticle::Mesh itself. Particle records never come through here either:
        // CFXParticleAppearance::SpawnParticle allocates and fills them itself.
        //
        // Perp and dust (STRIDE_DUST == STRIDE_PERP) keep three floats after PooledParticle
        // (perp's persisted billboard axis, dust's previous view-space position), not a COM
        // pointer, so they are zeroed instead: pool storage is raw, and the first frame
        // reads them.
        if (pool->Stride == STRIDE_PERP)
        {
            Vector* axis = &reinterpret_cast<PooledPerpParticle*>(item)->Axis;
            *axis = {0.0f, 0.0f, 0.0f};
        }
        else if (pool->Stride >= sizeof(PooledBeamParticle))
            AssignComPtr(&reinterpret_cast<PooledBeamParticle*>(item)->Component, nullptr);
        return particle;
    }

    // The module's shift-register generator. State S = g_AlchemyRandState, call counter
    // C = g_AlchemyRandCounter (both 0 at load).
    //   Mixed = ((S & 0xff) << 8) ^ (S & 0xff00) | ((C ^ S) & 0xff)
    //   Bit   = ((S >> 14) & 1) ^ (S & 1);  C += 1
    //   S     = Bit + Mixed * 2
    //   return ((S & 0xff) ^ ((S >> 8) & 0xff)) * ALCHEMY_RAND_SCALE (1/255), in [0, 1].
    // The product is left unrounded on the x87 stack, so it is returned as double; an
    // 8-bit integer times a 24-bit mantissa is exact in double.
    // Retail: 0x0623f1f0
    double AlchemyRand01()
    {
        const unsigned long state = g_AlchemyRandState;
        unsigned long mixed = ((state & 0xFF) << 8) ^ (state & 0xFF00);
        mixed |= (g_AlchemyRandCounter ^ state) & 0xFF;
        const unsigned long bit = ((state >> 14) & 1) ^ (state & 1);
        g_AlchemyRandCounter = g_AlchemyRandCounter + 1;
        const unsigned long next = bit + mixed * 2;
        g_AlchemyRandState = next;
        const unsigned long byte = (next & 0xFF) ^ ((next >> 8) & 0xFF);
        return (double)(long)byte *
               (double)ALCHEMY_RAND_SCALE;
    }

    // Over owner's own particle list: age = dt + age; not greater than the duration (or
    // unordered) integrates pos += vel * dt, greater erases: unlink, decrement the owning
    // appearance's live count (only when the particle has an appearance), free the slot.
    // No dt, pool or count guards. Only the billboard and beam pools come here; the
    // particle appearance has its own. The original has one copy per appearance class
    // (basic, perp, rect, oriented, beam); the address is the basic one.
    // Retail: 0x062188c0
#pragma optimize("", off)
#pragma float_control(except, on, push)
    __declspec(noinline) void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool,
                                           const float& dt)
    {
        PooledParticle* particle = owner->m_InstanceListHead;
        while (particle != nullptr)
        {
            particle->Age = (float)((double)dt + particle->Age);
            if (particle->Age > particle->Duration)
            {
                PooledParticle* const next = particle->Next;
                UnlinkParticleNode(&owner->m_InstanceListHead, &owner->m_InstanceListTail, particle);
                CGenericFXObjectBase* const itemAppearance =
                    particle->Appearance;
                if (itemAppearance != nullptr)
                    --itemAppearance->m_LiveInstanceCount;
                ReleaseAppearancePoolItem(pool, particle);
                particle = next;
            }
            else
            {
                // As in the original, only the z product is rounded to float before the
                // three additions.
                const double deltaX = (double)dt * particle->Vel.x;
                const double deltaY = (double)dt * particle->Vel.y;
                const float deltaZ = (float)((double)dt * particle->Vel.z);
                particle->Pos.x = (float)(deltaX + particle->Pos.x);
                particle->Pos.y = (float)(deltaY + particle->Pos.y);
                particle->Pos.z = (float)((double)deltaZ + particle->Pos.z);
                particle = particle->Next;
            }
        }
    }
#pragma float_control(pop)
#pragma optimize("", on)

    // Called only by the EmitOne bodies, which then copy the spawn values and the lifetime.
    // Retail: 0x0623ec90
    void* AppearancePool::AllocItem()
    {
        if (FreeHead == nullptr)
            return nullptr;
        PoolLink* node = FreeHead;
        FreeCount -= 1;
        UnlinkPoolNode(&FreeHead, &FreeTail, node);
        AppendPoolNode(&UsedHead, &UsedTail, node);
        const unsigned long linkOffset = (unsigned long)(
            reinterpret_cast<std::uintptr_t>(node) -
            reinterpret_cast<std::uintptr_t>(FreeNodes));
        const unsigned long itemOffset = (linkOffset >> 3) * Stride;
        return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(Items) +
                                       itemOffset);
    }

    // Retail: 0x0623ecf0
    void AppearancePool::FreeItem(void* item)
    {
        const unsigned long offset = (unsigned long)(
            reinterpret_cast<std::uintptr_t>(item) -
            reinterpret_cast<std::uintptr_t>(Items));
        const unsigned long index = offset / Stride;
        PoolLink* const node = &FreeNodes[index];
        UnlinkPoolNode(&UsedHead, &UsedTail, node);
        AppendPoolNode(&FreeHead, &FreeTail, node);
        ++FreeCount;
    }

    template <typename ComponentType> struct PoolComponentSlotOwner
    {
        ComponentType** Slot;

        void Release()
        {
            ComponentType** const current = Slot;
            Slot = nullptr;
            if (*current != nullptr)
            {
                (*current)->Release();
                *current = nullptr;
            }
        }

        ~PoolComponentSlotOwner() noexcept(false)
        {
            if (Slot != nullptr)
                Release();
        }
    };

    void ReleaseAppearancePoolItem(AppearancePool* pool, void* item)
    {
        unsigned char* const bytes = static_cast<unsigned char*>(item);
        if (pool == &g_PoolMesh)
        {
            IFxMesh** const meshSlot = &reinterpret_cast<PooledMeshParticle*>(bytes)->Mesh;
            PoolComponentSlotOwner<IFxMesh> meshOwner = {meshSlot};
            if (*meshSlot != nullptr)
                (*meshSlot)->Destroy();
            meshOwner.Release();
        }
        else if (pool->Stride != STRIDE_PERP && pool->Stride >= sizeof(PooledBeamParticle) &&
                 pool != &g_PoolParticle)
        {
            ReleaseComPtr(&reinterpret_cast<PooledBeamParticle*>(bytes)->Component);
        }
        if (pool == &g_PoolParticle)
        {
            ParticleAppRecord* const record = reinterpret_cast<ParticleAppRecord*>(bytes);
            IFxEffect** const life = &record->LifeEffect;
            IFxEffect** const death = &record->DeathEffect;
            PoolComponentSlotOwner<IFxEffect> lifeOwner = {life};
            PoolComponentSlotOwner<IFxEffect> deathOwner = {death};
            if (*life != nullptr)
                (*life)->DestroyNodes(reinterpret_cast<void*>(FX_NODE_CLASS_ALL));
            if (*death != nullptr)
                (*death)->DestroyNodes(reinterpret_cast<void*>(FX_NODE_CLASS_ALL));
            deathOwner.Release();
            lifeOwner.Release();
        }
        pool->FreeItem(item);
    }


    // Retail: 0x0623ebc0
    void AllocateAppearancePool(AppearancePool* pool, unsigned long count, unsigned long stride)
    {
        while (pool->UsedHead != nullptr)
        {
            PoolLink* const node = pool->UsedHead;
            pool->UsedHead = node->Next;
            node->Next = nullptr;
            node->Prev = nullptr;
        }
        pool->UsedHead = nullptr;
        pool->UsedTail = nullptr;
        while (pool->FreeHead != nullptr)
        {
            PoolLink* const node = pool->FreeHead;
            pool->FreeHead = node->Next;
            node->Next = nullptr;
            node->Prev = nullptr;
        }
        pool->FreeHead = nullptr;
        pool->FreeTail = nullptr;
        if (pool->Items != nullptr)
            ::operator delete(pool->Items);
        pool->Items = nullptr;
        if (pool->FreeNodes != nullptr)
            ::operator delete(pool->FreeNodes);
        pool->FreeNodes = nullptr;
        pool->Stride = stride;
        pool->Capacity = count;
        pool->FreeCount = count;
        const unsigned long itemBytes = count * stride;
        pool->Items = ::operator new(itemBytes);
        const unsigned long linkBytes = count * sizeof(PoolLink);
        pool->FreeNodes = static_cast<PoolLink*>(::operator new(linkBytes));
        unsigned long index = 0;
        for (index = 0; index < pool->Capacity; ++index)
            AppendPoolNode(&pool->FreeHead, &pool->FreeTail, &pool->FreeNodes[index]);
    }

    void FreeAllAppearancePools()
    {
        g_PoolOriented.Free();
        g_PoolMesh.Free();
        g_PoolRect.Free();
        g_PoolPerp.Free();
        g_PoolParticle.Free();
        g_PoolBasic.Free();
        g_PoolDust.Free();
        g_PoolBeam.Free();
    }

    // The value parse of ReadAlchemyINIValue: strspn over the charset, then
    // "true"/"yes"/"false"/"no", else strtoul (hex) or atoi.
    unsigned long ParseAlchemyINIValue(char* buffer, unsigned long /*Default*/)
    {
        const size_t span = strspn(buffer, g_CharsetValue);
        if (span != 0)
            buffer[span] = '\0';

        if (_stricmp(buffer, "true") == 0 || _stricmp(buffer, "yes") == 0)
            return 1;
        if (_stricmp(buffer, "false") == 0 || _stricmp(buffer, "no") == 0)
            return 0;

        if (strchr(buffer, 'x') != nullptr || strchr(buffer, 'X') != nullptr)
            return strtoul(buffer, nullptr, 16);

        strspn(buffer, g_CharsetDigits);
        return (unsigned long)MsvcrtAtoi(buffer);
    }

    // ReadAlchemyINIValue owns only the parser across exceptions; an open section is
    // closed on the normal GetString path. The buffer is shared across reads.
    char g_AlchemyINIBuffer[0x400] = {};

    struct AlchemyINIParserRef
    {
        IProfileParser* Parser = nullptr;

        ~AlchemyINIParserRef()
        {
            if (Parser != nullptr)
                Parser->Release();
        }
    };

    // Retail: 0x06203c20
    unsigned long ReadAlchemyINIValue(ICOManager* manager, IProfileParser* parser,
                                     const char* sectionName, const char* key,
                                     unsigned long defaultValue, unsigned long* out)
    {
        unsigned long localResult =
            (unsigned long)reinterpret_cast<uintptr_t>(parser);
        if (out == nullptr)
            out = &localResult;

        AlchemyINIParserRef owned;
        owned.Parser = parser;
        if (owned.Parser != nullptr)
            owned.Parser->AddRef();
        if (owned.Parser == nullptr &&
            manager->QueryInterface(Iids::g_ProfileParser,
                                    reinterpret_cast<void**>(&owned.Parser)) != GR_OK)
            return *out;

        *out = defaultValue;
        void* section = owned.Parser->OpenSection(sectionName, 3);
        if (section == nullptr)
            return *out;

        const int got = owned.Parser->GetString(section, key, g_AlchemyINIBuffer, 0x400);
        if (got != 0)
            *out = ParseAlchemyINIValue(g_AlchemyINIBuffer, defaultValue);
        owned.Parser->CloseSection(section);
        // The value is read before owned releases the parser, as in the original.
        return *out;
    }

    // RTC stack poisoning would otherwise seed the two stack words the original leaves
    // untouched with a compiler-defined value before either parser QI.
#pragma runtime_checks("", off)
    void ApplyAlchemyINIAndPools(ICOManager* manager)
    {
        // As in the original, the two inline reads seed their defaults only after the parser
        // QI; a QI failure leaves these stack words untouched, with no fallback.
        unsigned long basicPoolSize;
        unsigned long particlePoolSize;
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "FxBasicAppearance.poolSize",
                            DEFAULT_POOL_SIZE, &basicPoolSize);
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "FxParticleAppearance.poolSize",
                            DEFAULT_POOL_SIZE, &particlePoolSize);
        g_Defaults.BasicPoolSize = basicPoolSize;
        g_Defaults.ParticlePoolSize = particlePoolSize;
        g_Defaults.RectPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxRectAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.PerpPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxPerpAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.MeshPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxMeshAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.OrientedPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxOrientedAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.DustPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FLDustAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.BeamPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FLBeamAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        // As in the original, this key is read and its value discarded.
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "Alchemy.useMaterialBatcher",
                            DEFAULT_USE_MATERIAL_BATCHER, nullptr);

        AllocateAppearancePool(&g_PoolBasic, g_Defaults.BasicPoolSize, STRIDE_BASIC);
        AllocateAppearancePool(&g_PoolParticle, g_Defaults.ParticlePoolSize, STRIDE_PARTICLE);
        AllocateAppearancePool(&g_PoolRect, g_Defaults.RectPoolSize, STRIDE_RECT);
        AllocateAppearancePool(&g_PoolPerp, g_Defaults.PerpPoolSize, STRIDE_PERP);
        AllocateAppearancePool(&g_PoolMesh, g_Defaults.MeshPoolSize, STRIDE_MESH);
        AllocateAppearancePool(&g_PoolOriented, g_Defaults.OrientedPoolSize, STRIDE_ORIENTED);
        AllocateAppearancePool(&g_PoolDust, g_Defaults.DustPoolSize, STRIDE_DUST);
        AllocateAppearancePool(&g_PoolBeam, g_Defaults.BeamPoolSize, STRIDE_BEAM);
        ComputeDrawBufferHints();
    }
#pragma runtime_checks("", restore)

    static_assert(sizeof(AlchemyVertex) == ALCHEMY_VERTEX_STRIDE,
                  "FAlchemyVertex must match FUN_06208aa0 stride 0x18");

    // Field pointers are borrowed from the captured vector range. Alive callbacks
    // reload the slot; only an erase refreshes the loop end. Particle arguments alias
    // the stored position/velocity and age directly, including on exception paths.
    void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly)
    {
        IDAComponent** position = owner->m_AssociatedFields;
        IDAComponent** loopEnd = position;
        if (owner->m_FieldCount != 0)
            loopEnd += owner->m_FieldCount;
        if (position == loopEnd)
            return;
        do
        {
            if ((unsigned char)AsFXNode(*position)->IsNodeDead() != 0)
            {
                owner->EraseAssociatedField(position);
                loopEnd = owner->m_AssociatedFields + owner->m_FieldCount;
            }
            else
            {
                AsFXNode(*position)->BeginField(owner);
                PooledParticle* particle = owner->m_InstanceListHead;
                while (particle != nullptr)
                {
                    if (!liveItemsOnly || particle->Age < particle->Duration)
                        AsFXNode(*position)->ApplyFieldToVel(&particle->Pos.x, &particle->Age);
                    particle = particle->Next;
                }
                AsFXNode(*position)->EndField();
                ++position;
            }
        } while (position != loopEnd);
    }
} // namespace AlchemyImpl
