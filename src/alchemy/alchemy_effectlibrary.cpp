// The method bodies of CFXEffectLibrary: the archetype registry, ALE load and save, and effect
// instantiation. Declared in alchemy_effectlibrary.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#include "alchemy_effectlibrary.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "alchemy_common.h"
#include "alchemy_effectarchetype.h"
#include "alchemy_effectobject.h"
#include "Port/BitCast.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    CFXEffectLibrary::MapStorageOwner::~MapStorageOwner() noexcept(false)
    {
        if (storage != nullptr)
        {
            ArchetypeMap* current = storage;
            storage = nullptr;
            owner->DestroyMapStorage(current);
        }
    }

    CFXEffectLibrary::~CFXEffectLibrary() noexcept(false)
    {
        DetachEffectList();
    }

    Genresult DACOM_API CFXEffectLibrary::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, Iids::g_FXEffectLibrary) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IFxEffectLibrary*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CFXEffectLibrary::Release()
    {
        // FUN_06222ab0 (vtable slot 2 at 0624d980): the decrement saturates at 0, and the
        // count (+0x24) is set back to 1 before the map teardown (FUN_06222cc0) and
        // operator delete.
        if (m_RefCount != 0)
            --m_RefCount;
        if (m_RefCount != 0)
            return m_RefCount;

        m_RefCount = 1;
        this->~CFXEffectLibrary();
        ::operator delete(this);
        return 0;
    }

    Genresult DACOM_API CFXEffectLibrary::BindAlchemy(IAlchemy* alchemy, IFxNodeLibrary* nodeLibrary)
    {
        g_EffectAlchemy = alchemy;
        g_EffectNodeLibrary = nodeLibrary;
        return GR_OK;
    }

    // FUN_0621fd50: the unsigned-key map owns archetypes; each stable map
    // record also carries borrowed Next/Prev links for insertion-order iteration.
    // Temporary smart-pointer copies preserve the individual reference calls.
    Genresult DACOM_API CFXEffectLibrary::InsertArchetype(IFxEffectArchetype* archetype,
                                                          unsigned long* outHash)
    {
        const unsigned long hash = g_EffectAlchemy->HashNodeName(archetype->GetName());
        ALELibEntry::ArchetypeReference existing;
        if (FindByHash(hash, &existing.m_Archetype) >= 0)
        {
            const char* newName = archetype->GetName();
            const char* existingName = existing.m_Archetype->GetName();
            if (std::strcmp(existingName, newName) != 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxEffect.cpp",
                      0x2d3, "Different name generates same Hash");
            }
            return GR_GENERIC;
        }
        if (outHash != nullptr)
            *outHash = hash;
        ALELibEntry* inserted = nullptr;
        {
            ALELibEntry::ArchetypeReference owner(archetype);
            {
                ALELibEntry pair(owner);
                ArchetypeMap::iterator position = m_Entries->lower_bound(hash);
                if (position == m_Entries->end() || position->first != hash)
                {
                    ArchetypeMap::iterator entry = m_Entries->emplace_hint(position, hash, pair);
                    inserted = &entry->second;
                }
            }
        }
        if (inserted == nullptr)
            return GR_GENERIC;
        inserted->next = nullptr;
        if (m_Tail != nullptr)
        {
            m_Tail->next = inserted;
            inserted->prev = m_Tail;
        }
        else
        {
            inserted->prev = nullptr;
            m_Head = inserted;
        }
        m_Tail = inserted;
        ++m_EntryCount;
        return GR_OK;
    }

    Genresult DACOM_API CFXEffectLibrary::RemoveByHash(unsigned long hash)
    {
        ArchetypeMap::iterator found = m_Entries->find(hash);
        if (found == m_Entries->end())
            return GR_GENERIC;
        ALELibEntry* entry = &found->second;
        ALELibEntry* prev = entry->prev;
        ALELibEntry* next = entry->next;
        if (prev != nullptr)
            prev->next = next;
        else
            m_Head = next;
        if (next != nullptr)
            next->prev = prev;
        else
            m_Tail = prev;
        entry->prev = nullptr;
        entry->next = nullptr;
        {
            ArchetypeMap::node_type removed = m_Entries->extract(found);
            removed.mapped().reference.Reset();
        }
        --m_EntryCount;
        return GR_OK;
    }

    // FUN_06220020 (this, Param1, Key, Out):
    //   operator_new(0x24) and the effect constructor inline (count +0x20 = 1) come FIRST;
    //   this->+0x2C FindByHash(Key as a raw dword, &Archetype); non-zero -> Release the
    //   archetype if one came back, return -8 -- the new effect is not released (retail
    //   leaks it on this path).
    //   Otherwise Desc = {8, "FxEffect" (0x06256054), Archetype, Param1}; Result = effect
    //   +0x48 Initialize(&Desc); if Out != 0, *Out = effect -- whatever Result is; the
    //   archetype reference is released; return Result.
    Genresult DACOM_API CFXEffectLibrary::CreateEffect(IDAComponent* param1, void* key, IFxEffect** out)
    {
        CFXEffectObject* const effect = new CFXEffectObject();
        IFxEffectArchetype* archetype = nullptr;
        const unsigned long hash = (unsigned long)reinterpret_cast<unsigned int>(key);
        if (FindByHash(hash, &archetype) != GR_OK)
        {
            if (archetype != nullptr)
                archetype->Release();
            return GR_ALE_CREATE_FAIL;
        }

        FXEffectCreateDesc desc;
        desc.size = 8;
        desc.nameAt4 = "FxEffect";
        desc.archetype = archetype;
        desc.rootParent = param1;
        const Genresult result = effect->Initialize(reinterpret_cast<Aggdesc*>(&desc));
        if (out != nullptr)
            *out = effect;
        if (archetype != nullptr)
            archetype->Release();
        return result;
    }

    Genresult DACOM_API CFXEffectLibrary::SaveALE(IFileSystem* filesys)
    {
        ALEChunk chunk;
        chunk.m_Filesys = filesys;
        chunk.CreateNode(g_ALENodeName);
        chunk.OpenNode(g_ALENodeName);
        chunk.OpenChunk(filesys, g_ALENodeName, 1);
        const unsigned long versionBits = ALE_VERSION11_BITS;
        chunk.WriteBytes(&versionBits, 4);
        chunk.WriteBytes(&m_EntryCount, 4);
        ALELibEntry* entry = m_Head;
        while (entry != nullptr)
        {
            IFxEffectArchetype* archetype = entry->reference.m_Archetype;
            chunk.WriteString(archetype->GetName());
            unsigned char header16[16];
            archetype->GetHeader16(header16);
            chunk.WriteBytes(header16, 12);
            chunk.WriteBytes(header16 + 12, 4);
            unsigned long recCount = archetype->GetRec16Count();
            chunk.WriteBytes(&recCount, 4);
            for (long index = 0; index < (long)recCount; ++index)
            {
                ALERec16 rec;
                archetype->GetRec16((unsigned long)index, &rec);
                chunk.WriteBytes(&rec, 16);
            }
            recCount = archetype->GetRec8Count();
            chunk.WriteBytes(&recCount, 4);
            for (long index = 0; index < (long)recCount; ++index)
            {
                ALERec8 rec;
                archetype->GetRec8((unsigned long)index, &rec);
                chunk.WriteBytes(&rec, 8);
            }
            entry = entry->next;
        }
        chunk.OpenNode(g_ALELeaveNode);
        chunk.CloseChunk();
        return GR_OK;
    }

    // LAB_06220310: failed header reads close only; failed record-count reads
    // take the successful leave/close epilogue. Neither path releases the current
    // archetype. Its construction EH owns storage only until construction ends.
    Genresult DACOM_API CFXEffectLibrary::LoadALE(IFileSystem* filesys)
    {
        if (filesys->OpenNode(g_ALENodeName) == 0)
            return GR_ALE_LOAD_FAIL;

        ALEChunk chunk;
        chunk.OpenChunk(filesys, g_ALENodeName, 0);
        unsigned long versionBits = 0;
        long count = 0;
        if (chunk.ReadBytes(&versionBits, 4) < 0 || chunk.ReadBytes(&count, 4) < 0)
        {
            chunk.CloseChunk();
            return GR_ALE_LOAD_FAIL;
        }

        const float version = BitCast<float>(versionBits);
        const float threshold = BitCast<float>(ALE_VERSION11_BITS);

        for (long index = 0; index < count; ++index)
        {
            CFXEffectArchetype* const archetype = new (std::nothrow) CFXEffectArchetype();
            char name[ALE_NAME_MAX];
            if (chunk.ReadString(name, ALE_NAME_MAX) < 0)
            {
                archetype->Release();
                continue;
            }
            archetype->SetName(name);

            unsigned char header16[16];
            // Less or unordered skips the two header reads.
            if (version >= threshold)
            {
                if (chunk.ReadBytes(header16, 12) < 0 || chunk.ReadBytes(header16 + 12, 4) < 0)
                {
                    chunk.CloseChunk();
                    return GR_ALE_LOAD_FAIL;
                }
            }
            else
            {
                std::memset(header16, 0, sizeof(header16));
            }
            archetype->SetHeader16(header16);

            long recCount = 0;
            if (chunk.ReadBytes(&recCount, 4) < 0)
                break;
            for (long recIndex = 0; recIndex < recCount; ++recIndex)
            {
                ALERec16 rec;
                if (chunk.ReadBytes(&rec, 16) < 0)
                    break;
                archetype->AddRec16(&rec, nullptr, rec.d);
            }

            if (chunk.ReadBytes(&recCount, 4) < 0)
                break;
            for (long recIndex = 0; recIndex < recCount; ++recIndex)
            {
                ALERec8 rec;
                if (chunk.ReadBytes(&rec, 8) < 0)
                    break;
                archetype->AddRec8(&rec);
            }
            InsertArchetype(archetype, nullptr);
            archetype->Release();
        }

        filesys->OpenNode(g_ALELeaveNode);
        chunk.CloseChunk();
        return GR_OK;
    }

    Genresult DACOM_API CFXEffectLibrary::ClearEffects()
    {
        m_EntryCount = 0;
        ClearEffectList();
        return GR_OK;
    }

    Genresult DACOM_API CFXEffectLibrary::EnumerateArchetypes(EffectLibraryEnumCallback callback,
                                                            void* context)
    {
        ALELibEntry* entry = m_Head;
        while (entry != nullptr)
        {
            if (callback(entry->reference.m_Archetype, context) != 0)
                break;
            entry = entry->next;
        }
        return GR_OK;
    }

    // LAB_06220760 (this, Hash, Out): FUN_06222000 lower_bound on the map at this+4;
    // end or node key (+0xC) above Hash -> return -1, *Out untouched. Hit: *Out = node value
    // (+0x18) -- no null test on Out -- then AddRef on it, return 0.
    Genresult DACOM_API CFXEffectLibrary::FindByHash(unsigned long hash, IFxEffectArchetype** out)
    {
        ArchetypeMap::iterator entry = m_Entries->find(hash);
        if (entry == m_Entries->end())
            return GR_GENERIC;
        IFxEffectArchetype* found = entry->second.reference.m_Archetype;
        *out = found;
        found->AddRef();
        return GR_OK;
    }

    Genresult DACOM_API CFXEffectLibrary::MakeUniqueName(const char* name, const char** out)
    {
        const char* currentName = name;
        char base[0x100];
        char ext[0x20];
        int suffix = 0;
        while (ContainsHash(HashNameCRC(currentName)))
        {
            if (suffix == 0)
            {
                std::strcpy(base, currentName);
                char* hashMark = std::strrchr(base, '#');
                if (hashMark != nullptr)
                {
                    *hashMark = '\0';
                    suffix = MsvcrtAtoi(hashMark + 1);
                }
                const char* dot = std::strrchr(currentName, '.');
                if (dot != nullptr)
                    std::strcpy(ext, dot);
                else
                    ext[0] = '\0';
            }
            // Retail's counter wraps at 32 bits; unsigned avoids signed overflow.
            unsigned int suffixBits;
            suffixBits = (unsigned int)suffix;
            ++suffixBits;
            suffix = (int)suffixBits;
            std::sprintf(g_EffectResolvedName, "%s#%d%s", base, suffix, ext);
            currentName = g_EffectResolvedName;
        }
        *out = currentName;
        return GR_OK;
    }

    Genresult DACOM_API CFXEffectLibrary::RemapAllRec16FieldD(unsigned long oldID,
                                                               unsigned long newID)
    {
        ALELibEntry* entry = m_Head;
        while (entry != nullptr)
        {
            entry->reference.m_Archetype->RemapRec16FieldD(oldID, newID);
            entry = entry->next;
        }
        return GR_OK;
    }

    unsigned char CFXEffectLibrary::ContainsHash(unsigned long hash) const
    {
        return m_Entries->find(hash) != m_Entries->end() ? 1 : 0;
    }

    void CFXEffectLibrary::DetachEffectList()
    {
        while (m_Head != nullptr)
        {
            ALELibEntry* entry = m_Head;
            m_Head = entry->next;
            entry->next = nullptr;
            entry->prev = nullptr;
        }
        m_Head = nullptr;
        m_Tail = nullptr;
    }

    void CFXEffectLibrary::ClearMapEntries(ArchetypeMap* storage)
    {
        for (ArchetypeMap::reverse_iterator entry = storage->rbegin();
             entry != storage->rend(); ++entry)
        {
            entry->second.reference.Reset();
        }
        storage->clear();
    }

    void CFXEffectLibrary::DestroyMapStorage(ArchetypeMap* storage)
    {
        ClearMapEntries(storage);
        delete storage;
        m_Entries = nullptr;
    }

    void CFXEffectLibrary::ClearEffectList()
    {
        DetachEffectList();
        ClearMapEntries(m_Entries);
    }

} // namespace AlchemyImpl
