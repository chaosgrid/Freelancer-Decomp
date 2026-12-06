// The zones of a system (SystemZone), their vignette types and path labels, and the zone
// enumerator that reads them (CSystemZoneEnumerator). The code is in SystemZoneEnumerator.cpp.
//
// Retail: Content.dll, TU64.

#pragma once

#include "Common/FLIDMaker.h"      // ID_String
#include "Common/INIReader.h"     // Vector
#include "Server/Pub.h"           // pub::System::ZoneEnumerator
#include "Encounters/PatrolPath.h"    // PatrolPath
#include "Encounters/ZonePopulation.h" // ZonePopulation (zone +0x18)

#include <vector>

struct CSystemInfo;
struct ZonePathLabel;

// SystemZone::m_VignetteType, the "vignette_type" of the zone, also the bits of a random
// mission node's allowable_zone_types (FRmMissionParams::AllowableZoneTypes).
enum VignetteZoneType
{
    VIGNETTE_ZONE_OPEN = 1,        // the default ("open")
    VIGNETTE_ZONE_FIELD = 2,       // "field"
    VIGNETTE_ZONE_EXCLUSION = 4    // "exclusion"
};

// m_SystemInfo +0x60 vector element, retail 0x5c bytes. Built on the stack by the zone
// enumerator FUN_06fa77c0 and parsed by FUN_06fa7980; operator= FUN_06fa7e40, dtor
// FUN_06f30830 (both member-wise).
struct SystemZone
{
    unsigned int m_ZoneID = 0;            // +0x00 the enumerated zone
    IDString m_Nickname;                 // +0x04 CreateID("nickname")
    CSystemInfo* m_System = nullptr;      // +0x08 the owning system
    PatrolPath* m_Path = nullptr;        // +0x0c the path of the zone's path_label (FUN_06f76380)
    // +0x10: 1 by default; on an encounter load, 1 only when the zone has neither
    // population keys nor a path_label. Such a zone with no mission_type is dropped.
    bool m_Unpopulated = true;
    bool m_Tradelane = false;            // +0x11 "Tradelane" ring zone, 10x longer than wide
    bool m_Lawful = false;               // +0x12 mission_type lawful, or a "vignette" nickname
    bool m_Unlawful = false;             // +0x13 mission_type unlawful
    unsigned int m_VignetteType = 1;      // +0x14 1 default, 2 "field", 4 "exclusion"
    ZonePopulation m_Population;         // +0x18

    SystemZone() = default;
    // FUN_06f302a0 (cdecl construct-in-place used by the zone vector): every member, +0x14
    // included -- the implicit copy.
    SystemZone(SystemZone const& other) = default;
    // FUN_06fa7e40: member-wise, EXCEPT m_VignetteType (+0x14), which keeps the
    // destination's value. Retail only reaches it through the zone vector's shifting copies,
    // which neither the loader's push_back at the end nor the full clear performs.
    SystemZone& operator=(SystemZone const& other);

    // FUN_06fa7ff0: the zone's centre moved by +/- half its y size along its own y axis.
    // Always true.
    bool GetPathEnds(Vector* outFirst, Vector* outSecond);
    // FUN_06fa8120.
    void SetPath(PatrolPath* inPath);
    // FUN_06fa8130 (ICF-folded getter).
    PatrolPath* GetPath();
    // FUN_06fa7fb0: pub::Zone::GetPopulation(ZoneId) -- the zone's faction weights (the
    // result code is ignored).
    WeightedVector<unsigned int> const* GetPopulationFactions();
    // FUN_06fa7fd0 (x87 result): 0 for an unpopulated zone, else Population.m_TradelaneAttack.
    float GetTradelaneAttack() const;

    // FUN_06fa7980: parse one [Zone] section into Zone / PathLabel; false = drop.
    bool Parse(INIReader* reader, ZonePathLabel* pathLabel, bool loadEncounters);
};

// "path_label" record the enumerator collects for FUN_06f76380 (retail 0x38 bytes; the
// loader's local vector, element dtor = the vector at +0x08).
struct ZonePathLabel
{
    unsigned int zoneID = 0;            // +0x00 0 = the zone had no path_label
    IDString label;                    // +0x04 CreateID(value 0)
    std::vector<int> indices;           // +0x08 values 1.., unique, in first-seen order
    // +0x18 / +0x24: the zone's two path ends, written by the PatrolPath ctor through
    // SystemZone::GetPathEnds; the enumerator leaves them unset (uninitialised in retail).
    Vector start = {};
    Vector end = {};
    unsigned int usage = 0;             // +0x30 "usage": trade 0x10, patrol 0x01
    bool missionEligible = false;      // +0x34 "mission_eligible"
};

// The ZoneEnumerator FUN_06f74ae0 hands to pub::System::EnumerateZones; vtable 06fbbf44,
// slot 0 = FUN_06fa77c0.
struct CSystemZoneEnumerator : public pub::System::CZoneEnumerator
{
private:
    CSystemInfo* m_System;                        // +0x04
    bool m_LoadEncounters;                       // +0x08
    std::vector<SystemZone>* m_Zones;            // +0x0c
    std::vector<ZonePathLabel>* m_PathLabels;    // +0x10

public:
    // FUN_06fa77c0.
    void OnZone(unsigned int const* zoneID, INIReader* reader) override;

    void SetSystem(CSystemInfo* value) { m_System = value; }
    void SetLoadEncounters(bool value) { m_LoadEncounters = value; }
    void SetZones(std::vector<SystemZone>* value) { m_Zones = value; }
    void SetPathLabels(std::vector<ZonePathLabel>* value) { m_PathLabels = value; }
};
