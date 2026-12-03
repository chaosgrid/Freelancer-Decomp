// The miscellaneous exports of Common.dll: global utilities and the command-line option table.
// File I/O, the Heap, DamageList / DamageEntry and the sphere and frustum culling helpers
// (Geometry::Sphere and Frustum, public because Server.dll builds them on its stack) have their
// own headers, included from here.
//
// The catch-all for the exports not covered by the other headers of the module.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "DACOM/DACOM.h"

// Common.dll MISC batch: global utilities, File I/O, DamageList/Entry, culling helpers
// Wave 5 catch-all for remaining exports not covered by other batches

#include <cstddef>
#include <cstdio>
#include <list>
#include "INIReader.h"  // Vector, StringAlloc declaration
#include "FLIDMaker.h"   // ID_String (the four sound/fuse id globals below)
#include "Csys.h" // Transform (Geometry::Frustum below)

// Forward declarations
struct IFileSystem;
struct FmtStr;
// Parts of a split header, included in place.
#include "Common/Geometry.h"
namespace Universe { struct IZone; }
struct CObject;

// ============================================================================
// CRT-heap string helpers (malloc_strcpy family; StringAlloc lives in StringCache.h)
// ============================================================================

// Retail exports only ??4option_spec@@QAEAAU0@ABU0@@Z (ord 882, .text:06280ee0, the
// two-dword copy ICF-shared with ActionDB/CollisionGroupDesc/... operator=).
struct COMMON_API OptionSpec  // retail: option_spec
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    OptionSpec& operator=(OptionSpec const&) = default;

    char const* name;     // +0x00
    unsigned long value;  // +0x04
};

// retail: select_option_from_string
COMMON_API unsigned long __cdecl SelectOptionFromString(char* string, OptionSpec const* const options, int count, char const* defaultName);

// ?malloc_strcpy@@YAPBDPAPADPBD@Z  RVA 0xd4400
COMMON_API char const* __cdecl MallocStrcpy(char** dest, char const* src);  // retail: malloc_strcpy

// ?malloc_strfree@@YAXPAPAD@Z  RVA 0xd4430
COMMON_API void __cdecl MallocStrfree(char** str);  // retail: malloc_strfree

// Retail ?malloc_wstrcpy@@YAPBGPAPAGPBG@Z  RVA 0xd4450 (VC6 spells wchar_t `unsigned short`, G;
// ours is the same function over wchar_t, _W).
// retail: malloc_wstrcpy
COMMON_API wchar_t const* __cdecl MallocWstrcpy(wchar_t** dest, wchar_t const* src);

// Retail ?malloc_wstrfree@@YAXPAPAG@Z  RVA 0xd4430 (ICF-folded)
COMMON_API void __cdecl MallocWstrfree(wchar_t** str);  // retail: malloc_wstrfree

// ============================================================================
// Client/server run-permission handshake (0x0631d970 .. 0x0631da4c)
// Two named manual-reset events, both created already signalled. Only the client waits with
// a 5 s budget; the server side gets 500 ms. A wait that times out signals its own event
// again, so a dead peer degrades to "everyone runs" instead of deadlocking.
// ============================================================================

// ?WaitForClientRunPermission@@YAXXZ  RVA 0xbd9b0
COMMON_API void __cdecl WaitForClientRunPermission();

// ?WaitForServerRunPermission@@YAXXZ  RVA 0xbd9f0
COMMON_API void __cdecl WaitForServerRunPermission();

// ?GiveClientRunPermission@@YAXXZ  RVA 0xbda30
COMMON_API void __cdecl GiveClientRunPermission();

// ?GiveServerRunPermission@@YAXXZ  RVA 0xbda40
COMMON_API void __cdecl GiveServerRunPermission();

// ?SafeWaitForSingleObject@@YAKPAXK@Z  RVA 0x9d4c0. WaitForSingleObject that keeps pumping the
// message queue. Returns WAIT_TIMEOUT (0x102) when WM_QUIT shows up.
COMMON_API unsigned long __cdecl SafeWaitForSingleObject(HANDLE handle, unsigned long timeout);

// ============================================================================
// Hex <-> wide-string and GUID text parsing (0x063032b0 / 0x06303260 / 0x0631b980)
// ============================================================================

// Retail ?HexToWide@@YAXPBDPAG@Z  RVA 0xa32b0 (G = VC6 wchar_t). If every character of Src is a hex digit the string is
// read back four characters at a time as UTF-16 code units; otherwise it is converted with
// mbstowcs. Dst is NUL-terminated in the hex path only.
COMMON_API void __cdecl HexToWide(char const* src, wchar_t* dst);

// Retail ?WideToHex@@YAXPBGPAD@Z  RVA 0xa3260. The inverse of the hex path: "%04x" per code unit.
COMMON_API void __cdecl WideToHex(wchar_t const* src, char* dst);

// Retail ?filetime_to_wstring@@YAPBGABU_FILETIME@@@Z  RVA 0xa3360. Short date, a space, the
// 24-hour time, in one shared static buffer (DAT_063fcc78) that every call overwrites.
struct _FILETIME;
// retail: filetime_to_wstring
COMMON_API wchar_t const* __cdecl FiletimeToWstring(_FILETIME const& time);

// ?ParseGUID@@YAPAU_GUID@@PBDPAU1@@Z  RVA 0xbb980. Parses "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}"
// into Out. Returns Out, or NULL when the text is the null GUID (Out is still filled with zeros).
struct _GUID;
COMMON_API _GUID* __cdecl ParseGUID(char const* text, _GUID* out);

// ============================================================================
// Math utilities
// ============================================================================

// FUN_062df7f0 (the unexported fast inverse square root) is ported next to its only two
// callers as FastInvSqrtX87 in AIRaycast.cpp.

// Parts of a split header, included in place.
#include "Common/File.h"

#include "Common/Heap.h"

#include "Common/DamageList.h"

// ============================================================================
// Math/utility globals
// ============================================================================

#ifdef COMMON_EXPORTS
// DAT_063ed17c (.data byte, init 01h). Retail does not export it: other modules go through
// SinglePlayer()/SetMultiPlayer(). Visible only inside Common.dll (MPCritSec::lock/unlock and
// the SinglePlayer family read it directly, as retail does).
extern bool g_SinglePlayer;
#endif
COMMON_API extern bool g_PlayerTrailAvailable; // DAT_063ece0d; retail: PlayerTrailAvailable

// ID_String constants. The real definition, not a local forward declaration: these four are
// ?<name>@@3UID_String@@A in retail, and a bare "struct ID_String;" here would disagree with
// FLIDMaker.h's dllimport-decorated one (C2371).
COMMON_API extern IDString g_DeathCommFuse;  // retail: DEATH_COMM_FUSE
COMMON_API extern IDString g_FireFailedSound;  // retail: FIRE_FAILED_SOUND
COMMON_API extern IDString g_SndCargoJettisoned;  // retail: SND_CARGO_JETTISONED
COMMON_API extern IDString g_SpaceflightLocationID;  // retail: SpaceflightLocationID

// Constants
// Values: NONE=0, ROOT=1, POWER=2 -- see CmnMisc.cpp for the retail-address verification note.
COMMON_API extern unsigned short const SUBOBJ_ID_NONE;   // .rdata:063a4aa4
COMMON_API extern unsigned short const SUBOBJ_ID_ROOT;   // .rdata:063a4aa6
COMMON_API extern unsigned short const SUBOBJ_ID_POWER;  // .rdata:063a4aa8

// State-machine message-type ids, NOT tuning values. Retail declares both as
// `unsigned int const` (?SMM_TIMEOUT@@3IB ord 1949, ?SMM_CHANGE_STATE@@3IB ord 1948) but leaves
// the .data slots uninitialised in the image and fills them from a CRT static initialiser that
// inlines StateMachineMessage::GenerateUniqueMessageType() (.text:06332f70). Values are pinned
// to 1 and 2 by CRT-table slot order -- see the derivation note in CmnMisc.cpp, where the
// definition order is load-bearing.
COMMON_API extern unsigned const SMM_TIMEOUT;            // .data:0640a764 (assigned 2)
COMMON_API extern unsigned const SMM_CHANGE_STATE;       // .data:0640a768 (assigned 1)

// ============================================================================
// Utility functions
// ============================================================================

// Random generation
COMMON_API Vector __cdecl RandomVector(float radius);
COMMON_API Vector __cdecl RandomOnUnitSphere();  // retail: random_on_unit_sphere
COMMON_API Vector __cdecl RandomInsideSphere(float radius);  // retail: random_inside_sphere
COMMON_API Vector __cdecl RandomInsideBox(float x, float y, float z);  // retail: random_inside_box
// retail: random_inside_cylinder
COMMON_API Vector __cdecl RandomInsideCylinder(float radius, float halfHeight);   // axis y
// retail: random_inside_ellipsoid
COMMON_API Vector __cdecl RandomInsideEllipsoid(float a, float b, float c);
// retail: random_inside_ring
COMMON_API Vector __cdecl RandomInsideRing(float outer, float inner, float halfHeight); // axis y
// retail: random_sphere_constrained
COMMON_API Vector __cdecl RandomSphereConstrained(Vector const& dir, float angle);
// retail: random_sphere_constrained_2
COMMON_API Vector __cdecl RandomSphereConstrained2(Vector const& dir, float minAngle, float maxAngle);

// Safe string ops. Size is sizeof(Dest) in BYTES for all three (safe_wcscpy divides by 2
// internally to get a wchar_t count, matching 0x06304840's `Size >> 1`).
COMMON_API char* __cdecl SafeStrcpy(char* dest, int size, char const* src);  // retail: safe_strcpy
COMMON_API char* __cdecl SafeStrcat(char* dest, int size, char const* src);  // retail: safe_strcat
// retail: safe_wcscpy
COMMON_API wchar_t* __cdecl SafeWcscpy(wchar_t* dest, int size, wchar_t const* src);

// String equality
COMMON_API bool __cdecl Strequal(char const* a, char const* b);  // retail: strequal

// Build directory helper
COMMON_API void __cdecl BuildDirectory(char const* path);

// Debug output
COMMON_API void __cdecl DebugPrint(char const* format, ...);

// CmnMisc.cpp file-system paths, single-player flag and CleanUpDatabases, defined in
// CmnMisc.cpp. (SetIsMPServer / IsMPServer are declared in Net.h.)
struct IFileSystem;

// Common.dll.c @ 0xa3220 / 0xa3210 — not Timing. Default g_SinglePlayer = true (.data 01h).
COMMON_API bool __cdecl SinglePlayer();
COMMON_API void __cdecl SetMultiPlayer(bool multiPlayer);
// Common.dll.c @ 0xa4870 — JMP Reputation::Vibe::FreeDynamic (not CObjDB / not class lists).
// Connect calls this *before* spawn — must not run DataConfig::shutdown.
COMMON_API void __cdecl CleanUpDatabases();

// Common.dll.c GetFileSysPath @ 0xa2df0
// ?GetFileSysPath@@YAXPADPBDPAUIFileSystem@@@Z
COMMON_API void __cdecl GetFileSysPath(char* dest, char const* relOrAbs, IFileSystem* filesys);

// Common.dll.c GetFullFilename @ 0xa2ea0
// ?GetFullFilename@@YAPBDPBD@Z — returns static 0x104 buffer (DAT_063fccf8).
COMMON_API char const* __cdecl GetFullFilename(char const* relOrAbs);

// SHGetFolderPath + _mkdir. Mangle QAD = char * const. No GetUserPath export.
// ?GetUserLocalDataPath@@YA_NQAD@Z  CSIDL_LOCAL_APPDATA|CREATE + "Freelancer"
// ?GetUserDataPath@@YA_NQAD@Z       CSIDL_PERSONAL|CREATE + "My Games" + "Freelancer"
// ?GetScreenShotPath@@YA_NQAD@Z     CSIDL_MYPICTURES|CREATE + "FreelancerShots"
COMMON_API bool __cdecl GetUserLocalDataPath(char* const dest);
COMMON_API bool __cdecl GetUserDataPath(char* const dest);
COMMON_API bool __cdecl GetScreenShotPath(char* const dest);

// Common.dll.c DAEngine_create_filesystem @ 0xa3140 / release @ 0x1ba10
// ?DAEngine_create_filesystem@@YAXPBDPAPAUIFileSystem@@0@Z
// ?DAEngine_release_filesystem@@YAXPAPAUIFileSystem@@@Z
// retail: DAEngine_create_filesystem
COMMON_API void __cdecl DAEngineCreateFilesystem(char const* path, IFileSystem** out,
                                        char const* implementation);
// retail: DAEngine_release_filesystem
COMMON_API void __cdecl DAEngineReleaseFilesystem(IFileSystem** filesys);

// Parts of a split header, included in place.
#include "Render/ICamera.h"

// Common.dll 06304320: the intersection volume of two spheres whose centres are Dist apart.
COMMON_API float __cdecl GetSphereIntersectVol(float dist, float radiusA, float radiusB);
// retail: get_projected_bounding_sphere
COMMON_API long __cdecl GetProjectedBoundingSphere(ICamera* camera, Vector const& center, float radius, float& out1, float& out2, float& out3, float& out4);
struct ViewRect;
// retail: get_projected_bounding_box
COMMON_API long __cdecl GetProjectedBoundingBox(ICamera* camera, Vector const& center, float radius, ViewRect* rect, float& outZ);
COMMON_API void __cdecl ComputeExplosiveImpulses(long engineHandle, Vector& outLinear, Vector& outAngular1, Vector& outAngular2);

