// The client's material cache (one entry per material file, keyed by the CRC of its path) and
// the material-batcher sink of a room's opaque pass.
//
// Retail: freelancer.exe, Client\cmn\MaterialLib.cpp.

#pragma once

#include "Common/CliVc6Vector.h"

struct IFileSystem;
struct CRoomObject;
struct CRoomRuntime;

namespace Archetype
{
    // A cache entry; its layout is in MaterialLib.cpp.
    struct CliMaterialEntry;

    // MaterialLib path pair (stride 8). First dword is char* path into FUN_0041aa50 /
    // MaterialLib::Load — not a CreateID hash. Arg is FUN_0041aa50's third
    // argument (-1 from FUN_00446160).
    struct CliMaterialPathPair
    {
        char const* path;
        unsigned arg;
    };

    static_assert(sizeof(CliMaterialPathPair) == 8, "material path pair stride 8");

    // FUN_0041aa50 (cdecl) — find-or-load the MaterialLib cache entry for Path, ++RefCount.
    // bForceApply = retail arg 2, Arg = retail arg 3 (-1 from FUN_00420dd0 / FUN_00420f30).
    CliMaterialEntry* ResolveMaterialEntry(char const* path, bool forceApply, unsigned arg);

    // FUN_0041ade0 (cdecl) — the same cache lookup for a file system the caller already
    // opened (FUN_0041c540 passes the .cmp's own): find-or-insert Path, and for a new entry
    // load its textures, materials, material animations and meshes from Filesys.
    CliMaterialEntry* ResolveMaterialEntryFromFs(IFileSystem* filesys, char const* path,
                                                  bool forceApply, unsigned arg);

    // FUN_0041af40 (cdecl) — resolve at most Max entries of Paths through FUN_0041aa50 (with
    // bForceApply) into Out, FDUMP an error first when Paths holds more than Max. Returns the
    // number written; 0 for a null Paths.
    int ResolveMaterialEntryList(CliVc6Vector<CliMaterialPathPair> const* paths,
                                 CliMaterialEntry** out, int maximum);

    // FUN_0041afd0 -- apply and resolve the textures of the entry's material group again, under
    // the cache lock (CCliObjArchetype's slot-10 walk). Not a release. -1 for a null entry, else 0.
    int ForceRealizeMaterialEntry(CliMaterialEntry* entry);

    // FUN_0041b030 — DecRef a cache entry through its slot; frees libs + erases at 0.
    int ReleaseMaterialEntrySlot(CliMaterialEntry** slot);

    // FUN_0041b150 (cdecl) — WinMain teardown: give every cached entry's texture,
    // material, material-animation and mesh handles back to their libraries regardless of the
    // reference counts, empty the cache, return how many entries there were.
    int FlushMaterialCache();
}

// FUN_0041a670 -- the sink becomes the batcher's observer (bin order 1, 1) for a room's opaque pass.
void RoomBatcherBegin();
// FUN_0041a6b0 -- every bin flushed (the sink relights each record's object), observer off.
void RoomBatcherEnd();
// FUN_0041a6f0 -- the records queued from here on carry object and room.
void RoomBatcherTagObject(CRoomRuntime* room, CRoomObject* object);
// FUN_0041a720 -- the record tags cleared.
void RoomBatcherUntagObject();
