// The asteroid and nebula exclusion zones and their managers (Exclusion::ExclusionZoneMgr and
// its two derived classes).
//
// Implemented in Universe/common_exclusionzone.cpp.
//
// Retail: Common.dll, namespace Exclusion.

#pragma once

#include "common_exports.h"
#include "common_universe.h" // Universe::IZone

#include <cstddef>
#include <list>
#include <string>

// ---------------------------------------------------------------------------
// Exclusion namespace classes
// ---------------------------------------------------------------------------

// Freelancer.exe's inlined copy of AsteroidExclusionZoneMgr::set_max_cliasteroid_exclusion_
// distance (defined in cli_asteroid.cpp; befriended below, not exported).
struct CliAsteroidExclusionInline;

namespace Exclusion
{

// ExcludeObjectType — used by is_excluded virtual
enum ExcludeObjectType
{
    EOT_CLI_ASTEROID       = 0,
    EOT_CMN_ASTEROID       = 1,
    EOT_BILLBOARD         = 2,
    EOT_DYNAMIC_ASTEROID   = 3,
};

// AsteroidExclusionZone — per-zone exclusion data
// Layout from ctor: zone_ptr+0, max_dist+4, exclude_billboards+8(byte),
//                   exclude_dynamic_asteroids+9(byte), padding, dist_sq_cache+0xC,
//                   another_float+0x10
// sizeof == 0x14
struct COMMON_API AsteroidExclusionZone
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    AsteroidExclusionZone& operator=(AsteroidExclusionZone const&) = default;

    Universe::IZone const* m_ZonePtr;   // +0x00 — IZone const* (get_zone returns it as such)
    // Despite the "m_MaxDist" name, this is a LIVE per-frame proximity cache, not a static
    // config value: update_dist() (Common.dll.c 94101-94154) overwrites it every call with
    // (distance-to-observer minus zone radius)^2 (or 0 if inside/unrecognized shape), and
    // AsteroidExclusionZoneMgr::is_cliasteroid_excluded/is_cmnasteroid_excluded
    // (common_exclusionzone.cpp) compare it against the Mgr's static m_MaxCliDist/m_MaxDynDist. Ctor default
    // 10000000.0f (0x4b189680) is a "far away" sentinel before the first update_dist call.
    float         m_MaxDistSq;          // +0x04
    unsigned char m_ExcludeBillboards; // +0x08 — read by is_billboard_excluded (common_exclusionzone.cpp)
    // +0x09 — a second per-zone flag: is_dynamic_asteroid_excluded (0x062bc370) and the inlined
    // AsteroidExclusionZoneMgr::is_excluded case 3 (0x062bbe70) read byte[Zone+0x9] to gate the
    // InZone() test; the ctor (0x062bc480) and push_back's raw-alloc path (0x062bbde0) zero it.
    // Set by CAsteroidField::load's exclusion-zone parsing.
    unsigned char m_ExcludeDynamicAsteroids; // +0x09 — read by is_dynamic_asteroid_excluded
    // padding +0x0A..+0x0B
    // "empty_cube_frequency" of the [Exclusion Zones] entry (CAsteroidField::load 062a4fc0 stores
    // it when >= 0). is_cliasteroid_excluded / is_cmnasteroid_excluded hand it out when it is
    // >= 0.
    float         m_EmptyCubeFrequency; // +0x0C — default -1.0f
    // "billboard_count" (CAsteroidField::load 062a4f40 stores float(ftol(value)) when > 0);
    // normalize_billboard_density rescales it, is_billboard_excluded hands it out.
    float         m_BillboardCount;     // +0x10 — default -1.0f

    AsteroidExclusionZone();
    // .text:062a8920: an empty RET shared with ~NebulaExclusionZone; retail exports it.
    ~AsteroidExclusionZone();
    void UpdateDist(const Vector& pos);  // retail: update_dist
    bool SetZone(Universe::IZone const* zone, Universe::IZone const* parent);  // retail: set_zone
    // .text:06261d90 (ICF fold): MOV EAX,[this]; RET.
    Universe::IZone const* GetZone();  // retail: get_zone
};

static_assert(sizeof(AsteroidExclusionZone) == 0x14, "AsteroidExclusionZone size");

// NebulaExclusionZone -- sizeof 0x10. The ctor (.text:062bcbc0) and the inlined copy in
// NebulaExclusionZoneMgr::push_back (.text:062bc73b: operator_new(0x10)) write +0x00 = 0,
// +0x04 = 1e7, +0x08 = -1.0f and clear the ID_String at +0x0c; operator= (.text:06287290,
// folded with CEquipTraverser::operator=) copies exactly four dwords.
struct COMMON_API NebulaExclusionZone
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    NebulaExclusionZone& operator=(NebulaExclusionZone const&) = default;

    Universe::IZone const* m_ZonePtr;   // +0x00
    // NOTE: despite sharing AsteroidExclusionZone's field name/offset, this is NOT a static
    // per-zone config limit here -- update_dist() (Common.dll.c 94511-94545) overwrites it every
    // call with the current shell-distance-squared (0 if inside the shell, computed distance^2
    // otherwise), and NebulaExclusionZoneMgr::is_in_exclusion_zone reads it back as a live proximity
    // cache (`Zone->MaxDistSq <= 10.0f`, common_exclusionzone.cpp). Ctor default 10000000.0f
    // (0x4b189680) is just a "far away" sentinel before the first update_dist call.
    float         m_MaxDistSq;          // +0x04
    // "fog_far" from the nebula INI: get_fog_far .text:06261da0 (FLD [this+8]) and
    // set_fog_far .text:0631d940; freelancer.exe stores it inline (.text:00505bcd).
    float         m_FogFar;             // +0x08 — default -1.0f
    IDString     m_ZoneShellName;      // +0x0C — CreateID of the "zone_shell" mesh name

    NebulaExclusionZone();
    // .text:062a8920: an empty RET shared with ~AsteroidExclusionZone; retail exports it.
    ~NebulaExclusionZone();
    void UpdateDist(const Vector& pos);  // retail: update_dist
    bool SetZone(Universe::IZone const* zone, Universe::IZone const* parent);  // retail: set_zone
    // .text:06261d90 (ICF fold): MOV EAX,[this]; RET.
    Universe::IZone const* GetZone();  // retail: get_zone
    float GetFogFar();  // retail: get_fog_far
    void SetFogFar(float farValue);  // retail: set_fog_far

    // .text:062a2db0 returns the ID_String at +0x0C by value; .text:062bcd50 stores
    // CreateID(Name) into it.
    IDString GetZoneShellName();  // retail: get_zone_shell_name
    void SetZoneShellName(const char* name);  // retail: set_zone_shell_name
};

static_assert(sizeof(NebulaExclusionZone) == 0x10, "NebulaExclusionZone size");

// ExclusionZoneMgr -- the abstract base of both managers (RTTI '.?AVExclusionZoneMgr@Exclusion@@',
// COL .rdata:063a80b4 at vftable [-4]). Its vftable .rdata:0639dcf0 holds three _purecall slots
// (LAB_06391fb0) in the order below; the derived copy constructors store it first
// (.text:062a2b98 / 062a2dc8) before their own table. No destructor slot, and the destructor
// is not virtual (both managers' are QAE). Retail exports nothing of this class, so it carries
// no COMMON_API (C4275 on the exported managers is expected).
class CExclusionZoneMgr  // retail: ExclusionZoneMgr
{
public:
    virtual void push_back(Universe::IZone const* zone, Universe::IZone const* parent) = 0; // +0x00
    // Retail declares OutValue / Observer as void*; every caller passes a float* (or null)
    // and a Vector* respectively.
    virtual bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) = 0; // +0x04
    virtual void Sort(Vector const* observer) = 0;                                           // +0x08

protected:
    ~CExclusionZoneMgr() = default;
};

#pragma warning(push)
#pragma warning(disable : 4275)

// AsteroidExclusionZoneMgr — vector<AsteroidExclusionZone*> + vtable
// Layout: vtable+0, field_4+4, begin+8, end+0xC, capacity+0x10,
//         max_cli_dist+0x14, max_dyn_dist+0x18
// sizeof == 0x1C
// retail: AsteroidExclusionZoneMgr
class COMMON_API CAsteroidExclusionZoneMgr : public CExclusionZoneMgr
{
public:
    // NOT virtual in retail: ??1AsteroidExclusionZoneMgr@Exclusion@@QAE@XZ (Q, not U), and
    // ??_7AsteroidExclusionZoneMgr@Exclusion@@6B@ holds no destructor slot.
    ~CAsteroidExclusionZoneMgr();
    // Declaration order is the retail vftable ??_7AsteroidExclusionZoneMgr (.rdata:0639dce0):
    // slot 0 push_back 0x5bde0, slot 1 is_excluded 0x5be70, slot 2 sort 0x5bfe0. Freelancer.exe
    // calls is_excluded as slot +0x4 (FUN_0054e900 0x0054ef7d / 0x0054f1cd).
    void push_back(Universe::IZone const* zone, Universe::IZone const* parent) override;
    // retail: is_excluded
    bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) override;
    // update_dist(*Observer) on every zone (no null test), then the zones sorted by MaxDistSq.
    void Sort(Vector const* observer) override;  // retail: sort

    CAsteroidExclusionZoneMgr();
    CAsteroidExclusionZoneMgr(const CAsteroidExclusionZoneMgr& other);
    CAsteroidExclusionZoneMgr& operator=(const CAsteroidExclusionZoneMgr& other);

    AsteroidExclusionZone* back();
    int  GetMaxBillboardCount();  // retail: get_max_billboard_count
    void NormalizeBillboardDensity(int count);  // retail: normalize_billboard_density
    // retail: set_max_cliasteroid_exclusion_distance
    void SetMaxCliasteroidExclusionDistance(float dist);
    // retail: set_max_dynamicasteroid_exclusion_distance
    void SetMaxDynamicasteroidExclusionDistance(float dist);

private:
    // Freelancer.exe inlines set_max_cliasteroid_exclusion_distance at 0x00524919..0x00524939
    // (FUN_00524880): the distance stays on the x87 stack, is squared there (FLD ST0 / FMUL
    // ST1) and rounded to float once by FSTP [mgr+0x14]. The exported setter takes a float,
    // which rounds the distance before squaring; the exe's copy reaches m_MaxCliDist through
    // this friend instead. No export and no Common behaviour change.
    friend struct ::CliAsteroidExclusionInline;

    // Private in retail (AAE): ?is_cliasteroid_excluded@...@AAE_NABVVector@@PAM@Z etc.
    // retail: is_cliasteroid_excluded
    bool IsCliasteroidExcluded(const Vector& pos, float* outFrequency);
    // retail: is_cmnasteroid_excluded
    bool IsCmnasteroidExcluded(const Vector& pos, float* outFrequency);
    // retail: is_billboard_excluded
    bool IsBillboardExcluded(const Vector& pos, float* outDensity);
    bool IsDynamicAsteroidExcluded(const Vector& pos);  // retail: is_dynamic_asteroid_excluded

    unsigned char           m_ZonesAllocator;       // +0x04 VC6 vector allocator byte, never read
    AsteroidExclusionZone** m_Begin;                // +0x08
    AsteroidExclusionZone** m_End;                  // +0x0C
    AsteroidExclusionZone** m_CapacityEnd;          // +0x10
    // Both hold SQUARED distances (compared directly against AsteroidExclusionZone::MaxDistSq,
    // itself squared). Ctor defaults: this+0x14 = 0x4a742400 = 4000000.0f (2000^2), this+0x18 =
    // 0x48742400 = 250000.0f (500^2). The setters square their argument before storing.
    float                   m_MaxCliDist;           // +0x14 — default 4000000.0f (2000^2)
    float                   m_MaxDynDist;           // +0x18 — default 250000.0f (500^2)
};

static_assert(sizeof(CAsteroidExclusionZoneMgr) == 0x1C, "CAsteroidExclusionZoneMgr size");

// NebulaExclusionZoneMgr — same shape as AsteroidExclusionZoneMgr but only
// ONE distance float (+0x14) — copy ctor 0x42dc0 copies through +0x14 only.
// sizeof == 0x18
// retail: NebulaExclusionZoneMgr
class COMMON_API CNebulaExclusionZoneMgr : public CExclusionZoneMgr
{
public:
    // ??1NebulaExclusionZoneMgr@Exclusion@@QAE@XZ -- Q, so NOT virtual. The class still has a
    // vptr because is_excluded / push_back / sort are; only the destructor stays out of it.
    ~CNebulaExclusionZoneMgr();
    // Retail vftable ??_7NebulaExclusionZoneMgr (.rdata:0639dd00): slot 0 push_back 0x5c720,
    // slot 1 is_excluded 0x5c840, slot 2 sort 0x5c890.
    void push_back(Universe::IZone const* zone, Universe::IZone const* parent) override;
    // retail: is_excluded
    bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) override;
    // update_dist inlined on every zone with a m_ZonePtr (no null test of Observer), then the
    // zones sorted by MaxDistSq.
    void Sort(Vector const* observer) override;  // retail: sort

    CNebulaExclusionZoneMgr();
    CNebulaExclusionZoneMgr(const CNebulaExclusionZoneMgr& other);
    CNebulaExclusionZoneMgr& operator=(const CNebulaExclusionZoneMgr& other);

    NebulaExclusionZone* back();
    // retail: is_in_exclusion_zone
    bool IsInExclusionZone(const Vector& pos, NebulaExclusionZone** outZone,
                              float* outImmersion, bool nearOnly);
    void SetMaxDistance(float dist);  // retail: set_max_distance

private:
    unsigned char         m_ZonesAllocator;         // +0x04 VC6 vector allocator byte, never read
    NebulaExclusionZone** m_Begin;                  // +0x08
    NebulaExclusionZone** m_End;                    // +0x0C
    NebulaExclusionZone** m_CapacityEnd;            // +0x10
    // SQUARED distance (set_max_distance squares its argument, confirmed ICF-shared code with
    // AsteroidExclusionZoneMgr's setters). Retail's default ctor
    // (.text:062bc660) never writes it: indeterminate until set_max_distance (named UB; the
    // port starts it at 0.0f). Nothing in Common reads it.
    float                 m_MaxDist;                // +0x14
};

static_assert(sizeof(CNebulaExclusionZoneMgr) == 0x18, "CNebulaExclusionZoneMgr size");

#pragma warning(pop)

} // namespace Exclusion
