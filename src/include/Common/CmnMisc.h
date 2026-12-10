// The miscellaneous exports of Common.dll: global utilities and the command-line option table.
// File I/O, the Heap, DamageList / DamageEntry and the sphere and frustum culling helpers
// (Geometry::Sphere and Frustum, public because Server.dll builds them on its stack) have their
// own headers.
//
// The catch-all for the exports not covered by the other headers of the module.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "DACOM/DACOM.h"

#include <cstddef>
#include <cstdio>
#include <list>
#include "INIReader.h"
#include "FLIDMaker.h"
#include "Csys.h"
#include "Render/ICamera.h"

// Forward declarations
struct IFileSystem;
struct FmtStr;
namespace Universe { struct IZone; }
struct CObject;

// ============================================================================
// CRT-heap string helpers (MallocStrcpy family; StringAlloc lives in StringCache.h)
// ============================================================================

// One entry of the option table SelectOptionFromString searches: a name and its value.
struct COMMON_API OptionSpec  // retail: option_spec
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    OptionSpec& operator=(OptionSpec const&) = default;

    char const* Name;
    unsigned long Value;
};

// retail: select_option_from_string
COMMON_API unsigned long __cdecl SelectOptionFromString(char* string, OptionSpec const* const options, int count, char const* defaultName);

COMMON_API char const* __cdecl MallocStrcpy(char** dest, char const* src);  // retail: malloc_strcpy

COMMON_API void __cdecl MallocStrfree(char** str);  // retail: malloc_strfree

// retail: malloc_wstrcpy
COMMON_API wchar_t const* __cdecl MallocWstrcpy(wchar_t** dest, wchar_t const* src);

COMMON_API void __cdecl MallocWstrfree(wchar_t** str);  // retail: malloc_wstrfree

// ============================================================================
// Client/server run-permission handshake
// Two named manual-reset events, both created already signalled. Only the client waits with
// a 5 s budget; the server side gets 500 ms. A wait that times out signals its own event
// again, so a dead peer degrades to "everyone runs" instead of deadlocking.
// ============================================================================

COMMON_API void __cdecl WaitForClientRunPermission();

COMMON_API void __cdecl WaitForServerRunPermission();

COMMON_API void __cdecl GiveClientRunPermission();

COMMON_API void __cdecl GiveServerRunPermission();

// WaitForSingleObject that keeps pumping the message queue. Returns WAIT_TIMEOUT (0x102) when
// WM_QUIT shows up.
COMMON_API unsigned long __cdecl SafeWaitForSingleObject(HANDLE handle, unsigned long timeout);

// ============================================================================
// Hex <-> wide-string and GUID text parsing
// ============================================================================

// If every character of src is a hex digit the string is read back four characters at a time as
// UTF-16 code units; otherwise it is converted with mbstowcs.
COMMON_API void __cdecl HexToWide(char const* src, wchar_t* dst);

// The inverse of the hex path: "%04x" per code unit.
COMMON_API void __cdecl WideToHex(wchar_t const* src, char* dst);

// Short date, a space, the 24-hour time, in one shared static buffer that every call
// overwrites.
struct _FILETIME;
// retail: filetime_to_wstring
COMMON_API wchar_t const* __cdecl FiletimeToWstring(_FILETIME const& time);

// Parses "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}" into out. Returns out, or NULL when the text
// is the null GUID (out is still filled with zeros).
struct _GUID;
COMMON_API _GUID* __cdecl ParseGUID(char const* text, _GUID* out);

// ============================================================================
// Math utilities
// ============================================================================

// The unexported fast inverse square root lives next to its only two callers as FastInvSqrtX87
// in AIRaycast.cpp.

// ============================================================================
// Math/utility globals
// ============================================================================

#ifdef COMMON_EXPORTS
// True in single player, which is the start value. Not exported: other modules go through
// SinglePlayer()/SetMultiPlayer(). Visible only inside Common.dll (MPCritSec::Lock/Unlock and
// the SinglePlayer family read it directly).
extern bool g_SinglePlayer;
#endif
COMMON_API extern bool g_PlayerTrailAvailable; // retail: PlayerTrailAvailable

// IDString constants. The real definition, not a local forward declaration: these four are
// IDString objects in the original too, and a bare "struct IDString;" here would disagree with
// FLIDMaker.h's dllimport-decorated one (C2371).
COMMON_API extern IDString g_DeathCommFuse;  // retail: DEATH_COMM_FUSE
COMMON_API extern IDString g_FireFailedSound;  // retail: FIRE_FAILED_SOUND
COMMON_API extern IDString g_SndCargoJettisoned;  // retail: SND_CARGO_JETTISONED
COMMON_API extern IDString g_SpaceflightLocationID;  // retail: SpaceflightLocationID

// Constants
// Values: SUBOBJ_ID_NONE = 0, SUBOBJ_ID_ROOT = 1, SUBOBJ_ID_POWER = 2.
COMMON_API extern unsigned short const SUBOBJ_ID_NONE;
COMMON_API extern unsigned short const SUBOBJ_ID_ROOT;
COMMON_API extern unsigned short const SUBOBJ_ID_POWER;

// State-machine message-type ids, not tuning values. Both are filled by static initialisers
// that call CStateMachineMessage::GenerateUniqueMessageType(); the initialisation order pins
// them to 1 and 2. See the note in CmnMisc.cpp, where the definition order is load-bearing.
COMMON_API extern unsigned const SMM_TIMEOUT;            // 2
COMMON_API extern unsigned const SMM_CHANGE_STATE;       // 1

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
COMMON_API Vector __cdecl RandomSphereConstrainedRange(Vector const& dir, float minAngle, float maxAngle);

// Safe string ops. size is sizeof(dest) in BYTES for all three (SafeWcscpy divides by 2
// internally to get a wchar_t count).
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

// CmnMisc.cpp file-system paths, single-player and server flags and CleanUpDatabases, defined
// in CmnMisc.cpp.
struct IFileSystem;

// Not part of Timing. g_SinglePlayer starts true.
COMMON_API bool __cdecl SinglePlayer();
COMMON_API void __cdecl SetMultiPlayer(bool multiPlayer);
COMMON_API bool __cdecl IsMPServer();
COMMON_API void __cdecl SetIsMPServer(bool isMPServer);
// Only frees the dynamic vibe map (Reputation::Vibe::FreeDynamic), not CObjDB or the class
// lists. Connect calls this *before* spawn, so it must not run DataConfig::Shutdown.
COMMON_API void __cdecl CleanUpDatabases();

COMMON_API void __cdecl GetFileSysPath(char* dest, char const* relOrAbs, IFileSystem* filesys);

// Returns a static 0x104-byte buffer.
COMMON_API char const* __cdecl GetFullFilename(char const* relOrAbs);

// SHGetFolderPath + _mkdir. No GetUserPath export.
//   GetUserLocalDataPath  CSIDL_LOCAL_APPDATA|CREATE + "Freelancer"
//   GetUserDataPath       CSIDL_PERSONAL|CREATE + "My Games" + "Freelancer"
//   GetScreenShotPath     CSIDL_MYPICTURES|CREATE + "FreelancerShots"
COMMON_API bool __cdecl GetUserLocalDataPath(char* const dest);
COMMON_API bool __cdecl GetUserDataPath(char* const dest);
COMMON_API bool __cdecl GetScreenShotPath(char* const dest);

// retail: DAEngine_create_filesystem
COMMON_API void __cdecl DAEngineCreateFilesystem(char const* path, IFileSystem** out,
                                        char const* implementation);
// retail: DAEngine_release_filesystem
COMMON_API void __cdecl DAEngineReleaseFilesystem(IFileSystem** filesys);

// The intersection volume of two spheres whose centres are dist apart.
COMMON_API float __cdecl GetSphereIntersectVol(float dist, float radiusA, float radiusB);
// retail: get_projected_bounding_sphere
COMMON_API long __cdecl GetProjectedBoundingSphere(ICamera* camera, Vector const& center, float radius, float& out1, float& out2, float& out3, float& out4);
struct ViewRect;
// retail: get_projected_bounding_box
COMMON_API long __cdecl GetProjectedBoundingBox(ICamera* camera, Vector const& center, float radius, ViewRect* rect, float& outZ);
COMMON_API void __cdecl ComputeExplosiveImpulses(long engineHandle, Vector& outLinear, Vector& outAngular1, Vector& outAngular2);

