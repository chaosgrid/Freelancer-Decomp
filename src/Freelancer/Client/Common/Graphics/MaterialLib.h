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
    // A cache entry; defined in MaterialLib.cpp.
    struct CliMaterialEntry;

    // A material file path (a path, not a CreateID hash) and the texture-group argument
    // ResolveMaterialEntry takes with it (-1 from the archetype loader).
    struct CliMaterialPathPair
    {
        char const* Path;
        unsigned LibraryID;
    };

    // Find-or-load the cache entry for path, ++RefCount. arg is the texture-group override
    // (-1 from the mesh holder loads).
    CliMaterialEntry* ResolveMaterialEntry(char const* path, bool forceApply, unsigned arg);

    // The same cache lookup for a file system the caller already opened (the compound mesh
    // loader passes the .cmp's own): find-or-insert path, and for a new entry load its
    // textures, materials, material animations and meshes from filesys.
    CliMaterialEntry* ResolveMaterialEntryFromFs(IFileSystem* filesys, char const* path,
                                                  bool forceApply, unsigned arg);

    // Resolve at most maximum entries of paths through ResolveMaterialEntry (with forceApply)
    // into out, FDUMP an error first when paths holds more than maximum. Returns the number
    // written; 0 for a null paths.
    int ResolveMaterialEntryList(CliVc6Vector<CliMaterialPathPair> const* paths,
                                 CliMaterialEntry** out, int maximum);

    // Apply and resolve the textures of the entry's material group again, under
    // the cache lock (a CCliObjArchetype walk). Not a release. -1 for a null entry, else 0.
    int ForceRealizeMaterialEntry(CliMaterialEntry* entry);

    // DecRef a cache entry through its slot; frees libs + erases at 0.
    int ReleaseMaterialEntrySlot(CliMaterialEntry** slot);

    // WinMain teardown: give every cached entry's texture,
    // material, material-animation and mesh handles back to their libraries regardless of the
    // reference counts, empty the cache, return how many entries there were.
    int FlushMaterialCache();
}

// The sink becomes the batcher's observer (bin order 1, 1) for a room's opaque pass.
void RoomBatcherBegin();
// Every bin flushed (the sink relights each record's object), observer off.
void RoomBatcherEnd();
// The records queued from here on carry object and room.
void RoomBatcherTagObject(CRoomRuntime* room, CRoomObject* object);
// The record tags cleared.
void RoomBatcherUntagObject();
