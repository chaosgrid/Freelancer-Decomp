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
#include "FXParticleAppearance.h" // ParticleAppRecord (the g_PoolParticle record)

// The concrete ramp classes the node-lib readers construct with `new`, as retail does
// (FUN_06229eb0 / FUN_06229f00 children, the FUN_06227c70 IAnimatedSingle children).
#include "Ramp.h"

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
    const unsigned long ALCHEMY_VERTEX_STRIDE = 0x18; // FUN_06208aa0 pointer += 0x18
    // FUN_06203c20 / FUN_06203480 defaults when the key or parser is missing.
    const unsigned long DEFAULT_POOL_SIZE = 1000;
    const unsigned long DEFAULT_USE_MATERIAL_BATCHER = 1;

    // FUN_0623ebc0 element sizes (third arg) per appearance pool.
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

    // FUN_0623f1f0's state (DAT_06257bac) and call counter (DAT_06257bb0).
    unsigned long g_AlchemyRandState = 0;
    unsigned long g_AlchemyRandCounter = 0;
    // DAT_0624bc98 (0x3b808081 = 1/255).
    const float ALCHEMY_RAND_SCALE = 0.003921568859368563f;

    void UnlinkPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node)
    {
        PoolLink* prev = node->prev;
        PoolLink* next = node->next;
        if (prev != nullptr)
            prev->next = next;
        else
            *head = next;
        if (next != nullptr)
            next->prev = prev;
        else
            *tail = prev;
        node->next = nullptr;
        node->prev = nullptr;
    }

    void AppendPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node)
    {
        node->next = nullptr;
        node->prev = *tail;
        if (*tail != nullptr)
            (*tail)->next = node;
        else
            *head = node;
        *tail = node;
    }

    // As UnlinkPoolNode/AppendPoolNode, on PooledParticle's own Next/Prev (the per-node
    // particle list).
    void UnlinkParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        PooledParticle* prev = node->prev;
        PooledParticle* next = node->next;
        if (prev != nullptr)
            prev->next = next;
        else
            *head = next;
        if (next != nullptr)
            next->prev = prev;
        else
            *tail = prev;
        node->next = nullptr;
        node->prev = nullptr;
    }

    void AppendParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        node->next = nullptr;
        node->prev = *tail;
        if (*tail != nullptr)
            (*tail)->next = node;
        else
            *head = node;
        *tail = node;
    }

    // The link-in half of FUN_0620be90 (0x0620bee4..0x0620bf04): Prev = 0,
    // Next = head, old head's Prev = node, head = node, and tail = node when the
    // tail was empty. The beam spawn prepends; everything else appends.
    void PrependParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        node->prev = nullptr;
        node->next = *head;
        if (*head != nullptr)
            (*head)->prev = node;
        PooledParticle* oldTail = *tail;
        *head = node;
        if (oldTail == nullptr)
            *tail = node;
    }

    void AppearancePool::ResetLists()
    {
        m_FreeCount = 0;
        m_UsedHead = nullptr;
        m_UsedTail = nullptr;
        m_FreeHead = nullptr;
        m_FreeTail = nullptr;
    }

    void ReleaseComPtr(IDAComponent** slot);

    void AppearancePool::Free()
    {
        // FUN_0623eb40 (and the same prologue of FUN_0623ebc0) first unlinks every node of the
        // used (+0x14/+0x18) and free (+0x1c/+0x20) chains one by one; the port does not walk
        // the chains: it frees the item and node buffers (the nodes live in the latter), zeroes
        // stride and capacity, and ResetLists zeroes the free count and the four chain ends.
        // No COM release of any live item -- the per-item teardown
        // (IFxMesh slot 7, the particle record's child effects) belongs to the erasers.
        // On the perp/dust pools +0x30 is a float triple, not a COM pointer.
        ::operator delete(m_Items);
        ::operator delete(m_FreeNodes);
        m_Items = nullptr;
        m_FreeNodes = nullptr;
        m_Stride = 0;
        m_Capacity = 0;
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


    // FUN_062257b0 thiscall RET 4: *slot = value; if value: AddRef (+4). No QI,
    // no Release of the previous pointer (listing 062257b0–062257c6).
    IDAComponent** AssignComPtr(IDAComponent** slot, IDAComponent* value)
    {
        *slot = value;
        if (value != nullptr)
            value->AddRef();
        return slot;
    }

    // FUN_062257d0 thiscall RET 0: if *slot: Release (+8); *slot = 0.
    // XREF unwind 06248e06 / 06248e11 / 06248ed6 / 06248f06 and item+0x30.
    void ReleaseComPtr(IDAComponent** slot)
    {
        if (*slot == nullptr)
            return;
        (*slot)->Release();
        *slot = nullptr;
    }

    PooledParticle* ParticleFromUsedLink(AppearancePool* pool, PoolLink* link)
    {
        if (pool == nullptr || link == nullptr || pool->m_Items == nullptr ||
            pool->m_FreeNodes == nullptr || pool->m_Stride < 0x30)
            return nullptr;
        const unsigned long index = (unsigned long)(link - pool->m_FreeNodes);
        if (index >= pool->m_Capacity)
            return nullptr;
        return reinterpret_cast<PooledParticle*>(static_cast<unsigned char*>(pool->m_Items) +
                                                  index * pool->m_Stride);
    }

    // FUN_0620be90 / FUN_06215f40: AppearancePool::AllocItem + 6 floats + 1/duration. Not poolSize loop.
    void* EmitOneParticle(AppearancePool* pool, CGenericFXObjectBase* appearance, const float* six, float age,
                          float duration)
    {
        if (pool == nullptr || six == nullptr || duration == 0.0f)
            return nullptr;
        unsigned char* item = static_cast<unsigned char*>(pool->AllocItem());
        if (item == nullptr)
            return nullptr;
        PooledParticle* particle = reinterpret_cast<PooledParticle*>(item);
        particle->appearance = appearance;
        particle->pos = {six[0], six[1], six[2]};
        particle->vel = {six[3], six[4], six[5]};
        particle->age = age;
        particle->duration = duration;
        particle->invDuration = 1.0f / duration;
        // Mesh particles never come through here: CFXMeshAppearance overrides EmitOne with
        // FUN_06224c20 (FXMeshAppearance.cpp), which asks the mesh factory and fills
        // Extra2 +0x30 itself. Particle (0x74) records never come through here either:
        // CFXParticleAppearance::SpawnParticle (FUN_0622f6a0) allocates and fills them itself.
        //
        // Perp and dust (stride 0x3C, STRIDE_DUST == STRIDE_PERP) keep three floats at
        // +0x30 (perp's persisted billboard axis, FUN_06233330; dust's previous
        // view-space position), not a COM pointer, so they are zeroed instead -- pool
        // storage is a raw new[], and the first frame reads them.
        if (pool->m_Stride == STRIDE_PERP)
        {
            Vector* axis = &reinterpret_cast<PooledPerpParticle*>(item)->axis;
            *axis = {0.0f, 0.0f, 0.0f};
        }
        else if (pool->m_Stride >= 0x34)
            AssignComPtr(&reinterpret_cast<PooledBeamParticle*>(item)->Field_0x30, nullptr);
        return particle;
    }

    // FUN_0623f1f0: the module's shift-register generator. State S = DAT_06257bac,
    // call counter C = DAT_06257bb0 (both 0 at load).
    //   Mixed = ((S & 0xff) << 8) ^ (S & 0xff00) | ((C ^ S) & 0xff)
    //   Bit   = ((S >> 14) & 1) ^ (S & 1);  C += 1
    //   S     = Bit + Mixed * 2
    //   return ((S & 0xff) ^ ((S >> 8) & 0xff)) * DAT_0624bc98 (1/255), in [0, 1].
    // The product (0x0623f250) is left unrounded on the x87 stack, so it is returned as
    // double; an 8-bit integer times a 24-bit mantissa is exact in double.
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

    // FUN_062188c0 (basic; perp FUN_06234c70, rect FUN_0623a4a0, oriented FUN_0622de40 are
    // the same instructions; beam FUN_0620bda0) over Owner's own particle list: Age = Dt +
    // Age; not greater than Duration (or unordered) integrates pos += vel * Dt, greater
    // erases through FUN_06217ae0 -- unlink, decrement the owning appearance's live count
    // ([item+8] + 0xe4, only when [item+8] is non-null), free the slot (FUN_0623ecf0).
    // No Dt, pool or count guards. Only the billboard and beam pools come here; the
    // particle appearance has its own (FUN_06230370 / FUN_0622ff00).
#pragma optimize("", off)
#pragma float_control(except, on, push)
    __declspec(noinline) void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool,
                                           const float& dt)
    {
        PooledParticle* particle = owner->m_InstanceListHead;
        while (particle != nullptr)
        {
            particle->age = (float)((double)dt + particle->age);
            if (particle->age > particle->duration)
            {
                PooledParticle* const next = particle->next;
                UnlinkParticleNode(&owner->m_InstanceListHead, &owner->m_InstanceListTail, particle);
                CGenericFXObjectBase* const itemAppearance =
                    particle->appearance;
                if (itemAppearance != nullptr)
                    --itemAppearance->m_LiveInstanceCount;
                ReleaseAppearancePoolItem(pool, particle);
                particle = next;
            }
            else
            {
                // Retail rounds only the Z product before the three additions.
                const double deltaX = (double)dt * particle->vel.x;
                const double deltaY = (double)dt * particle->vel.y;
                const float deltaZ = (float)((double)dt * particle->vel.z);
                particle->pos.x = (float)(deltaX + particle->pos.x);
                particle->pos.y = (float)(deltaY + particle->pos.y);
                particle->pos.z = (float)((double)deltaZ + particle->pos.z);
                particle = particle->next;
            }
        }
    }
#pragma float_control(pop)
#pragma optimize("", on)

    void* AppearancePool::AllocItem()
    {
        // FUN_0623ec90. Retail XREF only from emit-one (FUN_0620be90 / FUN_06211440 /
        // FUN_06215f40 / FUN_06234ab0 / FUN_0623a2e0): copy 6 floats + lifetime.
        // Not IAlchemy::Initialize / BeginDraw / IFxEffect+0x48. No poolSize one-shot.
        if (m_FreeHead == nullptr)
            return nullptr;
        PoolLink* node = m_FreeHead;
        m_FreeCount -= 1;
        UnlinkPoolNode(&m_FreeHead, &m_FreeTail, node);
        AppendPoolNode(&m_UsedHead, &m_UsedTail, node);
        const unsigned long linkOffset = (unsigned long)(
            reinterpret_cast<std::uintptr_t>(node) -
            reinterpret_cast<std::uintptr_t>(m_FreeNodes));
        const unsigned long itemOffset = (linkOffset >> 3) * m_Stride;
        return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(m_Items) +
                                       itemOffset);
    }

    void AppearancePool::FreeItem(void* item)
    {
        const unsigned long offset = (unsigned long)(
            reinterpret_cast<std::uintptr_t>(item) -
            reinterpret_cast<std::uintptr_t>(m_Items));
        const unsigned long index = offset / m_Stride;
        PoolLink* const node = &m_FreeNodes[index];
        UnlinkPoolNode(&m_UsedHead, &m_UsedTail, node);
        AppendPoolNode(&m_FreeHead, &m_FreeTail, node);
        ++m_FreeCount;
    }

    template <typename ComponentType> struct PoolComponentSlotOwner
    {
        ComponentType** m_Slot;

        void Release()
        {
            ComponentType** const current = m_Slot;
            m_Slot = nullptr;
            if (*current != nullptr)
            {
                (*current)->Release();
                *current = nullptr;
            }
        }

        ~PoolComponentSlotOwner() noexcept(false)
        {
            if (m_Slot != nullptr)
                Release();
        }
    };

    void ReleaseAppearancePoolItem(AppearancePool* pool, void* item)
    {
        unsigned char* const bytes = static_cast<unsigned char*>(item);
        if (pool == &g_PoolMesh)
        {
            IFxMesh** const meshSlot = &reinterpret_cast<PooledMeshParticle*>(bytes)->mesh;
            PoolComponentSlotOwner<IFxMesh> meshOwner = {meshSlot};
            if (*meshSlot != nullptr)
                (*meshSlot)->Destroy();
            meshOwner.Release();
        }
        else if (pool->m_Stride != STRIDE_PERP && pool->m_Stride >= 0x34 &&
                 pool != &g_PoolParticle)
        {
            ReleaseComPtr(&reinterpret_cast<PooledBeamParticle*>(bytes)->Field_0x30);
        }
        if (pool == &g_PoolParticle)
        {
            ParticleAppRecord* const record = reinterpret_cast<ParticleAppRecord*>(bytes);
            IFxEffect** const life = &record->lifeEffect;
            IFxEffect** const death = &record->deathEffect;
            PoolComponentSlotOwner<IFxEffect> lifeOwner = {life};
            PoolComponentSlotOwner<IFxEffect> deathOwner = {death};
            if (*life != nullptr)
                (*life)->DestroyNodes(reinterpret_cast<void*>(7));
            if (*death != nullptr)
                (*death)->DestroyNodes(reinterpret_cast<void*>(7));
            deathOwner.Release();
            lifeOwner.Release();
        }
        pool->FreeItem(item);
    }


    void AllocateAppearancePool(AppearancePool* pool, unsigned long count, unsigned long stride)
    {
        while (pool->m_UsedHead != nullptr)
        {
            PoolLink* const node = pool->m_UsedHead;
            pool->m_UsedHead = node->next;
            node->next = nullptr;
            node->prev = nullptr;
        }
        pool->m_UsedHead = nullptr;
        pool->m_UsedTail = nullptr;
        while (pool->m_FreeHead != nullptr)
        {
            PoolLink* const node = pool->m_FreeHead;
            pool->m_FreeHead = node->next;
            node->next = nullptr;
            node->prev = nullptr;
        }
        pool->m_FreeHead = nullptr;
        pool->m_FreeTail = nullptr;
        if (pool->m_Items != nullptr)
            ::operator delete(pool->m_Items);
        pool->m_Items = nullptr;
        if (pool->m_FreeNodes != nullptr)
            ::operator delete(pool->m_FreeNodes);
        pool->m_FreeNodes = nullptr;
        pool->m_Stride = stride;
        pool->m_Capacity = count;
        pool->m_FreeCount = count;
        const unsigned long itemBytes = count * stride;
        pool->m_Items = ::operator new(itemBytes);
        const unsigned long linkBytes = count * sizeof(PoolLink);
        pool->m_FreeNodes = static_cast<PoolLink*>(::operator new(linkBytes));
        unsigned long index = 0;
        for (index = 0; index < pool->m_Capacity; ++index)
            AppendPoolNode(&pool->m_FreeHead, &pool->m_FreeTail, &pool->m_FreeNodes[index]);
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

    // FUN_06203c20 value parse: strspn charset, then "true"/"yes"/"false"/"no", else atoi/strtoul.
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

    // FUN_06203c20 owns only the parser across exceptions; an open section is
    // closed on the normal GetString path. DAT_06257f80 is shared across reads.
    char g_AlchemyINIBuffer[0x400] = {};

    struct AlchemyINIParserRef
    {
        IProfileParser* parser = nullptr;

        ~AlchemyINIParserRef()
        {
            if (parser != nullptr)
                parser->Release();
        }
    };

    unsigned long ReadAlchemyINIValue(ICOManager* manager, IProfileParser* parser,
                                     const char* sectionName, const char* key,
                                     unsigned long defaultValue, unsigned long* out)
    {
        unsigned long localResult =
            (unsigned long)reinterpret_cast<uintptr_t>(parser);
        if (out == nullptr)
            out = &localResult;

        AlchemyINIParserRef owned;
        owned.parser = parser;
        if (owned.parser != nullptr)
            owned.parser->AddRef();
        if (owned.parser == nullptr &&
            manager->QueryInterface(Iids::g_ProfileParser,
                                    reinterpret_cast<void**>(&owned.parser)) != GR_OK)
            return *out;

        *out = defaultValue;
        void* section = owned.parser->OpenSection(sectionName, 3);
        if (section == nullptr)
            return *out;

        const int got = owned.parser->GetString(section, key, g_AlchemyINIBuffer, 0x400);
        if (got != 0)
            *out = ParseAlchemyINIValue(g_AlchemyINIBuffer, defaultValue);
        owned.parser->CloseSection(section);
        // Capture the value before Owned releases the parser, as 06203dfe does.
        return *out;
    }

    // RTC stack poisoning would otherwise seed the two intentionally untouched
    // retail words with a compiler-defined value before either parser QI.
#pragma runtime_checks("", off)
    void ApplyAlchemyINIAndPools(ICOManager* manager)
    {
        // The two inline retail reads seed their defaults only after parser QI.
        // A QI failure leaves these stack words untouched; there is no fallback.
        unsigned long basicPoolSize;
        unsigned long particlePoolSize;
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "FxBasicAppearance.poolSize",
                            DEFAULT_POOL_SIZE, &basicPoolSize);
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "FxParticleAppearance.poolSize",
                            DEFAULT_POOL_SIZE, &particlePoolSize);
        g_Defaults.basicPoolSize = basicPoolSize;
        g_Defaults.particlePoolSize = particlePoolSize;
        g_Defaults.rectPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxRectAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.perpPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxPerpAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.meshPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxMeshAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.orientedPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxOrientedAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.dustPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FLDustAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.beamPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FLBeamAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        // Retail reads this key but discards its value (0620398c onward).
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "Alchemy.useMaterialBatcher",
                            DEFAULT_USE_MATERIAL_BATCHER, nullptr);

        AllocateAppearancePool(&g_PoolBasic, g_Defaults.basicPoolSize, STRIDE_BASIC);
        AllocateAppearancePool(&g_PoolParticle, g_Defaults.particlePoolSize, STRIDE_PARTICLE);
        AllocateAppearancePool(&g_PoolRect, g_Defaults.rectPoolSize, STRIDE_RECT);
        AllocateAppearancePool(&g_PoolPerp, g_Defaults.perpPoolSize, STRIDE_PERP);
        AllocateAppearancePool(&g_PoolMesh, g_Defaults.meshPoolSize, STRIDE_MESH);
        AllocateAppearancePool(&g_PoolOriented, g_Defaults.orientedPoolSize, STRIDE_ORIENTED);
        AllocateAppearancePool(&g_PoolDust, g_Defaults.dustPoolSize, STRIDE_DUST);
        AllocateAppearancePool(&g_PoolBeam, g_Defaults.beamPoolSize, STRIDE_BEAM);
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
                    if (!liveItemsOnly || particle->age < particle->duration)
                        AsFXNode(*position)->ApplyFieldToVel(&particle->pos.x, &particle->age);
                    particle = particle->next;
                }
                AsFXNode(*position)->EndField();
                ++position;
            }
        } while (position != loopEnd);
    }
} // namespace AlchemyImpl
