// Declarations of the client trade lane ring runtime: the per-ring-side record and the entry
// points that start, stop and tick a ship on a lane.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp (0x005135b0..0x00516ae3).

#pragma once

#include "Space/Objects/GameObj.h"
#include "X86Math/X86Math.h"

#include <cstddef>

struct GoTradelaneInfo;

// World rings are ordinary CSolar objects (m_TypeBits bit 7 = CSolar::is_lane_ring). For every
// (ring gameobj, lane side) pair a ship is travelling through, the client keeps one
// TradeLaneRingRuntime (operator_new 0x40 in FUN_00515200): the ids of the ships on it, a watcher
// on the ring gameobj, a glow fade and the ring's own "tl_ring_active" effect. Live nodes sit on
// DAT_006751c0/c4/c8, dead ones on the free list DAT_006751b4/b8/bc (both {head, tail, count},
// linked through the node's first two dwords by FUN_00404d50 / FUN_00404d90).
//
// A ship on a lane keeps its current node at ship +0x160, two effect companions at +0x164 (the
// ship's lane effects) and +0x174 (the player's tunnel effect), and flag bytes at +0x184 /
// +0x185. The effects come from the ring solar's TradeLane equipment companion (CliEQTradeLane,
// CliArch.cpp CCliTradeLaneArchetype): the tl_player_* / tl_ship_* / tl_ring_* effect ids and the
// timings m_SecsBeforeEnter/Exit/Splash.
//
// The TLR joint spin and the HpRightLane / HpLeftLane tube effects of the ring itself live in
// ClientEquipFX.cpp (CCliTradeLaneEquipFX, FUN_00516af0 .. FUN_00516ea0).

// FUN_00515200 node -- sizeof 0x40.
// FUN_0042a7e0 list node -- {Next, Prev, ship id}, 0xc bytes.
struct TlShipListNode
{
    TlShipListNode* Next;
    TlShipListNode* Prev;
    unsigned ShipID;
};

// Retail size 0x40.
struct TradeLaneRingRuntime
{
private:
    TradeLaneRingRuntime* m_LiveNext; // +0x00  live / free list link (FUN_00404d50 / 00404d90)
    TradeLaneRingRuntime* m_LivePrev; // +0x04
    // +0x08..+0x13 -- a std::list<unsigned> of ship ids. +0x08 is its allocator byte (the new node
    // gets the Side argument's byte there; nothing reads it), +0x0c the head node
    // (FUN_0042a7e0, node {Next, Prev, Id}), +0x10 the size.
    unsigned char m_Side;              // +0x08
    TlShipListNode* m_ShipListSentinel; // +0x0c
    int m_ShipListCount;               // +0x10
    BaseWatcher m_RingWatcher;         // +0x14  the ring gameobj's Watchable (gameobj + 8)
    unsigned char m_SideKey;           // +0x1c  lane side; the live list is keyed on (gameobj, side)
    // +0x1d -- 1 when the node is made or reused (FUN_00515200); FUN_00516910 stores "no ship is
    // using the lane" in it. The ring's tl_ring_active effect is only (re)started while it is set.
    unsigned char m_Active;
    // +0x20 -- the glow fade block FUN_004fcbe0 / 004fcbf0 / 004fcc40 run on.
    float m_GlowMax;                   // +0x20  the larger of CliEQTradeLane +0xa4 / +0xa0
    float m_GlowMin;                   // +0x24  the smaller
    float m_GlowScale;                 // +0x28  the current value; 4fcbe0 sets 1.0f, 515200 0
    float m_GlowParam;                 // +0x2c  the fade rate (per second)
    // +0x30 -- an effect companion {arch, sound, particle, light} (FUN_005154a0): the ring's
    // tl_ring_active effect.
    EffectCompanion m_EffectCompanion; // +0x30

    // FUN_004fcbe0 (on ring + 0x20): the current glow to 1.0f.
    void InitGlow();
    // FUN_004fcbf0 (on ring + 0x20): max / min of A and B (A > B keeps A as
    // the max, anything else -- NaN included -- B), the rate Param when above 0, else 0.
    void SetGlowRange(float param, float a, float b);
    // FUN_004fcc40 (on ring + 0x20) -- the glow moves towards its target at
    // m_GlowParam per second: 0 with no ship probe or the probe outside m_GlowMax, 1 inside m_GlowMin,
    // a linear ramp in between.
    float UpdateGlow(float dt, Vector const* probeA, Vector const* probeB);
    // FUN_00514050 (on ring + 0x30): the companion's particle (+8), when there
    // is one, gets its own vtable slot +0x0c with the glow -- a tail JMP.
    void NotifyGlowScale(float glow);

public:
    TradeLaneRingRuntime* GetLiveNext() const { return m_LiveNext; }
    void SetLiveNext(TradeLaneRingRuntime* liveNext) { m_LiveNext = liveNext; }
    TradeLaneRingRuntime* GetLivePrev() const { return m_LivePrev; }
    void SetLivePrev(TradeLaneRingRuntime* livePrev) { m_LivePrev = livePrev; }
    TlShipListNode* GetShipListSentinel() const { return m_ShipListSentinel; }
    int GetShipListCount() const { return m_ShipListCount; }
    unsigned char GetSideKey() const { return m_SideKey; }
    void SetActive(unsigned char active) { m_Active = active; }
    EffectCompanion const& GetEffectCompanion() const { return m_EffectCompanion; }
    // The ring's tl_ring_active effect stopped and released.
    void StopRingEffect() { m_EffectCompanion.StopAndClear(); }

    // push_back, inlined twice in retail.
    void PushShipID(unsigned shipID);
    // FUN_00516f70 (erase) -- unlink, free (FUN_005b7e1d), size - 1.
    void EraseShipNode(TlShipListNode* node);
    // The find loop every leave path inlines: the node holding ShipId, or null.
    TlShipListNode* FindShipNode(unsigned shipID);
    // The watched ring gameobj, or null.
    CClientGameobj* GetRingGameobj() const;

    // The tail FUN_00513b40 and FUN_00516060's leave path share: the glow probe at the ring's
    // lane hardpoint in world space; with a nearest ship, the ring's tl_ring_active effect
    // restarted at the lane hardpoint (DAT_00674c60, into ring + 0x30) when its companion is no
    // longer alive and the node is active; the glow updated against the nearest ship's position;
    // false when the node has no ship and the glow is at or below 0.001 (double DAT_005c75f8),
    // else the glow handed to the effect (FUN_00514050) and true.
    bool GlowTail(CClientGameobj* nearest, float dt);

    // FUN_00515200 -- the live node for (RingGameobj, Side), or a new one (the free list first,
    // else operator_new) when bCreate; null for a solar that is not a lane ring.
    static TradeLaneRingRuntime* FindOrCreate(CClientGameobj* ringGameobj, unsigned char side,
                                              bool create);

    // FUN_005139d0 (this is not read) -- the ship's tunnel and lane effects stopped, its flags
    // and node pointer cleared.
    void ShipLeaveRingEffects(CClientGameobj* ship);
    // FUN_00514750 -- the travel effect, once.
    void Oneshot14750(CClientGameobj* ship);
    // FUN_00514f20 -- leaving the lane early: the exit or the disrupt effect.
    void LeaveOneshot14F20(CClientGameobj* ship);
    // FUN_005142e0 -- puts the ship on this node.
    void AssignShipToRing(CClientGameobj* ship);
    // FUN_005163e0 -- one pass over the node's ships; the nearest ship not riding the lane.
    CClientGameobj* UpdateShips();
    // FUN_00513b40 -- false when the ring gameobj is gone; else the ship pass and the glow.
    bool KeepAlive(float dt);
    // FUN_005137c0 -- the node emptied on its way to the free list.
    void Destroy();
    // FUN_00515730 -- the node's destructor, called before the node is freed.
    void Destruct();

private:
    // FUN_005145a0 -- the enter effect, once.
    void Oneshot145A0(CClientGameobj* ship);
    // FUN_00514960 -- the splash ahead of the next ring, once.
    void Oneshot14960(CClientGameobj* ship);
    // FUN_00514bf0 -- the exit effect, once.
    void Oneshot14Bf0(CClientGameobj* ship, bool announce);
    // FUN_00514260 -- the next ring of the lane in the node's direction, or null.
    CClientGameobj* NextRingGameobj();
};

// FUN_00514110 -- HpRightLane (Side != 0) / HpLeftLane position of the ring, cached in
// DAT_006751dc / DAT_006751d0 on the first call for the process (DAT_006751fc).
void TradeLaneRingLaneHardpoint(Vector* out, CClientGameobj* ringGameobj, unsigned char side);

// FUN_00514010 -- identity orientation, Translation as the position.
void TradeLaneRingMakeTranslationXform(Transform* out, Vector const* translation);

// FUN_00515890 -- the start tradelane command: the rings must be contiguous (else FDUMP,
// false); the ship moves onto the (entrance or exit, side) node.
bool TradeLaneStartCommand(CClientGameobj* entranceRing, CClientGameobj* exitRing,
                           CClientGameobj* ship, unsigned char sideByte);

// FUN_005135b0 -- per frame: a player ship that stopped using the lane leaves its node;
// then every live node runs FUN_00513b40 and the ones it rejects go to the free list.
void TradeLaneDetachTick(float dt);

// FUN_00515b60 / FUN_00515e20 -- the ship leaves its node (exit or disrupt effect when it was
// riding the lane). FUN_00515e20 is the entry the stop-tradelane paths call (IClient slot 7
// LAB_0053c760, CShip client slot LAB_00546f80); FUN_00515b60 is FUN_00515890's.
void TradeLaneShipStop(CClientGameobj* ship);

// FUN_00515500 -- the star system unload: live nodes to the free list with
// their ships detached, then free-list nodes destroyed (FUN_00515730) and freed.
void TradeLaneShutdown();

// LAB_0053c830 -- IClient slot 6 (GoTradelane): the player's behavior manager hears event 4,
// then the ship uses the lane and FUN_00515890(Ring1, Ring2, Ship, Info->Field_0x0c).
void TradeLaneIClientGoTradelane(GoTradelaneInfo const* info);

// LAB_0053c760 -- IClient slot 7 (StopTradelane): event 4 (leaving) to the player's
// behavior manager, then use_tradelane(false) and FUN_00515e20 on the ship.
void TradeLaneIClientStopTradelane(unsigned shipID, unsigned entranceID);

// LAB_00546e90 tail -- after CShip::go_tradelane succeeds: StartCommand(RingA, RingB, Ship, 0).
bool TradeLaneShipGoHandler(CClientGameobj* ship, CClientGameobj* ringA,
                            CClientGameobj* ringB);

// FUN_00516060 -- a lane ring (de)activated for a ship: leave (bActivate false) or join
// the node of the ring's lane direction.
void TradeLaneRingSideCommand(CClientGameobj* ringGameobj, unsigned shipID, bool activate);

// FUN_0053d940 -- IClient SPObjActivate: FindByID(ObjectId); m_ManagerKind 2 -> 005484c0.
void TradeLaneSPObjActivate(unsigned objectID, bool activate, unsigned shipID);

// FUN_00516910 -- a lane ring solar's notify 0x11 (the event byte as bShipLeft): its CliTradeLaneEquip ship count steps -1 / +1, the lane effects follow, and both
// side nodes learn whether any ship still uses the lane. Returns 1 when none does; the caller
// stores it in CClientSolarGameobj +0x1f0. A ring without TradeLane equipment returns its
// current +0x1f0 (the port; retail reads through a null wrapper).
unsigned char TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, unsigned char shipLeft);
