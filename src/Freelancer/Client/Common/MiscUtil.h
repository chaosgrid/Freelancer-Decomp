// MiscUtil: the client-side FmtStr formatter ("FmtStr::sprintf()" in its own FDUMP text) and
// the helpers around it.
//
// It expands the mad-lib template named by FmtStr::m_MadLibID against the FmtStr's Val list,
// resolving each value through Universe / GoodList / Reputation into display text.
//
// Retail: freelancer.exe, Client\cmn\MiscUtil.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "CliArch.h"

#include <vector>

struct AnimScriptSet;

// The %R expansion: the reputation instance's display name, rebuilt from its
// second name FmtStr (and cached back through Reputation::Vibe::SetName) when it is empty.
// end is taken but never read, as in the original.
void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end);

// Append one ids string at *cursor, FDUMP on a miss, and re-terminate the last
// character when the copy lands exactly on end.
void MiscUtilAppendIDs(wchar_t** cursor, wchar_t* end, unsigned ids);

// A number with thousands separators ("1,234,567"), after an optional ids
// prefix: prefixIDs < 0 loads IDS_DOLLAR_SIGN, prefixIDs > 0 loads that ids, 0 starts empty.
// The prefix is loaded with a 0xff-character limit whatever out's real size is.
void FormatGroupedNumber(wchar_t* out, int value, int prefixIDs);

// Load ids into a 0x400-character buffer (FDUMP an error on a miss) and heap-copy it into
// *out with Common's MallocWstrcpy; returns what MallocWstrcpy returns.
wchar_t const* MiscUtilLoadIDsCopy(wchar_t** out, unsigned ids);

// Open file as a "UTF" file system, load every texture below its "Texture library" node
// (DALib::g_TextureLib->LoadTextureGroup) and return the texture group id. Used for
// fx\efx.txm.
int MiscUtilLoadTextureLibrary(char const* file);

// DALib::g_TextureLib->GarbageCollect on group: release a group
// MiscUtilLoadTextureLibrary loaded.
void MiscUtilReleaseTextureLibrary(int group);

// Open file as a file system (null implementation), load its material library into a new
// group (DALib::g_MaterialLib->LoadFromFileSystem), apply-verify it at 1.0 (ApplyVerifyGroup)
// and resolve its textures (ResolveTexturesGroup); returns the group id (-1 when the load wrote
// none). Released with DALib::g_MaterialLib->DeleteGroup. Used by the mission vendor.
int MiscUtilLoadMaterialLibrary(char const* file);

// Create an engine instance of the .cmp/.3db file.
// When the engine does not know the archetype yet: open the file's own file system (FDUMP a
// warning and return -1 when it does not exist), take its material library entry
// (ResolveMaterialEntryFromFs) and the at most 5 extra material files in materialPaths
// (ResolveMaterialEntryList), load the archetype (FDUMP and return -1 on failure), instance it,
// read the animation scripts into scripts, and hand the material entries to entries -- or
// release them when entries is null. When it does: instance it, and read scripts from a fresh
// file system. *outHandle receives the archetype handle when outHandle is not null. data is
// never read.
InstanceIndex MiscUtilLoadEngineInstance(char const* file, IFileSystem* data, AnimScriptSet* scripts,
                                 void* unused,
                                 Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const*
                                     materialPaths,
                                 std::vector<Archetype::CliMaterialEntry*>* entries,
                                 long* outHandle);

struct ICamera;

// The sphere (center, radius) through the camera's view transform (GetViewTransform) with
// 3DMathEngine TransformXform (acquired on first use), then ICamera::ClassifySphere; true when
// it answers SPHERE_STRADDLING or more (straddle or inside). Callers: the character object's
// opaque draw and the LightsCamera particle draw.
bool MiscUtilSphereInView(ICamera* camera, Vector const* center, float radius);
