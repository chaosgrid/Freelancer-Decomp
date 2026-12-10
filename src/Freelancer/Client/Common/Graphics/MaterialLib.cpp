// The client's material cache: one entry per material file, keyed by the CRC of its path and
// holding the texture, material, material-animation and mesh handles loaded from it, with a
// reference count; and the material-batcher sink a room's opaque pass observes the batcher
// through.
//
// Retail: freelancer.exe, Client\cmn\MaterialLib.cpp.

#include "MaterialLib.h"

#include "Core/PerfOptions.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "DALib/DALib.h"
#include "GameFlow/RoomControl.h"
#include "ReadFile/ReadFile.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <windows.h>

namespace Archetype
{
    struct CliMaterialEntry
    {
        unsigned long PathCRC;
        int TextureID;
        int MaterialID;
        void* MeshHandle;
        void* MatAnimHandle;
        int RefCount;

        // Init probe/entry fields from path CRC.
        void Init(char const* path);
    };

    // Init probe/entry fields from path CRC.
    // Retail: 0x0041acf0
    void CliMaterialEntry::Init(char const* path)
    {
        PathCRC = DACOM_CRC::GetCRC32(path);
        TextureID = -1;
        MaterialID = -1;
        MeshHandle = nullptr;
        MatAnimHandle = nullptr;
        RefCount = 1;
    }

    // Types and helpers local to this file.
    namespace
    {
        // The cache lock: initialised at load, deleted at exit. There is no lazy "initialised
        // yet?" latch -- every user just enters the lock.
        struct MaterialCacheLock
        {
            CRITICAL_SECTION Cs;

            MaterialCacheLock() { InitializeCriticalSection(&Cs); }
            ~MaterialCacheLock() { DeleteCriticalSection(&Cs); }

            MaterialCacheLock(MaterialCacheLock const&) = delete;
            MaterialCacheLock& operator=(MaterialCacheLock const&) = delete;
        };
        MaterialCacheLock g_MaterialCacheLock;

        // The cache, keyed by path CRC. The ENTRY lives in the tree node, not in a separate
        // allocation, so the pointer every caller holds stays valid until the node is erased.
        // At exit the nodes are only freed -- nothing is released through the libraries.
        std::map<unsigned long, CliMaterialEntry> g_MaterialCacheByCRC;

        // Returns whether the entry was inserted. Only when the key was ALREADY there does the
        // existing entry gain a reference -- after the lock has been released, as in the
        // original.
        // Retail: 0x0041a9a0
        bool FindOrInsertMaterialEntry(char const* path, CliMaterialEntry** out)
        {
            EnterCriticalSection(&g_MaterialCacheLock.Cs);
            CliMaterialEntry candidate;
            candidate.Init(path);
            std::pair<std::map<unsigned long, CliMaterialEntry>::iterator, bool> const result =
                g_MaterialCacheByCRC.insert(std::pair<unsigned long const, CliMaterialEntry>(
                    candidate.PathCRC, candidate));
            LeaveCriticalSection(&g_MaterialCacheLock.Cs);

            CliMaterialEntry* const entry = &result.first->second;
            *out = entry;
            if (!result.second)
                entry->RefCount += 1;
            return result.second;
        }

        // The texture library load into entry->TextureID, with a texture-group override while
        // the PERF_SLOT_HIGH_DETAIL_TEXTURES option is below 1.0. None of
        // DALib::g_TextureLib, filesys or entry is tested.
        // Retail: 0x0041ad30
        bool LoadMaterialTextures(IFileSystem* filesys, CliMaterialEntry* entry, unsigned arg)
        {
            unsigned long savedGroup = 0;
            bool restoreGroup = false;
            int groupOverride = (int)arg;

            // Unordered takes the plain load.
            if (GetPerfOptionSlot(PERF_SLOT_HIGH_DETAIL_TEXTURES) < 1.0f)
            {
                // A zero group arg refuses the load outright.
                if (groupOverride == 0)
                    return false;

                restoreGroup = true;
                // A negative arg (the -1 every caller passes) becomes 0x80.
                if (groupOverride < 0)
                    groupOverride = 0x80;

                DALib::g_TextureLib->GetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, &savedGroup);
                DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, (unsigned long)groupOverride);
            }

            Genresult const result = DALib::g_TextureLib->LoadTextureGroup(filesys, &entry->TextureID);

            if (restoreGroup)
                DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, savedGroup);

            // The texture id is not looked at.
            return result >= 0;
        }

        void DestroyMaterialEntryResources(CliMaterialEntry* entry)
        {
            if (entry->TextureID != -1)
            {
                DALib::g_TextureLib->GarbageCollect(entry->TextureID);
                entry->TextureID = -1;
            }

            if (entry->MaterialID != -1)
            {
                DALib::g_MaterialLib->DeleteGroup(entry->MaterialID);
                entry->MaterialID = -1;
            }

            if (entry->MatAnimHandle != nullptr)
            {
                DALib::g_MatAnimLibrary->UnloadAnimationGroup(entry->MatAnimHandle);
                entry->MatAnimHandle = nullptr;
            }

            if (entry->MeshHandle != nullptr)
            {
                DALib::g_VMeshLibrary->Unload(entry->MeshHandle);
                entry->MeshHandle = nullptr;
            }
        }
    } // namespace

    // Callers: this file's companion material walk, and the mesh holder load
    // (MeshHolder.cpp).
    // Retail: 0x0041aa50
    CliMaterialEntry* ResolveMaterialEntry(char const* path, bool forceApply, unsigned arg)
    {
        if (path == nullptr || path[0] == '\0')
            return nullptr;

        CliMaterialEntry* entry = nullptr;
        bool const inserted = FindOrInsertMaterialEntry(path, &entry);

        if (inserted)
        {
            // The DALib::OpenData-shaped descriptor, built inline.
            FileSystemDesc desc;
            desc.Init(path, "FileSystem");

            IFileSystem* fsOut = nullptr;
            Genresult const openResult = static_cast<IFileSystem*>(DALib::g_DataFileSystem)->CreateInstance(
                &desc, reinterpret_cast<void**>(&fsOut));
            if (openResult < 0)
            {
                // As in the original, the error and NOTHING else -- the empty entry stays in the
                // cache and is still returned below.
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: DATA: MaterialLib::Load(%s) couldn't load file.",
                      "E:\\FL\\Scratch\\Source\\Client\\cmn\\MaterialLib.cpp", 0x10a, path);
            }
            else
            {
                IFileSystem* const filesys = fsOut;

                bool const texOk = LoadMaterialTextures(filesys, entry, arg);

                // The material load's RESULT is what the failure test reads.
                Genresult materialResult = -1;
                if (DALib::g_MaterialLib != nullptr)
                    materialResult =
                        DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->MaterialID);

                // These library null tests are the original's.
                if (DALib::g_MatAnimLibrary != nullptr)
                    entry->MatAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
                if (DALib::g_VMeshLibrary != nullptr)
                    entry->MeshHandle = DALib::g_VMeshLibrary->Load(filesys, -1);

                // Nothing loaded at all -> the entry leaves the cache (erased under the lock)
                // and the result becomes null.
                if (!texOk && materialResult < 0 && entry->MeshHandle == nullptr &&
                    entry->MatAnimHandle == nullptr)
                {
                    unsigned long const key = entry->PathCRC;   // the node dies with the erase
                    EnterCriticalSection(&g_MaterialCacheLock.Cs);
                    g_MaterialCacheByCRC.erase(key);
                    LeaveCriticalSection(&g_MaterialCacheLock.Cs);
                    entry = nullptr;
                }
            }

            if (fsOut != nullptr)
                fsOut->Release();
        }

        if (entry == nullptr)
            return nullptr;

        // For a cache hit and a fresh load alike, with no library null test.
        if (forceApply && entry->MaterialID != -1)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(
                entry->MaterialID, nullptr, reinterpret_cast<void*>(0x3f800000));
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->MaterialID, 0.0f);
        }

        return entry;
    }

    // Retail: 0x0041ade0
    CliMaterialEntry* ResolveMaterialEntryFromFs(IFileSystem* filesys, char const* path,
                                                  bool forceApply, unsigned arg)
    {
        // The same steps as ResolveMaterialEntry from the caller's file system. Only a new
        // entry is loaded.
        CliMaterialEntry* entry = nullptr;
        bool const inserted = FindOrInsertMaterialEntry(path, &entry);

        if (inserted)
        {
            bool texOk = LoadMaterialTextures(filesys, entry, arg);

            Genresult materialResult = -1;
            if (DALib::g_MaterialLib != nullptr)
                materialResult = DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->MaterialID);

            if (DALib::g_MatAnimLibrary != nullptr)
                entry->MatAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
            if (DALib::g_VMeshLibrary != nullptr)
                entry->MeshHandle = DALib::g_VMeshLibrary->Load(filesys, -1);

            // Erasing the node frees the entry.
            if (!texOk && materialResult < 0 && entry->MeshHandle == nullptr &&
                entry->MatAnimHandle == nullptr)
            {
                unsigned long const key = entry->PathCRC;       // the node dies with the erase
                EnterCriticalSection(&g_MaterialCacheLock.Cs);
                g_MaterialCacheByCRC.erase(key);
                LeaveCriticalSection(&g_MaterialCacheLock.Cs);
                return nullptr;
            }
        }

        if (entry != nullptr && forceApply && entry->MaterialID != -1)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(
                entry->MaterialID, nullptr, reinterpret_cast<void*>(0x3f800000));
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->MaterialID, 0.0f);
        }
        return entry;
    }

    // Retail: 0x0041af40
    int ResolveMaterialEntryList(CliVc6Vector<CliMaterialPathPair> const* paths,
                                 CliMaterialEntry** out, int maximum)
    {
        int count = 0;
        if (paths == nullptr)
            return count;
        // More pairs than maximum is an error, reported once.
        if (paths->Begin != nullptr && (unsigned)(paths->End - paths->Begin) >
                                           (unsigned)maximum)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\n",
                  "E:\\FL\\Scratch\\Source\\Client\\cmn\\MaterialLib.cpp", 0x14a,
                  "too many material files passed to the material loader");
        }
        CliMaterialPathPair const* pair = paths->Begin;
        for (; pair != paths->End; ++pair)
        {
            if (count >= maximum)
                break;
            out[count] = ResolveMaterialEntry(pair->Path, true, pair->LibraryID);
            ++count;
        }
        return count;
    }

    // Force-realize one cache entry. Not a release. No library null test.
    // Retail: 0x0041afd0
    int ForceRealizeMaterialEntry(CliMaterialEntry* entry)
    {
        if (entry == nullptr)
            return -1;

        EnterCriticalSection(&g_MaterialCacheLock.Cs);
        if (entry->MaterialID != -1)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(
                entry->MaterialID, nullptr, reinterpret_cast<void*>(0x3f800000));
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->MaterialID, 0.0f);
        }
        LeaveCriticalSection(&g_MaterialCacheLock.Cs);
        return 0;
    }

    // Retail: 0x0041b030
    int ReleaseMaterialEntrySlot(CliMaterialEntry** slot)
    {
        int remaining = -1;
        if (*slot != nullptr)
        {
            EnterCriticalSection(&g_MaterialCacheLock.Cs);
            CliMaterialEntry* entry = *slot;
            if (entry != nullptr)
            {
                --entry->RefCount;
                if (entry->RefCount <= 0)
                    DestroyMaterialEntryResources(entry);
                remaining = entry->RefCount;
                // Erasing the node frees the entry with it; entry is not touched afterwards.
                if (remaining <= 0)
                {
                    unsigned long const key = entry->PathCRC;   // the node dies with the erase
                    g_MaterialCacheByCRC.erase(key);
                }
            }
            LeaveCriticalSection(&g_MaterialCacheLock.Cs);
        }
        *slot = nullptr;
        return remaining;
    }

    // Retail: 0x0041b150
    int FlushMaterialCache()
    {
        // Called once from the client shutdown. Under the cache lock, and with no library null
        // tests anywhere.
        EnterCriticalSection(&g_MaterialCacheLock.Cs);

        // Every entry's handles given back (DestroyMaterialEntryResources, the body
        // ReleaseMaterialEntrySlot also uses). Reference counts are ignored.
        int count = 0;
        std::map<unsigned long, CliMaterialEntry>::iterator it = g_MaterialCacheByCRC.begin();
        for (; it != g_MaterialCacheByCRC.end(); ++it)
        {
            ++count;
            DestroyMaterialEntryResources(&it->second);
        }

        // erase(begin, end): every entry is freed with its node.
        g_MaterialCacheByCRC.clear();

        LeaveCriticalSection(&g_MaterialCacheLock.Cs);

        return count;
    }
}

// The material-batcher sink.

// Types and helpers local to this file.
namespace
{
    // Raised by RoomBatcherBegin, dropped by RoomBatcherEnd; nothing reads it.
    unsigned char g_RoomBatchActive = 0;

    // The one IMaterialBatcherEvents of the client. While a room's opaque pass runs it is the
    // batcher's observer, and every queued record it flushes relights its object
    // (CRoomRuntime::LightObject) from the room and object stored with the record.
    struct CRoomBatcherSink final : public IMaterialBatcherEvents
    {
    private:
        unsigned long m_RefCount;

    public:
        CRoomBatcherSink()
            : m_RefCount(1)
        {
        }

        // Retail: 0x0041a750
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            // One interface: IMaterialBatcherEvents.
            if (strcmp(iid, Iids::g_MaterialBatcherEvents) == 0)
            {
                AddRef();
                *out = static_cast<IMaterialBatcherEvents*>(this);
                return GR_OK;
            }
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        // Retail: 0x0051e8e0
        unsigned long DACOM_API AddRef() override
        {
            ++m_RefCount;
            return m_RefCount;
        }

        // Retail: 0x0041a800
        unsigned long DACOM_API Release() override
        {
            // This runs on the static sink, whose count starts at 1 and only sees the batcher's
            // balanced AddRef / Release pairs, so the free is never reached; it is kept as in
            // the original.
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            free(this);
            return 0;
        }

        // Retail: 0x00451370
        void DACOM_API BeginFlush(unsigned char /*Clear*/) override
        {
        }

        // Retail: 0x00451370
        void DACOM_API EndFlush(unsigned char /*Clear*/) override
        {
        }

        void DACOM_API BeginRecord(void* /*Material*/, void* object, void* room) override;

        // Retail: 0x0041a630
        void DACOM_API EndRecord(void* /*Material*/, void* /*Object*/, void* /*Room*/) override
        {
        }
    };

    CRoomBatcherSink g_RoomBatcherSink;

    // Retail: 0x0041a640
    void DACOM_API CRoomBatcherSink::BeginRecord(void* /*Material*/, void* object, void* room)
    {
        // The record's two tags: the object and its room.
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, 0);
        if (object != nullptr)
            static_cast<CRoomRuntime*>(room)->LightObject(static_cast<CRoomObject*>(object));
    }
} // namespace

// Observer on, the room pass flag up.
// Retail: 0x0041a670
void RoomBatcherBegin()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    g_RoomBatchActive = 1;
    batcher->SetBinOrder(1, 1);
    batcher->SetEvents(static_cast<IMaterialBatcherEvents*>(&g_RoomBatcherSink));
}

// Flag down, flush every bin (so the sink sees each record), observer off.
// Retail: 0x0041a6b0
void RoomBatcherEnd()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    g_RoomBatchActive = 0;
    batcher->FlushAll(1);
    batcher->SetEvents(nullptr);
    batcher->SetBinOrder(1, -1);
}

// Tag the records queued from here on.
// Retail: 0x0041a6f0
void RoomBatcherTagObject(CRoomRuntime* room, CRoomObject* object)
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetRecordTag(object);
    batcher->SetRecordTagContext(room);
}

// Untag.
// Retail: 0x0041a720
void RoomBatcherUntagObject()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetRecordTag(nullptr);
    batcher->SetRecordTagContext(nullptr);
}
