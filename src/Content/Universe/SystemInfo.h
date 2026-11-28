// Freelancer Decomp: a reimplementation of the Freelancer (2003) game client and engine,
// faithful to the behaviour of the original game.
// This file was reconstructed by reverse engineering the binaries of Freelancer 1.1,
// developed by Digital Anvil.
// Author: Giperion.

#pragma once

// Content.dll TU58: the per-system information table SystemInfo (DAT_06fd3a5c,
// map<system id, SystemInfo>), plus the pieces of TU30 (the zone population block) and TU64
// (the zone enumerator) that fill its zones.

#include "common_net.h"     // CommReferrable
#include "common_id.h"      // ID_String
#include "common_ini.h"     // Vector
#include "common_server.h"  // pub::System::ZoneEnumerator
#include "x86math.h"        // Matrix
#include "Encounters/PatrolPaths.h"    // FPatrolPath (FSystemInfo +0x50)
#include "NPCs/NpcCreate.h"      // FSolarNpc (FSystemInfo +0x88)
#include "Encounters/EncounterParams.h" // FZoneEncounter (zone +0x38), FEncounterParameters (+0x120)

#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INI_Reader;
class FContentNpcShip;              // NpcShip.h (TU43)
class FContentPlayerShip;           // ContentPlayerState.h (TU46)
struct FContentNpcShipParams;       // NpcShip.h (TU43)
struct FSpawnRequest;               // Populators.h (the SpacePop population request)
struct FSystemInfo;
struct FSystemZone;
struct FZonePathLabel;

// ---------------------------------------------------------------------------------------
// TU30 -- the zone population block (zone +0x18, retail 0x44 bytes).
// ---------------------------------------------------------------------------------------

// "density_restriction = count, type" list element (8 bytes; FUN_06f305b0 copies it).
struct FDensityRestriction
{
    int MaxCount;               // +0x00 get_value_int(0)
    ID_String Type;             // +0x04 CreateID(get_value_string(1))
};

// Ctor FUN_06ef8f90, value parser FUN_06ef9000, validation FUN_06ef9dd0.
struct FZonePopulation
{
    int Density = 0;                                    // +0x00 zone "density" (FUN_06fa7980)
    float RepopTime = 10.0f;                            // +0x04 zone "repop_time"
    bool bValid = false;                                // +0x08 FUN_06ef9dd0 result
    bool bHasPopulationKeys = false;                    // +0x09 set by every key FUN_06ef9000 takes
    float TradelaneAttack = 0.0f;                       // +0x0c "tradelane_attack" * 0.01
    std::list<FDensityRestriction> DensityRestrictions; // +0x10 "density_restriction"
    // +0x1c / +0x30 (3.0f / -1.0f): written only by the ctor FUN_06ef8f90; the TU30 population
    // functions (FUN_06ef9000, FUN_06ef95d0, FUN_06ef9dd0) do not read them.
    float Field_0x1c = 3.0f;
    // +0x20 "encounter" (EncounterParams.h); element dtor FUN_06ef93c0 / its twin
    // FUN_06ef94e0, insert FUN_06efa050.
    std::vector<FZoneEncounter> Encounters;
    float Field_0x30 = -1.0f;                           // +0x30 -1.0f from the ctor FUN_06ef8f90 only; see +0x1c
    bool bPopulationAdditive = true;                    // +0x34 "population_additive"
    int MaxBattleSize = 0;                              // +0x38 "max_battle_size"
    float ReliefTime = 15.0f;                           // +0x3c "relief_time"
    FSystemInfo* System = nullptr;                      // +0x40 written by FUN_06ef9000

    // FUN_06ef9000: one [Zone] value; false when the key is not a population key.
    bool ParseValue(INI_Reader* Reader, FSystemInfo* InSystem, FSystemZone* Zone);
    // FUN_06ef9dd0: bValid = every encounter passes FUN_06ef52d0(0).
    bool Validate();

    // FUN_06ef95d0 (caller SpacePop FUN_06f5b690): every encounter refreshes at *Time
    // (failures are erased; bValid drops when none is left) and spawns its starred
    // formations; then, when RollSpawnChance allows, encounters are drawn by chance (rand)
    // until one spawns. Returns the number of ships created.
    int Populate(FSpawnRequest const* Request, float const* Time, float const* DensityScale,
                 unsigned int const* MaxDensity);
    // FUN_06ef9940: the chance of a spawn -- clamp((MaxDensity * Scale - ships
    // within the density radius) / (RepopTime / Scale), 0, 1) -- against rand(). MaxDensity -1
    // means the zone's own density. False (without rand) when the zone is already full.
    bool RollSpawnChance(FSpaceObjPlacement const* Placement, float const* DensityScale,
                         unsigned int const* MaxDensity);
    // FUN_06ef9a60 (caller SpacePop FUN_06f5beb0): as Populate without the chance roll; the
    // draw repeats (a successful encounter stays in the pool) until the ships created reach
    // *MaxCount or the pool empties.
    int PopulateUpTo(FSpawnRequest const* Request, float const* Time, unsigned int const* MaxCount);
};

// TU30 static-init globals (LAB_06ef8f40 / 8f50 / 8f70 / 8f80).
extern float GEncounterDensityRadiusSP;     // DAT_06fcf300 = 3750 (single-player density radius)
extern float GEncounterDensityRadiusMP;     // DAT_06fcf2fc = 850 * 2 + 7500 = 9200
extern float GEncounterRestrictionCone;     // DAT_06fcf2f8 = 3750 (density_restriction cone range)
// DAT_06fcf2f4 = 2700: read by TU53 (SpawnPlacement.cpp): the search range of the
// non-arrival spawn placement points.
extern float GEncounterPlacementRange;

// ---------------------------------------------------------------------------------------
// TU64 -- zones.
// ---------------------------------------------------------------------------------------

// FSystemZone::VignetteType, the "vignette_type" of the zone, also the bits of a random
// mission node's allowable_zone_types (FRmMissionParams::AllowableZoneTypes).
enum EVignetteZoneType
{
    kVignetteZoneOpen = 1,        // the default ("open")
    kVignetteZoneField = 2,       // "field"
    kVignetteZoneExclusion = 4    // "exclusion"
};

// SystemInfo +0x60 vector element, retail 0x5c bytes. Built on the stack by the zone
// enumerator FUN_06fa77c0 and parsed by FUN_06fa7980; operator= FUN_06fa7e40, dtor
// FUN_06f30830 (both member-wise).
struct FSystemZone
{
    unsigned int ZoneId = 0;            // +0x00 the enumerated zone
    ID_String Nickname;                 // +0x04 CreateID("nickname")
    FSystemInfo* System = nullptr;      // +0x08 the owning system
    FPatrolPath* Path = nullptr;        // +0x0c the path of the zone's path_label (FUN_06f76380)
    // +0x10: 1 by default; on an encounter load, 1 only when the zone has neither
    // population keys nor a path_label. Such a zone with no mission_type is dropped.
    bool bUnpopulated = true;
    bool bTradelane = false;            // +0x11 "Tradelane" ring zone, 10x longer than wide
    bool bLawful = false;               // +0x12 mission_type lawful, or a "vignette" nickname
    bool bUnlawful = false;             // +0x13 mission_type unlawful
    unsigned int VignetteType = 1;      // +0x14 1 default, 2 "field", 4 "exclusion"
    FZonePopulation Population;         // +0x18

    FSystemZone() = default;
    // FUN_06f302a0 (cdecl construct-in-place used by the zone vector): every member, +0x14
    // included -- the implicit copy.
    FSystemZone(FSystemZone const& Other) = default;
    // FUN_06fa7e40: member-wise, EXCEPT VignetteType (+0x14), which keeps the
    // destination's value. Retail only reaches it through the zone vector's shifting copies,
    // which neither the loader's push_back at the end nor the full clear performs.
    FSystemZone& operator=(FSystemZone const& Other);

    // FUN_06fa7ff0: the zone's centre moved by +/- half its y size along its own y axis.
    // Always true.
    bool GetPathEnds(Vector* OutFirst, Vector* OutSecond);
    // FUN_06fa8120.
    void SetPath(FPatrolPath* InPath);
    // FUN_06fa8130 (ICF-folded getter).
    FPatrolPath* GetPath();
    // FUN_06fa7fb0: pub::Zone::GetPopulation(ZoneId) -- the zone's faction weights (the
    // result code is ignored).
    weighted_vector<unsigned int> const* GetPopulationFactions();
    // FUN_06fa7fd0 (x87 result): 0 for an unpopulated zone, else Population.TradelaneAttack.
    float GetTradelaneAttack() const;

    // FUN_06fa7980: parse one [Zone] section into Zone / PathLabel; false = drop.
    bool Parse(INI_Reader* Reader, FZonePathLabel* PathLabel, bool bLoadEncounters);
};

// "path_label" record the enumerator collects for FUN_06f76380 (retail 0x38 bytes; the
// loader's local vector, element dtor = the vector at +0x08).
struct FZonePathLabel
{
    unsigned int ZoneId = 0;            // +0x00 0 = the zone had no path_label
    ID_String Label;                    // +0x04 CreateID(value 0)
    std::vector<int> Indices;           // +0x08 values 1.., unique, in first-seen order
    // +0x18 / +0x24: the zone's two path ends, written by the FPatrolPath ctor through
    // FSystemZone::GetPathEnds; the enumerator leaves them unset (uninitialised in retail).
    Vector Start = {};
    Vector End = {};
    unsigned int Usage = 0;             // +0x30 "usage": trade 0x10, patrol 0x01
    bool bMissionEligible = false;      // +0x34 "mission_eligible"
};

// The ZoneEnumerator FUN_06f74ae0 hands to pub::System::EnumerateZones; vtable 06fbbf44,
// slot 0 = FUN_06fa77c0.
struct FSystemZoneEnumerator : public pub::System::ZoneEnumerator
{
    FSystemInfo* System;                        // +0x04
    bool bLoadEncounters;                       // +0x08
    std::vector<FSystemZone>* Zones;            // +0x0c
    std::vector<FZonePathLabel>* PathLabels;    // +0x10

    // FUN_06fa77c0.
    void OnZone(unsigned int const* ZoneId, INI_Reader* Reader) override;
};

// ---------------------------------------------------------------------------------------
// TU58 -- SystemInfo.
// ---------------------------------------------------------------------------------------

// A jump gate / jump hole of the system ([Object] archetype jumpgate / jumphole), +0x10c
// vector element, retail 0x1c bytes (plain copy).
struct FSystemJump
{
    unsigned int ObjectId;      // +0x00 pub::GetNicknameId(nickname)
    int Type;                   // +0x04 1 = jumpgate, 2 = jumphole
    Vector Position;            // +0x08 "pos"
    unsigned int GotoSystem;    // +0x14 "goto" value 0 (pub::GetSystemID)
    unsigned int GotoObject;    // +0x18 "goto" value 1 (pub::GetNicknameId)
};

// A Trade_Lane_Ring [Object], value of the loader's local map keyed by the ring nickname
// (retail 0x4c bytes); consumed by FUN_06f76b10.
struct FTradeLaneRingInfo
{
    unsigned int ObjectId;          // +0x00
    Vector Position;                // +0x04 "pos"
    // +0x10: 0x30-byte transform copied whole (FUN_06f594c0). Rotation = "rotate" (identity
    // when absent); the loader zeroes the translation and never sets it.
    Transform Placement;
    unsigned int PrevRing;          // +0x40 "prev_ring"
    unsigned int NextRing;          // +0x44 "next_ring"
    unsigned int Reputation;        // +0x48 "reputation" (uninitialised when absent)
};

// One ring of a trade lane, retail 0x44 bytes (member-wise copy FUN_06f31000). Built by
// FUN_06f76b10 from the loader's ring map and by FUN_06f77090 from the live ring objects.
struct FTradeLaneRing
{
    unsigned int ObjectId;          // +0x00
    Vector Position;                // +0x04
    Transform Placement;           // +0x10 translation always zero
    unsigned int Reputation;        // +0x40 ring "reputation"; -1 from FUN_06f77090
};

// +0x88 element of FTradeLane, retail 0x18 bytes (dtor FUN_06f98760): the zones around one
// ring whose population can attack the lane. Only FUN_06f77090 writes it, from FUN_06f778e0.
struct FTradeLaneRingCandidates
{
    int RingIndex = 0;                                         // +0x00 index into Rings
    // +0x04: {patrol zone, its tradelane_attack} for the zones near the ring with a patrol
    // path whose population is partly hostile to the ring's faction.
    std::vector<std::pair<FSystemZone*, float>> Candidates;
    float MaxWeight = 0.0f;                                    // +0x14 max of .second
};

// A trade lane of the system, SystemInfo +0xe8 element, retail 0x98 bytes: copy ctor
// FUN_06f2ff40, dtor FUN_06f305d0 (member-wise). Default values from FUN_06f76b10 /
// FUN_06f77090.
struct FTradeLane
{
    std::vector<FTradeLaneRing> Rings;          // +0x00 prev_ring -> next_ring order
    Vector StartPosition;                       // +0x10 ring with no prev_ring (else unset)
    Vector EndPosition;                         // +0x1c ring with no next_ring (else unset)
    Transform Placement;                       // +0x28 rotation of the first ring taken
    // +0x58 / +0x68 (copy FUN_06eb6560): the ids of the ships travelling the lane forward
    // (towards the last ring) / backward. FUN_06f78110 appends (GameSupport msg 0x16),
    // FUN_06f78dd0 removes (GameSupport msg 0x17, SpaceSupport).
    std::vector<unsigned int> ForwardShips;
    std::vector<unsigned int> BackwardShips;
    // +0x78 / +0x7c: the game time a ship last left ForwardShips / BackwardShips
    // (FUN_06f78dd0); -1 until then.
    float LastForwardLeaveTime = -1.0f;
    float LastBackwardLeaveTime = -1.0f;
    float MaxWeight = 0.0f;                     // +0x80 FUN_06f77090: max over RingCandidates
    // +0x84: the game time of the last trade-lane attack roll (FUN_06f782e0); 0 = never.
    float LastAttackTime = 0.0f;
    std::vector<FTradeLaneRingCandidates> RingCandidates;  // +0x88 FUN_06f77090

    FTradeLane();
};

// TU53 FUN_06f611a0 (cdecl): squared distance from Point to the segment Start-End;
// OutClosest receives the nearest point of the segment. Lives here because the trade-lane
// queries of SystemInfo need it; SpaceSupport calls this one too.
// Retail returns the x87 value (float10); double keeps the extended compare of the callers.
double __cdecl DistanceSquaredToSegment(Vector const* Point, Vector const* Start,
                                        Vector const* End, Vector* OutClosest);

// TU53 FUN_06f672d0 (cdecl; callers in TU58): true when Point is no farther than
// *MaxDistance from the viewer and inside the cone of full angle *ConeAngle degrees around
// the viewer's -z axis (the third orientation column, negated). Both lengths use the
// 0x5f3759df reciprocal square root with one Newton step, as retail does. Lives here with
// its only callers.
bool __cdecl IsPointInViewCone(Vector const* Point, FSpaceObjPlacement const* Viewer,
                               float const* MaxDistance, float const* ConeAngle);

// The weighted draw retail inlines over a range (TU58 FUN_06f782e0, BasePop FUN_06eb2ca0):
// the x87 sum of the weights is compared with 0 before its float store; 2^-15 is
// DAT_06fb4448. An empty range, a zero sum or no match give End, which the retail callers
// dereference as it is.
template <typename T, typename WeightFn>
T* PickByWeight(T* Begin, T* End, WeightFn GetWeight)
{
    double Sum = 0.0;
    for (T* It = Begin; It != End; ++It)
        Sum += GetWeight(*It);
    if (Begin == End || Sum == 0.0)
        return End;
    float const SumStored = static_cast<float>(Sum);
    float const Target = static_cast<float>(
        static_cast<double>(rand()) * (1.0 / 32768.0) * static_cast<double>(SumStored));
    double Running = 0.0;
    for (T* It = Begin; It != End; ++It)
    {
        Running += GetWeight(*It);
        if (static_cast<double>(Target) <= Running)
            return It;
    }
    return End;
}

// Mapped value of FSystemInfo +0xc8. The tree node is 0x20 bytes (links +0/+4/+8, a
// 16-byte value_type at +0xc, colour +0x1c, isnil +0x1d); the value_type is copied as four
// dwords by FUN_06f6a670 (copy FUN_06f7a9f0) and has no destructor (FUN_06f79600 frees the
// nodes only). No retail code inserts into, looks up or iterates this map (only the ctor,
// dtor, copy ctor and the pair<id, FSystemInfo> copy FUN_06f2f320 touch it), so the
// key/mapped split and the field types are not derivable. TODO: the 4-byte key + three
// dwords are an assumption.
struct FSystemInfoField0xc8Value
{
    unsigned int Field_0x0 = 0;
    unsigned int Field_0x4 = 0;
    unsigned int Field_0x8 = 0;
};

// Retail class (0x124 bytes) derived from CommReferrable without overriding any slot:
// vtable 06fb93c4 = the three CommReferrable import thunks 06fa8f0c/06fa8f06/06fa8f00.
// Ctor FUN_06f721c0, copy ctor FUN_06f79d30 and dtor FUN_06f75d10 are member-wise.
struct FSystemInfo : public CommReferrable
{
    unsigned int SystemId;                          // +0x48
    int LoadCount = 0;                              // +0x4c FUN_06f74ae0 / FUN_06f75840
    // +0x50: the zone paths, one per path_label (FUN_06f76380); FUN_06f75840 keeps them.
    std::vector<FPatrolPath> Paths;
    std::vector<FSystemZone> Zones;                 // +0x60
    std::map<unsigned int, FSystemZone*> ZoneById;  // +0x70 points into Zones
    unsigned int LocalFaction = 0;                  // +0x84 [System] local_faction
    // +0x88: the solar NPCs of the system's [Object] sections, only filled by the full
    // load (FUN_06f748a0) and emptied by the full unload (FUN_06f75bc0).
    std::vector<FSolarNpc> SolarNpcs;
    // +0x98: space object ids the mission scripts created in this system (FUN_06f743e0,
    // callers TU38 and TU61); FUN_06f74620 drops one (and frees its vibe), FUN_06f746f0 /
    // FUN_06f72a80 destroy them all.
    std::vector<unsigned int> MissionObjects;
    // +0xa8: ids flagged by FUN_06f745a0 (the vignette machine's shutdown); dropped together
    // with +0x98, and destroyed away from players by DestroyFlaggedObjectsAwayFromPlayers.
    std::vector<unsigned int> DeferredDestroyObjects;
    // +0xb8: the player states in the system, added uniquely by FUN_06f72a20; searched
    // through the player's ship (+0x10) by FUN_06f73930 / FUN_06f73a40.
    std::vector<FContentPlayerState*> Players;
    // +0xc8: a map only ever constructed (FUN_06f2e290), copied (FUN_06f7a9f0) and destroyed
    // (FUN_06f79600); see FSystemInfoField0xc8Value.
    std::map<unsigned int, FSystemInfoField0xc8Value> Field_0xc8;
    // +0xdc: the space objects (NPC ships) of the system: FUN_06f74380 appends and sets
    // their system, FUN_06f74310 removes; node value = the object.
    std::list<FContentSpaceObj*> SpaceObjs;
    std::vector<FTradeLane> TradeLanes;             // +0xe8 FUN_06f76b10 / FUN_06f77090
    // +0xf8: ring id -> its lane in TradeLanes (FUN_06f77090; read by FUN_06f77b40 /
    // FUN_06f77bd0 / FUN_06f77e00).
    std::map<unsigned int, FTradeLane*> TradeLaneByRing;
    std::vector<FSystemJump> Jumps;                 // +0x10c
    bool bRpopSolarDetection = true;                // +0x11c
    // +0x120: only non-null while an encounter load runs (FUN_06f74ae0 creates it and
    // deletes it with every value after the zones are read).
    std::map<unsigned int, FEncounterParameters*>* EncounterParameters = nullptr;

    // FUN_06f721c0.
    explicit FSystemInfo(unsigned int const* InSystemId);

    // FUN_06f75830: LoadFromReader(nullptr, bLoadEncounters).
    void Load(bool bLoadEncounters);
    // FUN_06f74ae0: reference-counted; only the first call reads the system.
    void LoadFromReader(INI_Reader* Reader, bool bLoadEncounters);
    // FUN_06f75840: the last release clears the jumps and the zones.
    void Unload();
    // FUN_06f748a0: [Object] sections -> SolarNpcs, [SystemInfo] rpop_solar_detection; ends
    // with Reader->reset().
    void LoadSolarNpcs(INI_Reader* Reader);
    // FUN_06f75940: the full load (solar NPCs, then LoadFromReader with encounters). Caller
    // SpaceSupport.
    void LoadFull();
    // FUN_06f75bc0: the full unload. Caller SpaceSupport.
    void UnloadFull();

    // FUN_06f72a20: append Player unless it is already listed.
    void AddPlayer(FContentPlayerState* Player);
    // FUN_06f72c30: drop Player from Players (when listed); in single player then
    // DestroyObjectsIfUnoccupied. Caller SpaceSupport.
    void RemovePlayer(FContentPlayerState* Player);
    // FUN_06f72c90 (the argument is not read): in single player, DestroyObjectsIfUnoccupied.
    // Caller SpaceSupport.
    void OnPlayerChanged(FContentPlayerState* Unused);
    // FUN_06f72a80: when no player of Players has a ship, destroys the space objects of
    // SpaceObjs (FUN_06f34670) and the mission objects.
    void DestroyObjectsIfUnoccupied();

    // FUN_06f743e0.
    void AddMissionObject(unsigned int SpaceObjId);
    // FUN_06f74620: erase SpaceObjId from MissionObjects -- when it was there, its reputation
    // (pub::SpaceObj::GetRep) is freed on success -- then from DeferredDestroyObjects.
    void RemoveMissionObject(unsigned int SpaceObjId);
    // FUN_06f745a0: bFlag adds SpaceObjId to DeferredDestroyObjects unless present, !bFlag
    // erases it.
    void SetObjectFlag(unsigned int SpaceObjId, bool bFlag);
    // FUN_06f746e0. Caller TU56.
    std::vector<unsigned int>* GetMissionObjects();
    // FUN_06f746f0: destroys every id of a copy of MissionObjects (the RemoveMissionObject
    // body inlined). Caller TU38.
    void DestroyMissionObjects();
    // FUN_06f74380: append Object to SpaceObjs and set its system to this (FUN_06eb7090).
    // Callers TU43, TU53.
    void AddSpaceObj(FContentSpaceObj* Object);
    // FUN_06f74310: unlink the first object with this space object id; deleted through its
    // virtual dtor when bDelete. Callers TU43, TU53.
    void RemoveSpaceObj(unsigned int SpaceObjId, bool bDelete);
    // FUN_06f73930: the ship of the first player in Players whose ship has this space object
    // id, else the first object of SpaceObjs with it, else null.
    FContentSpaceObj* FindShip(unsigned int SpaceObjId);
    // FUN_06f73a40: as FindShip; on a miss, the LAST solar NPC with this id (the loop over
    // SolarNpcs does not stop at a match), else null.
    FContentSpaceObj* FindShipOrSolar(unsigned int SpaceObjId);
    // FUN_06f73990: the first object of SpaceObjs with this space object id, or null.
    FContentSpaceObj* FindSpaceObj(unsigned int SpaceObjId);
    // FUN_06f739c0: the first object of SpaceObjs whose nickname (+0xd8) equals Nickname
    // (retail takes a TString), or null. Callers TU40.
    FContentSpaceObj* FindSpaceObjByNickname(char const* Nickname);
    // FUN_06f72980: every object of SpaceObjs, every solar NPC and every player's ship gets
    // SendPendingComm(Arg1, Key, 1). Caller SpaceSupport.
    void SendPendingComms(unsigned int Arg1, unsigned int Unused2, unsigned int Key);

    // FUN_06f72dd0: true when the ship of a player of Players is within *Radius
    // of Point (squared distance <= Radius^2, compared against the float square); then
    // *OutDistanceSq = -1. Otherwise false and *OutDistanceSq = the smallest squared
    // distance to a player's ship (-1 when no player has a ship).
    bool IsPlayerShipNear(Vector const* Point, float const* Radius, float* OutDistanceSq);
    // FUN_06f72ea0 (caller SpaceSupport): Out is cleared, then receives every player of
    // Players whose ship is within *Radius of Point.
    void FindPlayersNear(Vector const* Point, float const* Radius,
                         std::vector<FContentPlayerState*>* Out);
    // FUN_06f730c0 (callers TU53): some player's ship sees Point (IsPointInViewCone with the
    // ship's placement).
    bool IsSeenByPlayerShip(Vector const* Point, float const* MaxDistance,
                            float const* ConeAngle);
    // FUN_06f73130: some player's ship is in a trade lane (IsInTradeLane) and the end ring of
    // its lane run (TradeLaneEndRing, ship +0x124) is within *Radius of Point.
    bool IsNearPlayerTradeLaneEndRing(Vector const* Point, float const* Radius);
    // FUN_06f73210: some player's ship is in a trade lane and Point is within *Radius of the
    // segment from its entry ring (+0x120) to its end ring (+0x124).
    bool IsNearPlayerTradeLaneSegment(Vector const* Point, float const* Radius);
    // FUN_06f732e0: creates one NPC ship in this system from a copy of *Params
    // (System = this). Without a dock target: new FContentNpcShip, *OutShip = it (when
    // OutShip), appended to SpaceObjs, controller 0 gets message 0x1010 with the ship;
    // returns 0. With one (DockTarget & 0x3fffffff): the result of the dock launch queue
    // TU53 FUN_06f60340 (QueueDockLaunch, DockQueues.h).
    int CreateNpcShip(FContentNpcShipParams const* Params, unsigned int DockTarget,
                      FContentNpcShip** OutShip);
    // FUN_06f73810 (callers TU29, TU31, TU38, TU59, TU61): CreateNpcShip for every block of
    // ParamsList;
    // each created ship goes to OutShips (when both are non-null). A non-zero result of a
    // block owned by SpacePop (ControllerId == GSpacePopControllerId) stops the loop and is
    // returned; otherwise 0.
    int CreateNpcShips(std::list<FContentNpcShipParams> const* ParamsList,
                       unsigned int DockTarget, std::list<FContentNpcShip*>* OutShips);
    // FUN_06f738c0 (caller TU38): the AddSpaceObj body inlined, then
    // pub::SpaceObj::JumpIn(ship, GateId) (result ignored).
    void AddJumpingInSpaceObj(FContentSpaceObj* Object, unsigned int GateId);

    // FUN_06f73bb0 (callers TU46: true when the player's combat ends, false when it begins):
    // every object of SpaceObjs, taken as an NPC ship, gets SetCommMuted(!bEnabled).
    void SetNpcShipsCommEnabled(bool bEnabled);
    // FUN_06f73bf0 (x87 result): how fast Ship's remaining life (+0x1c8) runs down.
    // -1 when a player is close: a player ship within 2500, in single player one whose
    // 70 degree view cone reaches it within 4000, or a lane-travelling player ship's end ring
    // within 4000 / lane segment within 2500 of it; also -1 when the ship itself is in a
    // trade lane. Otherwise min(15, (distance to the nearest player ship - 2500) * 0.01 + 1),
    // 15 when that distance is at most 2500 or no player has a ship.
    double GetNpcShipLifeRate(FContentNpcShip* Ship);
    // FUN_06f73dd0 (the argument is not read; caller SpaceSupport passes the tick
    // DAT_06fce770): the ids of DeferredDestroyObjects with no player ship within 10000 are
    // destroyed (DESTROY_VANISH) and removed (the RemoveMissionObject body inlined).
    void DestroyFlaggedObjectsAwayFromPlayers(float Unused);
    // FUN_06f73fa0 (caller SpaceSupport with the tick DAT_06fce770): runs
    // down the remaining life of the NPC ships of SpaceObjs and destroys the expired ones
    // (whole formations at once) that no player targets.
    void UpdateNpcShipLives(float DeltaTime);

    // FUN_06f78ef0: *Out = a copy of (*EncounterParameters)[Id] (copy FUN_06f79100; retail
    // reads the map's head node for an unknown id). Caller: the zone "encounter" key (TU30).
    void GetEncounterParameters(unsigned int Id, FEncounterParameters* Out);

    // FUN_06f72cb0: the zone with this id, or null.
    FSystemZone* FindZone(unsigned int ZoneId);
    // FUN_06f72d10: of the zones containing Position, the one with the smallest radius, or
    // null.
    FSystemZone* FindSmallestZoneAt(Vector const* Position);

    // FUN_06f76380: sorts the zones' path labels, builds one FPatrolPath per label
    // (emptying Labels), points each zone at its path and registers the system's objects
    // near the paths. Returns the path count.
    int BuildPatrolPaths(std::vector<FZonePathLabel>* Labels);

    // FUN_06f767c0: &TradeLanes.
    std::vector<FTradeLane>* GetTradeLanes();
    // FUN_06f767d0: Out = the lanes whose start-end segment passes closer than
    // Radius to Position (every lane when Radius == -1), each once.
    void FindTradeLanesNear(Vector const* Position, float Radius,
                            std::vector<FTradeLane*>* Out);
    // FUN_06f76970: as FindTradeLanesNear, but Out receives copies of the lanes'
    // ring lists, unique by their first ring.
    void FindTradeLaneRingListsNear(Vector const* Position, float Radius,
                                    std::vector<std::vector<FTradeLaneRing>>* Out);
    // FUN_06f77e00 (callers GameSupport, SpacePop, TU53): *OutLane = the lane of the ring
    // *RingId (TradeLaneByRing), true; null and false when the ring is unknown.
    bool FindTradeLaneByRing(unsigned int const* RingId, FTradeLane** OutLane);
    // FUN_06f77bd0 (callers the TU37 goto guide): *OutRings = the rings of the lane of the
    // ring *RingId (TradeLaneByRing), true; false (OutRings untouched) when the ring is unknown.
    bool GetTradeLaneRingsByRing(unsigned int const* RingId,
                                 std::vector<FTradeLaneRing>* OutRings);
    // FUN_06f76b10: rebuilds TradeLanes from the loader's ring map by following prev_ring /
    // next_ring; empties Rings. Returns the lane count.
    int BuildTradeLanes(std::map<unsigned int, FTradeLaneRingInfo>* Rings);
    // FUN_06f77090 (caller LoadFull): TradeLanes rebuilt from the live trade lane
    // rings of the system (ScanObjects type 0x80, chained with GetTradelaneNextAndPrev);
    // then every ring enters TradeLaneByRing (the map is not cleared first) and gets its
    // attack candidates (FUN_06f778e0); each lane's MaxWeight = the largest candidate
    // weight. Returns the lane count.
    int RebuildTradeLanes();
    // FUN_06f778e0 (Ring is not read): the patrol zones at / near Position
    // (CollectSpacePopZones) whose faction population is partly hostile to *Affiliation and
    // whose tradelane_attack is positive go to Out->Candidates with that weight.
    void CollectRingCandidates(FTradeLaneRing const* Ring, Vector const* Position,
                               unsigned int const* Affiliation, FTradeLaneRingCandidates* Out);
    // FUN_06f782e0 (callers SpacePop msg 0x16): a player ship
    // (PlayerShip) entered *Lane at ring EntryIndex travelling *Direction (1 / -1). Unless the
    // player's flags hold 8, at most every 180 s and with the lane's MaxWeight as chance, a ring
    // ahead (beyond the next one) with no player ship within 5000 is drawn by weight, then one
    // of its attack zones, then an encounter of that zone with factions hostile to the ring's
    // owner: a "TLParams" random encounter of that encounter's first formation is spawned at
    // the ring (Spawn(false)). No destroyed ring (relative health 0) may be on the lane.
    void SpawnTradeLaneAttack(FContentPlayerShip* PlayerShip, int const* Direction,
                              int EntryIndex, FTradeLane** Lane);
    // FUN_06f78110 (callers GameSupport msg 0x16): *ShipId joins
    // the ForwardShips (*Direction == 1) or BackwardShips of the lane of ring *RingId. Retail
    // reads the map's head node for an unknown ring.
    void AddTradeLaneShip(unsigned int const* RingId, int const* Direction,
                          unsigned int const* ShipId);
    // FUN_06f78dd0 (callers GameSupport msg 0x17, SpaceSupport):
    // *ShipId leaves the lane of ring *RingId (every lane when *RingId is 0): the first match
    // in ForwardShips (LastForwardLeaveTime = now), and -- until some lane matched -- in
    // BackwardShips (LastBackwardLeaveTime = now).
    void RemoveTradeLaneShip(unsigned int const* ShipId, unsigned int const* RingId);
    // FUN_06f78ee0.
    std::vector<FContentPlayerState*>* GetPlayers();

    // FUN_06f72930: one-line comm through SendSpaceComm (TextCount 1, PermutationIds 0,
    // interrupt). Returns pub::SpaceObj::SendComm's result.
    int SendComm(unsigned int SenderId, unsigned int TargetId, unsigned int TextId,
                 unsigned int VoiceId, unsigned int CaptionIds, Costume const* CommCostume,
                 float Duration);

    // FUN_06f73ac0 (callers the TU40 directives, TU21, TU27): the space object id a mission name
    // stands for. Empty -> 0; "Player" -> the ship of the player whose live mission is
    // ControllerId (FindContentPlayerStateByLiveMission), else in single player the first
    // player's ship; else the first SpaceObjs entry with this nickname; else
    // pub::GetNicknameId(name) when IsSpaceObjTypeSet accepts it, 0 otherwise.
    unsigned int FindObjectIdByName(TString<0x30> const* Name, unsigned int ControllerId);

    // --- Spawn placement helpers (for TU53 SpawnPlacement.cpp) ---
    // FUN_06f72380 (caller FUN_06f724f0): Out gets every object of the system
    // within Range of *Position (ScanObjects, 32 at most, type *TypeMask) that is not
    // *ExcludeId, not a gate locked for NPCs, a dock target ships of ClassIds could use
    // (CanUseDockTarget with ShipId 0) and -- unless its type has a bit of 0xc40 -- a base of
    // the group (*ShipRep, or *Group when it is -1) whose docking target is set. Returns
    // Out's size.
    int CollectDockTargets(std::vector<unsigned int> const* ClassIds, int const* ShipRep,
                           unsigned int const* Group, unsigned int const* ExcludeId,
                           Vector const* Position, float Range, unsigned int const* TypeMask,
                           std::vector<unsigned int>* Out);
    // FUN_06f724f0 (callers TU53 FUN_06f65900, FUN_06f63cc0): a random one of
    // CollectDockTargets, 0 when there is none.
    unsigned int PickDockTarget(std::vector<unsigned int> const* ClassIds, int const* ShipRep,
                                unsigned int const* Group, unsigned int const* ExcludeId,
                                Vector const* Position, float Range,
                                unsigned int const* TypeMask);
    // FUN_06f725c0 (caller TU53 FUN_06f63cc0): as PickDockTarget over the
    // objects of Path's points First..Last (FPatrolPath::FindObjectsInRange with *TypeMask),
    // each farther than MinDistance (compared with the squared distance) from *ExcludeId's
    // position, without the docking-target test; 0 when there is none.
    unsigned int PickPathDockTarget(std::vector<unsigned int> const* ClassIds,
                                    int const* ShipRep, unsigned int const* Group,
                                    unsigned int const* ExcludeId, FPatrolPath* Path,
                                    int First, int Last, float MinDistance,
                                    unsigned int const* TypeMask);
    // FUN_06f77b40 (caller TU53 FUN_06f63cc0): 0 when either ring id is 0; else 1
    // when *SecondRing is the ring right after *FirstRing on *FirstRing's lane, -1 otherwise.
    // Retail dereferences the null lane of an unknown ring.
    int GetTradeLaneRingOrder(unsigned int const* FirstRing, unsigned int const* SecondRing);
    // FUN_06f77e70 (caller TU53 FUN_06f62f50): *OutDistance = the distance from
    // *Position to the nearest ship travelling ring *RingId's lane in *Direction (1 forward),
    // negative when *Position lies behind it along the lane's z axis; false (untouched) when
    // no ship travels that way.
    bool GetLaneShipDistance(int const* Direction, unsigned int const* RingId,
                             Vector const* Position, float* OutDistance);
    // FUN_06f78070 (x87 result; caller TU53 FUN_06f62f50): the game time since a
    // ship last left ring *RingId's lane in *Direction, -1 when none has.
    double GetTimeSinceLaneLeave(int const* Direction, unsigned int const* RingId);
};

// TU53 FUN_06f60dd0 (cdecl, 11 args): forwards to pub::SpaceObj::SendComm. The first
// argument (the caller's SystemInfo) is not read. Lives here with the SystemInfo wrapper;
// SpaceSupport calls this one too.
int __cdecl SendSpaceComm(void const* Unused, unsigned int SenderId, unsigned int TargetId,
                          unsigned int* TextIds, int const* TextCount, unsigned int VoiceId,
                          unsigned int CaptionIds, Costume const* CommCostume, unsigned int PermutationIds,
                          float Duration, bool bInterrupt);

// DAT_06fd3a5c: static init LAB_06f75ee0, atexit FUN_06f75f10.
extern std::map<unsigned int, FSystemInfo> GSystemInfos;

std::map<unsigned int, FSystemInfo>* __cdecl GetSystemInfos();     // FUN_06f75f20
FSystemInfo* __cdecl FindSystemInfo(unsigned int const* SystemId);  // FUN_06f75f30
void __cdecl BuildSystemInfos();                                    // FUN_06f75f80
void __cdecl ClearSystemInfos();                                    // FUN_06f76140
void __cdecl LoadDynSysInfo(INI_Reader* Reader);                    // FUN_06f76200
void __cdecl VisitSystemInfos();                                    // FUN_06f76350
