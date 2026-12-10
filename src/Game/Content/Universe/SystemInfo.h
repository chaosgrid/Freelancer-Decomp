// The per-system information table: for each system its zones, trade lanes, solar NPCs, paths,
// players and space objects.
//
// CSystemInfo (g_SystemInfos, map<system id, CSystemInfo>). The zone population block
// (ZonePopulation.h), the zones and their enumerator (SystemZoneEnumerator.h) that fill its
// zones, and its jump gates and trade lanes (TradeLane.h) are in their own headers; this one
// includes SystemZoneEnumerator.h and TradeLane.h for the members that hold them. The code is
// in SystemInfo.cpp, SystemInfoTradeLanes.cpp and SystemZoneEnumerator.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"
#include "Encounters/PatrolPath.h"
#include "NPCs/SolarNpc.h"
#include "Encounters/EncounterParameters.h"
#include "SystemZoneEnumerator.h"
#include "TradeLane.h"

#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INIReader;
class CContentNpcShip;              // ContentNpcShip.h
class CContentPlayerShip;           // ContentPlayerState.h
struct CContentNpcShipParams;       // ContentNpcShip.h
struct SpawnRequest;               // SpacePop.h (the SpacePop population request)
struct CSystemInfo;
struct SystemZone;
struct ZonePathLabel;

// ---------------------------------------------------------------------------------------
// CSystemInfo.
// ---------------------------------------------------------------------------------------

// Squared distance from point to the segment start-end; outClosest receives the nearest point
// of the segment. Lives here because the trade-lane queries of CSystemInfo need it;
// SpaceSupport calls this one too. The original returns the unrounded x87 value; double keeps
// the extended-precision compare of the callers.
double __cdecl DistanceSquaredToSegment(Vector const* point, Vector const* start,
                                        Vector const* end, Vector* outClosest);

// True when point is no farther than *maxDistance from the viewer and inside the cone of full
// angle *coneAngle degrees around the viewer's -z axis (the third orientation column,
// negated). Both lengths use the 0x5f3759df reciprocal square root with one Newton step, as
// in the original. Lives here with its only callers.
bool __cdecl IsPointInViewCone(Vector const* point, SpaceObjPlacement const* viewer,
                               float const* maxDistance, float const* coneAngle);

// A weighted draw over a range: the x87 sum of the weights is compared
// with 0 before its float store, and rand() is scaled by 2^-15. An empty range, a zero sum or
// no match give end, which the callers dereference as it is, as in the original.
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

// The runtime information of one system: its zones, patrol paths, trade lanes, jumps, solar
// NPCs, players and space objects. Derives from CCommReferrable without overriding any of its
// functions.
struct CSystemInfo : public CCommReferrable
{
private:
    unsigned int m_SystemID;
    int m_LoadCount = 0;
    // The zone paths, one per path_label (BuildPatrolPaths); Unload keeps them.
    std::vector<PatrolPath> m_Paths;
    std::vector<SystemZone> m_Zones;
    std::map<unsigned int, SystemZone*> m_ZoneByID;  // points into m_Zones
    unsigned int m_LocalFaction = 0;                  // [System] local_faction
    // The solar NPCs of the system's [Object] sections, only filled by the full load
    // (LoadSolarNpcs) and emptied by the full unload (UnloadFull).
    std::vector<CSolarNpc> m_SolarNpcs;
    // Space object ids the mission scripts created in this system (AddMissionObject);
    // RemoveMissionObject drops one (and frees its reputation), DestroyMissionObjects /
    // DestroyObjectsIfUnoccupied destroy them all.
    std::vector<unsigned int> m_MissionObjects;
    // Ids flagged by SetObjectFlag (the vignette machine's shutdown); dropped together with
    // m_MissionObjects, and destroyed away from players by DestroyFlaggedObjectsAwayFromPlayers.
    std::vector<unsigned int> m_DeferredDestroyObjects;
    // The player states in the system, added uniquely by AddPlayer; searched through the
    // player's ship by FindShip / FindShipOrSolar.
    std::vector<CContentPlayerState*> m_Players;
    // The original has a std::map here that is only constructed, copied and destroyed;
    // nothing inserts into or reads it.
    // The space objects (NPC ships) of the system: AddSpaceObj appends and sets their system,
    // RemoveSpaceObj removes.
    std::list<CContentSpaceObj*> m_SpaceObjs;
    std::vector<TradeLane> m_TradeLanes;
    // Ring id -> its lane in m_TradeLanes (RebuildTradeLanes; read by GetTradeLaneRingOrder /
    // GetTradeLaneRingsByRing / FindTradeLaneByRing).
    std::map<unsigned int, TradeLane*> m_TradeLaneByRing;
    std::vector<SystemJump> m_Jumps;
    bool m_RpopSolarDetection = true;
    // Only non-null while an encounter load runs (LoadFromReader creates it and deletes it
    // with every value after the zones are read).
    std::map<unsigned int, EncounterParameters*>* m_EncounterParameters = nullptr;

public:
    explicit CSystemInfo(unsigned int const* inSystemID);

    unsigned int GetSystemID() const { return m_SystemID; }
    std::list<CContentSpaceObj*> const& GetSpaceObjs() const { return m_SpaceObjs; }
    std::vector<SystemJump> const& GetJumps() const { return m_Jumps; }

    // LoadFromReader(nullptr, loadEncounters).
    void Load(bool loadEncounters);
    // Reference-counted; only the first call reads the system.
    void LoadFromReader(INIReader* reader, bool loadEncounters);
    // The last release clears the jumps and the zones.
    void Unload();
    // [Object] sections -> m_SolarNpcs, [SystemInfo] rpop_solar_detection; ends
    // with reader->Reset().
    void LoadSolarNpcs(INIReader* reader);
    // The full load (solar NPCs, then LoadFromReader with encounters). Caller
    // SpaceSupport.
    void LoadFull();
    // The full unload. Caller SpaceSupport.
    void UnloadFull();

    // Append player unless it is already listed.
    void AddPlayer(CContentPlayerState* player);
    // Drop player from m_Players (when listed); in single player then
    // DestroyObjectsIfUnoccupied. Caller SpaceSupport.
    void RemovePlayer(CContentPlayerState* player);
    // The argument is not read: in single player, DestroyObjectsIfUnoccupied.
    // Caller SpaceSupport.
    void OnPlayerChanged(CContentPlayerState* unused);
    // When no player of m_Players has a ship, destroys the space objects of m_SpaceObjs and
    // the mission objects.
    void DestroyObjectsIfUnoccupied();

    void AddMissionObject(unsigned int spaceObjID);
    // Erase spaceObjID from m_MissionObjects -- when it was there, its reputation
    // (pub::SpaceObj::GetRep) is freed on success -- then from m_DeferredDestroyObjects.
    void RemoveMissionObject(unsigned int spaceObjID);
    // flag adds spaceObjID to m_DeferredDestroyObjects unless present, !flag
    // erases it.
    void SetObjectFlag(unsigned int spaceObjID, bool flag);
    std::vector<unsigned int>* GetMissionObjects();
    // Destroys every id of a copy of m_MissionObjects and removes it with
    // RemoveMissionObject.
    void DestroyMissionObjects();
    // Append object to m_SpaceObjs and set its system to this.
    void AddSpaceObj(CContentSpaceObj* object);
    // Unlink the first object with this space object id; deleted through its
    // virtual destructor when deleteFlag.
    void RemoveSpaceObj(unsigned int spaceObjID, bool deleteFlag);
    // The ship of the first player in m_Players whose ship has this space object
    // id, else the first object of m_SpaceObjs with it, else null.
    CContentSpaceObj* FindShip(unsigned int spaceObjID);
    // As FindShip; on a miss, the LAST solar NPC with this id (the loop over
    // m_SolarNpcs does not stop at a match), else null.
    CContentSpaceObj* FindShipOrSolar(unsigned int spaceObjID);
    // The first object of m_SpaceObjs with this space object id, or null.
    CContentSpaceObj* FindSpaceObj(unsigned int spaceObjID);
    // The first object of m_SpaceObjs whose nickname equals nickname, or null.
    CContentSpaceObj* FindSpaceObjByNickname(char const* nickname);
    // Every object of m_SpaceObjs, every solar NPC and every player's ship gets
    // SendPendingComm(speakerID, key, 1). Caller SpaceSupport.
    void SendPendingComms(unsigned int speakerID, unsigned int unused2, unsigned int key);

    // True when the ship of a player of m_Players is within *radius
    // of point (squared distance <= radius^2, compared against the float square); then
    // *outDistanceSq = -1. Otherwise false and *outDistanceSq = the smallest squared
    // distance to a player's ship (-1 when no player has a ship).
    bool IsPlayerShipNear(Vector const* point, float const* radius, float* outDistanceSq);
    // Caller SpaceSupport: out is cleared, then receives every player of m_Players whose ship
    // is within *radius of point.
    void FindPlayersNear(Vector const* point, float const* radius,
                         std::vector<CContentPlayerState*>* out);
    // Some player's ship sees point (IsPointInViewCone with the ship's placement).
    bool IsSeenByPlayerShip(Vector const* point, float const* maxDistance,
                            float const* coneAngle);
    // Some player's ship is in a trade lane (IsInTradeLane) and the end ring of
    // its lane run (GetTradeLaneRings) is within *radius of point.
    bool IsNearPlayerTradeLaneEndRing(Vector const* point, float const* radius);
    // Some player's ship is in a trade lane and point is within *radius of the
    // segment from its entry ring to its end ring.
    bool IsNearPlayerTradeLaneSegment(Vector const* point, float const* radius);
    // Creates one NPC ship in this system from a copy of *params (System = this). Without a
    // dock target: new CContentNpcShip, *outShip = it (when outShip is set), appended to
    // m_SpaceObjs, controller 0 gets NPC_SHIP_CREATED with the ship; returns 0. With one
    // (dockTarget & ID_VALUE_MASK): the result of the dock launch queue (QueueDockLaunch,
    // DockLaunchQueue.h).
    int CreateNpcShip(CContentNpcShipParams const* params, unsigned int dockTarget,
                      CContentNpcShip** outShip);
    // CreateNpcShip for every block of paramsList; each created ship goes to outShips (when
    // both are non-null). A non-zero result of a block owned by SpacePop
    // (ControllerID == g_SpacePopControllerID) stops the loop and is returned; otherwise 0.
    int CreateNpcShips(std::list<CContentNpcShipParams> const* paramsList,
                       unsigned int dockTarget, std::list<CContentNpcShip*>* outShips);
    // The AddSpaceObj body, then pub::SpaceObj::JumpIn(ship, gateID) (result ignored).
    void AddJumpingInSpaceObj(CContentSpaceObj* object, unsigned int gateID);

    // Called by the player state with true when the player's combat ends, false when it
    // begins: every object of m_SpaceObjs, taken as an NPC ship, gets SetCommMuted(!enabled).
    void SetNpcShipsCommEnabled(bool enabled);
    // x87 result in the original: how fast ship's remaining life runs down.
    // -1 when a player is close: a player ship within 2500, in single player one whose
    // 70 degree view cone reaches it within 4000, or a lane-travelling player ship's end ring
    // within 4000 / lane segment within 2500 of it; also -1 when the ship itself is in a
    // trade lane. Otherwise min(15, (distance to the nearest player ship - 2500) * 0.01 + 1),
    // 15 when that distance is at most 2500 or no player has a ship.
    double GetNpcShipLifeRate(CContentNpcShip* ship);
    // The argument is not read (SpaceSupport passes the tick): the ids of
    // m_DeferredDestroyObjects with no player ship within 10000 are destroyed (DESTROY_VANISH)
    // and removed (RemoveMissionObject).
    void DestroyFlaggedObjectsAwayFromPlayers(float unused);
    // Caller SpaceSupport with the tick: runs down the remaining life of the NPC ships of
    // m_SpaceObjs and destroys the expired ones (whole formations at once) that no player
    // targets.
    void UpdateNpcShipLives(float deltaTime);

    // *out = a copy of (*m_EncounterParameters)[id], true; false (out untouched) for an id
    // with no [EncounterParameters]. Caller: the zone "encounter" key (ZonePopulation).
    bool GetEncounterParameters(unsigned int id, EncounterParameters* out);

    // The zone with this id, or null.
    SystemZone* FindZone(unsigned int zoneID);
    // Of the zones containing position, the one with the smallest radius, or
    // null.
    SystemZone* FindSmallestZoneAt(Vector const* position);

    // Sorts the zones' path labels, builds one PatrolPath per label (emptying labels), points
    // each zone at its path and registers the system's objects near the paths. Returns the
    // path count.
    int BuildPatrolPaths(std::vector<ZonePathLabel>* labels);

    // &m_TradeLanes.
    std::vector<TradeLane>* GetTradeLanes();
    // out = the lanes whose start-end segment passes closer than
    // radius to position (every lane when radius == -1), each once.
    void FindTradeLanesNear(Vector const* position, float radius,
                            std::vector<TradeLane*>* out);
    // As FindTradeLanesNear, but out receives copies of the lanes'
    // ring lists, unique by their first ring.
    void FindTradeLaneRingListsNear(Vector const* position, float radius,
                                    std::vector<std::vector<TradeLaneRing>>* out);
    // Callers GameSupport, SpacePop and the spawn code: *outLane = the lane of the ring
    // *ringID (m_TradeLaneByRing), true; null and false when the ring is unknown.
    bool FindTradeLaneByRing(unsigned int const* ringID, TradeLane** outLane);
    // Caller the goto guide: *outRings = the rings of the lane of the ring *ringID
    // (m_TradeLaneByRing), true; false (outRings untouched) when the ring is unknown.
    bool GetTradeLaneRingsByRing(unsigned int const* ringID,
                                 std::vector<TradeLaneRing>* outRings);
    // Rebuilds m_TradeLanes from the loader's ring map by following prev_ring /
    // next_ring; empties rings. Returns the lane count.
    int BuildTradeLanes(std::map<unsigned int, TradeLaneRingInfo>* rings);
    // Caller LoadFull: m_TradeLanes rebuilt from the live trade lane rings of the system
    // (ScanObjects with OBJ_TRADELANE_RING, chained with GetTradelaneNextAndPrev); then every
    // ring enters m_TradeLaneByRing (emptied first, with the lanes) and gets its attack
    // candidates (CollectRingCandidates); each lane's MaxWeight = the largest candidate
    // weight. Returns the lane count.
    int RebuildTradeLanes();
    // ring is not read: the patrol zones at / near position (CollectSpacePopZones) whose
    // faction population is partly hostile to *affiliation and whose tradelane_attack is
    // positive go to out->Candidates with that weight.
    void CollectRingCandidates(TradeLaneRing const* ring, Vector const* position,
                               unsigned int const* affiliation, TradeLaneRingCandidates* out);
    // Caller SpacePop msg 0x16: a player ship (playerShip) entered *lane at ring entryIndex
    // travelling *direction (1 / -1). Unless the player's flags hold
    // PLAYER_FLAG_MISSION_DEST_SYSTEM, at most every 180 s and with the lane's MaxWeight as
    // chance, a ring ahead (beyond the next one) with no player ship within 5000 is drawn by
    // weight, then one of its attack zones, then an encounter of that zone with factions
    // hostile to the ring's owner: a "TLParams" random encounter of that encounter's first
    // formation is spawned at the ring (Spawn(false)). No destroyed ring (relative health 0)
    // may be on the lane.
    void SpawnTradeLaneAttack(CContentPlayerShip* playerShip, int const* direction,
                              int entryIndex, TradeLane** lane);
    // Caller GameSupport msg 0x16: *shipID joins the ForwardShips (*direction == 1) or
    // BackwardShips of the lane of ring *ringID. The original reads the map's head node for
    // an unknown ring.
    void AddTradeLaneShip(unsigned int const* ringID, int const* direction,
                          unsigned int const* shipID);
    // Callers GameSupport msg 0x17, SpaceSupport: *shipID leaves the lane of ring *ringID
    // (every lane when *ringID is 0): the first match in ForwardShips
    // (LastForwardLeaveTime = now), and -- until some lane matched -- in BackwardShips
    // (LastBackwardLeaveTime = now).
    void RemoveTradeLaneShip(unsigned int const* shipID, unsigned int const* ringID);
    std::vector<CContentPlayerState*>* GetPlayers();

    // One-line comm through SendSpaceComm (textCount 1, permutationIDs 0,
    // interrupt). Returns pub::SpaceObj::SendComm's result.
    int SendComm(unsigned int senderID, unsigned int targetID, unsigned int textID,
                 unsigned int voiceID, unsigned int captionIDs, Costume const* commCostume,
                 float duration);

    // Callers the mission directives and others: the space object id a mission name stands
    // for. Empty -> 0; "Player" -> the ship of the player whose live mission is controllerID
    // (FindContentPlayerStateByLiveMission), else in single player the first player's ship;
    // else the first m_SpaceObjs entry with this nickname; else pub::GetNicknameID(name) when
    // IsSpaceObjTypeSet accepts it, 0 otherwise.
    unsigned int FindObjectIDByName(FixedString<0x30> const* name, unsigned int controllerID);

    // --- Spawn placement helpers (for SpawnPlacement.cpp) ---
    // Caller PickDockTarget: out gets every object of the system within range of *position
    // (ScanObjects, 32 at most, type *typeMask) that is not *excludeID, not a gate locked for
    // NPCs, a dock target ships of classIDs could use (CanUseDockTarget with ship id 0) and --
    // unless its type has OBJ_JUMP_GATE, OBJ_AIRLOCK_GATE or OBJ_JUMP_HOLE -- a base of the
    // group (*shipRep, or *group when it is -1) whose docking target is set. Returns out's
    // size.
    int CollectDockTargets(std::vector<unsigned int> const* classIDs, int const* shipRep,
                           unsigned int const* group, unsigned int const* excludeID,
                           Vector const* position, float range, unsigned int const* typeMask,
                           std::vector<unsigned int>* out);
    // A random one of CollectDockTargets, 0 when there is none.
    unsigned int PickDockTarget(std::vector<unsigned int> const* classIDs, int const* shipRep,
                                unsigned int const* group, unsigned int const* excludeID,
                                Vector const* position, float range,
                                unsigned int const* typeMask);
    // As PickDockTarget over the objects of path's points first..last
    // (PatrolPath::FindObjectsInRange with *typeMask), each farther than minDistance
    // (compared with the squared distance) from *excludeID's position, without the
    // docking-target test; 0 when there is none.
    unsigned int PickPathDockTarget(std::vector<unsigned int> const* classIDs,
                                    int const* shipRep, unsigned int const* group,
                                    unsigned int const* excludeID, PatrolPath* path,
                                    int first, int last, float minDistance,
                                    unsigned int const* typeMask);
    // 0 when either ring id is 0; else 1 when *secondRing is the ring right after *firstRing
    // on *firstRing's lane, -1 otherwise. An unknown ring dereferences a null lane, as in the
    // original.
    int GetTradeLaneRingOrder(unsigned int const* firstRing, unsigned int const* secondRing);
    // *outDistance = the distance from *position to the nearest ship travelling ring
    // *ringID's lane in *direction (1 forward), negative when *position lies behind it along
    // the lane's z axis; false (untouched) when no ship travels that way.
    bool GetLaneShipDistance(int const* direction, unsigned int const* ringID,
                             Vector const* position, float* outDistance);
    // x87 result in the original: the game time since a ship last left ring *ringID's lane
    // in *direction, -1 when none has.
    double GetTimeSinceLaneLeave(int const* direction, unsigned int const* ringID);
};

// Forwards to pub::SpaceObj::SendComm. The first argument (the caller's CSystemInfo) is not
// read. Lives here with the CSystemInfo wrapper; SpaceSupport calls this one too.
int __cdecl SendSpaceComm(void const* unused, unsigned int senderID, unsigned int targetID,
                          unsigned int* textIDs, int const* textCount, unsigned int voiceID,
                          unsigned int captionIDs, Costume const* commCostume, unsigned int permutationIDs,
                          float duration, bool interrupt);

extern std::map<unsigned int, CSystemInfo> g_SystemInfos;

std::map<unsigned int, CSystemInfo>* __cdecl GetSystemInfos();
CSystemInfo* __cdecl FindSystemInfo(unsigned int const* systemID);
void __cdecl BuildSystemInfos();
void __cdecl ClearSystemInfos();
void __cdecl LoadDynSysInfo(INIReader* reader);
void __cdecl VisitSystemInfos();
