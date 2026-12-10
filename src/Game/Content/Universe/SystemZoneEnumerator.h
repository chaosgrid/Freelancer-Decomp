// The zones of a system (SystemZone), their vignette types and path labels, and the zone
// enumerator that reads them (CSystemZoneEnumerator). The code is in SystemZoneEnumerator.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Encounters/PatrolPath.h"
#include "Encounters/ZonePopulation.h"

#include <vector>

struct CSystemInfo;
struct ZonePathLabel;

// SystemZone::VignetteType, the "vignette_type" of the zone, also the bits of a random
// mission node's allowable_zone_types (CRmVignetteParams::AllowableZoneTypes).
enum VignetteZoneType
{
    VIGNETTE_ZONE_OPEN = 1,        // the default ("open")
    VIGNETTE_ZONE_FIELD = 2,       // "field"
    VIGNETTE_ZONE_EXCLUSION = 4    // "exclusion"
};

// A zone of a system, element of CSystemInfo's zone list. Built by the zone enumerator
// (CSystemZoneEnumerator::OnZone) and parsed by Parse.
struct SystemZone
{
    unsigned int ZoneID = 0;            // the enumerated zone
    IDString Nickname;                 // CreateID("nickname")
    CSystemInfo* System = nullptr;      // the owning system
    PatrolPath* Path = nullptr;        // the path of the zone's path_label (BuildPatrolPaths)
    // True by default; on an encounter load, true only when the zone has neither population
    // keys nor a path_label. Such a zone with no mission_type is dropped.
    bool Unpopulated = true;
    bool Tradelane = false;            // "Tradelane" ring zone, 10x longer than wide
    bool Lawful = false;               // mission_type lawful, or a "vignette" nickname
    bool Unlawful = false;             // mission_type unlawful
    unsigned int VignetteType = 1;      // a VignetteZoneType, VIGNETTE_ZONE_OPEN by default
    ZonePopulation Population;

    SystemZone() = default;
    // Every member, VignetteType included -- the implicit copy.
    SystemZone(SystemZone const& other) = default;
    // Member-wise, EXCEPT VignetteType, which keeps the destination's value. The original
    // only reaches it through the zone vector's shifting copies, which neither the loader's
    // push_back at the end nor the full clear performs.
    SystemZone& operator=(SystemZone const& other);

    // The zone's centre moved by +/- half its y size along its own y axis.
    // Always true.
    bool GetPathEnds(Vector* outFirst, Vector* outSecond);
    void SetPath(PatrolPath* inPath);
    PatrolPath* GetPath();
    // pub::Zone::GetPopulation(ZoneID) -- the zone's faction weights (the result code is
    // ignored).
    WeightedVector<unsigned int> const* GetPopulationFactions();
    // x87 result in the original: 0 for an unpopulated zone, else Population.TradelaneAttack.
    float GetTradelaneAttack() const;

    // Parse one [Zone] section into this zone / pathLabel; false = drop.
    bool Parse(INIReader* reader, ZonePathLabel* pathLabel, bool loadEncounters);
};

// "path_label" record the enumerator collects for CSystemInfo::BuildPatrolPaths (the
// loader's local vector).
struct ZonePathLabel
{
    unsigned int ZoneID = 0;            // 0 = the zone had no path_label
    IDString Label;                    // CreateID(value 0)
    std::vector<int> Indices;           // values 1.., unique, in first-seen order
    // The zone's two path ends, written by the PatrolPath ctor through
    // SystemZone::GetPathEnds; the enumerator leaves them unset (uninitialised in the
    // original).
    Vector Start = {};
    Vector End = {};
    unsigned int Usage = 0;             // "usage": PATH_USAGE_TRADE, PATH_USAGE_PATROL
    bool MissionEligible = false;      // "mission_eligible"
};

// The CZoneEnumerator CSystemInfo::LoadFromReader hands to pub::System::EnumerateZones.
struct CSystemZoneEnumerator : public pub::System::CZoneEnumerator
{
    CSystemInfo* System;
    bool LoadEncounters;
    std::vector<SystemZone>* Zones;
    std::vector<ZonePathLabel>* PathLabels;

    void OnZone(unsigned int const* zoneID, INIReader* reader) override;

};
