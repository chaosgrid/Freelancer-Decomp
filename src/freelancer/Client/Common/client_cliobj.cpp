// The client ICliObj companions and their factory: the member functions of the typed Cli* classes
// that give each solar, ship, asteroid, equipment item, projectile and munition its client-side
// state, plus the material cache they load their meshes and materials through.
//
// The classes and the type-to-class table are declared in client_cliobj.h.
//
// Retail: freelancer.exe, the Archetype::Cli* classes and their factory.

#include "Common/client_cliobj.h"

#include "common_goods.h"
#include "common_id.h"
#include "common_ini.h"
#include "common_misc.h"
#include "dacom.h"
#include "dacom_iids.h"
#include "DALib.h"
#include "engine/engbase.h"
#include "Core/perf_options.h"      // GetPerfOptionSlot (FUN_005b3510)
#include "readfile.h"          // IFileSystem (the inline "FileSystem" instance in FUN_0041aa50)
#include "render/rendcomp.h"
#include "render/shading.h"
#include "Common/Graphics/vis_effect_arch.h"

#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <windows.h>

// The turn-angle clamp of the camera block of a ship archetype's ini loader (the ini value handler
// 0x0040763f, CCliShipArchetype::ReadUnknown below; the third-person camera's attach FUN_00518af0 reads the
// block back). camera_angular_acceleration lands at +0x70 while
// camera_angular_slerp_multiplier, which retail tests FIRST, lands at +0x74, and the three turn
// angles are clamped before the degrees-to-radians conversion, not after.
// Clamped to [0, 90] DEGREES and then converted to radians.
namespace
{
    // .rdata 0x005c7474, 0x005c77f0, 0x005c77f4.
    const float MIN_TURN_ANGLE_DEGREES = 0.0f;
    const float MAX_TURN_ANGLE_DEGREES = 90.0f;
    const float DEGREES_TO_RADIANS = 0.01745329238474369f;
}

static float ShipCameraClampTurnAngle(float degrees)
{
    // Only a strictly negative value clamps to 0 and only a greater one to 90; retail keeps a
    // NaN through both tests, so a NaN turn angle in the ini stays NaN all the way into the
    // camera.
    if (degrees < MIN_TURN_ANGLE_DEGREES)
        return MIN_TURN_ANGLE_DEGREES * DEGREES_TO_RADIANS;
    if (degrees > MAX_TURN_ANGLE_DEGREES)
        return MAX_TURN_ANGLE_DEGREES * DEGREES_TO_RADIANS;
    return degrees * DEGREES_TO_RADIANS;
}

namespace Archetype
{
    struct CliMaterialEntry
    {
        unsigned long pathCRC;
        int textureID;
        int materialID;
        void* vMeshHandle;
        void* matAnimHandle;
        int refCount;
    };

    namespace
    {
        // Load* TypeIds pushed by Common.dll into exe FUN_0040ca50. Gaps 1/6/7/0x10/0x1E
        // are not pushed by LoadEquipment/LoadAsteroids — default 0x54 if hit.
        enum CliObjFactoryType
        {
            CLI_OBJ_TYPE_SIMPLE = 0,
            CLI_OBJ_TYPE_SOLAR = 2,
            CLI_OBJ_TYPE_SHIP = 3,
            CLI_OBJ_TYPE_ASTEROID = 4,
            CLI_OBJ_TYPE_DYN_ASTEROID = 5,
            CLI_OBJ_TYPE_LOOT_CRATE = 8,
            CLI_OBJ_TYPE_CARGO_POD = 9,
            CLI_OBJ_TYPE_COMMODITY = 0xA,
            CLI_OBJ_TYPE_POWER = 0xB,
            CLI_OBJ_TYPE_ENGINE = 0xC,
            CLI_OBJ_TYPE_SHIELD = 0xD,
            CLI_OBJ_TYPE_SHIELD_GENERATOR = 0xE,
            CLI_OBJ_TYPE_THRUSTER = 0xF,
            CLI_OBJ_TYPE_GUN = 0x11,
            CLI_OBJ_TYPE_MINE_DROPPER = 0x12,
            CLI_OBJ_TYPE_CM_DROPPER = 0x13,
            CLI_OBJ_TYPE_SCANNER = 0x14,
            CLI_OBJ_TYPE_LIGHT = 0x15,
            CLI_OBJ_TYPE_TRACTOR = 0x16,
            CLI_OBJ_TYPE_ATTACHED_FX = 0x17,
            CLI_OBJ_TYPE_INTERNAL_FX = 0x18,
            CLI_OBJ_TYPE_REPAIR_DROID = 0x19,
            CLI_OBJ_TYPE_REPAIR_KIT = 0x1A,
            CLI_OBJ_TYPE_SHIELD_BATTERY = 0x1B,
            CLI_OBJ_TYPE_CLOAKING_DEVICE = 0x1C,
            CLI_OBJ_TYPE_TRADE_LANE = 0x1D,
            CLI_OBJ_TYPE_MUNITION = 0x1F,
            CLI_OBJ_TYPE_MINE = 0x20,
            CLI_OBJ_TYPE_COUNTER_MEASURE = 0x21,
            CLI_OBJ_TYPE_ARMOR = 0x22,
        };

        FLODNode* MakeLODNode()
        {
            FLODNode* node = new FLODNode();
            memset(node, 0, sizeof(FLODNode));
            node->ranges[0] = -1.0f;
            node->minSpecLOD = 1;
            return node;
        }

        void FreeLODList(FLODNode* head)
        {
            FLODNode* node = head;
            while (node != nullptr)
            {
                FLODNode* next = node->next;
                delete node;
                node = next;
            }
        }

        // FUN_00402310 — LODranges / MinSpecLOD into the current node pointer.
        bool ReadLODValue(INIReader* reader, FLODNode** nodeSlot)
        {
            if (reader->IsValue("LODranges"))
            {
                if (*nodeSlot == nullptr)
                    *nodeSlot = MakeLODNode();

                FLODNode* node = *nodeSlot;
                unsigned index = 0;
                while (!reader->IsValueEmpty(index) && index < 8)
                {
                    node->ranges[index] = reader->GetValueFloat(index);
                    index += 1;
                }
                float* termSlot = reinterpret_cast<float*>(
                    reinterpret_cast<char*>(node) + index * 4);
                *termSlot = -1.0f;
                if (index < 3)
                    node->minSpecLOD = 0;
                return true;
            }

            if (reader->IsValue("MinSpecLOD"))
            {
                if (*nodeSlot != nullptr)
                    (*nodeSlot)->minSpecLOD = reader->GetValueInt(0);
                return true;
            }

            return false;
        }

        // FUN_004023f0 — [LOD] header into linked list at ICliObj+0x04.
        void ApplyLODSection(FLODNode** head, INIReader* reader)
        {
            FLODNode* node = nullptr;
            if (!reader->ReadValue())
                return;

            do
            {
                if (reader->IsValue("obj"))
                {
                    node = MakeLODNode();
                    char const* name = reader->GetValueString();
                    node->objCRC = DACOM_CRC::GetCRC32(name);
                }
                else
                    ReadLODValue(reader, &node);
            } while (reader->ReadValue());

            if (node == nullptr)
                return;

            if (node->ranges[0] < 0.0f)
            {
                delete node;
                return;
            }

            node->next = *head;
            *head = node;
        }

        // CliVc6Vector / CliMaterialPathPair are declared in client_cliobj.h.

        static_assert(sizeof(CliMaterialEntry) == 0x18, "MaterialLib cache entry 0x18");

        // StateFlags (+0x50) bits from FUN_00407100 / Slot10 / Slot11 / Slot12 / Load.
        enum CliObjStateFlags : unsigned char
        {
            CLI_OBJ_FLAG_CACHE_BUILT = 0x01,
            CLI_OBJ_FLAG_MATERIALS_REALIZED = 0x02,
            CLI_OBJ_FLAG_ENGINE_SIDE = 0x04,
            CLI_OBJ_FLAG_HIT_EFFECTS_LOADED = 0x08,
            CLI_OBJ_FLAG_LOD_PICK_DONE = 0x10,
        };

        CCliShipArchetype* AsCliShip(ICliObj* companion)
        {
            return static_cast<CCliShipArchetype*>(companion);
        }

        CCliSolarArchetype* AsCliSolar(ICliObj* companion)
        {
            return static_cast<CCliSolarArchetype*>(companion);
        }

        // --- MaterialLib path cache (DAT_006166d8 / DAT_006166ec) ---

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

        // FUN_0041acf0 — init probe/entry fields from path CRC.
        void InitMaterialEntry(CliMaterialEntry* entry, char const* path)
        {
            entry->pathCRC = DACOM_CRC::GetCRC32(path);
            entry->textureID = -1;
            entry->materialID = -1;
            entry->vMeshHandle = nullptr;
            entry->matAnimHandle = nullptr;
            entry->refCount = 1;
        }

        // FUN_0041a9a0 (cdecl Path, CliMaterialEntry** Out) -> bool inserted. Its one caller is
        // FUN_0041ade0 (FUN_0041aa50 inlines the same body). FUN_0041b380 is the map's unique
        // insert. Only when the key was ALREADY there does the existing entry gain a reference
        // -- after the lock has been released, as retail does it.
        bool FindOrInsertMaterialEntry(char const* path, CliMaterialEntry** out)
        {
            EnterCriticalSection(&g_MaterialCacheLock.cs);
            CliMaterialEntry candidate;
            InitMaterialEntry(&candidate, path);
            std::pair<std::map<unsigned long, CliMaterialEntry>::iterator, bool> const result =
                g_MaterialCacheByCRC.insert(std::pair<unsigned long const, CliMaterialEntry>(
                    candidate.pathCRC, candidate));
            LeaveCriticalSection(&g_MaterialCacheLock.cs);

            CliMaterialEntry* const entry = &result.first->second;
            *out = entry;
            if (!result.second)
                entry->refCount += 1;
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

                DALib::g_TextureLib->GetGenericSlot(4, &savedGroup);
                DALib::g_TextureLib->SetGenericSlot(4, (unsigned long)groupOverride);
            }

            Genresult const result = DALib::g_TextureLib->LoadTextureGroup(filesys, &entry->textureID);

            if (restoreGroup)
                DALib::g_TextureLib->SetGenericSlot(4, savedGroup);

            // The texture id is not looked at.
            return result >= 0;
        }

        void DestroyMaterialEntryResources(CliMaterialEntry* entry)
        {
            if (entry->textureID != -1)
            {
                DALib::g_TextureLib->GarbageCollect(entry->textureID);
                entry->textureID = -1;
            }

            if (entry->materialID != -1)
            {
                DALib::g_MaterialLib->DeleteGroup(entry->materialID);
                entry->materialID = -1;
            }

            if (entry->matAnimHandle != nullptr)
            {
                DALib::g_MatAnimLibrary->UnloadAnimationGroup(entry->matAnimHandle);
                entry->matAnimHandle = nullptr;
            }

            if (entry->vMeshHandle != nullptr)
            {
                DALib::g_VMeshLibrary->Unload(entry->vMeshHandle);
                entry->vMeshHandle = nullptr;
            }
        }

    } // namespace (reopened below): FUN_0041aa50 has callers outside this file

    // FUN_0041aa50(path, bForceApply, arg) — cdecl, returns cache entry*.
    // Callers: this file's companion material walk, and the mesh holder load FUN_00420dd0
    // (client_mesh_load.cpp).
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
                FileSystemAggDesc desc;
                memset(&desc, 0, sizeof(desc));
                desc.size = 0x34;
                desc.componentName = "FileSystem";
                desc.dataPath = path;
                desc.access = GENERIC_READ;
                desc.shareMode = FILE_SHARE_READ;
                desc.creation = OPEN_EXISTING;
                desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
                desc.findHandle = 0xffffffff;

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
                            DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->materialID);

                    // These library null tests are retail's.
                    if (DALib::g_MatAnimLibrary != nullptr)
                        entry->matAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
                    if (DALib::g_VMeshLibrary != nullptr)
                        entry->vMeshHandle = DALib::g_VMeshLibrary->Load(filesys, -1);

                    // Nothing loaded at all -> the entry leaves the cache (FUN_0041ba10 +
                    // FUN_0041b590 under the lock) and the result becomes null.
                    if (!texOk && materialResult < 0 && entry->vMeshHandle == nullptr &&
                        entry->matAnimHandle == nullptr)
                    {
                        unsigned long const key = entry->pathCRC;   // the node dies with the erase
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
            if (forceApply && entry->materialID != -1)
            {
                DALib::g_MaterialLib->ApplyVerifyGroup(
                    entry->materialID, nullptr, reinterpret_cast<void*>(0x3f800000));
                DALib::g_MaterialLib->ResolveTexturesGroup(entry->materialID, 0.0f);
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
                materialResult = DALib::g_MaterialLib->LoadFromFileSystem(filesys, &entry->materialID);

            if (DALib::g_MatAnimLibrary != nullptr)
                entry->matAnimHandle = DALib::g_MatAnimLibrary->LoadAnimationGroup(filesys);
            if (DALib::g_VMeshLibrary != nullptr)
                entry->vMeshHandle = DALib::g_VMeshLibrary->Load(filesys, -1);

            // Erasing the node frees the entry (FUN_0041bd40 / FUN_0041bd10, FUN_0041b590).
            if (!texOk && materialResult < 0 && entry->vMeshHandle == nullptr &&
                entry->matAnimHandle == nullptr)
            {
                unsigned long const key = entry->pathCRC;       // the node dies with the erase
                EnterCriticalSection(&g_MaterialCacheLock.cs);
                g_MaterialCacheByCRC.erase(key);
                LeaveCriticalSection(&g_MaterialCacheLock.cs);
                return nullptr;
            }
        }

        if (entry != nullptr && forceApply && entry->materialID != -1)
        {
            DALib::g_MaterialLib->ApplyVerifyGroup(
                entry->materialID, nullptr, reinterpret_cast<void*>(0x3f800000));
            DALib::g_MaterialLib->ResolveTexturesGroup(entry->materialID, 0.0f);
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

    namespace
    {
        // FUN_0041afd0 — force-realize one cache entry (Slot10 walk). Not a release. No library
        // null test.
        int ForceRealizeMaterialEntry(CliMaterialEntry* entry)
        {
            if (entry == nullptr)
                return -1;

            EnterCriticalSection(&g_MaterialCacheLock.cs);
            if (entry->materialID != -1)
            {
                DALib::g_MaterialLib->ApplyVerifyGroup(
                    entry->materialID, nullptr, reinterpret_cast<void*>(0x3f800000));
                DALib::g_MaterialLib->ResolveTexturesGroup(entry->materialID, 0.0f);
            }
            LeaveCriticalSection(&g_MaterialCacheLock.cs);
            return 0;
        }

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
                --entry->refCount;
                if (entry->refCount <= 0)
                    DestroyMaterialEntryResources(entry);
                remaining = entry->refCount;
                // Erasing the node frees the entry with it (retail FUN_0041b590 on the
                // equal_range); Entry is not touched afterwards.
                if (remaining <= 0)
                {
                    unsigned long const key = entry->pathCRC;   // the node dies with the erase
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

    namespace
    {
        // The per-mesh body FUN_00425330 and its child callback LAB_004253f0 share: for every
        // LOD level from the last down, select it and hook up its materials through
        // IMatHookUp (no null test on the hook).
        void UnloadMatHookUpsSimple(ArchetypeIndex handle)
        {
            int lodCount = 0;
            DALib::g_Renderer->GetArchetypeLODCount(handle, &lodCount);
            for (int index = 0; index < lodCount; ++index)
            {
                DALib::g_Renderer->SetArchetypeLOD(handle, lodCount - index - 1);

                void* matHook = nullptr;
                Genresult const qi = DALib::g_Engine->QueryEngineComponent(
                    (int)handle,
                    Iids::g_MatHookUp, &matHook);
                if (qi >= 0)
                {
                    IMatHookUp* const hook = static_cast<IMatHookUp*>(matHook);
                    hook->HookUpMaterials();
                    hook->Release();
                }
            }
        }

        // FUN_00425330 (cdecl): a compound archetype walks its children with LAB_004253f0;
        // otherwise the body on the argument itself. No test of the argument or of the DALib
        // globals.
        void UnloadEngineComponents(long engineIndex)
        {
            const ArchetypeIndex handle = engineIndex;
            if (DALib::g_Engine->IsCompoundArchetype(handle) != 0)
            {
                DALib::g_Engine->EnumerateArchetypeChildren(
                    handle,
                    [](ArchetypeIndex parent, ArchetypeIndex childHandle, int zero, void* ctx) -> int {
                        (void)parent;
                        (void)zero;
                        (void)ctx;
                        UnloadMatHookUpsSimple(childHandle);   // LAB_004253f0
                        return 1;
                    },
                    nullptr);
                return;
            }
            UnloadMatHookUpsSimple(handle);
        }

        // ArchLod apply context (stack block built by FUN_004021b0 before FUN_00401ed0).
        struct ArchLODContext
        {
            FLODNode* head;       // +0x00
            float maxDistance;    // +0x04  written by apply; returned as m_LODPick
            int unused08;         // +0x08  setnz(bSolarOrShip) — unread by 00401ed0 body
            int minSpecCap;       // +0x0C  MinSpecLOD when global mute set
            float distanceScale;  // +0x10  DAT_006101d4
        };

        // DAT_00616470 / DAT_006101d4 — ArchLod global mute + distance scale.
        unsigned char g_ArchLODMute = 0;
        float g_ArchLODScale = 1.0f;
        unsigned char g_ArchLODWarned = 0;

        // FUN_004022b0
        void SetArchLODGlobals(unsigned char mute, float scale)
        {
            g_ArchLODMute = mute;
            g_ArchLODScale = scale;
        }

        // FUN_004022d0
        unsigned char GetArchLODGlobals(float* outScale)
        {
            if (outScale != nullptr)
                *outScale = g_ArchLODScale;
            return g_ArchLODMute;
        }

        // .rdata DAT_005c7478 (float 15000.0) and DAT_005c7410 (double 0.700208).
        static float const ARCH_LOD_FAR_CUTOFF = 15000.0f;
        static double const ARCH_LOD_RANGE_SCALE = 0.700208;

        // FUN_00401ed0 (cdecl, returns 1 on every path) -- the LOD ranges of one mesh onto the
        // renderer. EnumerateArchetypeChildren calls it with (parent, child, 0, context), and
        // FUN_004021b0 directly with (-1, mesh, 0, context). Nothing is null-tested.
        // The node's floats are read raw from the node base (Ranges, then whatever follows at
        // +0x20.. when the renderer reports more than eight levels), as retail indexes them.
        int __cdecl ApplyArchLODRanges(ArchetypeIndex parentOrNeg1, ArchetypeIndex meshHandle, int /*Zero*/,
                                       void* contextRaw)
        {
            ArchLODContext* const ctx = static_cast<ArchLODContext*>(contextRaw);

            // The call's result is not read.
            int lodCount = 0;
            DALib::g_Renderer->GetArchetypeLODCount(meshHandle, &lodCount);
            if (lodCount == 0)
                return 1;

            // The part name is the child record's first member; none -> "Root".
            IEngine* const engine2 = reinterpret_cast<IEngine*>(DALib::g_Engine2);
            char const* partName =
                static_cast<char const*>(engine2->FindArchetypeChild(parentOrNeg1, meshHandle));
            if (partName == nullptr)
                partName = "Root";

            // More than eight levels: always formatted, reported once (DAT_00616471 latch).
            if (lodCount > 8)
            {
                char message[0x2000];
                _snprintf(message, sizeof(message),
                          "number of lods(%d) in mesh exceeded max lods(%d) for %s", lodCount, 8,
                          partName);
                if (g_ArchLODWarned == 0)
                {
                    g_ArchLODWarned = 1;
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                          "E:\\FL\\Scratch\\Source\\Client\\cmn\\ArchLod.cpp", 0x6a, message);
                }
            }

            // The first node whose part CRC is 0 or matches; no list, or no match -> done.
            unsigned long const partCRC = DACOM_CRC::GetCRC32(partName);
            FLODNode* const head = ctx->head;
            FLODNode* match = head;
            if (match == nullptr)
                return 1;
            while (match->objCRC != 0 && match->objCRC != partCRC)
            {
                match = match->next;
                if (match == nullptr)
                    return 1;
            }
            float const* const raw = match->ranges;

            // The first "previous" range is stored as a float; the cap is clamped (signed) to
            // the level count.
            head->unk28 = 1;
            match->unk28 = 1;
            float priorScaled = (float)((double)raw[0] *
                                                   (double)ctx->distanceScale *
                                                   ARCH_LOD_RANGE_SCALE);
            int cap = ctx->minSpecCap;
            if (cap > lodCount)
                cap = lodCount;

            // Both compares are false when unordered (x87).
            bool farClamp = false;
            if ((double)raw[lodCount] < (double)ARCH_LOD_FAR_CUTOFF &&
                (double)g_ArchLODScale * (double)raw[lodCount] >
                    (double)ARCH_LOD_FAR_CUTOFF)
                farClamp = true;

            // The levels below the cap get the ranges (0, 0); an ordered negative next range
            // warns and stops there.
            int applied = 0;
            if (cap > 0)
            {
                int index = 0;
                for (; index < cap; ++index)
                {
                    if ((double)raw[index + 1] < 0.0)
                    {
                        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                              "E:\\FL\\Scratch\\Source\\Client\\cmn\\ArchLod.cpp", 0xa0,
                              "top lod specified more than the number of lods in the file???");
                        break;
                    }
                    DALib::g_Renderer->SetArchetypeLODRange(meshHandle, index, 0.0f, 0.0f);   // +0x3c
                }
                applied = index;
            }

            if (applied >= lodCount)
                return 1;

            // Unordered is not greater; the maximum is copied as a dword.
            if ((double)raw[applied] > (double)ctx->maxDistance)
                ctx->maxDistance = raw[applied];

            // Every remaining level I takes the NEXT range, R = range[I + 1]; a negative or
            // unordered one ends the walk. With the far clamp, R becomes I + 15000 (kept in
            // double, as on the x87 stack). The current range is the next "previous".
            int index = applied;
            do
            {
                double range = (double)raw[index + 1];
                if (!(range >= 0.0))
                    return 1;
                if (farClamp &&
                    range * (double)ctx->distanceScale >
                        (double)ARCH_LOD_FAR_CUTOFF)
                    range = (double)index + (double)ARCH_LOD_FAR_CUTOFF;
                float const currentScaled = (float)(ARCH_LOD_RANGE_SCALE * range);
                if (range > (double)ctx->maxDistance)
                    ctx->maxDistance = (float)range;
                DALib::g_Renderer->SetArchetypeLODRange(meshHandle, index, priorScaled, currentScaled);
                DALib::g_Renderer->SetArchetypeRootLODSelection(meshHandle, reinterpret_cast<void*>(-1),
                                        (unsigned long)ctx->unused08);
                priorScaled = currentScaled;
                ++index;
            } while (index < lodCount);

            return 1;
        }

        // FUN_004021b0 — thiscall on LodHead; blends optional source, then ApplyArchLODRanges.
        float ComputeLODPickThis(FLODNode* lodHead, long engineIndex, float const* blendSource,
                                 bool solarOrShip)
        {
            float const result = -1.0f;

            // A blend source that is neither null nor the list itself, with a list: every node
            // takes the source's ranges up to the first negative or unordered one, at most
            // eight, copied as dwords, then -1.0f in the slot after the last copied one.
            if (blendSource != nullptr && blendSource != reinterpret_cast<float const*>(lodHead) &&
                lodHead != nullptr)
            {
                FLODNode* node = lodHead;
                while (node != nullptr)
                {
                    int i = 0;
                    while (i < 8)
                    {
                        if (!((double)blendSource[i] >= 0.0))
                            break;
                        node->ranges[i] = blendSource[i];
                        i += 1;
                    }
                    float* const slot =
                        reinterpret_cast<float*>(reinterpret_cast<char*>(node) + i * 4);
                    *slot = -1.0f;
                    node = node->next;
                }
            }

            if (engineIndex == -1)
                return result;

            // With DAT_00616470 set the cap is the head's +0x2c (read without a null test).
            ArchLODContext ctx;
            ctx.head = lodHead;
            ctx.maxDistance = -1.0f;
            ctx.unused08 = solarOrShip ? 1 : 0;
            ctx.minSpecCap = 0;
            ctx.distanceScale = g_ArchLODScale;
            if (g_ArchLODMute != 0)
                ctx.minSpecCap = lodHead->minSpecLOD;

            // A compound archetype runs FUN_00401ed0 over its children; otherwise on itself. The
            // answer is the context's maximum.
            const ArchetypeIndex handle = engineIndex;
            if (DALib::g_Engine->IsCompoundArchetype(handle) != 0)
            {
                DALib::g_Engine->EnumerateArchetypeChildren(handle, ApplyArchLODRanges, &ctx);
                return ctx.maxDistance;
            }
            ApplyArchLODRanges(-1, handle, 0, &ctx);
            return ctx.maxDistance;
        }

        // FUN_004022f0 — cdecl thunk: (EngineIndex, LodHead, BlendSource, bSolarOrShip).
        float ComputeLODPick(long engineIndex, FLODNode* lodHead, int blendSource,
                             bool solarOrShip)
        {
            float const* blend = reinterpret_cast<float const*>(
                (ptrdiff_t)blendSource);
            return ComputeLODPickThis(lodHead, engineIndex, blend, solarOrShip);
        }

        // FUN_00402580 is BindRendererLods (part_cache.h); this file has no caller of it.

        // FUN_00402500 (cdecl; every Redefine and the base Inherit 00406970). Frees the chain
        // in *DestSlot, then copies Source node by node -- but retail uses *DestSlot itself as
        // the walking cursor: each pass stores the new node there, links it after the previous
        // one, then overwrites *DestSlot with the new node's +0x30 (copied from the source
        // node, i.e. the source's next). On return *DestSlot therefore holds the source tail's
        // Next -- null -- and the copied nodes are unreachable (leaked). Every caller then sees
        // an empty LOD list (m_LODPick -1). The port makes the same empty slot without building
        // the copies.
        //
        // Retail UB, safety fix (deviations.md, "FUN_00402500 aliasing"): the base Inherit
        // 00406970 calls this after its memberwise copy, so *DestSlot == Source there and retail
        // frees the donor's chain and then reads the freed nodes. The port does not free a
        // chain that is also the source; the recipient still ends with an empty slot, as in
        // retail. Shipped
        // data never takes that path (only [Light] archetypes use inherit=, and CliEQLight's
        // Inherit 0040b0a0 does not call this).
        void CopyLODChain(FLODNode** destSlot, FLODNode* source)
        {
            if (*destSlot != source)
                FreeLODList(*destSlot);
            *destSlot = nullptr;
        }

        // --- EffectArch registry (DAT_006164b0) — shared by distance-record + CliMunition ---
        // The lookup FUN_0040f080 (::FindEffectArch) and EffectArch AddRef/Release
        // FUN_0040e960 / FUN_0040e990 (::EffectArch::AddRef / ::EffectArch::Release) live with the
        // registry in vis_effect_arch.cpp.

        // FUN_00555810 — random pick from live EffectArch* vector.
        EffectArch* ActivateDistanceRecord(CliDistanceRecord* record)
        {
            if (record->liveBegin == nullptr)
                return nullptr;

            int count = (int)(record->liveEnd - record->liveBegin);
            if (count == 0)
                return nullptr;

            // Signed divide by 0x8000. rand() is at most 0x7fff, so the index is always below
            // count; retail has no clamp.
            int raw = rand() * count;
            int pick = (raw + ((raw >> 31) & 0x7fff)) >> 15;
            return record->liveBegin[pick];
        }

        void ClearLiveEffects(CliDistanceRecord* record)
        {
            // A null live begin is an empty range (retail FUN_005559c0 just finds begin == end).
            if (record->liveBegin == nullptr)
                return;
            EffectArch** it = record->liveBegin;
            EffectArch** end = record->liveEnd;
            while (it != end)
            {
                (*it)->Release();
                it += 1;
            }
            record->liveEnd = record->liveBegin;
        }

        // FUN_00555860 — rebuild live list from EffectId keys (Slot12 Arg unused by AddRef body).
        void ApplyDistanceRecord(CliDistanceRecord* record, unsigned arg)
        {
            ClearLiveEffects(record);

            int idCount = 0;
            if (record->effectIDBegin != nullptr && record->effectIDEnd != nullptr)
                idCount = (int)(record->effectIDEnd - record->effectIDBegin);

            int liveCap = 0;
            if (record->liveBegin != nullptr && record->liveCap != nullptr)
                liveCap = (int)(record->liveCap - record->liveBegin);

            if (liveCap < idCount)
            {
                int newCap = idCount;
                if (newCap < 0)
                    newCap = 0;
                EffectArch** newBuf = nullptr;
                if (newCap > 0)
                    newBuf = new EffectArch*[(unsigned)newCap];

                // Retail copies old live entries then OnReceive-destroys old buffer — after
                // ClearLiveEffects the live range is empty, so just swap buffers.
                delete[] record->liveBegin;
                record->liveBegin = newBuf;
                record->liveEnd = newBuf;
                record->liveCap = newBuf != nullptr ? newBuf + newCap : nullptr;
            }

            unsigned* idIt = record->effectIDBegin;
            unsigned* idEnd = record->effectIDEnd;
            while (idIt != idEnd)
            {
                // The reserve above guarantees room for every id, so the plain store never
                // outgrows the buffer (retail push_back FUN_00537260).
                EffectArch* arch = FindEffectArch(idIt);
                if (arch != nullptr)
                {
                    arch->AddRef(arg);
                    *record->liveEnd = arch;
                    record->liveEnd += 1;
                }
                idIt += 1;
            }
        }

        // FUN_005559c0 — Release live EffectArch* and reset end=begin.
        void TeardownDistanceRecord(CliDistanceRecord* record)
        {
            ClearLiveEffects(record);
        }
    }

    CCliObjArchetype::CCliObjArchetype()
        : m_LODHead(nullptr)
        , m_DistanceRender(-1.0f)
        , m_LODPick(-1.0f)
        , m_BoundRoot(nullptr)
        , m_RefCount(0)
        , m_PendingLoad(nullptr)
        , m_StateFlags(0)
    {
        memset(&m_MaterialPaths, 0, sizeof(m_MaterialPaths));
        memset(&m_ResolvedEntries, 0, sizeof(m_ResolvedEntries));
        memset(&m_DistanceRecords, 0, sizeof(m_DistanceRecords));
        memset(Pad51, 0, sizeof(Pad51));
        m_EnvmapMaterial.Clear();
    }

    namespace
    {
        // FUN_004de730 — free VC6 vector buffer at header (cookie + begin/end/cap): delete begin, zero ptrs.
        template <typename T>
        void DestroyVc6Buffer(CliVc6Vector<T>* vec)
        {
            if (vec == nullptr)
                return;
            delete[] vec->begin;
            vec->begin = nullptr;
            vec->end = nullptr;
            vec->capacity = nullptr;
        }
    }

    void CCliObjArchetype::FreeVectorBuffers()
    {
        if (m_DistanceRecords.begin != nullptr)
        {
            CliDistanceRecord* it = m_DistanceRecords.begin;
            CliDistanceRecord* end = m_DistanceRecords.end;
            while (it != end)
            {
                // FUN_00406b80: buffers freed only; the live EffectArch references are NOT
                // released here (that is Slot13's job, FUN_00407530).
                delete[] it->effectIDBegin;
                it->effectIDBegin = nullptr;
                it->effectIDEnd = nullptr;
                it->effectIDCap = nullptr;
                delete[] it->liveBegin;
                it->liveBegin = nullptr;
                it->liveEnd = nullptr;
                it->liveCap = nullptr;
                it += 1;
            }
            delete[] m_DistanceRecords.begin;
            m_DistanceRecords.begin = nullptr;
            m_DistanceRecords.end = nullptr;
            m_DistanceRecords.capacity = nullptr;
        }

        DestroyVc6Buffer(&m_ResolvedEntries);
        DestroyVc6Buffer(&m_MaterialPaths);
    }

    namespace
    {
        // FUN_00407000 — free Live (+0x18) then EffectId (+0x08) buffers of one distance record
        // (no null test on the record in retail).
        void DestroyDistanceRecordBuffers(CliDistanceRecord* record)
        {
            delete[] record->liveBegin;
            record->liveBegin = nullptr;
            record->liveEnd = nullptr;
            record->liveCap = nullptr;
            delete[] record->effectIDBegin;
            record->effectIDBegin = nullptr;
            record->effectIDEnd = nullptr;
            record->effectIDCap = nullptr;
        }

        // VC6 vector<POD>::operator= (FUN_005595c0 for pointers, the +0x04 block of FUN_0040e0a0
        // for unsigned, the +0x20 block of FUN_004086c0 for 8-byte pairs): only a self test; a
        // count within size or capacity reuses the buffer, otherwise it is freed and reallocated
        // to exactly the count. End state matches every branch.
        template <typename T>
        void AssignVc6Vector(CliVc6Vector<T>* dst, CliVc6Vector<T> const* src)
        {
            if (dst == src)
                return;

            unsigned srcCount = 0;
            if (src->begin != nullptr && src->end != nullptr)
                srcCount = static_cast<unsigned>(src->end - src->begin);

            unsigned dstCap = 0;
            if (dst->begin != nullptr && dst->capacity != nullptr)
                dstCap = static_cast<unsigned>(dst->capacity - dst->begin);

            if (dstCap < srcCount)
            {
                delete[] dst->begin;
                T* newBuf = nullptr;
                if (srcCount > 0)
                    newBuf = new T[srcCount];
                dst->begin = newBuf;
                dst->end = newBuf;
                dst->capacity = newBuf != nullptr ? newBuf + srcCount : nullptr;
            }

            unsigned index = 0;
            while (index < srcCount)
            {
                dst->begin[index] = src->begin[index];
                index += 1;
            }
            if (dst->begin != nullptr)
                dst->end = dst->begin + srcCount;
            else
                dst->end = nullptr;
        }

        // A record's +0x04 and +0x14 blocks are VC6 vector headers (cookie, begin, end, cap).
        CliVc6Vector<unsigned>* RecordEffectIDs(CliDistanceRecord* record)
        {
            return reinterpret_cast<CliVc6Vector<unsigned>*>(&record->effectIDCookie);
        }

        CliVc6Vector<void*>* RecordLive(CliDistanceRecord* record)
        {
            return reinterpret_cast<CliVc6Vector<void*>*>(&record->liveCookie);
        }

        // FUN_0040dfa0 -- copy-construct a distance record in raw storage: threshold, both
        // cookies, and each vector with a buffer of exactly its size (operator_new(n * 4) even
        // for n == 0), end = cap = begin + n.
        void CopyConstructDistanceRecord(CliDistanceRecord* dst, CliDistanceRecord const* src)
        {
            dst->distanceThreshold = src->distanceThreshold;
            dst->effectIDCookie = src->effectIDCookie;
            unsigned idCount = 0;
            if (src->effectIDBegin != nullptr)
                idCount = (unsigned)(src->effectIDEnd - src->effectIDBegin);
            unsigned* ids = new unsigned[idCount];
            unsigned j = 0;
            while (j < idCount)
            {
                ids[j] = src->effectIDBegin[j];
                j += 1;
            }
            dst->effectIDBegin = ids;
            dst->effectIDEnd = ids + idCount;
            dst->effectIDCap = ids + idCount;

            dst->liveCookie = src->liveCookie;
            unsigned liveCount = 0;
            if (src->liveBegin != nullptr)
                liveCount = (unsigned)(src->liveEnd - src->liveBegin);
            EffectArch** live = new EffectArch*[liveCount];
            j = 0;
            while (j < liveCount)
            {
                live[j] = src->liveBegin[j];
                j += 1;
            }
            dst->liveBegin = live;
            dst->liveEnd = live + liveCount;
            dst->liveCap = live + liveCount;
        }

        // FUN_0040e0a0 -- distance record operator=: threshold; the id vector (skipped only on
        // self-assignment); then the live vector through FUN_005595c0. Cookies are not copied.
        void AssignDistanceRecord(CliDistanceRecord* dst, CliDistanceRecord const* src)
        {
            CliDistanceRecord* mutableSrc = const_cast<CliDistanceRecord*>(src);
            dst->distanceThreshold = src->distanceThreshold;
            if (dst != src)
                AssignVc6Vector(RecordEffectIDs(dst), RecordEffectIDs(mutableSrc));
            AssignVc6Vector(RecordLive(dst), RecordLive(mutableSrc));
        }

        // FUN_0040d4b0 -- vector<distance record>::operator=. Self test only. Source count
        //  <= size:     assign over the first n (FUN_0040e0a0), destroy the tail (FUN_0040e200(0)
        //               = FUN_00407000), end = begin + n;
        //  <= capacity: assign over the existing size, copy-construct the rest (FUN_0040dfa0),
        //               end = begin + n;
        //  else:        destroy all (FUN_00407000), free, allocate exactly n, copy-construct each,
        //               end = cap = begin + n.
        void AssignDistanceRecords(CliVc6Vector<CliDistanceRecord>* dst,
                                   CliVc6Vector<CliDistanceRecord> const* src)
        {
            if (dst == src)
                return;

            unsigned srcCount = 0;
            if (src->begin != nullptr)
                srcCount = (unsigned)(src->end - src->begin);
            unsigned dstSize = 0;
            if (dst->begin != nullptr)
                dstSize = (unsigned)(dst->end - dst->begin);

            if (srcCount <= dstSize)
            {
                unsigned index = 0;
                while (index < srcCount)
                {
                    AssignDistanceRecord(&dst->begin[index], &src->begin[index]);
                    index += 1;
                }
                CliDistanceRecord* it = dst->begin + srcCount;
                while (it != dst->end)
                {
                    DestroyDistanceRecordBuffers(it);
                    it += 1;
                }
                dst->end = dst->begin + srcCount;
                return;
            }

            unsigned dstCap = 0;
            if (dst->begin != nullptr)
                dstCap = (unsigned)(dst->capacity - dst->begin);

            if (srcCount <= dstCap)
            {
                unsigned index = 0;
                while (index < dstSize)
                {
                    AssignDistanceRecord(&dst->begin[index], &src->begin[index]);
                    index += 1;
                }
                while (index < srcCount)
                {
                    CopyConstructDistanceRecord(&dst->begin[index], &src->begin[index]);
                    index += 1;
                }
                dst->end = dst->begin + srcCount;
                return;
            }

            CliDistanceRecord* it = dst->begin;
            while (it != dst->end)
            {
                DestroyDistanceRecordBuffers(it);
                it += 1;
            }
            delete[] dst->begin;
            CliDistanceRecord* buf = new CliDistanceRecord[srcCount];
            unsigned index = 0;
            while (index < srcCount)
            {
                CopyConstructDistanceRecord(&buf[index], &src->begin[index]);
                index += 1;
            }
            dst->begin = buf;
            dst->end = buf + srcCount;
            dst->capacity = buf + srcCount;
        }
    } // namespace (reopened below): FUN_0040d830 has a caller outside this file (FUN_00446160)

        // FUN_0040d830 insert-at-end for m_MaterialPaths (stride 8). The buffer comes from
        // new[]; a caller that owns the list frees Begin with delete[].
        void PushMaterialPathPair(CliVc6Vector<CliMaterialPathPair>* vec, char const* path,
                                  unsigned arg)
        {
            if (vec == nullptr)
                return;

            unsigned count = 0;
            if (vec->begin != nullptr && vec->end != nullptr)
                count = (unsigned)(vec->end - vec->begin);
            unsigned cap = 0;
            if (vec->begin != nullptr && vec->capacity != nullptr)
                cap = (unsigned)(vec->capacity - vec->begin);

            if (count + 1 > cap)
            {
                unsigned grow = 1;
                if (vec->begin != nullptr && count >= 1)
                    grow = count;
                unsigned newCap = count + grow;
                if (newCap < count + 1)
                    newCap = count + 1;
                CliMaterialPathPair* newBuf = new CliMaterialPathPair[newCap];
                unsigned index = 0;
                while (index < count)
                {
                    newBuf[index] = vec->begin[index];
                    index += 1;
                }
                delete[] vec->begin;
                vec->begin = newBuf;
                vec->end = newBuf + count;
                vec->capacity = newBuf + newCap;
            }

            vec->end->path = path;
            vec->end->arg = arg;
            vec->end += 1;
        }

    namespace
    {
        // FUN_0040daa0 insert-at-end for one empty DistanceRecord, returns pointer to it.
        CliDistanceRecord* PushEmptyDistanceRecord(CliVc6Vector<CliDistanceRecord>* vec)
        {
            if (vec == nullptr)
                return nullptr;

            unsigned count = 0;
            if (vec->begin != nullptr && vec->end != nullptr)
                count = (unsigned)(vec->end - vec->begin);
            unsigned cap = 0;
            if (vec->begin != nullptr && vec->capacity != nullptr)
                cap = (unsigned)(vec->capacity - vec->begin);

            if (count + 1 > cap)
            {
                unsigned grow = 1;
                if (vec->begin != nullptr && count >= 1)
                    grow = count;
                unsigned newCap = count + grow;
                if (newCap < count + 1)
                    newCap = count + 1;
                CliDistanceRecord* newBuf = new CliDistanceRecord[newCap];
                memset(newBuf, 0, sizeof(CliDistanceRecord) * newCap);
                unsigned index = 0;
                while (index < count)
                {
                    newBuf[index] = vec->begin[index];
                    index += 1;
                }
                delete[] vec->begin;
                vec->begin = newBuf;
                vec->end = newBuf + count;
                vec->capacity = newBuf + newCap;
            }

            memset(vec->end, 0, sizeof(CliDistanceRecord));
            CliDistanceRecord* added = vec->end;
            vec->end += 1;
            return added;
        }

        void PushEffectIDOnRecord(CliDistanceRecord* record, unsigned effectID)
        {
            if (record == nullptr)
                return;

            unsigned count = 0;
            if (record->effectIDBegin != nullptr && record->effectIDEnd != nullptr)
                count = (unsigned)(record->effectIDEnd - record->effectIDBegin);
            unsigned cap = 0;
            if (record->effectIDBegin != nullptr && record->effectIDCap != nullptr)
                cap = (unsigned)(record->effectIDCap - record->effectIDBegin);

            if (count + 1 > cap)
            {
                unsigned newCap = (count == 0) ? 1u : (count * 2);
                unsigned* newBuf = new unsigned[newCap];
                unsigned index = 0;
                while (index < count)
                {
                    newBuf[index] = record->effectIDBegin[index];
                    index += 1;
                }
                delete[] record->effectIDBegin;
                record->effectIDBegin = newBuf;
                record->effectIDEnd = newBuf + count;
                record->effectIDCap = newBuf + newCap;
            }

            *record->effectIDEnd = effectID;
            record->effectIDEnd += 1;
        }
    }

    CCliObjArchetype::~CCliObjArchetype()
    {
        // FUN_00406b80: FUN_004024d0 on the LOD head slot first, then the vectors.
        FreeLODList(m_LODHead);
        m_LODHead = nullptr;
        FreeVectorBuffers();
    }

    void CCliObjArchetype::AddRef()
    {
        m_RefCount += 1;
    }

    void CCliObjArchetype::Release()
    {
        // FUN_00406b60: --ref; at 0 → Slot11 then ScalarDeletingDtor(1).
        m_RefCount -= 1;
        if (m_RefCount == 0)
        {
            ReleaseResources();
            ScalarDeletingDtor(1);
        }
    }

    // FUN_00406dc0 — vtable slot 2 ReadUnknown.
    bool CCliObjArchetype::ReadUnknown(INIReader* reader)
    {
        // Retail does not test Reader for null.
        if (reader->IsValue("material_library"))
        {
            int libID = -1;
            if (!reader->IsValueEmpty(2))
                libID = reader->GetValueInt(2);
            char const* path = StringAlloc(reader->GetValueString(), true);
            PushMaterialPathPair(&m_MaterialPaths, path, (unsigned)libID);
            return true;
        }

        if (ReadLODValue(reader, &m_LODHead))
            return true;

        if (reader->IsValue("distance_render"))
        {
            m_DistanceRender = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("envmap_material"))
        {
            m_EnvmapMaterial.m_Value = StringAlloc(reader->GetValueString(), true);
            return true;
        }

        if (!reader->IsValue("surface_hit_effects"))
            return false;

        float threshold = reader->GetValueFloat(0);
        CliDistanceRecord* added = PushEmptyDistanceRecord(&m_DistanceRecords);
        if (added == nullptr)
            return true;

        added->distanceThreshold = threshold;
        unsigned valueIndex = 1;
        while (!reader->IsValueEmpty(valueIndex))
        {
            unsigned effectID = CreateID(reader->GetValueString(valueIndex));
            PushEffectIDOnRecord(added, effectID);
            valueIndex += 1;
        }
        return true;

    }

    void CCliObjArchetype::LOD(INIReader* reader)
    {
        // FUN_00407030: a straight forward to FUN_004023f0, no test of Reader.
        ApplyLODSection(&m_LODHead, reader);
    }

    // FUN_00407050 — base redefine: deep-copy LOD + m_DistanceRender, then m_LODPick.
    // Retail quirk: if m_BoundRoot is not loaded, m_LODPick is left untouched.
    void CCliObjArchetype::Redefine(ICliObj* donor)
    {
        // Retail does not test Donor for null.
        CCliObjArchetype* src = static_cast<CCliObjArchetype*>(donor);

        CopyLODChain(&m_LODHead, src->m_LODHead);
        if (src->m_DistanceRender != m_DistanceRender)
            m_DistanceRender = src->m_DistanceRender;

        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            return;
        }

        // Early-out keeps a stale m_LODPick when !is_loaded (m_BoundRoot not null-tested).
        if (!m_BoundRoot->IsLoaded())
            return;

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR);
        m_LODPick = ComputeLODPick(m_BoundRoot->m_EngineIndex, m_LODHead, 0, solarOrShip);
    }

    void CCliObjArchetype::Bind(CRootArchetype* record)
    {
        m_BoundRoot = record;
    }

    void CCliObjArchetype::FreeResources()
    {
        // LAB_00406d10: a tail jump to Slot11.
        ReleaseResources();
    }

    void CCliObjArchetype::AssignRootMembers(CCliObjArchetype const* src)
    {
        // FUN_004086c0 (thiscall, RET 4, returns this).
        m_LODHead = src->m_LODHead;
        m_DistanceRender = src->m_DistanceRender;
        m_LODPick = src->m_LODPick;
        m_EnvmapMaterial.m_Value = src->m_EnvmapMaterial.m_Value;
        m_BoundRoot = src->m_BoundRoot;
        m_RefCount = src->m_RefCount;
        m_PendingLoad = src->m_PendingLoad;

        AssignVc6Vector(&m_MaterialPaths, &src->m_MaterialPaths);
        AssignVc6Vector(&m_ResolvedEntries, &src->m_ResolvedEntries);   // FUN_005595c0
        AssignDistanceRecords(&m_DistanceRecords, &src->m_DistanceRecords); // FUN_0040d4b0

        // Bit-merge of flags 1/2/4/8/0x10 is overwritten by a full dword store (retail).
        unsigned donorFlagsDword = 0;
        memcpy(&donorFlagsDword, &src->m_StateFlags, sizeof(donorFlagsDword));
        memcpy(&m_StateFlags, &donorFlagsDword, sizeof(donorFlagsDword));
    }

    // LAB_00406970 -- Inherit (slot 7) for CliRoot / CliEQShield.
    void CCliObjArchetype::Inherit(ICliObj* donor)
    {
        // Retail does not test Donor for null.
        CCliObjArchetype* src = static_cast<CCliObjArchetype*>(donor);
        int savedRef = m_RefCount;

        // Retail first writes LodHead shallow, then FUN_00402500 deep-copies at the end.
        AssignRootMembers(src);

        m_RefCount = savedRef;

        CopyLODChain(&m_LODHead, src->m_LODHead);
        m_DistanceRender = src->m_DistanceRender;
        m_LODPick = src->m_LODPick;
    }

    // FUN_00406c50 — recompute cached m_LODPick; stale value kept when archetype not loaded.
    void CCliObjArchetype::RecomputeLODPick(float const* blendSource)
    {
        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            return;
        }

        // Retail does not test m_BoundRoot for null.
        if (!m_BoundRoot->IsLoaded())
            return;

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR);

        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            return;
        }

        int blendArg = 0;
        if (blendSource != nullptr)
            blendArg = (int)reinterpret_cast<ptrdiff_t>(blendSource);
        m_LODPick = ComputeLODPick(m_BoundRoot->m_EngineIndex, m_LODHead, blendArg, solarOrShip);
    }

    // FUN_00406cd0 — explicit-parameter overload (no Root::is_loaded gate).
    void CCliObjArchetype::RecomputeLODPickExplicit(long engineIndex, float const* blendSource,
                                           bool solarOrShip)
    {
        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            return;
        }

        int blendArg = 0;
        if (blendSource != nullptr)
            blendArg = (int)reinterpret_cast<ptrdiff_t>(blendSource);
        m_LODPick = ComputeLODPick(engineIndex, m_LODHead, blendArg, solarOrShip);
    }

    void CCliObjArchetype::PushResolvedEntry(CliMaterialEntry* entry)
    {
        // FUN_00407100 append into vector B (+0x30): VC6 growth when free slots < 1.
        // grow = 1 if empty or size < 2, else grow = size; new_cap = size + grow.
        unsigned count = 0;
        if (m_ResolvedEntries.begin != nullptr && m_ResolvedEntries.end != nullptr)
            count = (unsigned)(m_ResolvedEntries.end - m_ResolvedEntries.begin);

        unsigned cap = 0;
        if (m_ResolvedEntries.begin != nullptr && m_ResolvedEntries.capacity != nullptr)
            cap = (unsigned)(m_ResolvedEntries.capacity - m_ResolvedEntries.begin);

        if (count + 1 > cap)
        {
            unsigned grow = 1;
            if (m_ResolvedEntries.begin != nullptr && count >= 2)
                grow = count;
            unsigned newCap = count + grow;
            if (newCap < count + 1)
                newCap = count + 1;

            CliMaterialEntry** newBuf = new CliMaterialEntry*[newCap];
            unsigned index = 0;
            while (index < count)
            {
                newBuf[index] = m_ResolvedEntries.begin[index];
                index += 1;
            }
            // Retail OnReceive(ICF) on old [begin,end) is a no-op for POD pointers.
            delete[] m_ResolvedEntries.begin;
            m_ResolvedEntries.begin = newBuf;
            m_ResolvedEntries.end = newBuf + count;
            m_ResolvedEntries.capacity = newBuf + newCap;
        }

        *m_ResolvedEntries.end = entry;
        m_ResolvedEntries.end += 1;
    }

    bool CCliObjArchetype::BuildMaterialCache(bool applyNow)
    {
        // FUN_00407100. bApplyNow is retail's argument negated: retail's zero applies each
        // entry on resolve (FUN_0041aa50's second argument is `arg == 0`) and latches
        // CLI_OBJ_FLAG_MATERIALS_REALIZED.
        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0)
            return true;

        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_CACHE_BUILT);

        bool const forceApply = applyNow;

        CliMaterialPathPair* pair = m_MaterialPaths.begin;
        CliMaterialPathPair* pairEnd = m_MaterialPaths.end;
        if (pair != pairEnd)
        {
            while (pair != pairEnd)
            {
                CliMaterialEntry* entry =
                    ResolveMaterialEntry(pair->path, forceApply, pair->arg);
                if (entry != nullptr)
                    PushResolvedEntry(entry);
                pair += 1;
            }
        }

        // Retail does not test m_BoundRoot for null.
        char const* archPath = m_BoundRoot->m_DAArchetype.m_Value;
        CliMaterialEntry* rootEntry =
            ResolveMaterialEntry(archPath, forceApply, 0xFFFFFFFF);
        if (rootEntry != nullptr)
            PushResolvedEntry(rootEntry);

        if (applyNow)
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_MATERIALS_REALIZED);

        return true;
    }

    void CCliObjArchetype::RealizeMaterials()
    {
        // FUN_00407320
        if ((m_StateFlags & CLI_OBJ_FLAG_MATERIALS_REALIZED) == 0)
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_MATERIALS_REALIZED);
            CliMaterialEntry** it = m_ResolvedEntries.begin;
            CliMaterialEntry** end = m_ResolvedEntries.end;
            while (it != end)
            {
                // FUN_0041afd0 — force-realize, not release.
                ForceRealizeMaterialEntry(*it);
                it += 1;
            }
        }

        if ((m_StateFlags & CLI_OBJ_FLAG_ENGINE_SIDE) == 0)
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_ENGINE_SIDE);
            // Retail does not test m_BoundRoot for null.
            if (m_BoundRoot->IsLoaded())
                UnloadEngineComponents(m_BoundRoot->m_EngineIndex);
        }
    }

    void CCliObjArchetype::ReleaseResources()
    {
        // FUN_00406d20
        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0)
        {
            // Retail's m_PendingLoad branch is unreachable: nothing ever sets it non-null.
            CliMaterialEntry** it = m_ResolvedEntries.begin;
            while (it != m_ResolvedEntries.end)
            {
                ReleaseMaterialEntrySlot(it);
                it += 1;
            }
            m_ResolvedEntries.end = m_ResolvedEntries.begin;
            m_StateFlags = (unsigned char)(m_StateFlags & ~(CLI_OBJ_FLAG_CACHE_BUILT | CLI_OBJ_FLAG_MATERIALS_REALIZED));
        }

        ReleaseHitEffects();
        m_StateFlags = (unsigned char)(m_StateFlags & ~(CLI_OBJ_FLAG_ENGINE_SIDE | CLI_OBJ_FLAG_LOD_PICK_DONE));
    }

    void CCliObjArchetype::LoadHitEffects(unsigned arg)
    {
        // FUN_004074f0
        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_HIT_EFFECTS_LOADED);
        CliDistanceRecord* it = m_DistanceRecords.begin;
        CliDistanceRecord* end = m_DistanceRecords.end;
        while (it != end)
        {
            ApplyDistanceRecord(it, arg);
            it += 1;
        }
    }

    void CCliObjArchetype::ReleaseHitEffects()
    {
        // LAB_00407530
        if ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) == 0)
            return;

        CliDistanceRecord* it = m_DistanceRecords.begin;
        CliDistanceRecord* end = m_DistanceRecords.end;
        while (it != end)
        {
            TeardownDistanceRecord(it);
            it += 1;
        }
        m_StateFlags = (unsigned char)(m_StateFlags & ~CLI_OBJ_FLAG_HIT_EFFECTS_LOADED);
    }

    void CCliObjArchetype::DestroyMostDerived()
    {
        this->~CCliObjArchetype();
    }

    void* CCliObjArchetype::ScalarDeletingDtor(unsigned flags)
    {
        // FUN_00406940: dtor body then optional operator delete.
        DestroyMostDerived();
        if ((flags & 1) != 0)
            ::operator delete(this);
        return this;
    }

    namespace
    {
        // The body shared by FUN_00407450 (CliRoot, the +0x40 list) and FUN_00409f10
        // (CliEQShieldGenerator, the +0x60 list): null begin or empty list -> 0; the first record
        // whose threshold is above Distance (strictly, ordered) selects the record before it, or 0 when it is the first; no such record -> the last.
        EffectArch* PickRecordByDistance(CliVc6Vector<CliDistanceRecord> const* records, float distance)
        {
            if (records->begin == nullptr)
                return nullptr;

            int count = (int)(records->end - records->begin);
            if (count == 0)
                return nullptr;

            int index = 0;
            CliDistanceRecord* it = records->begin;
            while (index < count)
            {
                if (distance < it->distanceThreshold)
                {
                    if (index == 0)
                        return nullptr;
                    return ActivateDistanceRecord(it - 1);
                }
                index += 1;
                it += 1;
            }

            return ActivateDistanceRecord(records->end - 1);
        }
    }

    EffectArch* CCliObjArchetype::PickDistanceRecord(float distance)
    {
        // FUN_00407450
        return PickRecordByDistance(&m_DistanceRecords, distance);
    }

    EffectArch* CCliShieldGeneratorArchetype::PickShieldHitEffect(float distance)
    {
        // FUN_00409f10
        return PickRecordByDistance(&m_ShieldHitEffects, distance);
    }

    unsigned long CCliObjArchetype::Load(int loadMode)
    {
        // LAB_00407380 — LoadMode unread in base (Munition override uses it).
        (void)loadMode;

        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) == 0)
        {
            if (BuildMaterialCache(true))
                RealizeMaterials();
        }

        if ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) == 0)
            LoadHitEffects(0);

        if ((m_StateFlags & CLI_OBJ_FLAG_LOD_PICK_DONE) != 0)
            return 1;

        // Retail does not test m_BoundRoot for null.
        if (!m_BoundRoot->IsLoaded())
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        if (!m_BoundRoot->IsLoaded())
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = false;
        if (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR)
            solarOrShip = true;

        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        m_LODPick = ComputeLODPick(m_BoundRoot->m_EngineIndex, m_LODHead, 0, solarOrShip);
        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
        return 1;
    }

    // Factory caseD_3 (vptr 005c77b8). Retail does not write +0x54.
    CCliShipArchetype::CCliShipArchetype()
        : Pad54(0)
        , m_CameraOffsetX(0.0f)
        , m_CameraOffsetY(0.0f)
    {
        m_BayDoorsOpenSnd.Clear();
        m_BayDoorsCloseSnd.Clear();
        m_CockpitINI.Clear();
        m_PilotMesh.Clear();
        m_CamAngularAccel = 0.07f;
        m_CamAngularSlerp = 0.04f;
        m_CamHorizontalTurnAngle = 0.2f;
        m_CamVerticalTurnUpAngle = 0.2f;
        m_CamVerticalTurnDownAngle = 0.2f;
        m_CamTurnLookAhead = 0.5f;
    }

    // LAB_00407560. The three turn angles go through
    // ShipCameraClampTurnAngle (above): below 0.0 -> 0.0, above 90.0 ->
    // 90.0, NaN kept, then times DAT_005c77f4.
    bool CCliShipArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("bay_doors_open_snd"))
        {
            m_BayDoorsOpenSnd.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("bay_doors_close_snd"))
        {
            m_BayDoorsCloseSnd.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cockpit"))
        {
            m_CockpitINI.m_Value = StringAlloc(reader->GetValueString(), true);
            return true;
        }

        if (reader->IsValue("pilot_mesh"))
        {
            m_PilotMesh.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("camera_offset"))
        {
            m_CameraOffsetX = reader->GetValueFloat(0);
            m_CameraOffsetY = reader->GetValueFloat(1);
            return true;
        }

        if (reader->IsValue("camera_angular_slerp_multiplier"))
        {
            m_CamAngularSlerp = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("camera_angular_acceleration"))
        {
            m_CamAngularAccel = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("camera_horizontal_turn_angle"))
        {
            m_CamHorizontalTurnAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_vertical_turn_up_angle"))
        {
            m_CamVerticalTurnUpAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_vertical_turn_down_angle"))
        {
            m_CamVerticalTurnDownAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_turn_look_ahead_slerp_amount"))
        {
            m_CamTurnLookAhead = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CCliShipArchetype::DestroyMostDerived()
    {
        this->~CCliShipArchetype();
    }

    void CCliShipArchetype::Redefine(ICliObj* donor)
    {
        // FUN_00407830 — base LOD redefine then ship cam/id fields.
        CCliObjArchetype::Redefine(donor);

        CCliShipArchetype* src = AsCliShip(donor);
        if (src->m_BayDoorsOpenSnd.m_ID != m_BayDoorsOpenSnd.m_ID)
            m_BayDoorsOpenSnd.m_ID = src->m_BayDoorsOpenSnd.m_ID;
        if (src->m_BayDoorsCloseSnd.m_ID != m_BayDoorsCloseSnd.m_ID)
            m_BayDoorsCloseSnd.m_ID = src->m_BayDoorsCloseSnd.m_ID;
        if (src->m_CamAngularSlerp != m_CamAngularSlerp)
            m_CamAngularSlerp = src->m_CamAngularSlerp;
        if (src->m_CamAngularAccel != m_CamAngularAccel)
            m_CamAngularAccel = src->m_CamAngularAccel;
        if (src->m_CamHorizontalTurnAngle != m_CamHorizontalTurnAngle)
            m_CamHorizontalTurnAngle = src->m_CamHorizontalTurnAngle;
        if (src->m_CamVerticalTurnUpAngle != m_CamVerticalTurnUpAngle)
            m_CamVerticalTurnUpAngle = src->m_CamVerticalTurnUpAngle;
        if (src->m_CamVerticalTurnDownAngle != m_CamVerticalTurnDownAngle)
            m_CamVerticalTurnDownAngle = src->m_CamVerticalTurnDownAngle;
        if (src->m_CamTurnLookAhead != m_CamTurnLookAhead)
            m_CamTurnLookAhead = src->m_CamTurnLookAhead;
        if (src->m_CameraOffsetX != m_CameraOffsetX || src->m_CameraOffsetY != m_CameraOffsetY)
        {
            m_CameraOffsetX = src->m_CameraOffsetX;
            m_CameraOffsetY = src->m_CameraOffsetY;
        }
    }

    // FUN_00407990: __RTDynamicCast to CliShip (no null test), RefCount saved, CliRoot's
    // operator= inlined (no FUN_00402500 -- the LOD list stays shared with the donor), the
    // dwords +0x54..+0x84 copied, RefCount restored.
    void CCliShipArchetype::Inherit(ICliObj* donor)
    {
        CCliShipArchetype* donorShip = AsCliShip(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(donorShip);

        Pad54 = donorShip->Pad54;
        m_BayDoorsOpenSnd.m_ID = donorShip->m_BayDoorsOpenSnd.m_ID;
        m_BayDoorsCloseSnd.m_ID = donorShip->m_BayDoorsCloseSnd.m_ID;
        m_CockpitINI.m_Value = donorShip->m_CockpitINI.m_Value;
        m_PilotMesh.m_ID = donorShip->m_PilotMesh.m_ID;
        m_CameraOffsetX = donorShip->m_CameraOffsetX;
        m_CameraOffsetY = donorShip->m_CameraOffsetY;
        m_CamAngularAccel = donorShip->m_CamAngularAccel;
        m_CamAngularSlerp = donorShip->m_CamAngularSlerp;
        m_CamHorizontalTurnAngle = donorShip->m_CamHorizontalTurnAngle;
        m_CamVerticalTurnUpAngle = donorShip->m_CamVerticalTurnUpAngle;
        m_CamVerticalTurnDownAngle = donorShip->m_CamVerticalTurnDownAngle;
        m_CamTurnLookAhead = donorShip->m_CamTurnLookAhead;

        m_RefCount = savedRef;
    }

    CCliSolarArchetype::CCliSolarArchetype()
        : m_ShapeNameLen(0)
        , m_IDsInfo(0)
        , m_AnimatedTextures(0)
    {
        m_OpenSound.Clear();
        m_CloseSound.Clear();
        memset(m_ShapeNameText, 0, sizeof(m_ShapeNameText));
        memset(Pad85, 0, sizeof(Pad85));

        char const* src = "DEFAULT_TEXTURE";
        unsigned len = 0;
        while (src[len] != '\0')
            len += 1;
        if (len > 0x1F)
            len = 0x1F;
        memcpy(m_ShapeNameText, src, len);
        m_ShapeNameText[len] = '\0';
        m_ShapeNameLen = len;
    }

    void CCliSolarArchetype::DestroyMostDerived()
    {
        this->~CCliSolarArchetype();
    }

    // retail FUN_00407bd0.
    bool CCliSolarArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("shape_name"))
        {
            char const* text = reader->GetValueString();
            if (text == nullptr)
            {
                m_ShapeNameLen = 0;
                m_ShapeNameText[0] = '\0';
                return true;
            }

            unsigned len = 0;
            while (text[len] != '\0' && len < 0x1F)
                len += 1;
            memcpy(m_ShapeNameText, text, len);
            m_ShapeNameText[len] = '\0';
            m_ShapeNameLen = len;
            return true;
        }

        if (reader->IsValue("infocard_ids") || reader->IsValue("ids_info"))
        {
            m_IDsInfo = (unsigned)reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("open_sound"))
        {
            m_OpenSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("close_sound"))
        {
            m_CloseSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("animated_textures"))
        {
            m_AnimatedTextures = reader->GetValueBool(0);
            return true;
        }

        return false;
    }

    // LAB_00407d20: __RTDynamicCast to CliSolar (no null test), RefCount saved, CliRoot's
    // operator= inlined (the +0x20 vector through FUN_0040d2c0, the out-of-line copy of the
    // same assign) -- no FUN_00402500, so the LOD list stays shared with the donor -- then
    // the solar fields, RefCount restored.
    void CCliSolarArchetype::Inherit(ICliObj* donor)
    {
        CCliSolarArchetype* donorSolar = AsCliSolar(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(donorSolar);

        m_OpenSound = donorSolar->m_OpenSound;
        m_CloseSound = donorSolar->m_CloseSound;

        unsigned len = 0;
        while (len < 0x1F && donorSolar->m_ShapeNameText[len] != '\0')
            len += 1;
        memcpy(m_ShapeNameText, donorSolar->m_ShapeNameText, len);
        m_ShapeNameText[len] = '\0';
        m_ShapeNameLen = len;

        m_IDsInfo = donorSolar->m_IDsInfo;
        m_AnimatedTextures = donorSolar->m_AnimatedTextures;

        m_RefCount = savedRef;
    }

    namespace
    {
        void AdoptCompanion(ICliObj** out, CCliObjArchetype* obj)
        {
            *out = obj;
            obj->AddRef();
        }

        // exe FUN_00537260 (vector<unsigned>::insert(end(), 1, value), i.e. push_back).
        void PushU32ToVc6Vector(CliVc6Vector<unsigned>* vec, unsigned value)
        {
            if (vec->end == vec->capacity)
            {
                unsigned oldCount = 0;
                if (vec->begin != nullptr && vec->end != nullptr)
                    oldCount = (unsigned)(vec->end - vec->begin);
                unsigned newCap = (oldCount == 0) ? 1u : (oldCount * 2);
                unsigned* newBuf = new unsigned[newCap];
                unsigned index = 0;
                while (index < oldCount)
                {
                    newBuf[index] = vec->begin[index];
                    index += 1;
                }
                delete[] vec->begin;
                vec->begin = newBuf;
                vec->end = newBuf + oldCount;
                vec->capacity = newBuf + newCap;
            }

            *vec->end = value;
            vec->end += 1;
        }

        template <typename T>
        T* NewCompanion(ICliObj** out)
        {
            T* obj = new T();
            AdoptCompanion(out, obj);
            return obj;
        }
    }

    // Factory types 0x20 / 0x21 (vptr 005c79a8).
    CCliProjArchetype::CCliProjArchetype()
    {
        m_ConstEffectDelay = 0.0f;
        m_ConstEffect.Clear();
        m_OneShotSound.Clear();
    }

    // LAB_00407e60.
    bool CCliProjArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("const_effect_delay"))
        {
            m_ConstEffectDelay = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("const_effect"))
        {
            m_ConstEffect.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("one_shot_sound"))
        {
            m_OneShotSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // FUN_00407f00: FUN_00407050's body inlined, then +0x54 and +0x58 are copied when they
    // differ (a NaN compares unequal, so it copies). +0x5c is not touched.
    void CCliProjArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliProjArchetype* src = static_cast<CCliProjArchetype*>(donor);
        if (src->m_ConstEffectDelay != m_ConstEffectDelay)
            m_ConstEffectDelay = src->m_ConstEffectDelay;
        if (src->m_ConstEffect.m_ID != m_ConstEffect.m_ID)
            m_ConstEffect.m_ID = src->m_ConstEffect.m_ID;
    }

    // FUN_00407fc0. __RTDynamicCast(Donor, ICliObj -> CliProj) with no null test, RefCount
    // saved, CliRoot::operator= inlined, +0x54 / +0x58 / +0x5c copied,
    // RefCount restored. No FUN_00402500: the LOD list stays shared with the donor.
    void CCliProjArchetype::Inherit(ICliObj* donor)
    {
        CCliProjArchetype* src = static_cast<CCliProjArchetype*>(static_cast<CCliObjArchetype*>(donor));
        int savedRef = m_RefCount;

        AssignRootMembers(src);
        m_ConstEffectDelay = src->m_ConstEffectDelay;
        m_ConstEffect.m_ID = src->m_ConstEffect.m_ID;
        m_OneShotSound.m_ID = src->m_OneShotSound.m_ID;

        m_RefCount = savedRef;
    }

    CCliEQAttachedFXArchetype::CCliEQAttachedFXArchetype()
    {
        m_Particles.Clear();
        m_UseThrottle = false;
        memset(Pad59, 0, sizeof(Pad59));
    }

    // LAB_0040b6d0.
    bool CCliEQAttachedFXArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("particles"))
        {
            m_Particles.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("use_throttle"))
        {
            m_UseThrottle = reader->GetValueBool(0);
            return true;
        }

        return false;
    }

    // FUN_0040b740: FUN_00407050's body inlined, then +0x54 (dword) and
    // +0x58 (byte) copied when they differ.
    void CCliEQAttachedFXArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQAttachedFXArchetype* src = static_cast<CCliEQAttachedFXArchetype*>(donor);
        if (src->m_Particles.m_ID != m_Particles.m_ID)
            m_Particles.m_ID = src->m_Particles.m_ID;
        if (src->m_UseThrottle != m_UseThrottle)
            m_UseThrottle = src->m_UseThrottle;
    }

    // FUN_0040b7f0: __RTDynamicCast to CliEQAttachedFX (no null test), RefCount saved,
    // CliRoot::operator= inlined, +0x54 dword and +0x58 byte copied, RefCount restored.
    void CCliEQAttachedFXArchetype::Inherit(ICliObj* donor)
    {
        CCliEQAttachedFXArchetype* src = static_cast<CCliEQAttachedFXArchetype*>(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(src);
        m_Particles.m_ID = src->m_Particles.m_ID;
        m_UseThrottle = src->m_UseThrottle;

        m_RefCount = savedRef;
    }

    // FUN_00408ae0: __RTDynamicCast to CliAsteroid (no null test), RefCount saved,
    // CliRoot::operator= inlined, RefCount restored. Nothing else.
    void CCliAsteroidArchetype::Inherit(ICliObj* donor)
    {
        CCliAsteroidArchetype* src = static_cast<CCliAsteroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_RefCount = savedRef;
    }

    // Retail clears +0x54 and then stores CreateID(null) there.
    CCliDynamicAsteroidArchetype::CCliDynamicAsteroidArchetype()
    {
        m_ParticleEffect.Clear();
        m_ParticleEffect.m_ID = CreateID(nullptr);
        m_HasParticleEffect = false;
        memset(Pad59, 0, sizeof(Pad59));
    }

    // FUN_00408cd0.
    bool CCliDynamicAsteroidArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("particle_effect"))
        {
            m_ParticleEffect.m_ID = CreateID(reader->GetValueString());
            m_HasParticleEffect = true;
            return true;
        }

        return false;
    }

    // FUN_00408d20: __RTDynamicCast to CliDynamicAsteroid (no null test), RefCount saved,
    // CliRoot::operator= inlined, +0x54 dword and +0x58 byte copied, RefCount restored.
    void CCliDynamicAsteroidArchetype::Inherit(ICliObj* donor)
    {
        CCliDynamicAsteroidArchetype* src = static_cast<CCliDynamicAsteroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_ParticleEffect.m_ID = src->m_ParticleEffect.m_ID;
        m_HasParticleEffect = src->m_HasParticleEffect;
        m_RefCount = savedRef;
    }

    // Retail leaves +0x57 as allocated.
    CCliTractorArchetype::CCliTractorArchetype()
    {
        m_OperatingEffect.Clear();
        m_CompleteSound.Clear();
        m_Color[2] = 0xff;
        m_Color[1] = 0xff;
        m_Color[0] = 0xff;
    }

    // LAB_0040b320 (inside Ghidra's FUN_0040b0a0 span).
    bool CCliTractorArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        // ftol, low byte stored.
        if (reader->IsValue("color"))
        {
            m_Color[0] = (unsigned char)(int)reader->GetValueFloat(0);
            m_Color[1] = (unsigned char)(int)reader->GetValueFloat(1);
            m_Color[2] = (unsigned char)(int)reader->GetValueFloat(2);
            return true;
        }

        if (reader->IsValue("operating_effect"))
        {
            m_OperatingEffect.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("tractor_complete_snd"))
        {
            m_CompleteSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // FUN_0040b3f0: FUN_00407050's body inlined, then when any of the three color bytes
    // differs, all three are copied. +0x58/+0x5c untouched.
    void CCliTractorArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliTractorArchetype* src = static_cast<CCliTractorArchetype*>(donor);
        if (src->m_Color[0] != m_Color[0] || src->m_Color[1] != m_Color[1] || src->m_Color[2] != m_Color[2])
        {
            m_Color[0] = src->m_Color[0];
            m_Color[1] = src->m_Color[1];
            m_Color[2] = src->m_Color[2];
        }
    }

    // FUN_0040b4c0: __RTDynamicCast to CliEQTractor (no null test), RefCount saved,
    // CliRoot::operator= inlined, three color bytes, +0x58, +0x5c, RefCount restored.
    void CCliTractorArchetype::Inherit(ICliObj* donor)
    {
        CCliTractorArchetype* src = static_cast<CCliTractorArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_Color[0] = src->m_Color[0];
        m_Color[1] = src->m_Color[1];
        m_Color[2] = src->m_Color[2];
        m_OperatingEffect.m_ID = src->m_OperatingEffect.m_ID;
        m_CompleteSound.m_ID = src->m_CompleteSound.m_ID;
        m_RefCount = savedRef;
    }

    CCliEQThrusterArchetype::CCliEQThrusterArchetype()
    {
        m_Particles.Clear();
        m_HPParticles.Clear();
    }

    // LAB_0040a060.
    bool CCliEQThrusterArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("particles"))
        {
            m_Particles.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("hp_particles"))
        {
            m_HPParticles.m_Value = StringAlloc(reader->GetValueString(), false);
            return true;
        }

        return false;
    }

    // FUN_0040a0e0 (also CliSolar's slot 4): the inlined FUN_00407050 body, then the dwords at
    // +0x54 and +0x58 copied when they differ. The hp_particles pointer is copied, not the
    // string.
    void CCliEQThrusterArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQThrusterArchetype* src = static_cast<CCliEQThrusterArchetype*>(donor);
        if (src->m_Particles.m_ID != m_Particles.m_ID)
            m_Particles.m_ID = src->m_Particles.m_ID;
        if (src->m_HPParticles.m_Value != m_HPParticles.m_Value)
            m_HPParticles.m_Value = src->m_HPParticles.m_Value;
    }

    // CliSolar's vtable 005c7908 slot 4 is the same FUN_0040a0e0: open_sound (+0x54) and
    // close_sound (+0x58) follow the donor; the texture name and infocard do not.
    void CCliSolarArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliSolarArchetype* src = static_cast<CCliSolarArchetype*>(donor);
        if (src->m_OpenSound.m_ID != m_OpenSound.m_ID)
            m_OpenSound.m_ID = src->m_OpenSound.m_ID;
        if (src->m_CloseSound.m_ID != m_CloseSound.m_ID)
            m_CloseSound.m_ID = src->m_CloseSound.m_ID;
    }

    // FUN_0040a190: __RTDynamicCast to CliEQThruster (no null test), RefCount saved,
    // CliRoot::operator= inlined, +0x54 and +0x58 copied, RefCount restored.
    void CCliEQThrusterArchetype::Inherit(ICliObj* donor)
    {
        CCliEQThrusterArchetype* src = static_cast<CCliEQThrusterArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_Particles.m_ID = src->m_Particles.m_ID;
        m_HPParticles.m_Value = src->m_HPParticles.m_Value;
        m_RefCount = savedRef;
    }

    // FUN_0040a9e0, stores in retail order.
    CCliEQLightArchetype::CCliEQLightArchetype()
    {
        m_AvgDelay = 0.0f;
        m_Intensity = 0.0f;
        m_BulbSize = 1.0f;
        m_GlowSize = 1.0f;
        m_MinColor.r = 0.0f;
        m_MinColor.g = 0.0f;
        m_MinColor.b = 0.0f;
        m_GlowColor.r = 0.0f;
        m_GlowColor.g = 0.0f;
        m_GlowColor.b = 0.0f;
        m_Color.r = 0.0f;
        m_Color.g = 0.0f;
        m_Color.b = 0.0f;
        m_FlareConeCos[0] = -1.0f;
        m_FlareConeCos[1] = -1.0f;
        m_BlinkDuration = 0.3f;
        m_LightsourceCone = 180.0f;
    }

    // LAB_0040ab30 -- CliEQLight companion keys (FlashLight.cpp consumers).
    bool CCliEQLightArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        static float const COLOR_SCALE = 1.0f / 255.0f; // DAT_005c7f68
        static float const DEG_TO_RAD = 0.017453292f;    // DAT_005c77f4

        if (reader->IsValue("color"))
        {
            float r = reader->GetValueFloat(0) * COLOR_SCALE;
            float g = reader->GetValueFloat(1) * COLOR_SCALE;
            float b = reader->GetValueFloat(2) * COLOR_SCALE;
            m_Color.r = r;
            m_Color.g = g;
            m_Color.b = b;
            // The copy into glow_color happens only while all three glow components are
            // still exactly 0.0 (unordered skips too), so a `color=` line seeds an unset glow.
            if (m_GlowColor.r == 0.0f && m_GlowColor.g == 0.0f && m_GlowColor.b == 0.0f)
            {
                m_GlowColor.r = r;
                m_GlowColor.g = g;
                m_GlowColor.b = b;
            }
            return true;
        }

        if (reader->IsValue("glow_color"))
        {
            float r = reader->GetValueFloat(0);
            float g = reader->GetValueFloat(1);
            float b = reader->GetValueFloat(2);
            m_GlowColor.r = r * COLOR_SCALE;
            m_GlowColor.g = g * COLOR_SCALE;
            m_GlowColor.b = b * COLOR_SCALE;
            return true;
        }

        if (reader->IsValue("min_color"))
        {
            float r = reader->GetValueFloat(0);
            float g = reader->GetValueFloat(1);
            float b = reader->GetValueFloat(2);
            m_MinColor.r = r * COLOR_SCALE;
            m_MinColor.g = g * COLOR_SCALE;
            m_MinColor.b = b * COLOR_SCALE;
            return true;
        }

        if (reader->IsValue("avg_delay"))
        {
            m_AvgDelay = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("intensity"))
        {
            m_Intensity = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("bulb_size"))
        {
            m_BulbSize = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("glow_size"))
        {
            m_GlowSize = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("blink_duration"))
        {
            m_BlinkDuration = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("flare_cone"))
        {
            // Value 0 read first; note the swap: cos(v1) -> +0x8c, cos(v0) -> +0x90. x87
            // extended precision before the float store; double is the closest the port gets.
            float v0 = reader->GetValueFloat(0);
            float v1 = reader->GetValueFloat(1);
            m_FlareConeCos[0] = (float)(
                cos((double)v1 * (double)DEG_TO_RAD));
            m_FlareConeCos[1] = (float)(
                cos((double)v0 * (double)DEG_TO_RAD));
            return true;
        }

        if (reader->IsValue("lightsource_cone"))
        {
            m_LightsourceCone = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    // FUN_0040ae70: FUN_00407050's body inlined, then each color triplet is copied whole when
    // any component differs (NaN counts as different); the scalars each unless equal; the
    // flare-cone pair together when either differs.
    void CCliEQLightArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQLightArchetype* src = static_cast<CCliEQLightArchetype*>(donor);
        if (!(src->m_Color.r == m_Color.r) || !(src->m_Color.g == m_Color.g) ||
            !(src->m_Color.b == m_Color.b))
        {
            m_Color.r = src->m_Color.r;
            m_Color.g = src->m_Color.g;
            m_Color.b = src->m_Color.b;
        }
        if (!(src->m_GlowColor.r == m_GlowColor.r) || !(src->m_GlowColor.g == m_GlowColor.g) ||
            !(src->m_GlowColor.b == m_GlowColor.b))
        {
            m_GlowColor.r = src->m_GlowColor.r;
            m_GlowColor.g = src->m_GlowColor.g;
            m_GlowColor.b = src->m_GlowColor.b;
        }
        if (!(src->m_MinColor.r == m_MinColor.r) || !(src->m_MinColor.g == m_MinColor.g) ||
            !(src->m_MinColor.b == m_MinColor.b))
        {
            m_MinColor.r = src->m_MinColor.r;
            m_MinColor.g = src->m_MinColor.g;
            m_MinColor.b = src->m_MinColor.b;
        }
        if (!(src->m_AvgDelay == m_AvgDelay))
            m_AvgDelay = src->m_AvgDelay;
        if (!(src->m_Intensity == m_Intensity))
            m_Intensity = src->m_Intensity;
        if (!(src->m_BulbSize == m_BulbSize))
            m_BulbSize = src->m_BulbSize;
        if (!(src->m_GlowSize == m_GlowSize))
            m_GlowSize = src->m_GlowSize;
        if (!(src->m_BlinkDuration == m_BlinkDuration))
            m_BlinkDuration = src->m_BlinkDuration;
        if (!(src->m_FlareConeCos[0] == m_FlareConeCos[0]) ||
            !(src->m_FlareConeCos[1] == m_FlareConeCos[1]))
        {
            m_FlareConeCos[0] = src->m_FlareConeCos[0];
            m_FlareConeCos[1] = src->m_FlareConeCos[1];
        }
        if (!(src->m_LightsourceCone == m_LightsourceCone))
            m_LightsourceCone = src->m_LightsourceCone;
    }

    // FUN_0040b0a0: __RTDynamicCast to CliEQLight (no null test), RefCount saved,
    // CliRoot::operator= inlined, +0x54..+0x94 copied, RefCount restored.
    void CCliEQLightArchetype::Inherit(ICliObj* donor)
    {
        CCliEQLightArchetype* src = static_cast<CCliEQLightArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_Color.r = src->m_Color.r;
        m_Color.g = src->m_Color.g;
        m_Color.b = src->m_Color.b;
        m_GlowColor.r = src->m_GlowColor.r;
        m_GlowColor.g = src->m_GlowColor.g;
        m_GlowColor.b = src->m_GlowColor.b;
        m_MinColor.r = src->m_MinColor.r;
        m_MinColor.g = src->m_MinColor.g;
        m_MinColor.b = src->m_MinColor.b;
        m_BulbSize = src->m_BulbSize;
        m_GlowSize = src->m_GlowSize;
        m_AvgDelay = src->m_AvgDelay;
        m_BlinkDuration = src->m_BlinkDuration;
        m_Intensity = src->m_Intensity;
        m_FlareConeCos[0] = src->m_FlareConeCos[0];
        m_FlareConeCos[1] = src->m_FlareConeCos[1];
        m_LightsourceCone = src->m_LightsourceCone;
        m_RefCount = savedRef;
    }

    CCliInternalFXArchetype::CCliInternalFXArchetype()
    {
        m_UseSound.Clear();
        m_InsideSoundCone = 360.0f;
        m_OutsideSoundCone = 360.0f;
        m_OutsideConeAttenuation = 0.0f;
    }

    // LAB_0040b9f0.
    bool CCliInternalFXArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("use_sound"))
        {
            m_UseSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("inside_sound_cone"))
        {
            m_InsideSoundCone = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("outside_sound_cone"))
        {
            m_OutsideSoundCone = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("outside_cone_attenuation"))
        {
            m_OutsideConeAttenuation = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    // FUN_0040bab0: FUN_00407050's body inlined, then each field copied unless equal (a NaN
    // float copies).
    void CCliInternalFXArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliInternalFXArchetype* src = static_cast<CCliInternalFXArchetype*>(donor);
        if (src->m_UseSound.m_ID != m_UseSound.m_ID)
            m_UseSound.m_ID = src->m_UseSound.m_ID;
        if (!(src->m_InsideSoundCone == m_InsideSoundCone))
            m_InsideSoundCone = src->m_InsideSoundCone;
        if (!(src->m_OutsideSoundCone == m_OutsideSoundCone))
            m_OutsideSoundCone = src->m_OutsideSoundCone;
        if (!(src->m_OutsideConeAttenuation == m_OutsideConeAttenuation))
            m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
    }

    // FUN_0040bb90: __RTDynamicCast to CliEQInternalFX (no null test), RefCount saved,
    // CliRoot::operator= inlined, +0x54..+0x60 copied, RefCount restored.
    void CCliInternalFXArchetype::Inherit(ICliObj* donor)
    {
        CCliInternalFXArchetype* src = static_cast<CCliInternalFXArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_UseSound.m_ID = src->m_UseSound.m_ID;
        m_InsideSoundCone = src->m_InsideSoundCone;
        m_OutsideSoundCone = src->m_OutsideSoundCone;
        m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
        m_RefCount = savedRef;
    }

    // LAB_004083a0. Calls FUN_00406dc0 (CliRoot's ReadUnknown) directly, not CliProj's
    // 00407e60, and repeats the three CliProj keys itself.
    bool CCliMunitionArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("const_effect_delay"))
        {
            m_ConstEffectDelay = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("const_effect"))
        {
            m_ConstEffect.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("one_shot_sound"))
        {
            m_OneShotSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("munition_hit_effect"))
        {
            PushU32ToVc6Vector(&m_HitEffectIDs, CreateID(reader->GetValueString()));
            return true;
        }

        if (reader->IsValue("HP_trail_parent"))
        {
            m_HPTrailParent.m_Value = StringAlloc(reader->GetValueString(), false);
            return true;
        }

        return false;
    }

    // Retail builds the +0x74 vector with FUN_005a6900.
    CCliMunitionArchetype::CCliMunitionArchetype()
    {
        m_HPTrailParent.Clear();
        memset(&m_HitEffectIDs, 0, sizeof(m_HitEffectIDs));
        memset(&m_LiveEffects, 0, sizeof(m_LiveEffects));
    }

    // FUN_0040d1e0: free the +0x74 buffer and the +0x64 buffer (no EffectArch release --
    // that happens in Slot11 before Release reaches the destructor), then the CliRoot part.
    CCliMunitionArchetype::~CCliMunitionArchetype()
    {
        delete[] m_LiveEffects.begin;
        m_LiveEffects.begin = nullptr;
        m_LiveEffects.end = nullptr;
        m_LiveEffects.capacity = nullptr;
        delete[] m_HitEffectIDs.begin;
        m_HitEffectIDs.begin = nullptr;
        m_HitEffectIDs.end = nullptr;
        m_HitEffectIDs.capacity = nullptr;
    }

    void CCliMunitionArchetype::DestroyMostDerived()
    {
        this->~CCliMunitionArchetype();
    }

    // Inlined in FUN_004089a0 and in Load: release every live EffectArch, then erase.
    void CCliMunitionArchetype::ReleaseLiveEffects()
    {
        EffectArch** it = m_LiveEffects.begin;
        while (it != m_LiveEffects.end)
        {
            (*it)->Release();
            it += 1;
        }
        m_LiveEffects.end = m_LiveEffects.begin;
    }

    // Tail of LAB_004081c0.
    void CCliMunitionArchetype::RebuildLiveEffects(unsigned arg)
    {
        ReleaseLiveEffects();

        // reserve(m_HitEffectIDs.size()): a buffer of exactly that many slots when the
        // capacity is smaller.
        unsigned idCount = 0;
        if (m_HitEffectIDs.begin != nullptr)
            idCount = (unsigned)(m_HitEffectIDs.end - m_HitEffectIDs.begin);
        unsigned liveCap = 0;
        if (m_LiveEffects.begin != nullptr)
            liveCap = (unsigned)(m_LiveEffects.capacity - m_LiveEffects.begin);
        if (liveCap < idCount)
        {
            EffectArch** newBuf = new EffectArch*[idCount];
            unsigned liveCount = (unsigned)(m_LiveEffects.end - m_LiveEffects.begin);
            unsigned index = 0;
            while (index < liveCount)
            {
                newBuf[index] = m_LiveEffects.begin[index];
                index += 1;
            }
            delete[] m_LiveEffects.begin;
            m_LiveEffects.capacity = newBuf + idCount;
            m_LiveEffects.end = newBuf + liveCount;
            m_LiveEffects.begin = newBuf;
        }

        // The reserve above guarantees room for every push.
        unsigned* idIt = m_HitEffectIDs.begin;
        while (idIt != m_HitEffectIDs.end)
        {
            EffectArch* arch = FindEffectArch(idIt);
            if (arch != nullptr)
            {
                arch->AddRef(arg);
                *m_LiveEffects.end = arch;
                m_LiveEffects.end += 1;
            }
            idIt += 1;
        }
    }

    // FUN_00408a70 (thiscall).
    EffectArch* CCliMunitionArchetype::PickLiveEffect()
    {
        if (m_LiveEffects.begin == nullptr)
            return nullptr;
        int count = (int)(m_LiveEffects.end - m_LiveEffects.begin);
        if (count == 0)
            return nullptr;

        // Signed divide by 0x8000, as in FUN_00555810.
        int raw = rand() * count;
        int pick = (raw + ((raw >> 31) & 0x7fff)) >> 15;
        return m_LiveEffects.begin[pick];
    }

    // FUN_004089a0: release + erase the live list, then CliRoot's Slot11 (00406d20) inlined.
    void CCliMunitionArchetype::ReleaseResources()
    {
        ReleaseLiveEffects();
        CCliObjArchetype::ReleaseResources();
    }

    // LAB_004081c0. "skip" = cache built AND Slot12 done, sampled before anything runs;
    // then LAB_00407380's body inlined.
    unsigned long CCliMunitionArchetype::Load(int loadMode)
    {
        bool skipEffectRebuild =
            ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0) &&
            ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) != 0);

        unsigned long result = CCliObjArchetype::Load(loadMode);

        if (!skipEffectRebuild)
            RebuildLiveEffects((unsigned)loadMode);

        return result;
    }

    // LAB_004084b0: FUN_00402500 on the LOD list, distance_render copied when unequal,
    // FUN_00406c50(0) -- together FUN_00407050's effect -- then +0x54, +0x58 and the
    // +0x60 string pointer copied when unequal. +0x5c is not touched.
    void CCliMunitionArchetype::Redefine(ICliObj* donor)
    {
        CCliMunitionArchetype* src = static_cast<CCliMunitionArchetype*>(donor);

        CopyLODChain(&m_LODHead, src->m_LODHead);
        if (src->m_DistanceRender != m_DistanceRender)
            m_DistanceRender = src->m_DistanceRender;
        RecomputeLODPick(nullptr);

        if (src->m_ConstEffectDelay != m_ConstEffectDelay)
            m_ConstEffectDelay = src->m_ConstEffectDelay;
        if (src->m_ConstEffect.m_ID != m_ConstEffect.m_ID)
            m_ConstEffect.m_ID = src->m_ConstEffect.m_ID;
        if (src->m_HPTrailParent.m_Value != m_HPTrailParent.m_Value)
            m_HPTrailParent.m_Value = src->m_HPTrailParent.m_Value;
    }

    // FUN_00408520: __RTDynamicCast to CliMunition (no null test), RefCount saved,
    // FUN_004086c0 (CliRoot::operator=), +0x54..+0x60 copied, the +0x64 id vector
    // assigned (inline), the +0x74 EffectArch* vector assigned (FUN_005595c0 -- a plain
    // pointer copy, no AddRef and no release of what was there), RefCount restored.
    void CCliMunitionArchetype::Inherit(ICliObj* donor)
    {
        CCliMunitionArchetype* src = static_cast<CCliMunitionArchetype*>(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(src);

        m_ConstEffectDelay = src->m_ConstEffectDelay;
        m_ConstEffect.m_ID = src->m_ConstEffect.m_ID;
        m_OneShotSound.m_ID = src->m_OneShotSound.m_ID;
        m_HPTrailParent.m_Value = src->m_HPTrailParent.m_Value;

        AssignVc6Vector(&m_HitEffectIDs, &src->m_HitEffectIDs);
        AssignVc6Vector(&m_LiveEffects, &src->m_LiveEffects);

        m_RefCount = savedRef;
    }

    // 00401e90: an empty function.
    void CCliEQShieldArchetype::RealizeMaterials()
    {
    }

    CCliRepairDroidArchetype::CCliRepairDroidArchetype()
    {
        m_ActiveEffect.Clear();
    }

    // FUN_0040c810.
    bool CCliRepairDroidArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("active_effect"))
        {
            m_ActiveEffect.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // Slot 4 is FUN_00409bd0, shared with CliEQShieldGenerator: FUN_00407050's body, then +0x54
    // copied when it differs.
    void CCliRepairDroidArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliRepairDroidArchetype* src = static_cast<CCliRepairDroidArchetype*>(donor);
        if (src->m_ActiveEffect.m_ID != m_ActiveEffect.m_ID)
            m_ActiveEffect.m_ID = src->m_ActiveEffect.m_ID;
    }

    // FUN_0040c860: __RTDynamicCast to CliEQRepairDroid (no null test), RefCount saved,
    // CliRoot::operator= inlined, +0x54 copied, RefCount restored.
    void CCliRepairDroidArchetype::Inherit(ICliObj* donor)
    {
        CCliRepairDroidArchetype* src = static_cast<CCliRepairDroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_ActiveEffect.m_ID = src->m_ActiveEffect.m_ID;
        m_RefCount = savedRef;
    }

    CCliShieldGeneratorArchetype::CCliShieldGeneratorArchetype()
    {
        m_CollapseParticle.Clear();
        m_CollapseSound.Clear();
        m_RebuiltSound.Clear();
        memset(&m_ShieldHitEffects, 0, sizeof(m_ShieldHitEffects));
    }

    // FUN_004097a0: every +0x60 record's buffers are freed -- no EffectArch release -- then
    // the vector's own buffer; then the CliRoot part.
    CCliShieldGeneratorArchetype::~CCliShieldGeneratorArchetype()
    {
        CliDistanceRecord* it = m_ShieldHitEffects.begin;
        CliDistanceRecord* end = m_ShieldHitEffects.end;
        while (it != end)
        {
            DestroyDistanceRecordBuffers(it);
            it += 1;
        }
        delete[] m_ShieldHitEffects.begin;
        m_ShieldHitEffects.begin = nullptr;
        m_ShieldHitEffects.end = nullptr;
        m_ShieldHitEffects.capacity = nullptr;
    }

    void CCliShieldGeneratorArchetype::DestroyMostDerived()
    {
        this->~CCliShieldGeneratorArchetype();
    }

    // LAB_004098b0.
    bool CCliShieldGeneratorArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("shield_collapse_particle"))
        {
            m_CollapseParticle.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("shield_collapse_sound"))
        {
            m_CollapseSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("shield_rebuilt_sound"))
        {
            m_RebuiltSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (!reader->IsValue("shield_hit_effects"))
            return false;

        // Unlike the base's surface_hit_effects, the appended record is not null-tested.
        float threshold = reader->GetValueFloat(0);
        CliDistanceRecord* added = PushEmptyDistanceRecord(&m_ShieldHitEffects);
        added->distanceThreshold = threshold;
        unsigned valueIndex = 1;
        while (!reader->IsValueEmpty(valueIndex))
        {
            unsigned effectID = CreateID(reader->GetValueString(valueIndex));
            PushEffectIDOnRecord(added, effectID);
            valueIndex += 1;
        }
        return true;

    }

    // Slot 4 is FUN_00409bd0: FUN_00407050's body, then +0x54 copied when it differs.
    void CCliShieldGeneratorArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliShieldGeneratorArchetype* src = static_cast<CCliShieldGeneratorArchetype*>(donor);
        if (src->m_CollapseParticle.m_ID != m_CollapseParticle.m_ID)
            m_CollapseParticle.m_ID = src->m_CollapseParticle.m_ID;
    }

    // LAB_00409c80: __RTDynamicCast to CliEQShieldGenerator (no null test), RefCount saved;
    // CliRoot::operator= written out with its helpers called (FUN_0040d2c0 / FUN_005595c0 /
    // FUN_0040d4b0 on the three vectors); +0x54/+0x58/+0x5c raw; the +0x60 record vector
    // assigned when the two differ; RefCount restored.
    void CCliShieldGeneratorArchetype::Inherit(ICliObj* donor)
    {
        CCliShieldGeneratorArchetype* src = static_cast<CCliShieldGeneratorArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_CollapseParticle.m_ID = src->m_CollapseParticle.m_ID;
        m_CollapseSound.m_ID = src->m_CollapseSound.m_ID;
        m_RebuiltSound.m_ID = src->m_RebuiltSound.m_ID;
        AssignDistanceRecords(&m_ShieldHitEffects, &src->m_ShieldHitEffects);
        m_RefCount = savedRef;
    }

    // FUN_00409fb0: flag 8 raised, FUN_00555860(Arg) on every +0x40 record, then on every
    // +0x60 record.
    void CCliShieldGeneratorArchetype::LoadHitEffects(unsigned arg)
    {
        CCliObjArchetype::LoadHitEffects(arg);
        CliDistanceRecord* it = m_ShieldHitEffects.begin;
        while (it != m_ShieldHitEffects.end)
        {
            ApplyDistanceRecord(it, arg);
            it += 1;
        }
    }

    // FUN_0040a010: the +0x40 records released and flag 8 dropped only when flag 8 was set
    // (FUN_00407530's body); the +0x60 records are released (FUN_005559c0) unconditionally.
    void CCliShieldGeneratorArchetype::ReleaseHitEffects()
    {
        CCliObjArchetype::ReleaseHitEffects();
        CliDistanceRecord* it = m_ShieldHitEffects.begin;
        while (it != m_ShieldHitEffects.end)
        {
            TeardownDistanceRecord(it);
            it += 1;
        }
    }

    CCliLauncherArchetype::CCliLauncherArchetype()
    {
        m_FlashParticle.Clear();
        m_FlashRadius = 4.0f;
        m_LightAnimLength = 0;
        m_LightAnim[0] = 0;
        m_DryFireSound.Clear();
    }

    void CCliLauncherArchetype::AssignLightAnim(char const* text)
    {
        if (text == nullptr)
        {
            m_LightAnimLength = 0;
            m_LightAnim[0] = 0;
            return;
        }

        unsigned len = (unsigned)strlen(text);
        if (len >= 0x20)
            len = 0x1f;
        memcpy(m_LightAnim, text, len);
        m_LightAnim[len] = 0;
        m_LightAnimLength = len;
    }

    // FUN_0040a4d0.
    bool CCliLauncherArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("flash_radius"))
        {
            m_FlashRadius = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("light_anim"))
        {
            AssignLightAnim(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("flash_particle_name"))
        {
            m_FlashParticle.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("dry_fire_sound"))
        {
            m_DryFireSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // FUN_0040a5e0 (slot 4 of CliEQLauncher and CliEQGun): FUN_00407050's body (with the
    // m_LODPick step through FUN_00406cd0, the same computation), then +0x58 unless equal, the
    // light_anim string when strcmp says it differs, +0x54 when it differs. +0x80 (and the
    // gun's +0x84) are not touched.
    void CCliLauncherArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliLauncherArchetype* src = static_cast<CCliLauncherArchetype*>(donor);
        if (!(src->m_FlashRadius == m_FlashRadius))
            m_FlashRadius = src->m_FlashRadius;
        if (strcmp(src->m_LightAnim, m_LightAnim) != 0)
            AssignLightAnim(src->m_LightAnim);
        if (src->m_FlashParticle.m_ID != m_FlashParticle.m_ID)
            m_FlashParticle.m_ID = src->m_FlashParticle.m_ID;
    }

    // LAB_0040a720: __RTDynamicCast to CliEQLauncher (no null test), RefCount saved,
    // CliRoot::operator= written out with its helpers called, +0x54 / +0x58, the light_anim
    // string assigned from the donor's, +0x80, RefCount restored.
    void CCliLauncherArchetype::Inherit(ICliObj* donor)
    {
        CCliLauncherArchetype* src = static_cast<CCliLauncherArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_FlashParticle.m_ID = src->m_FlashParticle.m_ID;
        m_FlashRadius = src->m_FlashRadius;
        AssignLightAnim(src->m_LightAnim);
        m_DryFireSound.m_ID = src->m_DryFireSound.m_ID;
        m_RefCount = savedRef;
    }

    // FUN_0040a3b0. Whether this object was already fully loaded (flags 1 and 8 both set) is
    // taken on entry; then FUN_00407380's body; then, unless it was already loaded, the
    // launcher's projectile_archetype companion is loaded with the same argument (a tail
    // call; the companion is not null-tested).
    unsigned long CCliLauncherArchetype::Load(int loadMode)
    {
        bool const wasLoaded = (m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0 &&
                                (m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) != 0;

        unsigned long const result = CCliObjArchetype::Load(loadMode);
        if (wasLoaded)
            return result;

        CLauncherArchetype const* launcherArch = static_cast<CLauncherArchetype const*>(m_BoundRoot);
        if (launcherArch->m_ProjectileArchetype.IsEmpty())
            return result;

        CEquipmentArchetype* projectile = GetEquipment(launcherArch->m_ProjectileArchetype.m_ID);
        if (projectile == nullptr)
            return result;

        return projectile->m_Companion->Load(loadMode);
    }

    CCliGunArchetype::CCliGunArchetype()
    {
        m_TurretSound.Clear();
    }

    // FUN_0040a850: FUN_0040a4d0 first, then "turret_sound" -> CreateID -> +0x84.
    bool CCliGunArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliLauncherArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("turret_sound"))
        {
            m_TurretSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // LAB_0040a8a0: __RTDynamicCast to CliEQGun (no null test); the same body as 0040a720
    // plus +0x84; RefCount restored.
    void CCliGunArchetype::Inherit(ICliObj* donor)
    {
        CCliGunArchetype* src = static_cast<CCliGunArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_FlashParticle.m_ID = src->m_FlashParticle.m_ID;
        m_FlashRadius = src->m_FlashRadius;
        AssignLightAnim(src->m_LightAnim);
        m_DryFireSound.m_ID = src->m_DryFireSound.m_ID;
        m_TurretSound.m_ID = src->m_TurretSound.m_ID;
        m_RefCount = savedRef;
    }

    // FUN_00408f20.
    CCliEngineArchetype::CCliEngineArchetype()
    {
        m_InsideSoundCone = 0;
        m_OutsideSoundCone = 0x168;
        m_OutsideConeAttenuation = 0.0f;
        m_RumbleSound.Clear();
        m_RumblePitchRange[0] = 0;
        m_RumblePitchRange[1] = 0;
        m_RumbleAttenRange[0] = 0;
        m_RumbleAttenRange[1] = 0;
        m_CharacterStartSound.Clear();
        m_CharacterLoopSound.Clear();
        m_CharacterPitchRange[0] = 0;
        m_CharacterPitchRange[1] = 0;
        m_EngineKillSound.Clear();
        m_CruiseStartSound.Clear();
        m_CruiseLoopSound.Clear();
        m_CruiseStopSound.Clear();
        m_CruiseDisruptSound.Clear();
        m_CruiseBackfireSound.Clear();
        m_FlameEffect.Clear();
        m_TrailEffect.Clear();
        m_TrailEffectPlayer.Clear();
        m_CruiseDisruptEffect.Clear();
    }

    namespace
    {
        // The three "*_range" keys: when the first is greater (signed), log_link with the
        // "... out of order!" text and the second forced to the first.
        void ReadEngineRange(INIReader* reader, int* range, char const* outOfOrder)
        {
            range[0] = reader->GetValueInt(0);
            range[1] = reader->GetValueInt(1);
            if (range[0] > range[1])
            {
                reader->LogLink(outOfOrder);
                range[1] = range[0];
            }
        }
    }

    // LAB_00408ff0.
    bool CCliEngineArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        if (reader->IsValue("flame_effect"))
        {
            m_FlameEffect.m_ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("trail_effect"))
        {
            m_TrailEffect.m_ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("trail_effect_player"))
        {
            m_TrailEffectPlayer.m_ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("cruise_disrupt_effect"))
        {
            m_CruiseDisruptEffect.m_ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("inside_sound_cone"))
        {
            m_InsideSoundCone = reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("outside_sound_cone"))
        {
            m_OutsideSoundCone = reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("outside_cone_attenuation"))
        {
            m_OutsideConeAttenuation = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("rumble_sound"))
        {
            m_RumbleSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("rumble_pitch_range"))
        {
            ReadEngineRange(reader, m_RumblePitchRange, "rumble_pitch_range out of order!");
            return true;
        }

        if (reader->IsValue("rumble_atten_range"))
        {
            ReadEngineRange(reader, m_RumbleAttenRange, "rumble_atten_range out of order!");
            return true;
        }

        if (reader->IsValue("character_start_sound"))
        {
            m_CharacterStartSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("character_loop_sound"))
        {
            m_CharacterLoopSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("character_pitch_range"))
        {
            ReadEngineRange(reader, m_CharacterPitchRange,
                            "character_pitch_range out of order!");
            return true;
        }

        if (reader->IsValue("cruise_start_sound"))
        {
            m_CruiseStartSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_loop_sound"))
        {
            m_CruiseLoopSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_stop_sound"))
        {
            m_CruiseStopSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_disrupt_sound"))
        {
            m_CruiseDisruptSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_backfire_sound"))
        {
            m_CruiseBackfireSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("engine_kill_sound"))
        {
            m_EngineKillSound.m_ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // FUN_004093e0: FUN_00407050's body inlined, then each of the three int pairs copied
    // whole when either half differs. Nothing else follows the donor.
    void CCliEngineArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEngineArchetype* src = static_cast<CCliEngineArchetype*>(donor);
        if (src->m_RumblePitchRange[0] != m_RumblePitchRange[0] ||
            src->m_RumblePitchRange[1] != m_RumblePitchRange[1])
        {
            m_RumblePitchRange[0] = src->m_RumblePitchRange[0];
            m_RumblePitchRange[1] = src->m_RumblePitchRange[1];
        }
        if (src->m_RumbleAttenRange[0] != m_RumbleAttenRange[0] ||
            src->m_RumbleAttenRange[1] != m_RumbleAttenRange[1])
        {
            m_RumbleAttenRange[0] = src->m_RumbleAttenRange[0];
            m_RumbleAttenRange[1] = src->m_RumbleAttenRange[1];
        }
        if (src->m_CharacterPitchRange[0] != m_CharacterPitchRange[0] ||
            src->m_CharacterPitchRange[1] != m_CharacterPitchRange[1])
        {
            m_CharacterPitchRange[0] = src->m_CharacterPitchRange[0];
            m_CharacterPitchRange[1] = src->m_CharacterPitchRange[1];
        }
    }

    // FUN_004094e0: __RTDynamicCast to CliEQEngine (no null test), RefCount saved,
    // CliRoot::operator= inlined, every dword +0x54..+0xa8 copied, RefCount restored.
    void CCliEngineArchetype::Inherit(ICliObj* donor)
    {
        CCliEngineArchetype* src = static_cast<CCliEngineArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_InsideSoundCone = src->m_InsideSoundCone;
        m_OutsideSoundCone = src->m_OutsideSoundCone;
        m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
        m_RumbleSound.m_ID = src->m_RumbleSound.m_ID;
        m_RumblePitchRange[0] = src->m_RumblePitchRange[0];
        m_RumblePitchRange[1] = src->m_RumblePitchRange[1];
        m_RumbleAttenRange[0] = src->m_RumbleAttenRange[0];
        m_RumbleAttenRange[1] = src->m_RumbleAttenRange[1];
        m_CharacterStartSound.m_ID = src->m_CharacterStartSound.m_ID;
        m_CharacterLoopSound.m_ID = src->m_CharacterLoopSound.m_ID;
        m_CharacterPitchRange[0] = src->m_CharacterPitchRange[0];
        m_CharacterPitchRange[1] = src->m_CharacterPitchRange[1];
        m_EngineKillSound.m_ID = src->m_EngineKillSound.m_ID;
        m_CruiseStartSound.m_ID = src->m_CruiseStartSound.m_ID;
        m_CruiseLoopSound.m_ID = src->m_CruiseLoopSound.m_ID;
        m_CruiseStopSound.m_ID = src->m_CruiseStopSound.m_ID;
        m_CruiseDisruptSound.m_ID = src->m_CruiseDisruptSound.m_ID;
        m_CruiseBackfireSound.m_ID = src->m_CruiseBackfireSound.m_ID;
        m_FlameEffect.m_ID = src->m_FlameEffect.m_ID;
        m_TrailEffect.m_ID = src->m_TrailEffect.m_ID;
        m_TrailEffectPlayer.m_ID = src->m_TrailEffectPlayer.m_ID;
        m_CruiseDisruptEffect.m_ID = src->m_CruiseDisruptEffect.m_ID;
        m_RefCount = savedRef;
    }

    // FUN_0040bd90, stores in retail order. Retail leaves the five effect pointers at +0xb4 as allocated; FUN_0040c690 writes them
    // before anything reads them, so the port starts them null.
    CCliTradeLaneArchetype::CCliTradeLaneArchetype()
    {
        m_PlayerEnter.Clear();
        m_PlayerTravel.Clear();
        m_PlayerSplash.Clear();
        m_PlayerExit.Clear();
        m_PlayerDisrupt.Clear();
        m_ShipEnter.Clear();
        m_ShipTravel.Clear();
        m_ShipSplash.Clear();
        m_ShipExit.Clear();
        m_ShipDisrupt.Clear();
        m_RingActive.Clear();
        m_RingShield.Clear();
        m_RingTube.Clear();
        m_RingActiveStart.Clear();
        m_RingActiveLoop.Clear();
        m_RingActiveEnd.Clear();
        m_SecsBeforeEnter = 1.0f;
        m_SecsBeforeSplash = 1.0f;
        m_SecsBeforeExit = 1.0f;
        m_ActivationEnd = 300.0f;
        m_ActivationStart = 600.0f;
        m_SpinAccel = 25.0f;
        m_SpinMax = 50.0f;
        m_EffectRefCount = 0;
        unsigned index = 0;
        while (index < 5)
        {
            m_Effects[index] = nullptr;
            index += 1;
        }
    }

    // LAB_0040be90.
    bool CCliTradeLaneArchetype::ReadUnknown(INIReader* reader)
    {
        if (CCliObjArchetype::ReadUnknown(reader))
            return true;

        struct IDKey
        {
            char const* key;
            IDString CCliTradeLaneArchetype::* field;
        };
        static IDKey const idKeys[16] = {
            { "tl_player_enter", &CCliTradeLaneArchetype::m_PlayerEnter },
            { "tl_player_travel", &CCliTradeLaneArchetype::m_PlayerTravel },
            { "tl_player_splash", &CCliTradeLaneArchetype::m_PlayerSplash },
            { "tl_player_exit", &CCliTradeLaneArchetype::m_PlayerExit },
            { "tl_player_disrupt", &CCliTradeLaneArchetype::m_PlayerDisrupt },
            { "tl_ship_enter", &CCliTradeLaneArchetype::m_ShipEnter },
            { "tl_ship_travel", &CCliTradeLaneArchetype::m_ShipTravel },
            { "tl_ship_splash", &CCliTradeLaneArchetype::m_ShipSplash },
            { "tl_ship_exit", &CCliTradeLaneArchetype::m_ShipExit },
            { "tl_ship_disrupt", &CCliTradeLaneArchetype::m_ShipDisrupt },
            { "tl_ring_active", &CCliTradeLaneArchetype::m_RingActive },
            { "tl_ring_shield", &CCliTradeLaneArchetype::m_RingShield },
            { "tl_ring_tube", &CCliTradeLaneArchetype::m_RingTube },
            { "tl_ring_active_start", &CCliTradeLaneArchetype::m_RingActiveStart },
            { "tl_ring_active_loop", &CCliTradeLaneArchetype::m_RingActiveLoop },
            { "tl_ring_active_end", &CCliTradeLaneArchetype::m_RingActiveEnd },
        };
        unsigned index = 0;
        while (index < 16)
        {
            if (reader->IsValue(idKeys[index].key))
            {
                (this->*(idKeys[index].field)).m_ID = CreateID(reader->GetValueString());
                return true;
            }
            index += 1;
        }

        struct FloatKey
        {
            char const* key;
            float CCliTradeLaneArchetype::* field;
        };
        static FloatKey const floatKeys[7] = {
            { "secs_before_enter", &CCliTradeLaneArchetype::m_SecsBeforeEnter },
            { "secs_before_exit", &CCliTradeLaneArchetype::m_SecsBeforeExit },
            { "secs_before_splash", &CCliTradeLaneArchetype::m_SecsBeforeSplash },
            { "activation_start", &CCliTradeLaneArchetype::m_ActivationStart },
            { "activation_end", &CCliTradeLaneArchetype::m_ActivationEnd },
            { "spin_max", &CCliTradeLaneArchetype::m_SpinMax },
            { "spin_accel", &CCliTradeLaneArchetype::m_SpinAccel },
        };
        index = 0;
        while (index < 7)
        {
            if (reader->IsValue(floatKeys[index].key))
            {
                this->*(floatKeys[index].field) = reader->GetValueFloat(0);
                return true;
            }
            index += 1;
        }

        return false;
    }

    // FUN_0040c290. Unlike every other Redefine it tests the donor for null. Then
    // FUN_00407050's body (m_LODPick through FUN_00406cd0), then five floats, each -- when it
    // differs (NaN differs) -- warned about with (this value, donor value) and then copied.
    void CCliTradeLaneArchetype::Redefine(ICliObj* donor)
    {
        if (donor == nullptr)
            return;

        CCliObjArchetype::Redefine(donor);

        CCliTradeLaneArchetype* src = static_cast<CCliTradeLaneArchetype*>(donor);
        char const* const file = "E:\\FL\\Scratch\\Source\\Client\\cmn\\CliArch.cpp";
        if (!(src->m_SpinMax == m_SpinMax))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'spin_max' changed to %f.", file,
                  0x747, (double)m_SpinMax, (double)src->m_SpinMax);
            m_SpinMax = src->m_SpinMax;
        }
        if (!(src->m_SpinAccel == m_SpinAccel))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'spin_accel' changed to %f.", file,
                  0x748, (double)m_SpinAccel, (double)src->m_SpinAccel);
            m_SpinAccel = src->m_SpinAccel;
        }
        if (!(src->m_SecsBeforeEnter == m_SecsBeforeEnter))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_enter' changed to %f.",
                  file, 0x74a, (double)m_SecsBeforeEnter,
                  (double)src->m_SecsBeforeEnter);
            m_SecsBeforeEnter = src->m_SecsBeforeEnter;
        }
        if (!(src->m_SecsBeforeSplash == m_SecsBeforeSplash))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_splash' changed to %f.",
                  file, 0x74b, (double)m_SecsBeforeSplash,
                  (double)src->m_SecsBeforeSplash);
            m_SecsBeforeSplash = src->m_SecsBeforeSplash;
        }
        if (src->m_SecsBeforeExit == m_SecsBeforeExit)
            return;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_exit' changed to %f.",
              file, 0x74c, (double)m_SecsBeforeExit,
              (double)src->m_SecsBeforeExit);
        m_SecsBeforeExit = src->m_SecsBeforeExit;
    }

    // LAB_0040c4d0: __RTDynamicCast to CliEQTradeLane (no null test), RefCount saved,
    // CliRoot::operator= written out with its helpers called, then every dword +0x54..+0xb0
    // and the five effect pointers +0xb4..+0xc4 copied raw (no AddRef), RefCount restored.
    void CCliTradeLaneArchetype::Inherit(ICliObj* donor)
    {
        CCliTradeLaneArchetype* src = static_cast<CCliTradeLaneArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        memcpy(&m_PlayerEnter, &src->m_PlayerEnter, sizeof(CCliTradeLaneArchetype) - offsetof(CCliTradeLaneArchetype, m_PlayerEnter));
        m_RefCount = savedRef;
    }

    // FUN_0040c690: the first reference resolves the five effects -- the player variant
    // (+0x54..+0x64) through FUN_0040f080, else the ship variant (+0x68..+0x78) -- and
    // takes a FUN_0040e960(0) reference on each one found; every call bumps +0xb0.
    void CCliTradeLaneArchetype::AddEffectRef()
    {
        if (m_EffectRefCount == 0)
        {
            static IDString CCliTradeLaneArchetype::* const playerIDs[5] = {
                &CCliTradeLaneArchetype::m_PlayerEnter, &CCliTradeLaneArchetype::m_PlayerTravel,
                &CCliTradeLaneArchetype::m_PlayerSplash, &CCliTradeLaneArchetype::m_PlayerExit,
                &CCliTradeLaneArchetype::m_PlayerDisrupt,
            };
            static IDString CCliTradeLaneArchetype::* const shipIDs[5] = {
                &CCliTradeLaneArchetype::m_ShipEnter, &CCliTradeLaneArchetype::m_ShipTravel,
                &CCliTradeLaneArchetype::m_ShipSplash, &CCliTradeLaneArchetype::m_ShipExit,
                &CCliTradeLaneArchetype::m_ShipDisrupt,
            };
            unsigned slot = 0;
            while (slot < 5)
            {
                EffectArch* fx = FindEffectArch(&(this->*(playerIDs[slot])).m_ID);
                m_Effects[slot] = fx;
                if (fx == nullptr)
                {
                    fx = FindEffectArch(&(this->*(shipIDs[slot])).m_ID);
                    m_Effects[slot] = fx;
                }
                if (m_Effects[slot] != nullptr)
                    m_Effects[slot]->AddRef(0);
                slot += 1;
            }
        }
        m_EffectRefCount += 1;
    }

    // FUN_0040c7d0: --(+0xb0); at zero each non-null effect is released (FUN_0040e990) and
    // its slot cleared. Returns the remaining count.
    int CCliTradeLaneArchetype::ReleaseEffectRef()
    {
        m_EffectRefCount -= 1;
        if (m_EffectRefCount != 0)
            return m_EffectRefCount;

        unsigned slot = 0;
        while (slot < 5)
        {
            if (m_Effects[slot] != nullptr)
            {
                m_Effects[slot]->Release();
                m_Effects[slot] = nullptr;
            }
            slot += 1;
        }
        return m_EffectRefCount;
    }

    // FUN_0040ca50 (DAT_006164a0 vtable slot 0). Index = TypeId - 2 into the byte table
    // 0040d1a0 (types 0/1 and >= 0x22 go to caseD_7). Every case stores the new object through
    // Out with no null test and AddRefs it. Retail returns 0; the port's Create is void and no
    // caller reads it.
    void CCliObjFactoryArchetype::Create(int typeID, ICliObj** out)
    {
        switch (typeID)
        {
        case CLI_OBJ_TYPE_SOLAR:
        {
            CCliSolarArchetype* solar = new CCliSolarArchetype();
            AdoptCompanion(out, solar);
            return;
        }

        case CLI_OBJ_TYPE_SHIP:
        {
            CCliShipArchetype* ship = new CCliShipArchetype();
            AdoptCompanion(out, ship);
            return;
        }

        case CLI_OBJ_TYPE_ASTEROID:
        {
            // caseD_4 (CliAsteroid).
            NewCompanion<CCliAsteroidArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_DYN_ASTEROID:
        {
            // caseD_5 (CliDynamicAsteroid).
            NewCompanion<CCliDynamicAsteroidArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_ENGINE:
        {
            // caseD_c (CliEQEngine).
            NewCompanion<CCliEngineArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_SHIELD:
        {
            // caseD_d (CliEQShield).
            NewCompanion<CCliEQShieldArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_SHIELD_GENERATOR:
        {
            // caseD_e (CliEQShieldGenerator).
            NewCompanion<CCliShieldGeneratorArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_THRUSTER:
        {
            // caseD_f (CliEQThruster).
            NewCompanion<CCliEQThrusterArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_GUN:
        {
            // caseD_11 (CliEQGun : CliEQLauncher).
            NewCompanion<CCliGunArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_MINE_DROPPER:
        case CLI_OBJ_TYPE_CM_DROPPER:
        {
            // caseD_12, shared by types 0x12 and 0x13 (CliEQLauncher).
            NewCompanion<CCliLauncherArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_LIGHT:
        {
            // caseD_15 (CliEQLight).
            NewCompanion<CCliEQLightArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_TRACTOR:
        {
            // caseD_16 (CliEQTractor).
            NewCompanion<CCliTractorArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_ATTACHED_FX:
        {
            // caseD_17 (CliEQAttachedFX).
            NewCompanion<CCliEQAttachedFXArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_INTERNAL_FX:
        {
            // caseD_18 (CliEQInternalFX).
            NewCompanion<CCliInternalFXArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_REPAIR_DROID:
        {
            // caseD_19 (CliEQRepairDroid).
            NewCompanion<CCliRepairDroidArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_TRADE_LANE:
        {
            // caseD_1d (CliEQTradeLane).
            NewCompanion<CCliTradeLaneArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_MUNITION:
        {
            // caseD_1f (CliMunition).
            NewCompanion<CCliMunitionArchetype>(out);
            return;
        }

        case CLI_OBJ_TYPE_MINE:
        case CLI_OBJ_TYPE_COUNTER_MEASURE:
        {
            // caseD_20 / caseD_21 (CliProj).
            NewCompanion<CCliProjArchetype>(out);
            return;
        }

        default:
        {
            // caseD_7: a bare CliRoot (FUN_004068d0). Types 6, 7, LootCrate 8, CargoPod 9, Commodity 0xA,
            // Power 0xB, 0x10, Scanner 0x14, RepairKit 0x1A, ShieldBattery 0x1B,
            // CloakingDevice 0x1C, 0x1E; plus the out-of-range Simple 0, 1 and Armor 0x22+.
            CCliObjArchetype* simple = new CCliObjArchetype();
            AdoptCompanion(out, simple);
            return;
        }
        }
    }

    CCliObjFactoryArchetype g_CliObjFactory;

    bool CliObjPreloadMaterials(ICliObj* companion, bool deferApply)
    {
        // FUN_00407310. Retail calls it directly (not through the vtable) on Root+0x04, which
        // CCliObjFactoryArchetype::Create always fills with an CCliObjArchetype or a subclass of it. Retail's zero
        // means apply now and latch CLI_OBJ_FLAG_MATERIALS_REALIZED, so slot 10 (RealizeMaterials)
        // then skips its walk.
        return static_cast<CCliObjArchetype*>(companion)->PreloadMaterials(!deferApply);
    }

    void CliTradeLaneAddEffectRef(ICliObj* companion)
    {
        // FUN_0040c690, called on the equipment archetype's companion with no null test; the
        // equipment is a TradeLane, whose companion the factory built as CliEQTradeLane.
        static_cast<CCliTradeLaneArchetype*>(static_cast<CCliObjArchetype*>(companion))->AddEffectRef();
    }

    int CliTradeLaneReleaseEffectRef(ICliObj* companion)
    {
        // FUN_0040c7d0, called the same way.
        return static_cast<CCliTradeLaneArchetype*>(static_cast<CCliObjArchetype*>(companion))->ReleaseEffectRef();
    }

    EffectArch* CliObjPickDistanceRecord(ICliObj* companion, float distance)
    {
        // FUN_00407450, thiscall on the archetype's companion; GameObject slot 104 passes the
        // companion or null with no test, so a null companion reaches the callee as in retail.
        return static_cast<CCliObjArchetype*>(companion)->PickDistanceRecord(distance);
    }

    EffectArch* CliShieldGeneratorPickHitEffect(ICliObj* companion, float distance)
    {
        // FUN_00409f10 on a shield generator's companion (the factory builds CliEQShieldGenerator
        // for that equipment type).
        return static_cast<CCliShieldGeneratorArchetype*>(static_cast<CCliObjArchetype*>(companion))
            ->PickShieldHitEffect(distance);
    }

    EffectArch* CliMunitionPickLiveEffect(ICliObj* companion)
    {
        // FUN_00408a70 on a munition archetype's companion (CliMunition by the factory table).
        return static_cast<CCliMunitionArchetype*>(static_cast<CCliObjArchetype*>(companion))->PickLiveEffect();
    }

    IDString const* CliShipBayDoorSound(ICliObj* companion, bool open)
    {
        // The raw reads FUN_00545670 case 2 makes on a ship archetype's companion (a CliShip by
        // the factory table): +0x58 bay_doors_open_snd, +0x5c bay_doors_close_snd.
        CCliShipArchetype* const ship = static_cast<CCliShipArchetype*>(static_cast<CCliObjArchetype*>(companion));
        return open ? &ship->m_BayDoorsOpenSnd : &ship->m_BayDoorsCloseSnd;
    }

    IDString const* CliSolarDoorSound(ICliObj* companion, bool open)
    {
        // FUN_005478f0 on a solar archetype's companion (a CliSolar by the factory table): +0x54
        // open_sound, +0x58 close_sound.
        return static_cast<CCliSolarArchetype*>(static_cast<CCliObjArchetype*>(companion))->DoorSound(open);
    }

    IDString const* CliEngineFlameEffect(ICliObj* companion)
    {
        // Gf ObjectShip FUN_00446ca0 reads +0x9c on the companion of an archetype whose class is
        // Engine (0xc).
        return &static_cast<CCliEngineArchetype*>(static_cast<CCliObjArchetype*>(companion))->m_FlameEffect;
    }

    IDString const* CliEngineRumbleSound(ICliObj* companion)
    {
        // FUN_00447f90 reads +0x60.
        return &static_cast<CCliEngineArchetype*>(static_cast<CCliObjArchetype*>(companion))->m_RumbleSound;
    }

    IDString const* CliEngineCharacterLoopSound(ICliObj* companion)
    {
        // FUN_00447f90 reads +0x78.
        return &static_cast<CCliEngineArchetype*>(static_cast<CCliObjArchetype*>(companion))->m_CharacterLoopSound;
    }

    // The raw-offset reads Gf::ObjectProp (FUN_004464f0) makes on Root+0x04: +0x10 and +0x20. The same CCliObjArchetype-or-subclass guarantee as above holds.
    char const* CliObjEnvmapMaterial(ICliObj* companion)
    {
        return static_cast<CCliObjArchetype*>(companion)->m_EnvmapMaterial.m_Value;
    }

    CliVc6Vector<CliMaterialPathPair> const* CliObjMaterialPaths(ICliObj* companion)
    {
        return &static_cast<CCliObjArchetype*>(companion)->m_MaterialPaths;
    }

    char const* CliSolarShapeName(ICliObj* companion)
    {
        // Companion +0x60 (e.g. the nav map's FUN_004917c0).
        return static_cast<CCliSolarArchetype*>(companion)->ShapeName();
    }

    void CliObjRecomputeLODPickExplicit(ICliObj* companion, long engineIndex,
                                        float const* blendSource, bool solarOrShip)
    {
        // FUN_00406cd0, called directly (thiscall on the companion) by FUN_005595a0 and
        // FUN_004468f0.
        static_cast<CCliObjArchetype*>(companion)->RecomputeLODPickExplicit(engineIndex, blendSource,
                                                                   solarOrShip);
    }

    void CliObjRecomputeLODPick(ICliObj* companion, float const* blendSource)
    {
        // FUN_00406c50, called directly (thiscall on the companion, RET 4) by the
        // level_of_detail enumerator LAB_005b4540 and by FUN_004084b0.
        static_cast<CCliObjArchetype*>(companion)->RecomputeLODPick(blendSource);
    }

    void CliObjSetArchLODGlobals(unsigned char mute, float scale)
    {
        SetArchLODGlobals(mute, scale); // FUN_004022b0
    }

    unsigned char CliObjGetArchLODGlobals(float* outScale)
    {
        return GetArchLODGlobals(outScale); // FUN_004022d0
    }

    IDString const* CliProjConstEffect(ICliObj* companion)
    {
        return &static_cast<CCliProjArchetype*>(static_cast<CCliObjArchetype*>(companion))->m_ConstEffect;
    }

    float CliProjConstEffectDelay(ICliObj* companion)
    {
        return static_cast<CCliProjArchetype*>(static_cast<CCliObjArchetype*>(companion))->m_ConstEffectDelay;
    }

    char const* CliMunitionHPTrailParent(ICliObj* companion)
    {
        // The raw +0x60 read Guided slot 112 LAB_0053f030 makes: the CacheString's text
        // pointer, tested by its first byte.
        return static_cast<CCliMunitionArchetype*>(static_cast<CCliObjArchetype*>(companion))->m_HPTrailParent.m_Value;
    }

    bool CliDynamicAsteroidHasParticleEffect(ICliObj* companion)
    {
        return static_cast<CCliDynamicAsteroidArchetype*>(static_cast<CCliObjArchetype*>(companion))
            ->m_HasParticleEffect;
    }

    IDString const* CliDynamicAsteroidParticleEffect(ICliObj* companion)
    {
        return &static_cast<CCliDynamicAsteroidArchetype*>(static_cast<CCliObjArchetype*>(companion))
                    ->m_ParticleEffect;
    }

    void LoadMountedEquipmentCompanions(EquipDescVector const* items, int loadMode)
    {
        // FUN_004252d0 (cdecl).
        for (EquipDesc const* desc = items->m_Begin; desc != items->m_End; ++desc)
        {
            CEquipmentArchetype* const arch = GetEquipment(desc->m_ArchID);
            if (arch == nullptr)
                continue;
            if (desc->IsInternal())
                continue;
            if (!desc->m_Equipped)
                continue;
            arch->m_Companion->Load(loadMode);
        }
    }

    namespace
    {
        // The per-instance body FUN_00425480 inlines twice (the instance, then each related
        // instance): for every LOD index from the last down, select it and hook up the
        // instance's materials through IMatHookUp.
        void HookUpInstanceMaterials(InstanceIndex instance)
        {
            int count = 0;
            DALib::g_Renderer->GetInstanceLODCount(instance, &count);
            for (int index = 0; index < count; ++index)
            {
                DALib::g_Renderer->SetInstanceLOD(instance, count - index - 1);
                void* hook = nullptr;
                if (DALib::g_Engine->QueryInstance(instance, Iids::g_MatHookUp, &hook) >= 0)
                {
                    IMatHookUp* const matHook = static_cast<IMatHookUp*>(hook);
                    matHook->HookUpMaterials();
                    matHook->Release();
                }
            }
        }
    }

    void HookUpInstanceTreeMaterials(long engineIndex)
    {
        // FUN_00425480 (cdecl).
        const InstanceIndex instance = engineIndex;
        HookUpInstanceMaterials(instance);
        // The related-instance cursor starts from -1 and ends at -1.
        const InstanceIndex NO_INSTANCE = -1;
        InstanceIndex related = DALib::g_Engine->GetRelatedInstance(instance, 1, NO_INSTANCE);
        while (related != NO_INSTANCE)
        {
            HookUpInstanceMaterials(related);
            related = DALib::g_Engine->GetRelatedInstance(instance, 1, related);
        }
    }
}
