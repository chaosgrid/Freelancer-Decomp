// The per-system information table: for each system its zones, trade lanes, solar NPCs, paths,
// players and space objects.
//
// CSystemInfo (DAT_06fd3a5c, map<system id, CSystemInfo>) is TU58. The pieces of TU30 (the zone
// population block, ZonePopulation.h) and TU64 (the zones and their enumerator,
// SystemZoneEnumerator.h) that fill its zones, and its jump gates and trade lanes (TradeLane.h),
// are in their own headers; this one includes SystemZoneEnumerator.h and TradeLane.h for the
// members that hold them. The code is in SystemInfo.cpp,
// SystemInfoTradeLanes.cpp and SystemZoneEnumerator.cpp.
//
// Retail: Content.dll, TU58.

#pragma once

#include "Common/FLIDMaker.h"      // ID_String
#include "Common/INIReader.h"     // Vector
#include "Server/Pub.h"  // pub::System::ZoneEnumerator
#include "X86Math/X86Math.h"        // Matrix
#include "Encounters/PatrolPath.h"    // PatrolPath (CSystemInfo +0x50)
#include "NPCs/SolarNpc.h"      // CSolarNpc (CSystemInfo +0x88)
#include "Encounters/EncounterParameters.h" // ZoneEncounter (zone +0x38), EncounterParameters (+0x120)
#include "SystemZoneEnumerator.h"   // SystemZone (CSystemInfo +0x60)
#include "TradeLane.h"              // TradeLane, SystemJump (CSystemInfo +0xe8, +0x10c)

#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INIReader;
class CContentNpcShip;              // ContentNpcShip.h (TU43)
class CContentPlayerShip;           // ContentPlayerState.h (TU46)
struct CContentNpcShipParams;       // ContentNpcShip.h (TU43)
struct SpawnRequest;               // SpacePop.h (the SpacePop population request)
struct CSystemInfo;
struct SystemZone;
struct ZonePathLabel;

// ---------------------------------------------------------------------------------------
// TU58 -- m_SystemInfo.
// ---------------------------------------------------------------------------------------

// TU53 FUN_06f611a0 (cdecl): squared distance from Point to the segment Start-End;
// OutClosest receives the nearest point of the segment. Lives here because the trade-lane
// queries of m_SystemInfo need it; SpaceSupport calls this one too.
// Retail returns the x87 value (float10); double keeps the extended compare of the callers.
double __cdecl DistanceSquaredToSegment(Vector const* point, Vector const* start,
                                        Vector const* end, Vector* outClosest);

// TU53 FUN_06f672d0 (cdecl; callers in TU58): true when Point is no farther than
// *MaxDistance from the viewer and inside the cone of full angle *ConeAngle degrees around
// the viewer's -z axis (the third orientation column, negated). Both lengths use the
// 0x5f3759df reciprocal square root with one Newton step, as retail does. Lives here with
// its only callers.
bool __cdecl IsPointInViewCone(Vector const* point, SpaceObjPlacement const* viewer,
                               float const* maxDistance, float const* coneAngle);

// The weighted draw retail inlines over a range (TU58 FUN_06f782e0, BasePop FUN_06eb2ca0):
// the x87 sum of the weights is compared with 0 before its float store; 2^-15 is
// DAT_06fb4448. An empty range, a zero sum or no match give End, which the retail callers
// dereference as it is.
template <typename T, typename WeightFnType>
T* PickByWeight(T* begin, T* end, WeightFnType getWeight)
{
    double sum = 0.0;
    for (T* it = begin; it != end; ++it)
        sum += getWeight(*it);
    if (begin == end || sum == 0.0)
        return end;
    float const sumStored = (float)sum;
    float const target = (float)(
        (double)rand() * (1.0 / 32768.0) * (double)sumStored);
    double running = 0.0;
    for (T* it = begin; it != end; ++it)
    {
        running += getWeight(*it);
        if ((double)target <= running)
            return it;
    }
    return end;
}

// Mapped value of CSystemInfo +0xc8. The tree node is 0x20 bytes (links +0/+4/+8, a
// 16-byte value_type at +0xc, colour +0x1c, isnil +0x1d); the value_type is copied as four
// dwords by FUN_06f6a670 (copy FUN_06f7a9f0) and has no destructor (FUN_06f79600 frees the
// nodes only). No retail code inserts into, looks up or iterates this map (only the ctor,
// dtor, copy ctor and the pair<id, CSystemInfo> copy FUN_06f2f320 touch it), so the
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
struct CSystemInfo : public CCommReferrable
{
private:
    unsigned int m_SystemID;                          // +0x48
    int m_LoadCount = 0;                              // +0x4c FUN_06f74ae0 / FUN_06f75840
    // +0x50: the zone paths, one per path_label (FUN_06f76380); FUN_06f75840 keeps them.
    std::vector<PatrolPath> m_Paths;
    std::vector<SystemZone> m_Zones;                 // +0x60
    std::map<unsigned int, SystemZone*> m_ZoneByID;  // +0x70 points into Zones
    unsigned int m_LocalFaction = 0;                  // +0x84 [System] local_faction
    // +0x88: the solar NPCs of the system's [Object] sections, only filled by the full
    // load (FUN_06f748a0) and emptied by the full unload (FUN_06f75bc0).
    std::vector<CSolarNpc> m_SolarNpcs;
    // +0x98: space object ids the mission scripts created in this system (FUN_06f743e0,
    // callers TU38 and TU61); FUN_06f74620 drops one (and frees its vibe), FUN_06f746f0 /
    // FUN_06f72a80 destroy them all.
    std::vector<unsigned int> m_MissionObjects;
    // +0xa8: ids flagged by FUN_06f745a0 (the vignette machine's shutdown); dropped together
    // with +0x98, and destroyed away from players by DestroyFlaggedObjectsAwayFromPlayers.
    std::vector<unsigned int> m_DeferredDestroyObjects;
    // +0xb8: the player states in the system, added uniquely by FUN_06f72a20; searched
    // through the player's ship (+0x10) by FUN_06f73930 / FUN_06f73a40.
    std::vector<CContentPlayerState*> m_Players;
    // +0xc8: a map only ever constructed (FUN_06f2e290), copied (FUN_06f7a9f0) and destroyed
    // (FUN_06f79600); see FSystemInfoField0xc8Value.
    std::map<unsigned int, FSystemInfoField0xc8Value> Field_0xc8;
    // +0xdc: the space objects (NPC ships) of the system: FUN_06f74380 appends and sets
    // their system, FUN_06f74310 removes; node value = the object.
    std::list<CContentSpaceObj*> m_SpaceObjs;
    std::vector<TradeLane> m_TradeLanes;             // +0xe8 FUN_06f76b10 / FUN_06f77090
    // +0xf8: ring id -> its lane in m_TradeLanes (FUN_06f77090; read by FUN_06f77b40 /
    // FUN_06f77bd0 / FUN_06f77e00).
    std::map<unsigned int, TradeLane*> m_TradeLaneByRing;
    std::vector<SystemJump> m_Jumps;                 // +0x10c
    bool m_RpopSolarDetection = true;                // +0x11c
    // +0x120: only non-null while an encounter load runs (FUN_06f74ae0 creates it and
    // deletes it with every value after the zones are read).
    std::map<unsigned int, EncounterParameters*>* m_EncounterParameters = nullptr;

public:
    // FUN_06f721c0.
    explicit CSystemInfo(unsigned int const* inSystemID);

    unsigned int GetSystemID() const { return m_SystemID; }
    std::list<CContentSpaceObj*> const& GetSpaceObjs() const { return m_SpaceObjs; }
    std::vector<SystemJump> const& GetJumps() const { return m_Jumps; }

    // FUN_06f75830: LoadFromReader(nullptr, bLoadEncounters).
    void Load(bool loadEncounters);
    // FUN_06f74ae0: reference-counted; only the first call reads the system.
    void LoadFromReader(INIReader* reader, bool loadEncounters);
    // FUN_06f75840: the last release clears the jumps and the zones.
    void Unload();
    // FUN_06f748a0: [Object] sections -> m_SolarNpcs, [m_SystemInfo] rpop_solar_detection; ends
    // with Reader->reset().
    void LoadSolarNpcs(INIReader* reader);
    // FUN_06f75940: the full load (solar NPCs, then LoadFromReader with encounters). Caller
    // SpaceSupport.
    void LoadFull();
    // FUN_06f75bc0: the full unload. Caller SpaceSupport.
    void UnloadFull();

    // FUN_06f72a20: append Player unless it is already listed.
    void AddPlayer(CContentPlayerState* player);
    // FUN_06f72c30: drop Player from Players (when listed); in single player then
    // DestroyObjectsIfUnoccupied. Caller SpaceSupport.
    void RemovePlayer(CContentPlayerState* player);
    // FUN_06f72c90 (the argument is not read): in single player, DestroyObjectsIfUnoccupied.
    // Caller SpaceSupport.
    void OnPlayerChanged(CContentPlayerState* unused);
    // FUN_06f72a80: when no player of Players has a ship, destroys the space objects of
    // m_SpaceObjs (FUN_06f34670) and the mission objects.
    void DestroyObjectsIfUnoccupied();

    // FUN_06f743e0.
    void AddMissionObject(unsigned int spaceObjID);
    // FUN_06f74620: erase SpaceObjId from m_MissionObjects -- when it was there, its reputation
    // (pub::SpaceObj::GetRep) is freed on success -- then from m_DeferredDestroyObjects.
    void RemoveMissionObject(unsigned int spaceObjID);
    // FUN_06f745a0: bFlag adds SpaceObjId to m_DeferredDestroyObjects unless present, !bFlag
    // erases it.
    void SetObjectFlag(unsigned int spaceObjID, bool flag);
    // FUN_06f746e0. Caller TU56.
    std::vector<unsigned int>* GetMissionObjects();
    // FUN_06f746f0: destroys every id of a copy of m_MissionObjects (the RemoveMissionObject
    // body inlined). Caller TU38.
    void DestroyMissionObjects();
    // FUN_06f74380: append Object to m_SpaceObjs and set its system to this (FUN_06eb7090).
    // Callers TU43, TU53.
    void AddSpaceObj(CContentSpaceObj* object);
    // FUN_06f74310: unlink the first object with this space object id; deleted through its
    // virtual dtor when bDelete. Callers TU43, TU53.
    void RemoveSpaceObj(unsigned int spaceObjID, bool deleteFlag);
    // FUN_06f73930: the ship of the first player in Players whose ship has this space object
    // id, else the first object of m_SpaceObjs with it, else null.
    CContentSpaceObj* FindShip(unsigned int spaceObjID);
    // FUN_06f73a40: as FindShip; on a miss, the LAST solar NPC with this id (the loop over
    // m_SolarNpcs does not stop at a match), else null.
    CContentSpaceObj* FindShipOrSolar(unsigned int spaceObjID);
    // FUN_06f73990: the first object of m_SpaceObjs with this space object id, or null.
    CContentSpaceObj* FindSpaceObj(unsigned int spaceObjID);
    // FUN_06f739c0: the first object of m_SpaceObjs whose nickname (+0xd8) equals Nickname
    // (retail takes a TString), or null. Callers TU40.
    CContentSpaceObj* FindSpaceObjByNickname(char const* nickname);
    // FUN_06f72980: every object of m_SpaceObjs, every solar NPC and every player's ship gets
    // SendPendingComm(Arg1, Key, 1). Caller SpaceSupport.
    void SendPendingComms(unsigned int speakerID, unsigned int unused2, unsigned int key);

    // FUN_06f72dd0: true when the ship of a player of Players is within *Radius
    // of Point (squared distance <= Radius^2, compared against the float square); then
    // *OutDistanceSq = -1. Otherwise false and *OutDistanceSq = the smallest squared
    // distance to a player's ship (-1 when no player has a ship).
    bool IsPlayerShipNear(Vector const* point, float const* radius, float* outDistanceSq);
    // FUN_06f72ea0 (caller SpaceSupport): Out is cleared, then receives every player of
    // Players whose ship is within *Radius of Point.
    void FindPlayersNear(Vector const* point, float const* radius,
                         std::vector<CContentPlayerState*>* out);
    // FUN_06f730c0 (callers TU53): some player's ship sees Point (IsPointInViewCone with the
    // ship's placement).
    bool IsSeenByPlayerShip(Vector const* point, float const* maxDistance,
                            float const* coneAngle);
    // FUN_06f73130: some player's ship is in a trade lane (IsInTradeLane) and the end ring of
    // its lane run (TradeLaneEndRing, ship +0x124) is within *Radius of Point.
    bool IsNearPlayerTradeLaneEndRing(Vector const* point, float const* radius);
    // FUN_06f73210: some player's ship is in a trade lane and Point is within *Radius of the
    // segment from its entry ring (+0x120) to its end ring (+0x124).
    bool IsNearPlayerTradeLaneSegment(Vector const* point, float const* radius);
    // FUN_06f732e0: creates one NPC ship in this system from a copy of *Params
    // (System = this). Without a dock target: new CContentNpcShip, *OutShip = it (when
    // OutShip), appended to m_SpaceObjs, controller 0 gets message 0x1010 with the ship;
    // returns 0. With one (DockTarget & 0x3fffffff): the result of the dock launch queue
    // TU53 FUN_06f60340 (QueueDockLaunch, DockLaunchQueue.h).
    int CreateNpcShip(CContentNpcShipParams const* params, unsigned int dockTarget,
                      CContentNpcShip** outShip);
    // FUN_06f73810 (callers TU29, TU31, TU38, TU59, TU61): CreateNpcShip for every block of
    // ParamsList;
    // each created ship goes to OutShips (when both are non-null). A non-zero result of a
    // block owned by SpacePop (ControllerId == g_SpacePopControllerID) stops the loop and is
    // returned; otherwise 0.
    int CreateNpcShips(std::list<CContentNpcShipParams> const* paramsList,
                       unsigned int dockTarget, std::list<CContentNpcShip*>* outShips);
    // FUN_06f738c0 (caller TU38): the AddSpaceObj body inlined, then
    // pub::SpaceObj::JumpIn(ship, GateId) (result ignored).
    void AddJumpingInSpaceObj(CContentSpaceObj* object, unsigned int gateID);

    // FUN_06f73bb0 (callers TU46: true when the player's combat ends, false when it begins):
    // every object of m_SpaceObjs, taken as an NPC ship, gets SetCommMuted(!bEnabled).
    void SetNpcShipsCommEnabled(bool enabled);
    // FUN_06f73bf0 (x87 result): how fast Ship's remaining life (+0x1c8) runs down.
    // -1 when a player is close: a player ship within 2500, in single player one whose
    // 70 degree view cone reaches it within 4000, or a lane-travelling player ship's end ring
    // within 4000 / lane segment within 2500 of it; also -1 when the ship itself is in a
    // trade lane. Otherwise min(15, (distance to the nearest player ship - 2500) * 0.01 + 1),
    // 15 when that distance is at most 2500 or no player has a ship.
    double GetNpcShipLifeRate(CContentNpcShip* ship);
    // FUN_06f73dd0 (the argument is not read; caller SpaceSupport passes the tick
    // DAT_06fce770): the ids of m_DeferredDestroyObjects with no player ship within 10000 are
    // destroyed (DESTROY_VANISH) and removed (the RemoveMissionObject body inlined).
    void DestroyFlaggedObjectsAwayFromPlayers(float unused);
    // FUN_06f73fa0 (caller SpaceSupport with the tick DAT_06fce770): runs
    // down the remaining life of the NPC ships of m_SpaceObjs and destroys the expired ones
    // (whole formations at once) that no player targets.
    void UpdateNpcShipLives(float deltaTime);

    // FUN_06f78ef0: *Out = a copy of (*m_EncounterParameters)[Id] (copy FUN_06f79100; retail
    // reads the map's head node for an unknown id). Caller: the zone "encounter" key (TU30).
    void GetEncounterParameters(unsigned int id, EncounterParameters* out);

    // FUN_06f72cb0: the zone with this id, or null.
    SystemZone* FindZone(unsigned int zoneID);
    // FUN_06f72d10: of the zones containing Position, the one with the smallest radius, or
    // null.
    SystemZone* FindSmallestZoneAt(Vector const* position);

    // FUN_06f76380: sorts the zones' path labels, builds one PatrolPath per label
    // (emptying Labels), points each zone at its path and registers the system's objects
    // near the paths. Returns the path count.
    int BuildPatrolPaths(std::vector<ZonePathLabel>* labels);

    // FUN_06f767c0: &m_TradeLanes.
    std::vector<TradeLane>* GetTradeLanes();
    // FUN_06f767d0: Out = the lanes whose start-end segment passes closer than
    // Radius to Position (every lane when Radius == -1), each once.
    void FindTradeLanesNear(Vector const* position, float radius,
                            std::vector<TradeLane*>* out);
    // FUN_06f76970: as FindTradeLanesNear, but Out receives copies of the lanes'
    // ring lists, unique by their first ring.
    void FindTradeLaneRingListsNear(Vector const* position, float radius,
                                    std::vector<std::vector<TradeLaneRing>>* out);
    // FUN_06f77e00 (callers GameSupport, SpacePop, TU53): *OutLane = the lane of the ring
    // *RingId (m_TradeLaneByRing), true; null and false when the ring is unknown.
    bool FindTradeLaneByRing(unsigned int const* ringID, TradeLane** outLane);
    // FUN_06f77bd0 (callers the TU37 goto guide): *OutRings = the rings of the lane of the
    // ring *RingId (m_TradeLaneByRing), true; false (OutRings untouched) when the ring is unknown.
    bool GetTradeLaneRingsByRing(unsigned int const* ringID,
                                 std::vector<TradeLaneRing>* outRings);
    // FUN_06f76b10: rebuilds m_TradeLanes from the loader's ring map by following prev_ring /
    // next_ring; empties Rings. Returns the lane count.
    int BuildTradeLanes(std::map<unsigned int, TradeLaneRingInfo>* rings);
    // FUN_06f77090 (caller LoadFull): m_TradeLanes rebuilt from the live trade lane
    // rings of the system (ScanObjects type 0x80, chained with GetTradelaneNextAndPrev);
    // then every ring enters m_TradeLaneByRing (the map is not cleared first) and gets its
    // attack candidates (FUN_06f778e0); each lane's maxWeight = the largest candidate
    // weight. Returns the lane count.
    int RebuildTradeLanes();
    // FUN_06f778e0 (Ring is not read): the patrol zones at / near Position
    // (CollectSpacePopZones) whose faction population is partly hostile to *Affiliation and
    // whose tradelane_attack is positive go to Out->Candidates with that weight.
    void CollectRingCandidates(TradeLaneRing const* ring, Vector const* position,
                               unsigned int const* affiliation, TradeLaneRingCandidates* out);
    // FUN_06f782e0 (callers SpacePop msg 0x16): a player ship
    // (PlayerShip) entered *Lane at ring EntryIndex travelling *Direction (1 / -1). Unless the
    // player's flags hold 8, at most every 180 s and with the lane's maxWeight as chance, a ring
    // ahead (beyond the next one) with no player ship within 5000 is drawn by weight, then one
    // of its attack zones, then an encounter of that zone with factions hostile to the ring's
    // owner: a "TLParams" random encounter of that encounter's first formation is spawned at
    // the ring (Spawn(false)). No destroyed ring (relative health 0) may be on the lane.
    void SpawnTradeLaneAttack(CContentPlayerShip* playerShip, int const* direction,
                              int entryIndex, TradeLane** lane);
    // FUN_06f78110 (callers GameSupport msg 0x16): *ShipId joins
    // the forwardShips (*Direction == 1) or backwardShips of the lane of ring *RingId. Retail
    // reads the map's head node for an unknown ring.
    void AddTradeLaneShip(unsigned int const* ringID, int const* direction,
                          unsigned int const* shipID);
    // FUN_06f78dd0 (callers GameSupport msg 0x17, SpaceSupport):
    // *ShipId leaves the lane of ring *RingId (every lane when *RingId is 0): the first match
    // in forwardShips (lastForwardLeaveTime = now), and -- until some lane matched -- in
    // backwardShips (lastBackwardLeaveTime = now).
    void RemoveTradeLaneShip(unsigned int const* shipID, unsigned int const* ringID);
    // FUN_06f78ee0.
    std::vector<CContentPlayerState*>* GetPlayers();

    // FUN_06f72930: one-line comm through SendSpaceComm (TextCount 1, PermutationIds 0,
    // interrupt). Returns pub::SpaceObj::SendComm's result.
    int SendComm(unsigned int senderID, unsigned int targetID, unsigned int textID,
                 unsigned int voiceID, unsigned int captionIDs, Costume const* commCostume,
                 float duration);

    // FUN_06f73ac0 (callers the TU40 directives, TU21, TU27): the space object id a mission name
    // stands for. Empty -> 0; "Player" -> the ship of the player whose live mission is
    // ControllerId (FindContentPlayerStateByLiveMission), else in single player the first
    // player's ship; else the first m_SpaceObjs entry with this nickname; else
    // pub::GetNicknameId(name) when IsSpaceObjTypeSet accepts it, 0 otherwise.
    unsigned int FindObjectIDByName(FixedString<0x30> const* name, unsigned int controllerID);

    // --- Spawn placement helpers (for TU53 SpawnPlacement.cpp) ---
    // FUN_06f72380 (caller FUN_06f724f0): Out gets every object of the system
    // within Range of *Position (ScanObjects, 32 at most, type *TypeMask) that is not
    // *ExcludeId, not a gate locked for NPCs, a dock target ships of ClassIds could use
    // (CanUseDockTarget with ShipId 0) and -- unless its type has a bit of 0xc40 -- a base of
    // the group (*ShipRep, or *Group when it is -1) whose docking target is set. Returns
    // Out's size.
    int CollectDockTargets(std::vector<unsigned int> const* classIDs, int const* shipRep,
                           unsigned int const* group, unsigned int const* excludeID,
                           Vector const* position, float range, unsigned int const* typeMask,
                           std::vector<unsigned int>* out);
    // FUN_06f724f0 (callers TU53 FUN_06f65900, FUN_06f63cc0): a random one of
    // CollectDockTargets, 0 when there is none.
    unsigned int PickDockTarget(std::vector<unsigned int> const* classIDs, int const* shipRep,
                                unsigned int const* group, unsigned int const* excludeID,
                                Vector const* position, float range,
                                unsigned int const* typeMask);
    // FUN_06f725c0 (caller TU53 FUN_06f63cc0): as PickDockTarget over the
    // objects of Path's points First..Last (PatrolPath::FindObjectsInRange with *TypeMask),
    // each farther than MinDistance (compared with the squared distance) from *ExcludeId's
    // position, without the docking-target test; 0 when there is none.
    unsigned int PickPathDockTarget(std::vector<unsigned int> const* classIDs,
                                    int const* shipRep, unsigned int const* group,
                                    unsigned int const* excludeID, PatrolPath* path,
                                    int first, int last, float minDistance,
                                    unsigned int const* typeMask);
    // FUN_06f77b40 (caller TU53 FUN_06f63cc0): 0 when either ring id is 0; else 1
    // when *SecondRing is the ring right after *FirstRing on *FirstRing's lane, -1 otherwise.
    // Retail dereferences the null lane of an unknown ring.
    int GetTradeLaneRingOrder(unsigned int const* firstRing, unsigned int const* secondRing);
    // FUN_06f77e70 (caller TU53 FUN_06f62f50): *OutDistance = the distance from
    // *Position to the nearest ship travelling ring *RingId's lane in *Direction (1 forward),
    // negative when *Position lies behind it along the lane's z axis; false (untouched) when
    // no ship travels that way.
    bool GetLaneShipDistance(int const* direction, unsigned int const* ringID,
                             Vector const* position, float* outDistance);
    // FUN_06f78070 (x87 result; caller TU53 FUN_06f62f50): the game time since a
    // ship last left ring *RingId's lane in *Direction, -1 when none has.
    double GetTimeSinceLaneLeave(int const* direction, unsigned int const* ringID);
};

// TU53 FUN_06f60dd0 (cdecl, 11 args): forwards to pub::SpaceObj::SendComm. The first
// argument (the caller's m_SystemInfo) is not read. Lives here with the m_SystemInfo wrapper;
// SpaceSupport calls this one too.
int __cdecl SendSpaceComm(void const* unused, unsigned int senderID, unsigned int targetID,
                          unsigned int* textIDs, int const* textCount, unsigned int voiceID,
                          unsigned int captionIDs, Costume const* commCostume, unsigned int permutationIDs,
                          float duration, bool interrupt);

// DAT_06fd3a5c: static init LAB_06f75ee0, atexit FUN_06f75f10.
extern std::map<unsigned int, CSystemInfo> g_SystemInfos;

std::map<unsigned int, CSystemInfo>* __cdecl GetSystemInfos();     // FUN_06f75f20
CSystemInfo* __cdecl FindSystemInfo(unsigned int const* systemID);  // FUN_06f75f30
void __cdecl BuildSystemInfos();                                    // FUN_06f75f80
void __cdecl ClearSystemInfos();                                    // FUN_06f76140
void __cdecl LoadDynSysInfo(INIReader* reader);                    // FUN_06f76200
void __cdecl VisitSystemInfos();                                    // FUN_06f76350
