// MiscUtil: the client-side FmtStr formatter ("FmtStr::sprintf()" in its own FDUMP text) and
// the helpers around it.
//
// It expands the mad-lib template named by FmtStr::MadLibId against the FmtStr's Val list,
// resolving each value through Universe / GoodList / Reputation into display text.
//
// Retail: freelancer.exe, Client\cmn\MiscUtil.cpp.

#pragma once

#include "engine/engine_instance.h" // InstanceIndex / ArchetypeIndex
#include "common_text.h"
#include "Common/client_cliobj.h"

#include <vector>

struct AnimScriptSet;

// FUN_0041c940 -- __thiscall on the FmtStr: the first Val whose TypeTag equals Code and whose
// Flags (the per-kind running index) equals Index, or null.
FmtStr::Val const* FmtStrFindVal(FmtStr const* fmt, unsigned char index, unsigned short code);

// FUN_0041c970 -- __thiscall on the FmtStr, RET 8: writes at most DestChars wide characters
// (terminator included) into Dest and returns the number written, terminator excluded.
int FmtStrSprintf(FmtStr const* fmt, wchar_t* dest, int destChars);

// FUN_0041d440 -- the %R expansion: the reputation instance's display name, rebuilt from its
// second name FmtStr (and cached back through Reputation::Vibe::SetName) when it is empty.
// End is taken but never read, as in retail.
void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end);

// FUN_0041d5b0 -- append one ids string at *Cursor, FDUMP on a miss, and re-terminate the last
// character when the copy lands exactly on End.
void MiscUtilAppendIDs(wchar_t** cursor, wchar_t* end, unsigned ids);

// FUN_004779a0 -- a number with thousands separators ("1,234,567"), after an optional ids
// prefix: PrefixIds < 0 loads ids 0x2140, PrefixIds > 0 loads that ids, 0 starts empty.
// The prefix is loaded with a 0xff-character limit whatever Out's real size is.
void FormatGroupedNumber(wchar_t* out, int value, int prefixIDs);

// FUN_0041c770 -- load ids Ids into a 0x400-character buffer (FDUMP an error on a miss) and
// heap-copy it into *Out with Common's malloc_wstrcpy; returns what malloc_wstrcpy returns.
wchar_t const* MiscUtilLoadIDsCopy(wchar_t** out, unsigned ids);

// FUN_0041c7e0 (cdecl) -- open File as a "UTF" file system, load every texture below its
// "Texture library" node (DALib::g_TextureLib slot 5) and return the texture group id. Used by
// FUN_00557550 for fx\efx.txm.
int MiscUtilLoadTextureLibrary(char const* file);

// FUN_0041c830 (cdecl) -- DALib::g_TextureLib slot 7 on Group: release a group
// MiscUtilLoadTextureLibrary loaded.
void MiscUtilReleaseTextureLibrary(int group);

// FUN_0041c850 (cdecl) -- open File as a file system (implementation 0), load its material
// library into a new group (DALib::g_MaterialLib slot 8), apply-verify it at 1.0 (slot 11) and
// resolve its textures (slot 12); returns the group id (-1 when the load wrote none). Released
// with MaterialLib slot 10 (DeleteGroup). Used by NN_MissionVendor::Create.
int MiscUtilLoadMaterialLibrary(char const* file);

// FUN_0041c540 (cdecl, 7 arguments) -- create an engine instance of the .cmp/.3db File.
// When the engine does not know the archetype yet: open File's own file system (FDUMP a
// warning and return -1 when it does not exist), take its material library entry
// (FUN_0041ade0) and the at most 5 extra material files in MaterialPaths (FUN_0041af40), load
// the archetype (FDUMP and return -1 on failure), instance it, read the animation scripts
// into Scripts, and hand the material entries to Entries -- or release them when Entries is
// null. When it does: instance it, and read Scripts from a fresh file system. *OutHandle
// receives the archetype handle when OutHandle is not null. Data is never read.
InstanceIndex MiscUtilLoadEngineInstance(char const* file, IFileSystem* data, AnimScriptSet* scripts,
                                 void* unused,
                                 Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const*
                                     materialPaths,
                                 std::vector<Archetype::CliMaterialEntry*>* entries,
                                 long* outHandle);

struct ICamera;

// FUN_0041c8d0 (cdecl) -- the sphere (Center, Radius) through the camera's view transform
// (ICamera slot 16) with 3DMathEngine TransformXform (the file's DAT_00616720, acquired on
// first use), then ICamera slot 15 ClassifySphere; true when it answers 3 or more (straddle or
// inside). Callers: CharacterObject::DrawOpaque and the LightsCamera particle draw
// FUN_005574d0.
bool MiscUtilSphereInView(ICamera* camera, Vector const* center, float radius);
