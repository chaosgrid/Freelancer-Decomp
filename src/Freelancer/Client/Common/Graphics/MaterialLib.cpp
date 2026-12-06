// The client's material cache: one entry per material file, keyed by the CRC of its path and
// holding the texture, material, material-animation and mesh handles loaded from it, with a
// reference count; and the material-batcher sink a room's opaque pass observes the batcher
// through.
//
// Retail: freelancer.exe, Client\cmn\MaterialLib.cpp (0x0041a610..0x0041b150; static
// initialisers LAB_0041a610 for the sink, LAB_0041a860 and LAB_0041a890 for the cache).

#include "MaterialLib.h"

#include "Core/PerfOptions.h"      // GetPerfOptionSlot (FUN_005b3510)
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "DALib/DALib.h"
#include "GameFlow/RoomControl.h"   // CRoomRuntime::LightObject (FUN_0044ae80)
#include "ReadFile/ReadFile.h"          // IFileSystem (the inline "FileSystem" instance in FUN_0041aa50)
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <windows.h>

namespace Archetype
{
    // Retail size 0x18.
    struct CliMaterialEntry
    {
        unsigned long m_PathCRC;
        int m_TextureID;
        int m_MaterialID;
        void* m_VMeshHandle;
        void* m_MatAnimHandle;
        int m_RefCount;

        // FUN_0041acf0 — init probe/entry fields from path CRC.
        void Init(char const* path);
    };

    // FUN_0041acf0 — init probe/entry fields from path CRC.
    void CliMaterialEntry::Init(char const* path)
    {
        m_PathCRC = DACOM_CRC::GetCRC32(path);
        m_TextureID = -1;
        m_MaterialID = -1;
        m_VMeshHandle = nullptr;
        m_MatAnimHandle = nullptr;
        m_RefCount = 1;
    }

    // Types and helpers local to this file.
    namespace
    {
        // DAT_006166ec. LAB_0041a860 (static initializer) runs InitializeCriticalSection at load
        // and registers LAB_0041a880 (DeleteCriticalSection) through atexit (FUN_005b7e6c); a
        // namespace-scope object with that ctor/dtor pair is the same lifetime. There is no
        // lazy "initialised yet?" latch in retail -- every user just enters the lock.
        struct MaterialCacheLock
        {
            CRITICAL_SECTION cs;

            MaterialCacheLock() { InitializeCriticalSection(&cs); }
            ~MaterialCacheLock() { DeleteCriticalSection(&cs); }

            MaterialCacheLock(MaterialCacheLock const&) = delete;
            MaterialCacheLock& operator=(MaterialCacheLock const&) = delete;
        };
        MaterialCacheLock g_MaterialCacheLock;

        // DAT_006166d8: VC6 std::map<CRC, entry> -- the ENTRY lives in the tree node (value at
        // node + 0xc, the pointer every caller holds), not in a separate allocation. LAB_0041a890
        // builds it empty (FUN_0041b310) and registers LAB_0041a8c0, whose FUN_0041ba80 walk only
        // frees nodes -- nothing is released through the libraries at exit. std::map with the
        // entry by value has exactly those properties (node addresses are stable, so
        // &It->second is the retail node + 0xc pointer).
        std::map<unsigned long, CliMaterialEntry> g_MaterialCacheByCRC;

        // FUN_0041a9a0 (cdecl Path, CliMaterialEntry** Out) -> bool inserted. Its one caller is
        // FUN_0041ade0 (FUN_0041aa50 inlines the same body). FUN_0041b380 is the map's unique
        // insert. Only when the key was ALREADY there does the existing entry gain a reference
        // -- after the lock has been released, as retail does it.
        bool FindOrInsertMaterialEntry(char const* path, CliMaterialEntry** out)
        {
            EnterCriticalSection(&g_MaterialCacheLock.cs);
            CliMaterialEntry candidate;
            candidate.Init(path);
            std::pair<std::map<unsigned long, CliMaterialEntry>::iterator, bool> const result =
                g_MaterialCacheByCRC.insert(std::pair<unsigned long const, CliMaterialEntry>(
                    candidate.m_PathCRC, candidate));
            LeaveCriticalSection(&g_MaterialCacheLock.cs);

            CliMaterialEntry* const entry = &result.first->second;
            *out = entry;
            if (!result.second)
                entry->m_RefCount += 1;
            return result.second;
        }

        // FUN_0041ad30 (thiscall on the entry, RET 8: file system, group arg) -- TextureLib load
        // into Entry->TextureId (+0x04), with a texture-group override while the perf-option
        // float slot 1 (FUN_005b3510 = GetPerfOptionSlot, DAT_0067ed14) is below 1.0.
        // Retail tests none of TextureLib, Filesys or Entry.
        bool LoadMaterialTextures(IFileSystem* filesys, CliMaterialEntry* entry, unsigned arg)
        {
            unsigned long savedGroup = 0;
            bool restoreGroup = false;
            int groupOverride = (int)arg;

            // DAT_005c75dc = 1.0f; unordered takes the plain load.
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

            Genresult const result = DALib::g_TextureLib->LoadTextureGroup(filesys, &entry->m_TextureID);

            if (restoreGroup)
                DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, savedGroup);

            // The texture id is not looked at.
            return result >= 0;
        }

        void DestroyMaterialEntryResources(CliMaterialEntry* entry)
        {
            if (entry->m_TextureID != -1)
            {
                DALib::g_TextureLib->GarbageCollect(entry->m_TextureID);
                entry->m_TextureID = -1;
            }

            if (entry->m_MaterialID != -1)
            {
                DALib::g_MaterialLib->DeleteGroup(entry->m_MaterialID);
                entry->m_MaterialID = -1;
            }

            if (entry->m_MatAnimHandle != nullptr)
            {
                DALib::g_MatAnimLibrary->UnloadAnimationGroup(entry->m_MatAnimHandle);
                entry->m_MatAnimHandle = nullptr;
            }

            if (entry->m_VMeshHandle != nullptr)
            {
                DALib::g_VMeshLibrary->Unload(entry->m_VMeshHandle);
                entry->m_VMeshHandle = nullptr;
            }
        }
    } // namespace

    // FUN_0041aa50(path, bForceApply, arg) — cdecl, returns cache entry*.
    // Callers: this file's companion material walk, and the mesh holder load FUN_00420dd0
    // (MeshHolder.cpp).
    CliMaterialEntry* ResolveMaterialEntry(char const* path, bool forceApply, unsigned arg)
    {
        if (path == nullptr || path[0] == '\0')
            return nullptr;

        // FUN_0041a9a0's body, inlined here in retail.
        CliMaterialEntry* entry = nullptr;
        bool const inserted = FindOrInsertMaterialEntry(path, &entry);

        if (inserted)
        {
            // The DALib::OpenData-shaped descriptor, built inline.
            FileSystemDesc desc;
            desc.Init(path, "FileSystem");

            IFileSystem* fsOut = nullptr;
            Genresult const openResult = static_cast<IFileSystem*>(DALib::g_Data)->CreateInstance(
                reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&fsOut));
            if (openResult < 0)
            {
                // Retail quirk: the error and NOTHING else -- the empty entry stays in the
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
                        DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->m_MaterialID);

                // These library null tests are retail's.
                if (DALib::g_MatAnimLibrary != nullptr)
                    entry->m_MatAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
                if (DALib::g_VMeshLibrary != nullptr)
                    entry->m_VMeshHandle = DALib::g_VMeshLibrary->Load(filesys, -1);

                // Nothing loaded at all -> the entry leaves the cache (FUN_0041ba10 +
                // FUN_0041b590 under the lock) and the result becomes null.
                if (!texOk && materialResult < 0 && entry->m_VMeshHandle == nullptr &&
                    entry->m_MatAnimHandle == nullptr)
                {
                    unsigned long const key = entry->m_PathCRC;   // the node dies with the erase
                    EnterCriticalSection(&g_MaterialCacheLock.cs);
                    g_MaterialCacheByCRC.erase(key);
                    LeaveCriticalSection(&g_MaterialCacheLock.cs);
                    entry = nullptr;
                }
            }

            if (fsOut != nullptr)
                fsOut->Release();
        }

        if (entry == nullptr)
            return nullptr;

        // For a cache hit and a fresh load alike, with no library null test.
        if (forceApply && entry->m_MaterialID != -1)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(
                entry->m_MaterialID, nullptr, reinterpret_cast<void*>(0x3f800000));
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->m_MaterialID, 0.0f);
        }

        return entry;
    }

    CliMaterialEntry* ResolveMaterialEntryFromFs(IFileSystem* filesys, char const* path,
                                                  bool forceApply, unsigned arg)
    {
        // FUN_0041ade0: the same steps as FUN_0041aa50 from the caller's file system. Only a new
        // entry is loaded.
        CliMaterialEntry* entry = nullptr;
        bool const inserted = FindOrInsertMaterialEntry(path, &entry);

        if (inserted)
        {
            bool texOk = LoadMaterialTextures(filesys, entry, arg);

            Genresult materialResult = -1;
            if (DALib::g_MaterialLib != nullptr)
                materialResult = DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->m_MaterialID);

            if (DALib::g_MatAnimLibrary != nullptr)
                entry->m_MatAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
            if (DALib::g_VMeshLibrary != nullptr)
                entry->m_VMeshHandle = DALib::g_VMeshLibrary->Load(filesys, -1);

            // Erasing the node frees the entry (FUN_0041bd40 / FUN_0041bd10, FUN_0041b590).
            if (!texOk && materialResult < 0 && entry->m_VMeshHandle == nullptr &&
                entry->m_MatAnimHandle == nullptr)
            {
                unsigned long const key = entry->m_PathCRC;       // the node dies with the erase
                EnterCriticalSection(&g_MaterialCacheLock.cs);
                g_MaterialCacheByCRC.erase(key);
                LeaveCriticalSection(&g_MaterialCacheLock.cs);
                return nullptr;
            }
        }

        if (entry != nullptr && forceApply && entry->m_MaterialID != -1)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(
                entry->m_MaterialID, nullptr, reinterpret_cast<void*>(0x3f800000));
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->m_MaterialID, 0.0f);
        }
        return entry;
    }

    int ResolveMaterialEntryList(CliVc6Vector<CliMaterialPathPair> const* paths,
                                 CliMaterialEntry** out, int maximum)
    {
        // FUN_0041af40.
        int count = 0;
        if (paths == nullptr)
            return count;
        // More pairs than Max is an error, reported once.
        if (paths->begin != nullptr && (unsigned)(paths->end - paths->begin) >
                                           (unsigned)maximum)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\n",
                  "E:\\FL\\Scratch\\Source\\Client\\cmn\\MaterialLib.cpp", 0x14a,
                  "too many material files passed to the material loader");
        }
        CliMaterialPathPair const* pair = paths->begin;
        for (; pair != paths->end; ++pair)
        {
            if (count >= maximum)
                break;
            out[count] = ResolveMaterialEntry(pair->path, true, pair->arg);
            ++count;
        }
        return count;
    }

    // FUN_0041afd0 — force-realize one cache entry (Slot10 walk). Not a release. No library
    // null test.
    int ForceRealizeMaterialEntry(CliMaterialEntry* entry)
    {
        if (entry == nullptr)
            return -1;

        EnterCriticalSection(&g_MaterialCacheLock.cs);
        if (entry->m_MaterialID != -1)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(
                entry->m_MaterialID, nullptr, reinterpret_cast<void*>(0x3f800000));
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->m_MaterialID, 0.0f);
        }
        LeaveCriticalSection(&g_MaterialCacheLock.cs);
        return 0;
    }

    int ReleaseMaterialEntrySlot(CliMaterialEntry** slot)
    {
        int remaining = -1;
        if (*slot != nullptr)
        {
            EnterCriticalSection(&g_MaterialCacheLock.cs);
            CliMaterialEntry* entry = *slot;
            if (entry != nullptr)
            {
                --entry->m_RefCount;
                if (entry->m_RefCount <= 0)
                    DestroyMaterialEntryResources(entry);
                remaining = entry->m_RefCount;
                // Erasing the node frees the entry with it (retail FUN_0041b590 on the
                // equal_range); Entry is not touched afterwards.
                if (remaining <= 0)
                {
                    unsigned long const key = entry->m_PathCRC;   // the node dies with the erase
                    g_MaterialCacheByCRC.erase(key);
                }
            }
            LeaveCriticalSection(&g_MaterialCacheLock.cs);
        }
        *slot = nullptr;
        return remaining;
    }

    int FlushMaterialCache()
    {
        // FUN_0041b150 (cdecl), called once from the client shutdown. Under the cache lock, and
        // with no library null tests anywhere.
        EnterCriticalSection(&g_MaterialCacheLock.cs);

        // Every entry's handles given back (DestroyMaterialEntryResources, the body FUN_0041b030
        // also inlines). Reference counts are ignored.
        int count = 0;
        std::map<unsigned long, CliMaterialEntry>::iterator it = g_MaterialCacheByCRC.begin();
        for (; it != g_MaterialCacheByCRC.end(); ++it)
        {
            ++count;
            DestroyMaterialEntryResources(&it->second);
        }

        // erase(begin, end): every entry is freed with its node.
        g_MaterialCacheByCRC.clear();

        LeaveCriticalSection(&g_MaterialCacheLock.cs);

        return count;
    }
}

// The material-batcher sink.

// Types and helpers local to this file.
namespace
{
    // DAT_006166d4 -- raised by FUN_0041a670, dropped by FUN_0041a6b0; nothing reads it.
    unsigned char g_RoomBatchActive = 0;

    // DAT_006166bc -- the one IMaterialBatcherEvents the exe implements: vptr 0x005c9230 and a
    // reference count DAT_006166c0, both stored by the static initializer LAB_0041a610. While a
    // room's slot-7 pass runs it is the batcher's observer, and every queued record it flushes
    // relights its object (FUN_0044ae80) from the room and object stored with the record.
    struct CRoomBatcherSink final : public IMaterialBatcherEvents
    {
    private:
        unsigned long m_RefCount; // +0x04 DAT_006166c0

    public:
        CRoomBatcherSink()
            : m_RefCount(1)
        {
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            // LAB_0041a750: the interface table 0x005c9268 holds this one entry.
            if (strcmp(iid, Iids::g_MaterialBatcherEvents) == 0)
            {
                AddRef();
                *out = static_cast<IMaterialBatcherEvents*>(this);
                return GR_OK;
            }
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        unsigned long DACOM_API AddRef() override
        {
            // LAB_0051e8e0.
            ++m_RefCount;
            return m_RefCount;
        }

        unsigned long DACOM_API Release() override
        {
            // LAB_0041a800 (ICF-shared with FScriptCamSink::Release). Retail runs this body on
            // the static DAT_006166bc, whose count starts at 1 and only sees the batcher's
            // balanced AddRef / Release pairs, so the free is never reached; it is kept as retail.
            if (m_RefCount > 0)
                --m_RefCount;
            if (m_RefCount != 0)
                return m_RefCount;
            m_RefCount = 1;
            free(this);
            return 0;
        }

        void DACOM_API BeginFlush(unsigned char /*Clear*/) override
        {
            // LAB_00451370.
        }

        void DACOM_API EndFlush(unsigned char /*Clear*/) override
        {
            // LAB_00451370.
        }

        void DACOM_API BeginRecord(void* /*Material*/, void* object, void* room) override;

        void DACOM_API EndRecord(void* /*Material*/, void* /*Object*/, void* /*Room*/) override
        {
            // LAB_0041a630.
        }
    };

    CRoomBatcherSink g_RoomBatcherSink;

    void DACOM_API CRoomBatcherSink::BeginRecord(void* /*Material*/, void* object, void* room)
    {
        // LAB_0041a640. The record's two tags: the object and its room.
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, 0);
        if (object != nullptr)
            static_cast<CRoomRuntime*>(room)->LightObject(static_cast<CRoomObject*>(object));
    }
} // namespace

// FUN_0041a670 -- observer on, the room pass flag up.
void RoomBatcherBegin()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    g_RoomBatchActive = 1;
    batcher->SetBinOrder(1, 1);
    batcher->SetEvents(static_cast<IMaterialBatcherEvents*>(&g_RoomBatcherSink));
}

// FUN_0041a6b0 -- flag down, flush every bin (so the sink sees each record), observer off.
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

// FUN_0041a6f0(room, object) -- tag the records queued from here on.
void RoomBatcherTagObject(CRoomRuntime* room, CRoomObject* object)
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetRecordTag(object);
    batcher->SetRecordTagContext(room);
}

// FUN_0041a720 -- untag.
void RoomBatcherUntagObject()
{
    IMaterialBatcher2* batcher = DALib::g_MaterialBatcher;
    if (batcher == nullptr)
        return;
    batcher->SetRecordTag(nullptr);
    batcher->SetRecordTagContext(nullptr);
}
