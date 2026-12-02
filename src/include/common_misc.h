// The miscellaneous exports of Common.dll: global utilities, the command-line option table, File
// I/O, the Heap, DamageList / DamageEntry, the sphere and frustum culling helpers and the ICamera
// interface.
//
// The catch-all for the exports not covered by the other common_*.h headers. Geometry::Sphere and
// Frustum are public because Server.dll builds them on its stack.
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"
#include "dacom.h"

// Common.dll MISC batch: global utilities, File I/O, DamageList/Entry, culling helpers
// Wave 5 catch-all for remaining exports not covered by other batches

#include <cstddef>
#include <cstdio>
#include <list>
#include "common_ini.h"  // Vector, StringAlloc declaration
#include "common_id.h"   // ID_String (the four sound/fuse id globals below)
#include "common_csys.h" // Transform (Geometry::Frustum below)

// Forward declarations
struct IFileSystem;
struct FmtStr;
struct CullPlane;  // Common's zone culling plane (Geometry::Frustum::GetPlane)
// Geometry::Sphere / Geometry::Frustum -- the argument types of SphereCull / FrustumCull
// (exported) and of the zone spatial partition queries. Server.dll pub::System::InZones builds
// both on its stack (FUN_06cfb640 / FUN_06cfb760), so they are public.
namespace Geometry
{
    struct Sphere
    {
        Vector center; // +0x00
        float radius;  // +0x0C
    };
    static_assert(sizeof(Sphere) == 0x10, "Geometry::Sphere size is 0x10");

    struct Frustum
    {
        Transform xform; // +0x00
        float angleX;    // +0x30
        float angleY;    // +0x34
        float distance;  // +0x38

        // FUN_0633cc20: side index (0 near, 1 far, 2 to 5 the sides) as a plane; Common's
        // zone culling only (common_zone_cull.cpp).
        CullPlane GetPlane(unsigned index) const;
    };
    static_assert(sizeof(Frustum) == 0x3C, "Geometry::Frustum size is 0x3C");
}
namespace Universe { struct IZone; }
struct CObject;

// ============================================================================
// CRT-heap string helpers (malloc_strcpy family; StringAlloc lives in common_ini.h)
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
// callers as FastInvSqrtX87 in common_airaycast.cpp.

// ============================================================================
// Frustum/sphere culling (Universe::IZone intersection tests)
// ============================================================================

// ?FrustumCull@@YA_NABUFrustum@Geometry@@PBUIZone@Universe@@@Z  RVA 0xdc6d0
COMMON_API bool __cdecl FrustumCull(Geometry::Frustum const& frustum, Universe::IZone const* zone);

// ?SphereCull@@YA_NABUSphere@Geometry@@PBUIZone@Universe@@@Z  RVA 0xdd770
COMMON_API bool __cdecl SphereCull(Geometry::Sphere const& sphere, Universe::IZone const* zone);

// ============================================================================
// File — simple file I/O wrapper (not IFileSystem)
// ============================================================================

// Retail layout, sizeof 0x8C: operator= (06262e10) copies 0x23 dwords; File::File
// (0630b270) zeroes Name[0], +0x80, +0x84, +0x88. The ErrorHandler log node embeds one at
// +0x14 (common_errorhandler.cpp). The members are public because the ErrorHandler code in the
// same module reads Handle (+0x80 of the File, node +0x94) directly.
class COMMON_API File
{
public:
    File();             // 0630b270
    ~File();            // 0630b290: JMP close

    File(File const&) = delete;

    // 06262e10: raw 0x8C-byte copy (MOVSD x 0x23) - the copy shares the source's FILE*.
    File& operator=(File const&);

    // 0630cdc0: a null or empty Path skips the body; otherwise the path is copied into
    // Name (unbounded in retail), fopen(Name, "rb"), and on success Length = file size,
    // Offset = 0. A handle already open is overwritten, not closed (as retail).
    // Returns Handle != null.
    bool Open(char const* path);  // retail: open
    void Close();                                         // 0630cd40; retail: close
    // retail: read
    int Read(void* buffer, int bytes);                    // 0630cec0: fread, no Offset update
    // 06262de0: seek(OffsetFromStart), then read(Buffer, Bytes) - the offset is the
    // SECOND parameter (?read@File@@QAEHPAXHH@Z, param_2 goes to seek).
    int Read(void* buffer, int offsetFromStart, int bytes);  // retail: read
    int ReadLine(char* line, int maxLen);                // 0630cef0; retail: read_line
    bool IsOpen();                                       // 06262d80; retail: is_open
    int Eof();                                            // 06262d60: Offset >= Length; retail: eof
    int Tell() const;                                     // 06262dd0: Offset; retail: tell
    // 0630ce50: -1 is a pure query; otherwise Offset changes only for a different value in
    // [0, Length]; then fseek to Offset, returning Offset, or 0 without a handle or on failure.
    int Seek(int newOffset);  // retail: seek
    int GetLength();                                     // 06262d50: Length; retail: get_length
    void GetInfo();                                      // 0630cd70; retail: get_info
    // retail: set_name
    void SetName(char const* newName);                   // 06262d90: copy into Name
    int SetOffset(int newOffset);                        // 06262db0; retail: set_offset
    // retail: get_name
    char const* GetName() const;                         // 06261260: returns this (Name)

    char m_Name[0x80];    // +0x00  path; open() fopen()s this buffer
    FILE* m_Handle;       // +0x80
    int m_Offset;         // +0x84  cached position (seek / set_offset / read_line / get_info)
    int m_Length;         // +0x88  cached size (open / get_info)
};

static_assert(sizeof(File) == 0x8C, "File sizeof 0x8C");

// ============================================================================
// Heap — tiny fixed-size-block free-list pool allocator (0xae580/0xae5a0/0xae600).
// Used by CObject::Alloc's per-class object pools (6 static instances, one per
// CObject subclass size).
// ============================================================================
// Retail exports the ctor, Malloc, Free and Shrink only (no class-level export: no operator=).
class Heap
{
public:
    // 0x062ad450 (??0Heap@@QAE@IH@Z): {ElementSize, FreeList=nullptr, MaxFreeCount,
    // m_CurrentFreeCount=0}. No traced call site; the 6 static pools are presumably built
    // through it at static-init time.
    COMMON_API Heap(unsigned int elementSize, int maxFreeCount);

    COMMON_API void* Malloc();
    COMMON_API void Free(void* ptr);
    COMMON_API void Shrink();

private:
    // A pooled block: its first 4 bytes are the link to the next free block (the rest of the
    // block keeps the 0xCD fill written by Free).
    struct FreeBlock
    {
        FreeBlock* next;
    };

    unsigned int m_ElementSize; // +0x00  size of one pooled block, passed to malloc() on a miss
    FreeBlock* m_FreeList;     // +0x04  head of the free-block linked list
    int m_MaxFreeCount;         // +0x08  pool cap; negative means "unlimited" (always pool)
    int m_CurrentFreeCount;     // +0x0C  number of blocks currently on FreeList
};

static_assert(sizeof(Heap) == 0x10, "Heap sizeof 0x10");

// ============================================================================
// DamageEntry — single damage record
// ============================================================================

// Retail has no names for these values: DamageList::DmgCauseToString (.text:062bbce0)
// returns the string "???" (.rdata:0639ed24); DamageList::set_cause (.text:06332f50) is
// ICF-folded with EquipDesc::set_status and others, and its six Common.dll call sites all
// belong to those; get_cause (.text:06263a70) is a folded one-liner. Server.dll writes 0x19
// into +0x10 of a stack DamageList at .text:06cf61d2 / 06d07f8a.
// DamageCause values, from Server.dll, Common.dll, FLSDK and FLHook:
//   0    = Unknown (default)
//   1    = Collision (StarSystem::CollisionDamage 0x06d0d730 & non-bullet/non-guided fallback)
//   2    = Gun (m_ObjectType 0x2000000 BULLET munition hit, 0x06d0d604)
//   3    = GUIDED_HIT (m_ObjectType 0x1000000 GUIDED direct hit, 0x06d0d61d)
//   4    = Explosion (countermeasure / fuse / loot blast)
//   5    = MISSILE_TORPEDO (guided splash blast, m_CruiseDisruptor == 0)
//   6    = CRUISE_DISRUPTER (guided splash blast, m_CruiseDisruptor != 0; drops cruise)
//   7    = Mine (mine explosion blast)
//   8    = ZONE_DAMAGE (Ship::TickZoneDamage 0x06d01250; FLHook: Suicide)
//   0x11 = RepairDroid (SrvRepairDroid::update's repair list)
//   0x12 = RepairKit (EqObj::UseRepairKits)
//   0x13 = ShieldBattery (EqObj::UseShieldBatteries; a cause-0x13 list boosts the shield)
//   0x14 = LOOT_DECAY (loot expiration / equipment removal notify, 0x062abb06)
//   0x15 = Fuse (fuse damage / disruptor)
//   0x16 = CARGO_POD_JETTISON (cargo pod jettison destruction)
//   0x17 = DrainShields (pub::SpaceObj::DrainShields, 0x06cf89d6)
//   0x18 = Pending (GameObject::m_PendingDamage default / Admin, 0x06cee452)
//   0x19 = INITIAL_SYNC (StarSystem::AddPlayer / initial damage-state sync, 0x06cf61d2, 0x06d07f8a)
//   0x1a = WEAPON_RECOVERY (EqObj::update restores a weapons-offline hull and the disabled launchers after 60 s)
// The causes below 0x10 are the combat ones: they are what a lit death fuse and
// GameObject::IsDamageBlocked test (`< 0x10` / `>= 0x10`).
//   0xC0 = DUMMY_DISRUPTER (FLSDK sentinel)
enum class DamageCause : int
{
    UNKNOWN = 0,
    COLLISION = 1,
    GUN = 2,
    GUIDED_HIT = 3,
    EXPLOSION = 4,
    MISSILE_TORPEDO = 5,
    CRUISE_DISRUPTER = 6,
    MINE = 7,
    ZONE_DAMAGE = 8,
    REPAIR_DROID = 0x11,
    REPAIR_KIT = 0x12,
    SHIELD_BATTERY = 0x13,
    LOOT_DECAY = 0x14,
    FUSE = 0x15,
    CARGO_POD_JETTISON = 0x16,
    DRAIN_SHIELDS = 0x17,
    PENDING = 0x18,
    INITIAL_SYNC = 0x19,
    WEAPON_RECOVERY = 0x1a,
    DUMMY_DISRUPTER = 0xC0,
};

// Retail is 0xC bytes: {ushort SubObjId; float HitPts; SubObjFate Fate;} -- confirmed via
// DamageEntry::DamageEntry (Common.dll.c 0x20f00: zeroes a ushort at +0, sets a float at +4
// to -1.0f, zeroes a dword at +8) and DamageEntry::operator= (Common.dll.c 0x20f20: copies
// exactly 3 dwords). operator== (0x5bb20) compares all 3 fields; operator</> (0x5bb90/0x5bbb0)
// compare only SubObjId. A previous port revision fabricated extra InflictorId/Time/Cause/
// m_InflictorOwner fields (0x18 sizeof) that don't exist on this type in retail -- those fields
// actually belong to DamageList itself (see below), not to each per-subobject entry.
struct COMMON_API DamageEntry
{
    enum class SubObjFate : int
    {
        NONE = 0,
        DESTROYED = 1,
        SEPARATED = 2,
        HEALTH_PROXY = 3,
        LOOT = 4,
    };

    DamageEntry();
    // Retail exports operator= (0x06280f20) but no copy ctor; the implicit trivial copy
    // ctor is not exported. The user-declared operator= also keeps move members away.
    DamageEntry& operator=(DamageEntry const&) = default;

    bool operator==(DamageEntry const& other) const;
    bool operator!=(DamageEntry const& other) const;
    bool operator<(DamageEntry const& other) const;
    bool operator>(DamageEntry const& other) const;

    static char const* FateToString(SubObjFate fate);

    unsigned short m_SubObjID;   // +0x00
    float m_HitPts;              // +0x04  default -1.0f
    SubObjFate m_Fate;           // +0x08  default None
};

static_assert(sizeof(DamageEntry) == 0xC, "DamageEntry sizeof 0xC (retail, see comment above)");

// Retail Common.dll exports every member of this STL instantiation (VC6 std::list, 55
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). The port
// exports the modern MSVC instantiation instead: the definition is in common_damagelist.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<DamageEntry>;
#endif

// ============================================================================
// DamageList — list of damage entries for an object
// ============================================================================

// Retail is a real (unbounded) std::list<DamageEntry>, not a fixed 8-slot array: ctor
// (Common.dll.c 0x20f70) allocates a VC6 std::list sentinel/proxy node pair at +0x00/+0x04,
// zeroes an int Count at +0x08, a bool bDestroyed at +0x0c, and three more dwords at
// +0x10/+0x14/+0x18 identified via their accessors' ICF-shared bodies: get_cause reads
// +0x10 (DamageList@@get_cause ICF'd with IObjInspectImpl::cobject-family @ Common.dll.c
// 0x3a70), get_inflictor_id reads +0x14 (ICF'd with CEquip::GetType-family @ 0x3bb0),
// get_inflictor_owner_player / is_inflictor_a_player read +0x18 (ICF'd with
// CArchGroup::GetFate-family @ 0x40160). Total retail sizeof is 0x1C, matching the ctor's
// last write at +0x18. add_damage_entry (0x5bc00) dedups by SubObjId instead of appending
// unconditionally: an existing entry gets HitPts replaced by min(old, new) and Fate replaced
// by max(old, new) (i.e. keep the more severe fate); only a genuinely new SubObjId gets a new
// list node, with no 8-entry cap. It also auto-sets bDestroyed when SubObjId==1 (the
// root/hull entry) reaches HitPts<=0. get_hit_pts_left (0x5bbd0) returns the first (only)
// matching entry's HitPts, or -1.0f (not 0) if the SubObjId isn't present. Per this
// codebase's "no retail ABI" convention (see dalib_net.h CDPMsgList, engine_character.h) the list is
// ported as std::list<DamageEntry> rather than reproducing the VC6 node layout.
struct COMMON_API DamageList
{
    DamageList();
    DamageList(DamageList const&);
    DamageList& operator=(DamageList const&);
    ~DamageList();

    // retail: add_damage_entry
    void AddDamageEntry(unsigned short subObjID, float hitPts, DamageEntry::SubObjFate fate);
    float GetHitPtsLeft(unsigned short subObjID) const;  // retail: get_hit_pts_left
    DamageCause GetCause() const;  // retail: get_cause
    void SetCause(DamageCause cause);  // retail: set_cause
    // Retail: ?get_inflictor_id@DamageList@@QBEIXZ, ?set_inflictor_id@DamageList@@QAEXI@Z and
    // the owner-player pair alike -- unsigned int (I), not unsigned long.
    unsigned int GetInflictorID() const;  // retail: get_inflictor_id
    void SetInflictorID(unsigned int id);  // retail: set_inflictor_id
    unsigned int GetInflictorOwnerPlayer() const;  // retail: get_inflictor_owner_player
    void SetInflictorOwnerPlayer(unsigned int player);  // retail: set_inflictor_owner_player
    bool IsDestroyed() const;  // retail: is_destroyed
    void SetDestroyed(bool destroyed);  // retail: set_destroyed
    bool IsInflictorAPlayer() const;  // retail: is_inflictor_a_player

    static char const* DmgCauseToString(DamageCause cause);

    std::list<DamageEntry> m_Entries;   // +0x00/+0x04  retail VC6 std::list head+proxy
    int m_Count;                        // +0x08
    bool m_Destroyed;                  // +0x0c
    DamageCause m_Cause;                 // +0x10
    unsigned int m_InflictorID;          // +0x14
    unsigned int m_InflictorOwner;       // +0x18
};

// ============================================================================
// Math/utility globals
// ============================================================================

COMMON_API extern float g_ChatterMaxDist;          // DAT_063ed1a4
COMMON_API extern float g_ChatterMaxDistAtten;    // DAT_063ed1ac
COMMON_API extern float g_ChatterStartAtten;       // DAT_063ed1a8
COMMON_API extern float g_CollisionDamageFactor;   // DAT_063ed184
COMMON_API extern int g_CommConflictPriorityCutoff; // DAT_063ed1b0
COMMON_API extern float g_CommPlayerFarDist;      // DAT_063ed19c
COMMON_API extern float g_CommPlayerFarDistAtten;// DAT_063ed1a0
COMMON_API extern double g_DaysPerSecond;            // DAT_063edb78; retail: DaysPerSecond
COMMON_API extern float g_FireFailedDelay;         // DAT_063ed1c8
COMMON_API extern float g_JettisonedCargoVelocity; // DAT_063ed194
COMMON_API extern float g_LootOwnerSafeTime;      // DAT_063ed188
COMMON_API extern float g_LootUnseenLifeTime;     // DAT_063ed18c
COMMON_API extern float g_LootUnseenRadius;        // DAT_063ed190
COMMON_API extern int g_MaxPlayerAmmo;             // DAT_063ed1d4
COMMON_API extern float g_MusicCrossFadeDelay;    // DAT_063ed198
COMMON_API extern float g_MuzzleConeAngle;         // DAT_063ed1c4
COMMON_API extern float g_PlayerAttachedEquipHitPtsScale; // DAT_063ed1d0
COMMON_API extern float g_PlayerCollisionGroupHitPtsScale;// DAT_063ed1cc
COMMON_API extern float g_WallaMaxDist;            // DAT_063ed1b4
COMMON_API extern float g_WallaMaxDistAtten;      // DAT_063ed1b8
COMMON_API extern int g_WallaPriorityCutoff;       // DAT_063ed1c0
COMMON_API extern float g_WallaStartAtten;         // DAT_063ed1bc

#ifdef COMMON_EXPORTS
// DAT_063ed17c (.data byte, init 01h). Retail does not export it: other modules go through
// SinglePlayer()/SetMultiPlayer(). Visible only inside Common.dll (MPCritSec::lock/unlock and
// the SinglePlayer family read it directly, as retail does).
extern bool g_SinglePlayer;
#endif
COMMON_API extern bool g_PlayerTrailAvailable; // DAT_063ece0d; retail: PlayerTrailAvailable

// ID_String constants. The real definition, not a local forward declaration: these four are
// ?<name>@@3UID_String@@A in retail, and a bare "struct ID_String;" here would disagree with
// common_id.h's dllimport-decorated one (C2371).
COMMON_API extern IDString g_DeathCommFuse;  // retail: DEATH_COMM_FUSE
COMMON_API extern IDString g_FireFailedSound;  // retail: FIRE_FAILED_SOUND
COMMON_API extern IDString g_SndCargoJettisoned;  // retail: SND_CARGO_JETTISONED
COMMON_API extern IDString g_SpaceflightLocationID;  // retail: SpaceflightLocationID

// Constants
// Values: NONE=0, ROOT=1, POWER=2 -- see common_misc.cpp for the retail-address verification note.
COMMON_API extern unsigned short const SUBOBJ_ID_NONE;   // .rdata:063a4aa4
COMMON_API extern unsigned short const SUBOBJ_ID_ROOT;   // .rdata:063a4aa6
COMMON_API extern unsigned short const SUBOBJ_ID_POWER;  // .rdata:063a4aa8

// State-machine message-type ids, NOT tuning values. Retail declares both as
// `unsigned int const` (?SMM_TIMEOUT@@3IB ord 1949, ?SMM_CHANGE_STATE@@3IB ord 1948) but leaves
// the .data slots uninitialised in the image and fills them from a CRT static initialiser that
// inlines StateMachineMessage::GenerateUniqueMessageType() (.text:06332f70). Values are pinned
// to 1 and 2 by CRT-table slot order -- see the derivation note in common_misc.cpp, where the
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
// common_misc.cpp. (SetIsMPServer / IsMPServer are declared in common_net.h.)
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

// The answers of ICamera::ClassifySphere (FSpaceCamera FUN_0040ffe0 answers 1, 3 and 4; the
// room camera LAB_00556780 also 2).
enum SphereClass
{
    SPHERE_OUTSIDE = 1,
    SPHERE_TOO_SMALL = 2,    // inside the frustum but too small on screen
    SPHERE_STRADDLING = 3,  // crosses a frustum plane
    SPHERE_INSIDE = 4,
};

// "1.11_ICamera" -- the client camera. Two classes in freelancer.exe implement it:
//   * the 20-slot table PTR_LAB_005c8944 (0x005c8944..0x005c8990), which is the one
//     src/freelancer/Client/space_camera.h models as FSpaceCamera, and whose slot roles are
//     recovered one by one from their own bodies -- that is where the names below come from;
//   * the 22-slot table 0x005e12a4 (and its sibling 0x005e1304), whose slot 0 LAB_00558600 is
//     the QueryInterface that strcmps "1.11_ICamera". Its field layout is different, and only
//     slots 3, 4 and 16 are settled there, from the sound mixer's call sites at 0042816e and
//     004281a2.
//
// The declaration lives here because Common.dll's get_projected_bounding_sphere/box below take
// one, and this header is where the forward declaration already was.
//
// TODO: slot 5 is the one place the two classes look inconsistent. FSpaceCamera's slot 5 is
// LAB_0040f470 (`this + 0xac`, the ViewRect) while the 22-slot class puts LAB_0040f380
// (`this + 0x04`) there -- and LAB_0040f380 is FSpaceCamera's slot 4. Either it is a shared
// `return this + 4` stub landing on a different field, or one of the two tables is not this
// interface. Nothing in the tree calls slot 5 on the 22-slot class, so the name below is
// asserted from FSpaceCamera alone.
struct ICamera : IDAComponent
{
    // 3 +0x0C -- LAB_0040f370 `this + 0x28`; the other class LAB_00556a80 `this + 0x80`.
    virtual const Vector* DACOM_API GetPosition() = 0;
    // 4 +0x10 -- LAB_0040f380 `this + 0x04`; the other class LAB_00556a90 `this + 0x5C`.
    // Nine floats, row-major axes. The sound mixer feeds this straight into
    // ISoundManager::SetOrientationFromMatrix, which is what proves it is the 3x3. Both camera
    // classes store the position (three floats, a Transform's Translation) directly behind the
    // nine floats, and get_projected_bounding_sphere and FLBeamAppearance::FillRibbon read the
    // result as a Transform; most other callers read only the matrix, so the return type stays
    // Matrix.
    virtual const Matrix* DACOM_API GetOrientation() = 0;
    // 5 +0x14 -- LAB_0040f470, the ViewRect (left, top, right, bottom), inclusive edges.
    virtual int const* DACOM_API GetViewport() = 0;
    virtual float DACOM_API GetHalfFovXDeg() = 0;      // 6  +0x18 LAB_0040f480
    virtual float DACOM_API GetFovYDeg() = 0;          // 7  +0x1C LAB_0040f490
    virtual float DACOM_API GetZNear() = 0;            // 8  +0x20 LAB_0040f4a0
    virtual float DACOM_API GetZFar() = 0;             // 9  +0x24 LAB_0040f4b0
    virtual float DACOM_API GetAspect() = 0;           // 10 +0x28 LAB_0040f4c0
    // 11 / 12: every implementer returns an x87 quotient or product that no FSTP rounds
    // (LAB_0040f4d0 / LAB_0040f4e0 FLD / FDIV / RET 4, room camera LAB_00556680 / 00556690,
    // flmaterials LAB_066fdd40 / FUN_066fdd80 FMUL after the inner call), so the value the
    // caller sees is wider than a float: double here (project /arch:IA32 convention).
    virtual double DACOM_API GetXScaleOverNear() = 0;  // 11 +0x2C LAB_0040f4d0
    virtual double DACOM_API GetYScaleOverNear() = 0;  // 12 +0x30 LAB_0040f4e0
    // 13 +0x34  0x0040ff50 — Project(out x, out y, out z, world point). RET 0x14.
    virtual int DACOM_API Project(float* outX, float* outY, float* outZ,
                                  const Vector* world) = 0;
    // 14 +0x38  0x0040f520 — Unproject(out dir, screenX, screenY). RET 0x10.
    virtual void DACOM_API Unproject(Vector* outWorld3, float screenX, float screenY) = 0;
    // 15 +0x3C  0x0040ffe0 — sphere-vs-frustum (1=out, 3=straddle, 4=in). RET 0xC.
    virtual int DACOM_API ClassifySphere(const Vector* center, float radius) = 0;
    // 16 +0x40 -- LAB_0040f390, the packed view transform, rebuilt lazily; the other class's
    // LAB_00556aa0 builds the same 12 floats.
    virtual const Transform* DACOM_API GetViewTransform() = 0;
    // 17 +0x44  0x0040f4f0 — project-to-vector (out3, world). RET 0xC. The body tail-calls
    // slot 13 Project and returns its result; HUD_Target tests it (0x004e3f60, 0x004e507f).
    virtual int DACOM_API ProjectVec(Vector* out3, const Vector* world) = 0;
    // 18 +0x48  0x0040f5d0 — velocity out-vector. Retail __thiscall, one stack arg, RET 0x4.
    virtual void GetVelocity(Vector* out3) = 0;
    // 19 +0x4C  0x0040f5f0 — SpaceCamera "fovx"/"fovy"/"znear"/"zfar". Retail __thiscall,
    // two stack args, RET 0x8 (this in ECX). Room camera's same slot is SetPosition(Vector*)
    // (FUN_00556b70, stdcall RET 0x8) — different body, same cleanup width.
    virtual int SetProperty(char const* key, char const* value) = 0;

};

// Common.dll 06304320: the intersection volume of two spheres whose centres are Dist apart.
COMMON_API float __cdecl GetSphereIntersectVol(float dist, float radiusA, float radiusB);
// retail: get_projected_bounding_sphere
COMMON_API long __cdecl GetProjectedBoundingSphere(ICamera* camera, Vector const& center, float radius, float& out1, float& out2, float& out3, float& out4);
struct ViewRect;
// retail: get_projected_bounding_box
COMMON_API long __cdecl GetProjectedBoundingBox(ICamera* camera, Vector const& center, float radius, ViewRect* rect, float& outZ);
COMMON_API void __cdecl ComputeExplosiveImpulses(long engineHandle, Vector& outLinear, Vector& outAngular1, Vector& outAngular2);

