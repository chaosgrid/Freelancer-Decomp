// Declarations of the client trade lane ring runtime: the per-ring-side record and the entry
// points that start, stop and tick a ship on a lane.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp.

#pragma once

#include "Space/Objects/GameObj.h"
#include "X86Math/X86Math.h"

#include <cstddef>

struct GoTradelaneInfo;

// World rings are ordinary CSolar objects (CSolar::IsLaneRing). For every (ring gameobj, lane
// side) pair a ship is travelling through, the client keeps one TradeLaneRingRuntime: the ids of
// the ships on it, a watcher on the ring gameobj, a glow fade and the ring's own
// "tl_ring_active" effect. Live nodes sit on one list, dead ones on a free list (both {head,
// tail, count}, linked through LiveNext / LivePrev).
//
// A ship on a lane keeps its current node (TradeLaneRing), two effect companions
// (TradeLaneShipCompanion, the ship's lane effects, and TradeLaneTunnelCompanion, the player's
// tunnel effect) and two flag bytes. The effects come from the ring solar's TradeLane equipment
// companion (CliArch.cpp CCliTradeLaneArchetype): the tl_player_* / tl_ship_* / tl_ring_*
// effect ids and the timings SecsBeforeEnter/Exit/Splash.
//
// The TLR joint spin and the HpRightLane / HpLeftLane tube effects of the ring itself live in
// ClientEquipFX.cpp (CCliTradeLaneEquipFX).

// A node of a ring's ship id list.
struct TlShipListNode
{
    TlShipListNode* Next;
    TlShipListNode* Prev;
    unsigned ShipID;
};

// The client record for one (ring gameobj, lane side) pair; see above.
struct TradeLaneRingRuntime
{
    TradeLaneRingRuntime* LiveNext; // live / free list link
    TradeLaneRingRuntime* LivePrev;
    // A list of ship ids. Side is its allocator byte in the original (the constructor stores the
    // side argument there; nothing reads it), ShipListSentinel the head node, ShipListCount the
    // size.
    unsigned char Side;
    TlShipListNode* ShipListSentinel;
    int ShipListCount;
    BaseWatcher RingWatcher;         // the ring gameobj's watchable
    unsigned char SideKey;           // lane side; the live list is keyed on (gameobj, side)
    // 1 when the node is made or reused (FindOrCreate); TradeLaneSolarLaneSwitch stores "no ship
    // is using the lane" in it. The ring's tl_ring_active effect is only (re)started while it is
    // set.
    unsigned char Active;
    // The glow fade block InitGlow / SetGlowRange / UpdateGlow run on.
    float GlowMax;                   // the larger of ActivationStart / ActivationEnd
    float GlowMin;                   // the smaller
    float GlowScale;                 // the current value; InitGlow sets 1.0f, FindOrCreate 0
    float GlowParam;                 // the fade rate (per second)
    // The ring's tl_ring_active effect.
    EffectCompanion Companion;

private:
    // The current glow to 1.0f.
    void InitGlow();
    // Max / min of a and b (a > b keeps a as the max, anything else -- NaN included -- b), the
    // rate param when above 0, else 0.
    void SetGlowRange(float param, float a, float b);
    // The glow moves towards its target at GlowParam per second: 0 with no ship probe or the
    // probe outside GlowMax, 1 inside GlowMin, a linear ramp in between.
    float UpdateGlow(float dt, Vector const* probeA, Vector const* probeB);
    // The companion's particle, when there is one, gets SetIntensity with the glow.
    void NotifyGlowScale(float glow);

public:

    // Appends a ship id at the list's tail.
    void PushShipID(unsigned shipID);
    // Erase: unlink, free, size - 1.
    void EraseShipNode(TlShipListNode* node);
    // The find loop every leave path runs: the node holding shipID, or null.
    TlShipListNode* FindShipNode(unsigned shipID);
    // The watched ring gameobj, or null.
    CClientGameobj* GetRingGameobj() const;

    // The tail KeepAlive and TradeLaneRingSideCommand's leave path share: the glow probe at the
    // ring's lane hardpoint in world space; with a nearest ship, the ring's tl_ring_active
    // effect restarted at the lane hardpoint (CLI_EFFECT_FACTORY_C60, into Companion) when its
    // companion is no longer alive and the node is active; the glow updated against the nearest
    // ship's position; false when the node has no ship and the glow is at or below 0.001, else
    // the glow handed to the effect (NotifyGlowScale) and true.
    bool GlowTail(CClientGameobj* nearest, float dt);

    // The live node for (ringGameobj, side), or a new one (the free list first,
    // else operator new) when create; null for a solar that is not a lane ring.
    static TradeLaneRingRuntime* FindOrCreate(CClientGameobj* ringGameobj, unsigned char side,
                                              bool create);

    // The ship's tunnel and lane effects stopped, its flags and node pointer cleared (this is
    // not read).
    void ShipLeaveRingEffects(CClientGameobj* ship);
    // The travel effect, once.
    void PlayTravelEffect(CClientGameobj* ship);
    // Leaving the lane early: the exit or the disrupt effect.
    void PlayLeaveEffects(CClientGameobj* ship);
    // Puts the ship on this node.
    void AssignShipToRing(CClientGameobj* ship);
    // One pass over the node's ships; the nearest ship not riding the lane.
    CClientGameobj* UpdateShips();
    // False when the ring gameobj is gone; else the ship pass and the glow.
    bool KeepAlive(float dt);
    // The node emptied on its way to the free list.
    void Destroy();
    // The node's destructor, called before the node is freed.
    void Destruct();

private:
    // The enter effect, once.
    void PlayEnterEffect(CClientGameobj* ship);
    // The splash ahead of the next ring, once.
    void PlaySplashEffect(CClientGameobj* ship);
    // The exit effect, once.
    void PlayExitEffects(CClientGameobj* ship, bool announce);
    // The next ring of the lane in the node's direction, or null.
    CClientGameobj* NextRingGameobj();
};

// The HpRightLane (side != 0) / HpLeftLane position of the ring, cached on the first call for
// the process.
void TradeLaneRingLaneHardpoint(Vector* out, CClientGameobj* ringGameobj, unsigned char side);

// Identity orientation, translation as the position.
void TradeLaneRingMakeTranslationXform(Transform* out, Vector const* translation);

// The start tradelane command: the rings must be contiguous (else FDUMP,
// false); the ship moves onto the (entrance or exit, side) node.
bool TradeLaneStartCommand(CClientGameobj* entranceRing, CClientGameobj* exitRing,
                           CClientGameobj* ship, unsigned char sideByte);

// Per frame: a player ship that stopped using the lane leaves its node; then every live node
// runs KeepAlive and the ones it rejects go to the free list.
void TradeLaneDetachTick(float dt);

// The ship leaves its node (exit or disrupt effect when it was riding the lane). The entry the
// stop-tradelane paths call (TradeLaneIClientStopTradelane and the CShip client's stop).
void TradeLaneShipStop(CClientGameobj* ship);

// The star system unload: live nodes to the free list with their ships detached, then
// free-list nodes destroyed (Destruct) and freed.
void TradeLaneShutdown();

// IClient GoTradelane: the player's behavior manager hears the trade lane event, then the ship
// uses the lane and TradeLaneStartCommand(ring1, ring2, ship, info->MidLane).
void TradeLaneIClientGoTradelane(GoTradelaneInfo const* info);

// IClient StopTradelane: the trade lane event (leaving) to the player's behavior manager, then
// UseTradelane(false) and TradeLaneShipStop on the ship.
void TradeLaneIClientStopTradelane(unsigned shipID, unsigned entranceID);

// After CShip::GoTradelane succeeds: TradeLaneStartCommand(ringA, ringB, ship, 0).
bool TradeLaneShipGoHandler(CClientGameobj* ship, CClientGameobj* ringA,
                            CClientGameobj* ringB);

// A lane ring (de)activated for a ship: leave (activate false) or join
// the node of the ring's lane direction.
void TradeLaneRingSideCommand(CClientGameobj* ringGameobj, unsigned shipID, bool activate);

// IClient SPObjActivate: the object by objectID; a solar gets TradeLaneSolarActivate.
void TradeLaneSPObjActivate(unsigned objectID, bool activate, unsigned shipID);

// A lane ring solar's notify 0x11 (the event byte as shipLeft): its CCliTradeLaneEquipFX ship
// count steps -1 / +1, the lane effects follow, and both side nodes learn whether any ship still
// uses the lane. Returns 1 when none does; the caller stores it in
// CClientSolarGameobj::TradeLaneIdle. A ring without TradeLane equipment returns its current
// TradeLaneIdle (the original reads through a null wrapper there).
unsigned char TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, unsigned char shipLeft);
