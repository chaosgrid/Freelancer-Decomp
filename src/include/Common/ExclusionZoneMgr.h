// The asteroid and nebula exclusion zones and their managers (Exclusion::CExclusionZoneMgr and
// its two derived classes).
//
// Implemented in Universe/ExclusionZoneMgr.cpp.
//
// Retail: Common.dll, namespace Exclusion.

#pragma once

#include "Exports.h"
#include "Universe.h"

#include <cstddef>
#include <list>
#include <string>

// ---------------------------------------------------------------------------
// Exclusion namespace classes
// ---------------------------------------------------------------------------

// Freelancer.exe's inlined copy of CAsteroidExclusionZoneMgr::SetMaxCliasteroidExclusionDistance
// (defined in CliAsteroid.cpp; befriended below, not exported).
struct CliAsteroidExclusionInline;

namespace Exclusion
{

// The object kinds CExclusionZoneMgr::IsExcluded tests.
enum ExcludeObjectType
{
    EOT_CLI_ASTEROID       = 0,
    EOT_CMN_ASTEROID       = 1,
    EOT_BILLBOARD         = 2,
    EOT_DYNAMIC_ASTEROID   = 3,
    // The only kind CNebulaExclusionZoneMgr::IsExcluded answers.
    EOT_NEBULA             = 4,
};

// The exclusion data of one zone inside an asteroid field.
struct COMMON_API AsteroidExclusionZone
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    AsteroidExclusionZone& operator=(AsteroidExclusionZone const&) = default;

    Universe::IZone const* ZonePtr;
    // Despite the name, a per-frame proximity cache: UpdateDist() overwrites it with (distance
    // to the observer minus zone radius)^2, or 0 inside the zone or for an unknown shape, and
    // CAsteroidExclusionZoneMgr::IsCliasteroidExcluded / IsDynamicAsteroidExcluded compare it
    // against m_MaxCliDist / m_MaxDynDist. The constructor sets 1e7, "far away" until the
    // first UpdateDist call.
    float         MaxDistSq;
    unsigned char ExcludeBillboards; // read by IsBillboardExcluded
    // Gates the immersion test of IsDynamicAsteroidExcluded; set by the exclusion-zone parsing
    // of AsteroidField::Load.
    unsigned char ExcludeDynamicAsteroids;
    // "empty_cube_frequency" of the [Exclusion Zones] entry (AsteroidField::Load stores it when
    // >= 0). IsCliasteroidExcluded / IsCmnasteroidExcluded hand it out when it is >= 0.
    float         EmptyCubeFrequency; // default -1.0f
    // "billboard_count" (AsteroidField::Load stores the value truncated to an integer when
    // > 0); NormalizeBillboardDensity rescales it, IsBillboardExcluded hands it out.
    float         BillboardCount;     // default -1.0f

    AsteroidExclusionZone();
    // Empty; the original exports it.
    ~AsteroidExclusionZone();
    void UpdateDist(const Vector& pos);  // retail: update_dist
    bool SetZone(Universe::IZone const* zone, Universe::IZone const* parent);  // retail: set_zone
    Universe::IZone const* GetZone();  // retail: get_zone
};

// The exclusion data of one zone inside a nebula: its distance, fog range and shell mesh.
struct COMMON_API NebulaExclusionZone
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    NebulaExclusionZone& operator=(NebulaExclusionZone const&) = default;

    Universe::IZone const* ZonePtr;
    // As in AsteroidExclusionZone, a per-frame proximity cache: UpdateDist() overwrites it with
    // the squared distance to the zone shell (0 inside it), and
    // CNebulaExclusionZoneMgr::IsInExclusionZone reads it back (MaxDistSq > 10.0f ends a near
    // scan). The constructor sets 1e7, "far away" until the first UpdateDist call.
    float         MaxDistSq;
    // "fog_far" from the nebula INI; Freelancer.exe stores it inline.
    float         FogFar;             // default -1.0f
    IDString     ZoneShellName;      // CreateID of the "zone_shell" mesh name

    NebulaExclusionZone();
    // Empty; the original exports it.
    ~NebulaExclusionZone();
    void UpdateDist(const Vector& pos);  // retail: update_dist
    bool SetZone(Universe::IZone const* zone, Universe::IZone const* parent);  // retail: set_zone
    Universe::IZone const* GetZone();  // retail: get_zone
    float GetFogFar();  // retail: get_fog_far
    void SetFogFar(float farValue);  // retail: set_fog_far

    // GetZoneShellName returns ZoneShellName by value; SetZoneShellName stores CreateID(name)
    // into it.
    IDString GetZoneShellName();  // retail: get_zone_shell_name
    void SetZoneShellName(const char* name);  // retail: set_zone_shell_name
};

// The abstract base of both managers. Its destructor is not virtual. The original exports
// nothing of this class, so it carries no COMMON_API (C4275 on the exported managers is
// expected).
class CExclusionZoneMgr  // retail: ExclusionZoneMgr
{
public:
    virtual void push_back(Universe::IZone const* zone, Universe::IZone const* parent) = 0;
    // The original declares outValue / observer as void*; every caller passes a float* (or null)
    // and a Vector* respectively.
    virtual bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) = 0;
    virtual void Sort(Vector const* observer) = 0;

protected:
    ~CExclusionZoneMgr() = default;
};

#pragma warning(push)
#pragma warning(disable : 4275)

// The exclusion zones of an asteroid field, sorted by distance to the observer.
// retail: AsteroidExclusionZoneMgr
class COMMON_API CAsteroidExclusionZoneMgr : public CExclusionZoneMgr
{
public:
    // Not virtual, as in the original.
    ~CAsteroidExclusionZoneMgr();
    void push_back(Universe::IZone const* zone, Universe::IZone const* parent) override;
    // retail: is_excluded
    bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) override;
    // UpdateDist(*observer) on every zone (no null test), then the zones sorted by MaxDistSq.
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
    // Freelancer.exe inlines SetMaxCliasteroidExclusionDistance: the distance stays on the
    // x87 stack, is squared there and rounded to float once when stored. The exported setter
    // takes a float, which rounds the distance before squaring; the exe's copy reaches
    // m_MaxCliDist through this friend instead. No export and no Common behaviour change.
    friend struct ::CliAsteroidExclusionInline;

    // Private, as in the original.
    // retail: is_cliasteroid_excluded
    bool IsCliasteroidExcluded(const Vector& pos, float* outFrequency);
    // retail: is_cmnasteroid_excluded
    bool IsCmnasteroidExcluded(const Vector& pos, float* outFrequency);
    // retail: is_billboard_excluded
    bool IsBillboardExcluded(const Vector& pos, float* outDensity);
    bool IsDynamicAsteroidExcluded(const Vector& pos);  // retail: is_dynamic_asteroid_excluded

    unsigned char           m_ZonesAllocator;       // VC6 vector allocator byte, never read
    AsteroidExclusionZone** m_Begin;
    AsteroidExclusionZone** m_End;
    AsteroidExclusionZone** m_CapacityEnd;
    // Both hold squared distances (compared directly against AsteroidExclusionZone::MaxDistSq,
    // itself squared). The setters square their argument before storing.
    float                   m_MaxCliDist;           // default 4000000.0f (2000^2)
    float                   m_MaxDynDist;           // default 250000.0f (500^2)
};

// The exclusion zones of a nebula, sorted by distance to the observer; one distance limit
// only.
// retail: NebulaExclusionZoneMgr
class COMMON_API CNebulaExclusionZoneMgr : public CExclusionZoneMgr
{
public:
    // Not virtual, as in the original. The class still has a vptr because IsExcluded /
    // push_back / Sort are virtual.
    ~CNebulaExclusionZoneMgr();
    void push_back(Universe::IZone const* zone, Universe::IZone const* parent) override;
    // retail: is_excluded
    bool IsExcluded(const Vector& pos, ExcludeObjectType type, float* outValue) override;
    // UpdateDist inlined on every zone with a ZonePtr (no null test of observer), then the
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
    unsigned char         m_ZonesAllocator;         // VC6 vector allocator byte, never read
    NebulaExclusionZone** m_Begin;
    NebulaExclusionZone** m_End;
    NebulaExclusionZone** m_CapacityEnd;
    // Squared distance (SetMaxDistance squares its argument). The original constructor leaves
    // it unset until SetMaxDistance; here it starts at 0.0f. Nothing in Common reads it.
    float                 m_MaxDist;
};

#pragma warning(pop)

} // namespace Exclusion
