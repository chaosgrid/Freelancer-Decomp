// The client trade lane ring runtime: ships riding a lane, the ring glow and lane effects, and
// the IClient entry points that drive them.
//
// The solar activate hook is CClientGameobj::TradeLaneSolarActivate. The structures are
// declared in TradeLaneRingRuntime.h.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp.

#include "TradeLaneRingRuntime.h"
#include "Common/Solar.h"
#include "Port/BitCast.h"

#include "CliLauncher.h"
#include "ClientEquipFX.h"
#include "Common/CliArch.h"
#include "Space/Objects/ClientObjDB.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Server/IServerTypes.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Space/HUD/HUDTarget.h"
#include "NeuroNet/NNArrivalText.h"
#include "ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Common/Graphics/VisEffectArch.h"

#include <cmath>
#include <cstdint>
#include <cstring>

// Types and helpers local to this file.
namespace
{
    // The source paths the FDUMP lines carry.
    char const g_TradeLaneCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\tradelane.cpp";
    char const g_IClientSCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\IClientS.cpp";

    // {head, tail, count} -- the live nodes and the free list.
    struct TlRingList
    {
        TradeLaneRingRuntime* Head;
        TradeLaneRingRuntime* Tail;
        int Count;

        void Insert(TradeLaneRingRuntime* node, TradeLaneRingRuntime* before);
        void Remove(TradeLaneRingRuntime* node);
    };
    TlRingList g_TlLiveRings = {nullptr, nullptr, 0};
    TlRingList g_TlFreeRings = {nullptr, nullptr, 0};

    // TradeLaneRingLaneHardpoint's cache: the HpRightLane and HpLeftLane positions, looked up
    // once. The original also registers the two vectors' (empty) destructors at exit; there is
    // nothing to register here.
    bool g_TlHPCached = false;
    Vector g_TlHPRight = {};
    Vector g_TlHPLeft = {};

    // Read by UpdateShips and never written, as in the original, so the travel effect is only
    // ever started by AssignShipToRing / TradeLaneStartCommand.
    unsigned char g_TlStartTravelOnEnter = 0;

    // This file's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_TlMath = nullptr;

    CI3DMathEngine* TlMath()
    {
        if (g_TlMath == nullptr)
            g_TlMath = Acquire3DMathEngine();
        return g_TlMath;
    }

    // A new list node, next / prev as given, a null one pointing back at the node itself.
    // Retail: 0x0042a7e0
    TlShipListNode* TlNewShipListNode(TlShipListNode* next, TlShipListNode* prev)
    {
        TlShipListNode* const node = static_cast<TlShipListNode*>(operator new(sizeof(TlShipListNode)));
        node->Next = (next != nullptr) ? next : node;
        node->Prev = (prev != nullptr) ? prev : node;
        return node;
    }
} // namespace

// Appends a ship id at the list's tail.
void TradeLaneRingRuntime::PushShipID(unsigned shipID)
{
    TlShipListNode* const head = ShipListSentinel;
    TlShipListNode* const node = TlNewShipListNode(head, head->Prev);
    head->Prev = node;
    node->Prev->Next = node;
    node->ShipID = shipID;
    ++ShipListCount;
}

// Erase: unlink, free, size - 1.
// Retail: 0x00516f70
void TradeLaneRingRuntime::EraseShipNode(TlShipListNode* node)
{
    node->Prev->Next = node->Next;
    node->Next->Prev = node->Prev;
    operator delete(node);
    --ShipListCount;
}

// The find loop every leave path runs: the node holding shipID, or null.
TlShipListNode* TradeLaneRingRuntime::FindShipNode(unsigned shipID)
{
    TlShipListNode* const head = ShipListSentinel;
    for (TlShipListNode* node = head->Next; node != head; node = node->Next)
    {
        if (node->ShipID == shipID)
            return node;
    }
    return nullptr;
}

namespace
{
    // Inserts node in front of before (null: at the tail).
    // Retail: 0x00404d50
    void TlRingList::Insert(TradeLaneRingRuntime* node, TradeLaneRingRuntime* before)
    {
        TradeLaneRingRuntime* prev = nullptr;
        if (before == nullptr)
        {
            prev = Tail;
            Tail = node;
        }
        else
        {
            prev = before->LivePrev;
            before->LivePrev = node;
        }
        if (prev == nullptr)
            Head = node;
        else
            prev->LiveNext = node;
        node->LiveNext = before;
        node->LivePrev = prev;
        ++Count;
    }

    // Unlinks node; its own links are left as they are.
    // Retail: 0x00404d90
    void TlRingList::Remove(TradeLaneRingRuntime* node)
    {
        if (node->LivePrev == nullptr)
            Head = node->LiveNext;
        else
            node->LivePrev->LiveNext = node->LiveNext;
        if (node->LiveNext == nullptr)
            Tail = node->LivePrev;
        else
            node->LiveNext->LivePrev = node->LivePrev;
        --Count;
    }
} // namespace

// The watched ring gameobj, or null.
CClientGameobj* TradeLaneRingRuntime::GetRingGameobj() const
{
    return static_cast<CClientGameobj*>(WatchedObject(RingWatcher));
}

namespace
{
    // The CSolar narrowing every function here uses: null gameobj, null object or a class that
    // is not CLASS_SOLAR gives null.
    CSolar* TlNarrowSolar(CClientGameobj* gameobj)
    {
        if (gameobj == nullptr)
            return nullptr;
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SOLAR))
            return nullptr;
        return static_cast<CSolar*>(obj);
    }

    // The ring solar's TradeLane equipment (EQUIP_TYPE_TRADE_LANE) companion: the
    // CCliTradeLaneArchetype. FindFirst runs on the narrowed solar with no null test.
    // Retail: 0x005140c0
    Archetype::CCliTradeLaneArchetype* TlTradeLaneCompanion(CClientGameobj* ringGameobj)
    {
        CSolar* const solar = TlNarrowSolar(ringGameobj);
        CEquip const* const equip = solar->GetEquipManager().FindFirst(EQUIP_TYPE_TRADE_LANE);
        if (equip == nullptr)
            return nullptr;
        Archetype::CEquipmentArchetype const* const arch = equip->EquipArch();
        if (arch == nullptr)
            return nullptr;
        return static_cast<Archetype::CCliTradeLaneArchetype*>(arch->Companion);
    }

    // The player's gameobj or null.
    CClientGameobj* TlPlayerGameobj()
    {
        return static_cast<CClientGameobj*>(GetPlayerObjRW());
    }

} // namespace

// Helpers local to this file.
namespace
{

    // The camera-space player one-shot of the splash, exit and disrupt effects: identity
    // orientation at (0, 0, -radius) (GetPhysicalRadius), a zero velocity, on
    // CLI_EFFECT_FACTORY_CAMERA_PARTICLES with no companion out.
    void TlPlayerCameraOneShot(CClientGameobj* ship, IDString const* id)
    {
        float radius = 0.0f;
        Vector center = {};
        ship->GetPhysicalRadius(radius, center);
        Transform xform;
        TransformSetIdentity(xform);
        xform.translation.z = -radius;
        Vector const velocity = {0.0f, 0.0f, 0.0f};
        CLI_EFFECT_FACTORY_CAMERA_PARTICLES.CreateWorldEffectFromID(id, &xform, &velocity,
                                                                    nullptr);
    }

    // |v| through the fast inverse square root (magic 0x5f3759df): (1.5 - y*y*s*0.5) * y * s
    // with s = v.v. s stays unrounded (only its float copy feeds the bit trick) and so does the
    // result: callers that round it get a float (the distance), the speed keeps the full
    // precision, so the result is a double.
    // Retail: 0x00513fb0
    double TlVecLength(Vector const* v)
    {
        double const sqr = (double)v->x * v->x + (double)v->y * v->y +
                           (double)v->z * v->z;
        float const sqrFloat = (float)sqr;
        int bits = BitCast<int>(sqrFloat);
        int const guess = 0x5f3759df - (bits >> 1);
        float y = BitCast<float>(guess);
        double const YD = y;
        return (1.5 - YD * YD * sqr * 0.5) * YD * sqr;
    }
} // namespace

// The current glow to 1.0f.
// Retail: 0x004fcbe0
void TradeLaneRingRuntime::InitGlow()
{
    GlowScale = 1.0f;
}

// Max / min of a and b (a > b keeps a as the max, anything else -- NaN included -- b), the rate
// param when above 0, else 0.
// Retail: 0x004fcbf0
void TradeLaneRingRuntime::SetGlowRange(float param, float a, float b)
{
    GlowMax = b;
    GlowMin = a;
    if (a > b)
    {
        GlowMin = b;
        GlowMax = a;
    }
    if (param > 0.0f)
        GlowParam = param;
    else
        GlowParam = 0.0f;
}

// The glow moves towards its target at GlowParam per second: 0 with no ship probe or the probe
// outside GlowMax, 1 inside GlowMin, a linear ramp in between.
// Retail: 0x004fcc40
float TradeLaneRingRuntime::UpdateGlow(float dt, Vector const* probeA, Vector const* probeB)
{
    float* const block = &GlowMax;
    if (probeB == nullptr)
    {
        if (block[2] >= 0.0f)
        {
            if (block[2] > 0.0f)
            {
                float const next = block[2] - dt * block[3];
                block[2] = next;
                if (next < 0.0f)
                    block[2] = 0.0f;
            }
        }
        else
        {
            float const next = dt * block[3] + block[2];
            block[2] = next;
            if (next > 0.0f)
                block[2] = 0.0f;
        }
        return block[2];
    }
    float const dx = probeA->x - probeB->x;
    float const dy = probeA->y - probeB->y;
    float const dz = probeA->z - probeB->z;
    float const distSqr = dx * dx + dy * dy + dz * dz;
    // The squared radii and the ramp target keep the full precision of the original, so they
    // are doubles here.
    double const maxR = block[0];
    if ((double)distSqr < maxR * maxR)
    {
        double const minR = block[1];
        if ((double)distSqr > minR * minR)
        {
            double const dist = std::sqrt((double)distSqr);
            double const target = 1.0 - (dist - minR) / (maxR - minR);
            if (target <= block[2])
            {
                if (target < block[2])
                {
                    float const next = block[2] - dt * block[3];
                    block[2] = next;
                    if (next < target)
                        block[2] = (float)target;
                }
            }
            else
            {
                float const next = dt * block[3] + block[2];
                block[2] = next;
                if (target < next)
                    block[2] = (float)target;
            }
        }
        else if (block[2] >= 1.0f)
        {
            if (block[2] > 1.0f)
            {
                float const next = block[2] - dt * block[3];
                block[2] = next;
                if (next < 1.0f)
                    block[2] = 1.0f;
            }
        }
        else
        {
            float const next = dt * block[3] + block[2];
            block[2] = next;
            if (next > 1.0f)
                block[2] = 1.0f;
        }
    }
    else if (block[2] >= 0.0f)
    {
        if (block[2] > 0.0f)
        {
            float const next = block[2] - dt * block[3];
            block[2] = next;
            if (next < 0.0f)
                block[2] = 0.0f;
        }
    }
    else
    {
        float const next = dt * block[3] + block[2];
        block[2] = next;
        if (next > 0.0f)
            block[2] = 0.0f;
    }
    return block[2];
}

// The companion's particle, when there is one, gets SetIntensity with the glow.
// Retail: 0x00514050
void TradeLaneRingRuntime::NotifyGlowScale(float glow)
{
    CEffectBase* const effect = Companion.Effect;
    if (effect == nullptr)
        return;
    effect->SetIntensity(glow);
}

// The next ring of the lane in the node's direction (TraverseRings with the side key) while the
// current ring's health is not exactly 0.0f (NaN goes on), from the ObjDB solar bucket.
// Retail: 0x00514260
CClientGameobj* TradeLaneRingRuntime::NextRingGameobj()
{
    unsigned nextID = 0;
    if (GetRingGameobj()->TraverseRings(nextID, SideKey != 0) != 0)
        return nullptr;
    float health = 1.0f;
    GetRingGameobj()->GetStatus(health);
    if (health == 0.0f)
        return nullptr;
    return ClientObjDB_FindObject(nextID, (int)ClientGameobjKind::SOLAR);
}

// The node is never read: the player's tunnel companion stopped and cleared
// (TRADE_LANE_FLAG_TUNNEL_FX dropped), a live lane companion taken off the ship's effect list,
// then flags and the node pointer zeroed.
// Retail: 0x005139d0
void TradeLaneRingRuntime::ShipLeaveRingEffects(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if (ship == TlPlayerGameobj())
    {
        shipGameobj->TradeLaneTunnelCompanion.StopAndClear();
        shipGameobj->ClearTradeLaneShipFlags(TRADE_LANE_FLAG_TUNNEL_FX);
    }
    EffectCompanion* const lane = &shipGameobj->TradeLaneShipCompanion;
    if (CreateEffectCompanionAlive(lane) != 0)
        ship->RemoveEffect(lane);
    shipGameobj->ResetTradeLaneFlags();
    shipGameobj->TradeLaneRing = nullptr;
}

// The enter effect, once (one-shot flag 2; flags 1 and 2 set): tl_player_enter for the player
// when it names one, else tl_ship_enter; identity at the ship's engine index,
// CLI_EFFECT_FACTORY_C60, no companion out.
// Retail: 0x005145a0
void TradeLaneRingRuntime::PlayEnterEffect(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if ((shipGameobj->GetTradeLaneOneshotFlags() & 2) != 0)
        return;
    shipGameobj->AddTradeLaneOneshotFlags(3u);
    IDString const* id = &companion->ShipEnter;
    if (player && !companion->PlayerEnter.IsEmpty())
        id = &companion->PlayerEnter;
    Transform xform;
    TransformSetIdentity(xform);
    long const index = ship->GetIndex();
    if (id->IsEmpty())
        return;
    CLI_EFFECT_FACTORY_C60.CreateEffectOneShotOn(FindEffectArch(&id->ID), ship,
                                                (int)index, &xform, nullptr);
}

// The travel effect, once (TRADE_LANE_FLAG_TRAVEL_FX).
// Player: tl_player_travel on CLI_EFFECT_FACTORY_TUNNEL, oriented like the ring (its third
// column negated unless TRADE_LANE_FLAG_SIDE_KEY is set), at the ship's position, engine index
// -1, into TradeLaneTunnelCompanion. Anyone else: tl_ship_travel on CLI_EFFECT_FACTORY_C60,
// identity at the ship's engine index, into TradeLaneShipCompanion.
// Retail: 0x00514750
void TradeLaneRingRuntime::PlayTravelEffect(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_TRAVEL_FX) != 0)
        return;
    shipGameobj->AddTradeLaneShipFlags(TRADE_LANE_FLAG_TRAVEL_FX);
    if (player)
    {
        Transform const& ringXform = GetRingGameobj()->GetTransform();
        Transform xform;
        xform.rotation = ringXform.rotation;
        if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_SIDE_KEY) == 0)
        {
            xform.rotation.e[0][2] = -xform.rotation.e[0][2];
            xform.rotation.e[1][2] = -xform.rotation.e[1][2];
            xform.rotation.e[2][2] = -xform.rotation.e[2][2];
        }
        Vector const& pos = ship->GetPosition();
        xform.translation = pos;
        CLI_EFFECT_FACTORY_TUNNEL.CreateEffectFromID(&companion->PlayerTravel,
                                                     ship, -1, &xform, &shipGameobj->TradeLaneTunnelCompanion);
        return;
    }
    Transform xform;
    TransformSetIdentity(xform);
    long const index = ship->GetIndex();
    CLI_EFFECT_FACTORY_C60.CreateEffectFromID(&companion->ShipTravel, ship,
                                              (int)index, &xform,
                                              &shipGameobj->TradeLaneShipCompanion);
}

// The splash ahead of the next ring, once (one-shot flag 1). The player gets tl_player_splash
// in camera space when it names one; else tl_ship_splash in world space at the ring's lane
// hardpoint for the side in TRADE_LANE_FLAG_SIDE_KEY (TradeLaneRingLaneHardpoint, then
// TransformXform with the ring's transform), on CLI_EFFECT_FACTORY_C60 through
// CreateEffectWorldOneShotOn, no companion out.
// Retail: 0x00514960
void TradeLaneRingRuntime::PlaySplashEffect(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if ((shipGameobj->GetTradeLaneOneshotFlags() & 1) != 0)
        return;
    shipGameobj->AddTradeLaneOneshotFlags(1u);
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if (player && !companion->PlayerSplash.IsEmpty())
    {
        TlPlayerCameraOneShot(ship, &companion->PlayerSplash);
        return;
    }
    CClientGameobj* const ringGo = GetRingGameobj();
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, ringGo,
                               (unsigned char)(shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_SIDE_KEY));
    Transform const* const ringXform = &ringGo->GetTransform();
    Vector hpWorld;
    TlMath()->TransformXform(hpWorld, *ringXform, hpLocal);
    Transform xform;
    TransformSetIdentity(xform);
    xform.translation = hpWorld;
    Vector const velocity = {0.0f, 0.0f, 0.0f};
    IDString const* const id = &companion->ShipSplash;
    if (id->IsEmpty())
        return;
    CLI_EFFECT_FACTORY_C60.CreateEffectWorldOneShotOn(FindEffectArch(&id->ID), &xform,
                                                     &velocity, nullptr);
}

// The exit, once (one-shot flag 4; flags 1 and 4 set). The player: with announce, the lane's
// space name (CSolar::GetTradelaneSpaceName) through NNArrivalTextShowNamed; the tunnel
// companion stopped and cleared (TRADE_LANE_FLAG_TUNNEL_FX dropped). A live lane companion
// leaves the ship's effect list. Then tl_player_exit in camera space for the player when it
// names one, else tl_ship_exit at the ship on CLI_EFFECT_FACTORY_C60.
// Retail: 0x00514bf0
void TradeLaneRingRuntime::PlayExitEffects(CClientGameobj* ship, bool announce)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if ((shipGameobj->GetTradeLaneOneshotFlags() & 4) != 0)
        return;
    shipGameobj->AddTradeLaneOneshotFlags(5u);
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if (player)
    {
        if (announce)
        {
            CSolar* const solar = TlNarrowSolar(GetRingGameobj());
            if (solar != nullptr)
            {
                unsigned const nameIDs = solar->GetTradelaneSpaceName();
                if (nameIDs != 0)
                    NNArrivalTextShowNamed(nameIDs);
            }
        }
        shipGameobj->TradeLaneTunnelCompanion.StopAndClear();
        shipGameobj->ClearTradeLaneShipFlags(TRADE_LANE_FLAG_TUNNEL_FX);
    }
    EffectCompanion* const lane = &shipGameobj->TradeLaneShipCompanion;
    if (CreateEffectCompanionAlive(lane) != 0)
        ship->RemoveEffect(lane);
    if (player && !companion->PlayerExit.IsEmpty())
    {
        TlPlayerCameraOneShot(ship, &companion->PlayerExit);
        return;
    }
    Transform xform;
    TransformSetIdentity(xform);
    long const index = ship->GetIndex();
    IDString const* const id = &companion->ShipExit;
    if (id->IsEmpty())
        return;
    CLI_EFFECT_FACTORY_C60.CreateEffectOneShotOn(FindEffectArch(&id->ID), ship,
                                                (int)index, &xform, nullptr);
}

// Leaving a lane early, unless the exit already ran (one-shot flag 4). The player's tunnel
// companion stopped and cleared (TRADE_LANE_FLAG_TUNNEL_FX dropped first), a live lane
// companion off the effect list. When the ring gameobj of the ship's node has TradeLaneIdle
// set (no ship is using the lane, TradeLaneSolarLaneSwitch) it is a normal exit:
// PlayExitEffects with no announcement. Otherwise the disrupt effect: tl_player_disrupt in
// camera space for the player when it names one, else tl_ship_disrupt at the ship. One-shot
// flags 1 and 4 are set either way.
// Retail: 0x00514f20
void TradeLaneRingRuntime::PlayLeaveEffects(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    if ((shipGameobj->GetTradeLaneOneshotFlags() & 4) != 0)
        return;
    // The original reads the TradeLane equipment of the node's ring through a null pointer
    // when the ring's gameobj is gone (a DESTROYOBJECT before the next detach tick recycles
    // the node); here the effect is left out, as that tick does for the ships of such a node.
    // Every caller takes the ship off the node right after.
    if (GetRingGameobj() == nullptr)
        return;
    bool const player = ship == TlPlayerGameobj();
    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
    if (player)
    {
        shipGameobj->ClearTradeLaneShipFlags(TRADE_LANE_FLAG_TUNNEL_FX);
        shipGameobj->TradeLaneTunnelCompanion.StopAndClear();
    }
    EffectCompanion* const lane = &shipGameobj->TradeLaneShipCompanion;
    if (CreateEffectCompanionAlive(lane) != 0)
        ship->RemoveEffect(lane);
    CClientSolarGameobj const* const shipRingGo =
        static_cast<CClientSolarGameobj const*>(shipGameobj->TradeLaneRing->GetRingGameobj());
    if (shipRingGo->TradeLaneIdle != 0)
    {
        PlayExitEffects(ship, false);
    }
    else if (ship == TlPlayerGameobj() &&
             !companion->PlayerDisrupt.IsEmpty())
    {
        TlPlayerCameraOneShot(ship, &companion->PlayerDisrupt);
    }
    else
    {
        Transform xform;
        TransformSetIdentity(xform);
        long const index = ship->GetIndex();
        IDString const* const id = &companion->ShipDisrupt;
        if (!id->IsEmpty())
            CLI_EFFECT_FACTORY_C60.CreateEffectOneShotOn(FindEffectArch(&id->ID), ship,
                                                        (int)index, &xform, nullptr);
    }
    shipGameobj->AddTradeLaneOneshotFlags(5u);
}

// Helpers local to this file.
namespace
{

    void ReportShipNotOnRingList()
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_TradeLaneCpp, 0x367, "bad things (tm)");
    }

} // namespace

// Puts ship on this node. Already on it: only the travel effect when riding. On another node:
// off that one (not listed there: FDUMP "bad things (tm)"; listed: PlayLeaveEffects when
// riding, ShipLeaveRingEffects, erase). Then TradeLaneRing = this, one-shot flags 1 and 4
// cleared, the travel effect when riding, and the ship id appended to the list.
// Retail: 0x005142e0
void TradeLaneRingRuntime::AssignShipToRing(CClientGameobj* ship)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    TradeLaneRingRuntime* const old = shipGameobj->TradeLaneRing;
    if (old != nullptr)
    {
        if (old == this)
        {
            if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                PlayTravelEffect(ship);
            return;
        }
        TlShipListNode* const node = old->FindShipNode(ship->GetID());
        if (node == nullptr)
        {
            ReportShipNotOnRingList();
        }
        else
        {
            if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                old->PlayLeaveEffects(ship);
            old->ShipLeaveRingEffects(ship);
            old->EraseShipNode(node);
        }
    }
    shipGameobj->TradeLaneRing = this;
    shipGameobj->ClearTradeLaneOneshotFlags(5);
    if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        PlayTravelEffect(ship);
    PushShipID(ship->GetID());
}

// One pass over the node's ships; returns the nearest ship not riding the lane (1e7 to start),
// or null. Gone ships and ships on another node are erased. Each ship's time to the ring
// (distance over speed; 2500 while riding, 100 when the speed is not above 1) triggers the
// enter effect (PlayEnterEffect, plus PlayTravelEffect under g_TlStartTravelOnEnter) below
// SecsBeforeEnter; while riding, the splash (next ring exists) below SecsBeforeSplash or the
// exit (last ring) below SecsBeforeExit, and passing the ring (GetRingSide flips) moves the
// ship to the next ring's node or, at the end, clears it. KeepAlive runs the same pass.
// Retail: 0x005163e0
CClientGameobj* TradeLaneRingRuntime::UpdateShips()
{
    CClientGameobj* nearest = nullptr;
    float nearestDist = 1.0e7f;
    TlShipListNode* const head = ShipListSentinel;
    TlShipListNode* node = head->Next;
    while (node != head)
    {
        TlShipListNode* const next = node->Next;
        CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
            ClientObjDB_FindObject(node->ShipID, (int)ClientGameobjKind::SHIP));
        if (ship == nullptr)
        {
            EraseShipNode(node);
            node = next;
            continue;
        }
        Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
        if (ship->TradeLaneRing != this)
        {
            EraseShipNode(node);
            node = next;
            continue;
        }

        Vector const& ringPos = GetRingGameobj()->GetPosition();
        Vector const& shipPos = ship->GetPosition();
        Vector delta;
        delta.x = shipPos.x - ringPos.x;
        delta.y = shipPos.y - ringPos.y;
        delta.z = shipPos.z - ringPos.z;
        float const dist = (float)TlVecLength(&delta);

        double speed = 2500.0;
        if ((ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) == 0)
        {
            Vector const velocity = ship->GetVelocity();
            Vector v;
            v = velocity;
            speed = TlVecLength(&v);
        }
        // Only a speed strictly above 1 divides.
        float ratio = 100.0f;
        if (speed > 1.0)
            ratio = (float)(dist / speed);

        if (ratio < companion->SecsBeforeEnter)
        {
            PlayEnterEffect(ship);
            if (g_TlStartTravelOnEnter != 0)
                PlayTravelEffect(ship);
        }

        if ((ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) == 0)
        {
            if (dist < nearestDist)
            {
                nearestDist = dist;
                nearest = ship;
            }
            node = next;
            continue;
        }

        CClientGameobj* const nextRing = NextRingGameobj();
        if (nextRing != nullptr)
        {
            if (ratio < companion->SecsBeforeSplash)
                PlaySplashEffect(ship);
        }
        else if (ratio < companion->SecsBeforeExit)
        {
            PlayExitEffects(ship, true);
        }

        bool ringSide = true;
        CClientGameobj* const ringGo = GetRingGameobj();
        ringGo->GetRingSide(ship->GetTransform(), &ringSide);
        unsigned char const wasSide =
            (unsigned char)((ship->GetTradeLaneShipFlags() >> 1) & 1);
        if (wasSide != (unsigned char)(ringSide ? 1u : 0u))
        {
            EraseShipNode(node);
            ship->TradeLaneRing = nullptr;
            // The original hands the next ring's node to AssignShipToRing with no null test;
            // here the lane ends when the next ring gets no node (a solar that is no lane
            // ring, or a lane ring without TradeLane equipment), as it does at the last ring.
            TradeLaneRingRuntime* const newRing =
                (nextRing != nullptr) ? FindOrCreate(nextRing, SideKey, true) : nullptr;
            if (newRing != nullptr)
            {
                if ((ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_TRAVEL_FX) != 0 && ship == TlPlayerGameobj())
                    ship->AddTradeLaneShipFlags(TRADE_LANE_FLAG_TUNNEL_FX);
                newRing->AssignShipToRing(ship);
            }
            else if (nextRing != nullptr)
            {
                // At the last ring the exit effect (PlayExitEffects, as the ship nears it)
                // stops the tunnel and lane effects; with a next ring the splash runs
                // instead, so a next ring without a node ends them here as the other ways
                // off a ring do (ShipLeaveRingEffects).
                ShipLeaveRingEffects(ship);
            }
            else
            {
                ship->ResetTradeLaneFlags();
            }
        }
        node = next;
    }
    return nearest;
}

// The tail KeepAlive and TradeLaneRingSideCommand's leave path share: the glow probe at the
// ring's lane hardpoint in world space; with a nearest ship, the ring's tl_ring_active effect
// restarted at the lane hardpoint (CLI_EFFECT_FACTORY_C60, into Companion) when its companion
// is no longer alive and the node is active; the glow updated against the nearest ship's
// position; false when the node has no ship and the glow is at or below 0.001, else the glow
// handed to the effect (NotifyGlowScale) and true.
bool TradeLaneRingRuntime::GlowTail(CClientGameobj* nearest, float dt)
{
    CClientGameobj* const ringGo = GetRingGameobj();
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, ringGo, SideKey);
    Vector hpWorld;
    HUDTransformPoint(&ringGo->GetTransform(), &hpWorld,
                      &hpLocal);
    Transform probe;
    TradeLaneRingMakeTranslationXform(&probe, &hpWorld);

    Vector const* probeShip = nullptr;
    if (nearest != nullptr)
    {
        probeShip = &nearest->GetPosition();
        if (CreateEffectCompanionAlive(&Companion) == 0 && Active != 0)
        {
            Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(GetRingGameobj());
            Vector hp;
            TradeLaneRingLaneHardpoint(&hp, GetRingGameobj(), SideKey);
            Transform xform;
            TradeLaneRingMakeTranslationXform(&xform, &hp);
            CClientGameobj* const owner = GetRingGameobj();
            long const index = GetRingGameobj()->GetIndex();
            CLI_EFFECT_FACTORY_C60.CreateEffectFromID(&companion->RingActive,
                                                      owner, (int)index, &xform, &Companion);
        }
    }

    float const glow = UpdateGlow(dt, &probe.translation, probeShip);
    if (ShipListCount == 0 && !((double)glow > 0.001))
        return false;
    NotifyGlowScale(glow);
    return true;
}

// False when the ring gameobj is gone; else the ship pass (UpdateShips) and the glow tail.
// Retail: 0x00513b40
bool TradeLaneRingRuntime::KeepAlive(float dt)
{
    if (GetRingGameobj() == nullptr)
        return false;
    CClientGameobj* const nearest = UpdateShips();
    return GlowTail(nearest, dt);
}

// A node going to the free list: every listed ship still in ObjDB gets ShipLeaveRingEffects,
// every entry is erased, and the ring's own companion is stopped and cleared. The watcher and
// the rest stay as they are.
// Retail: 0x005137c0
void TradeLaneRingRuntime::Destroy()
{
    if (ShipListCount != 0)
    {
        TlShipListNode* const head = ShipListSentinel;
        TlShipListNode* node = head->Next;
        while (node != head)
        {
            CClientGameobj* const ship = ClientObjDB_FindObject(node->ShipID, (int)ClientGameobjKind::SHIP);
            if (ship != nullptr)
                ShipLeaveRingEffects(ship);
            EraseShipNode(node);
            node = head->Next;
        }
    }
    Companion.StopAndClear();
}

// The node's destructor: Destroy's ship pass (with StopAndClear for the player's tunnel
// companion), the ring companion stopped and cleared, then the members torn down in reverse
// order (companion release, watcher, list).
// Retail: 0x00515730
void TradeLaneRingRuntime::Destruct()
{
    if (ShipListCount != 0)
    {
        TlShipListNode* const head = ShipListSentinel;
        TlShipListNode* node = head->Next;
        while (node != head)
        {
            CClientGameobj* const ship = ClientObjDB_FindObject(node->ShipID, (int)ClientGameobjKind::SHIP);
            if (ship != nullptr)
                ShipLeaveRingEffects(ship);
            EraseShipNode(node);
            node = head->Next;
        }
    }
    Companion.StopAndClear();
    Companion.Clear(); // the member's own release
    RingWatcher.Set(nullptr);
    TlShipListNode* const head = ShipListSentinel;
    TlShipListNode* node = head->Next;
    while (node != head)
    {
        TlShipListNode* const next = node->Next;
        EraseShipNode(node);
        node = next;
    }
    operator delete(head);
    ShipListSentinel = nullptr;
    ShipListCount = 0;
}

// Helpers local to this file.
namespace
{

    // The ship leaves its node: no node, nothing; not listed there, FDUMP "bad things (tm)";
    // listed, PlayLeaveEffects when riding and the exit has not run, ShipLeaveRingEffects,
    // erase.
    // Retail: 0x00515b60
    void TlShipLeaveCurrentRing(CClientGameobj* ship)
    {
        CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
        TradeLaneRingRuntime* const ring = shipGameobj->TradeLaneRing;
        if (ring == nullptr)
            return;
        TlShipListNode* const node = ring->FindShipNode(ship->GetID());
        if (node == nullptr)
        {
            ReportShipNotOnRingList();
            return;
        }
        if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0 && (shipGameobj->GetTradeLaneOneshotFlags() & 4) == 0)
            ring->PlayLeaveEffects(ship);
        ring->ShipLeaveRingEffects(ship);
        ring->EraseShipNode(node);
    }

    // The trade lane event (EVENT_TRADELANE) to the player's CEqObj behavior manager, when the
    // player has one. The player's object is narrowed to a CEqObj with no null test on the
    // result.
    void TlNotifyPlayerBehavior(BehaviorTradelaneEvent* block)
    {
        CClientGameobj* const player = TlPlayerGameobj();
        if (player == nullptr)
            return;
        CObject* const playerObj = player->GetObject();
        CEqObj* const playerEq = ObjectCast<CEqObj>(playerObj, CObject::CLASS_EQ_OBJ);
        IBehaviorManager* const behavior = playerEq->GetBehaviorInterface();
        if (behavior == nullptr)
            return;
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_TRADELANE;
        event.Data = block;
        behavior->OnEvent(&event);
    }

    // The CShip narrowing of the IClient handlers: null unless the object is of CLASS_SHIP.
    CShip* TlNarrowShip(CClientGameobj* gameobj)
    {
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SHIP))
            return nullptr;
        return static_cast<CShip*>(obj);
    }
} // namespace

// Retail: 0x00514010
void TradeLaneRingMakeTranslationXform(Transform* out, Vector const* translation)
{
    MatrixSetIdentity(out->rotation);
    out->translation = *translation;
}

// Retail: 0x00514110
void TradeLaneRingLaneHardpoint(Vector* out, CClientGameobj* ringGameobj, unsigned char side)
{
    // The hardpoints are looked up once for the process, on the ring's engine index;
    // FindHardpointPS's result is not tested.
    if (!g_TlHPCached)
    {
        g_TlHPCached = true;
        long hpHandle = 0;
        HardpointInfo hpInfo = {};
        FindHardpointPS(ringGameobj->GetIndex(), "HpRightLane", hpHandle, hpInfo);
        g_TlHPRight = hpInfo.Position;
        FindHardpointPS(ringGameobj->GetIndex(), "HpLeftLane", hpHandle, hpInfo);
        g_TlHPLeft = hpInfo.Position;
    }
    if (side != 0)
        *out = g_TlHPRight;
    else
        *out = g_TlHPLeft;
}

// Retail: 0x00515200
TradeLaneRingRuntime* TradeLaneRingRuntime::FindOrCreate(CClientGameobj* ringGameobj,
                                                         unsigned char side,
                                                         bool create)
{
    // IsLaneRing on the narrowed solar, with no null test.
    if (!TlNarrowSolar(ringGameobj)->IsLaneRing())
        return nullptr;

    for (TradeLaneRingRuntime* node = g_TlLiveRings.Head; node != nullptr; node = node->LiveNext)
    {
        if (node->GetRingGameobj() == ringGameobj && node->SideKey == side)
            return node;
    }
    if (!create)
        return nullptr;

    // The original makes the node for any lane ring and then reads the companion of the ring's
    // TradeLane equipment with no null test; here a lane ring without that equipment gets no
    // node and the answer is as for a solar that is no lane ring.
    if (TlTradeLaneCompanion(ringGameobj) == nullptr)
        return nullptr;

    TradeLaneRingRuntime* ring = nullptr;
    if (g_TlFreeRings.Count == 0)
    {
        // A new node and its construction.
        ring = new TradeLaneRingRuntime;
        ring->LiveNext = nullptr;
        ring->LivePrev = nullptr;
        ring->Side = side;
        ring->ShipListSentinel = TlNewShipListNode(nullptr, nullptr);
        ring->ShipListCount = 0;
        ring->RingWatcher.Set(nullptr);
        ring->Active = 1;
        ring->InitGlow();
        ring->Companion.Init(nullptr, nullptr, nullptr, nullptr);
    }
    else
    {
        // The free list's head, unlinked inline.
        ring = g_TlFreeRings.Head;
        g_TlFreeRings.Remove(ring);
    }

    ring->Active = 1;
    // The ring gameobj's Watchable; null stays null.
    CWatchable const* const watchTarget = ringGameobj;
    ring->RingWatcher.Set(watchTarget);
    ring->SideKey = side;

    Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(ring->GetRingGameobj());

    // The lane hardpoint in world space made into a transform nothing reads
    // (TradeLaneRingLaneHardpoint fills its cache as a side effect).
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, ring->GetRingGameobj(), ring->SideKey);
    Vector hpWorld;
    HUDTransformPoint(&ring->GetRingGameobj()->GetTransform(),
                      &hpWorld, &hpLocal);
    Transform unused;
    TradeLaneRingMakeTranslationXform(&unused, &hpWorld);

    ring->GlowScale = 0.0f;
    ring->SetGlowRange(0.0f, companion->ActivationEnd, companion->ActivationStart);

    // Pushed in front of the live head.
    g_TlLiveRings.Insert(ring, g_TlLiveRings.Head);
    return ring;
}

// Retail: 0x00515890
bool TradeLaneStartCommand(CClientGameobj* entranceRing, CClientGameobj* exitRing,
                           CClientGameobj* ship, unsigned char sideByte)
{
    CClientShipGameobj* const shipGameobj = static_cast<CClientShipGameobj*>(ship);
    unsigned nextID = 0;
    unsigned char laneSide = 1;
    if (entranceRing->TraverseRings(nextID, true) < 0 || nextID != exitRing->GetID())
    {
        laneSide = 0;
        if (entranceRing->TraverseRings(nextID, false) < 0 || nextID != exitRing->GetID())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_TradeLaneCpp, 0x3bc,
                  "server passed non-contigious ring information.... start tradlane command ignored");
            return false;
        }
    }

    CClientGameobj* const anchor = (sideByte != 0) ? exitRing : entranceRing;
    TradeLaneRingRuntime* const newRing = TradeLaneRingRuntime::FindOrCreate(anchor, laneSide, true);
    // The original reads the new node below with no null test; here the command is ignored
    // when the anchor ring gets no node (a solar that is no lane ring, or a lane ring without
    // TradeLane equipment), as it is for rings that do not follow each other.
    if (newRing == nullptr)
        return false;

    TradeLaneRingRuntime* old = shipGameobj->TradeLaneRing;
    if (old != nullptr && old != newRing)
    {
        TradeLaneRingRuntime::FindOrCreate(anchor, laneSide, true); // result unused
        old = shipGameobj->TradeLaneRing;
        if (old != nullptr)
        {
            TlShipListNode* const node = old->FindShipNode(ship->GetID());
            if (node == nullptr)
            {
                ReportShipNotOnRingList();
            }
            else
            {
                if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                    old->PlayLeaveEffects(ship);
                old->ShipLeaveRingEffects(ship);
                old->EraseShipNode(node);
            }
        }
    }

    // The ship flags: the ring side against the exit ring (TRADE_LANE_FLAG_RING_SIDE), riding
    // (TRADE_LANE_FLAG_RIDING), the node's side key (TRADE_LANE_FLAG_SIDE_KEY).
    bool ringSide = false;
    exitRing->GetRingSide(ship->GetTransform(), &ringSide);
    unsigned char flags = shipGameobj->GetTradeLaneShipFlags();
    unsigned char const sideBit = (unsigned char)((ringSide ? 1u : 0u) << 1);
    flags = (unsigned char)((((sideBit ^ flags) & TRADE_LANE_FLAG_RING_SIDE) ^ flags) | TRADE_LANE_FLAG_RIDING);
    flags = (unsigned char)(((newRing->SideKey ^ flags) & TRADE_LANE_FLAG_SIDE_KEY) ^ flags);
    shipGameobj->SetTradeLaneShipFlags(flags);
    if (sideByte != 0)
        shipGameobj->AddTradeLaneOneshotFlags(2u);

    TradeLaneRingRuntime* const current = shipGameobj->TradeLaneRing;
    if (current != nullptr)
    {
        if (current == newRing)
        {
            if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                newRing->PlayTravelEffect(ship);
            return true;
        }
        TlShipLeaveCurrentRing(ship);
    }

    shipGameobj->TradeLaneRing = newRing;
    shipGameobj->ClearTradeLaneOneshotFlags(5);
    if ((shipGameobj->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        newRing->PlayTravelEffect(ship);
    newRing->PushShipID(ship->GetID());
    return true;
}

// Retail: 0x00515e20
void TradeLaneShipStop(CClientGameobj* ship)
{
    // The TlShipLeaveCurrentRing body again (no node: nothing; not listed: FDUMP; listed:
    // PlayLeaveEffects when riding and the exit has not run, ShipLeaveRingEffects, erase).
    TlShipLeaveCurrentRing(ship);
}

bool TradeLaneShipGoHandler(CClientGameobj* ship, CClientGameobj* ringA,
                            CClientGameobj* ringB)
{
    // The tail of the CShip client's go-tradelane handler.
    return TradeLaneStartCommand(ringA, ringB, ship, 0);
}

// Retail: 0x005135b0
void TradeLaneDetachTick(float dt)
{
    CClientShipGameobj* const player = static_cast<CClientShipGameobj*>(TlPlayerGameobj());
    if (player != nullptr)
    {
        CShip* const playerShip = TlNarrowShip(player);
        if (playerShip != nullptr && !playerShip->IsUsingTradelane() &&
            (player->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
        {
            TradeLaneRingRuntime* const ring = player->TradeLaneRing;
            if (ring != nullptr)
            {
                TlShipListNode* const node = ring->FindShipNode(player->GetID());
                if (node == nullptr)
                {
                    ReportShipNotOnRingList();
                }
                else
                {
                    if ((player->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                        ring->PlayLeaveEffects(player);
                    ring->ShipLeaveRingEffects(player);
                    ring->EraseShipNode(node);
                }
            }
            player->TradeLaneShipCompanion.StopAndClear();
            player->TradeLaneTunnelCompanion.StopAndClear();
        }
    }

    // A node KeepAlive rejects leaves the live list for the tail of the free list and is
    // emptied (Destroy); the walk then goes on from the node *after* the rejected one's
    // successor, and restarts at the head when the rejected node was the last -- the
    // original's cursor handling, kept as is.
    TradeLaneRingRuntime* cursor = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node = (cursor == nullptr) ? g_TlLiveRings.Head : cursor->LiveNext;
        if (node == nullptr)
            break;
        if (node->KeepAlive(dt))
        {
            cursor = node;
            continue;
        }
        cursor = node->LiveNext;
        g_TlLiveRings.Remove(node);
        g_TlFreeRings.Insert(node, nullptr);
        node->Destroy();
    }
}

// Retail: 0x00515500
void TradeLaneShutdown()
{
    // Both walks keep the original's cursor: after a node
    // is handled the next one looked at is the successor of the handled node's successor (the
    // head again once that successor is null), so they stop as soon as that lookup is null.
    TradeLaneRingRuntime* after = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node = (after == nullptr) ? g_TlLiveRings.Head : after->LiveNext;
        if (node == nullptr)
            break;
        after = node->LiveNext;
        g_TlLiveRings.Remove(node);
        g_TlFreeRings.Insert(node, nullptr);
        if (node->ShipListCount != 0)
        {
            TlShipListNode* const head = node->ShipListSentinel;
            TlShipListNode* entry = head->Next;
            while (entry != head)
            {
                CClientGameobj* const ship = ClientObjDB_FindObject(entry->ShipID, (int)ClientGameobjKind::SHIP);
                if (ship != nullptr)
                    node->ShipLeaveRingEffects(ship);
                node->EraseShipNode(entry);
                entry = head->Next;
            }
        }
        node->Companion.StopAndClear();
    }

    TradeLaneRingRuntime* freeAfter = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node =
            (freeAfter == nullptr) ? g_TlFreeRings.Head : freeAfter->LiveNext;
        if (node == nullptr)
            break;
        freeAfter = node->LiveNext;
        g_TlFreeRings.Remove(node);
        node->Destruct();
        delete node;
    }
}

// Retail: 0x00516060
void TradeLaneRingSideCommand(CClientGameobj* ringGameobj, unsigned shipID, bool activate)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(shipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
        return;

    if (!activate)
    {
        TradeLaneRingRuntime* const ring = ship->TradeLaneRing;
        if (ring == nullptr)
            return;
        TlShipListNode* const node = ring->FindShipNode(ship->GetID());
        if (node == nullptr)
        {
            ReportShipNotOnRingList();
            return;
        }
        if ((ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
            ring->PlayLeaveEffects(ship);
        ring->ShipLeaveRingEffects(ship);
        ring->EraseShipNode(node);
        if (ring->GetRingGameobj() == nullptr)
            return;
        CClientGameobj* const nearest = ring->UpdateShips();
        ring->GlowTail(nearest, 0.0f);
        return;
    }

    if (ship->TradeLaneRing != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_TradeLaneCpp, 0x424,
              "tradelane activate: server activating a tradelane twice for the same ship. ignoring. ");
        TradeLaneRingRuntime* const old = ship->TradeLaneRing;
        if (old != nullptr)
        {
            TlShipListNode* const node = old->FindShipNode(ship->GetID());
            if (node == nullptr)
            {
                ReportShipNotOnRingList();
            }
            else
            {
                if ((ship->GetTradeLaneShipFlags() & TRADE_LANE_FLAG_RIDING) != 0)
                    old->PlayLeaveEffects(ship);
                old->ShipLeaveRingEffects(ship);
                old->EraseShipNode(node);
                old->KeepAlive(0.0f); // the answer is not used
            }
        }
    }

    bool direction = false;
    if (ringGameobj->GetLaneDirection(ship->GetTransform(), &direction) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_TradeLaneCpp, 0x42d,
              " couldnt find lane direction for activation effect. ignoring. ");
        return;
    }
    TradeLaneRingRuntime* const newRing =
        TradeLaneRingRuntime::FindOrCreate(ringGameobj, (unsigned char)(direction ? 1u : 0u),
                                           true);
    if (newRing != nullptr)
        newRing->AssignShipToRing(ship);
}

// Retail: 0x005484c0
void CClientGameobj::TradeLaneSolarActivate(bool activate, unsigned shipID)
{
    // The object is narrowed with a null test only on the pointer; IsLaneRing then reads the
    // solar with no test.
    CObject* const obj = GetObject();
    CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
    if (solar->IsLaneRing())
        TradeLaneRingSideCommand(this, shipID, activate);
    if (!SinglePlayer())
        solar->Activate(activate, shipID);
}

// Retail: 0x00516910
unsigned char TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, unsigned char shipLeft)
{
    // The first equip-FX wrapper (the EquipFX list) whose equipment is a CETradeLaneEquip.
    EquipFXListNode* const head =
        static_cast<EquipFXListNode*>(static_cast<CClientEquippedObj*>(solarGo)->EquipFX.Head);
    CClientEquip* wrapper = nullptr;
    for (EquipFXListNode* node = head->Next; node != head; node = node->Next)
    {
        if (CETradeLaneEquip::Cast(node->Wrapper->GetEquip()) != nullptr)
        {
            wrapper = node->Wrapper;
            break;
        }
    }

    // The original reads the ship count through the null wrapper of a ring without TradeLane
    // equipment; here the lane and its count are left as they are and the ring's current flag
    // is returned.
    if (wrapper == nullptr)
        return static_cast<CClientSolarGameobj*>(solarGo)->TradeLaneIdle;

    // The count of ships using the lane.
    CliTradeLaneEquipFXStepShipCount(wrapper, shipLeft != 0);

    // Ships still on it: the host's effect list is cleared of the effects of type 0x28 (EFT_LANE_TUBE);
    // none left: the lane one-shots again.
    if (CliTradeLaneEquipFXShipCount(wrapper) != 0)
        wrapper->GetHost()->ClearEffects(0x28);
    else
        CliTradeLaneEquipFXAttachLaneEffects(wrapper);

    // For the side-1 node, then the side-0 node, of this ring (looked up, never created):
    // Active = "no ship is using the lane"; while ships use it, the node's tl_ring_active
    // effect is stopped and released when still alive.
    unsigned char const noShips = (CliTradeLaneEquipFXShipCount(wrapper) == 0) ? 1u : 0u;
    unsigned char const sides[2] = {1, 0};
    for (int index = 0; index < 2; ++index)
    {
        TradeLaneRingRuntime* const ring = TradeLaneRingRuntime::FindOrCreate(solarGo, sides[index], false);
        if (ring == nullptr)
            continue;
        ring->Active = noShips;
        if (noShips != 0)
            continue;
        if (CreateEffectCompanionAlive(&ring->Companion) != 0)
            ring->Companion.StopAndClear();
    }
    return noShips;
}

// Retail: 0x0053d940
void TradeLaneSPObjActivate(unsigned objectID, bool activate, unsigned shipID)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
    if (go == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_IClientSCpp, 0x5f0,
              "SPObjActivate failed... probably jump-gate in old system closing?\n");
        return;
    }
    if (go->GetManagerKind() == ClientGameobjKind::SOLAR)
    {
        go->TradeLaneSolarActivate(activate, shipID);
        return;
    }
    if (go->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_IClientSCpp, 0x5e8,
              "Combat mode no longer supported! (Ignorable)");
    }
}

void TradeLaneIClientGoTradelane(GoTradelaneInfo const* info)
{
    // IClient GoTradelane.
    BehaviorTradelaneEvent block;
    block.EnteringLane = 1;
    block.ExitRequested = 0;
    block.FastExit = (unsigned char)info->MidLane;
    block.Speed = 0.0f;
    block.Field_0x08 = 0;
    block.ShipID = info->ObjectID;
    block.EntranceID = info->TradelaneRing1;
    block.ExitID = info->TradelaneRing2;
    TlNotifyPlayerBehavior(&block);

    CClientGameobj* const ship = ClientObjDB_FindObject(info->ObjectID, (int)ClientGameobjKind::SHIP);
    if (ship != nullptr)
    {
        CShip* const shipObj = TlNarrowShip(ship);
        if (shipObj != nullptr)
            shipObj->UseTradelane(true);
    }
    CClientGameobj* const ring1 = ClientObjDB_FindObject(info->TradelaneRing1, (int)ClientGameobjKind::SOLAR);
    CClientGameobj* const ring2 = ClientObjDB_FindObject(info->TradelaneRing2, (int)ClientGameobjKind::SOLAR);
    if (ship != nullptr && ring1 != nullptr && ring2 != nullptr)
        TradeLaneStartCommand(ring1, ring2, ship, (unsigned char)info->MidLane);
}

void TradeLaneIClientStopTradelane(unsigned shipID, unsigned entranceID)
{
    // IClient StopTradelane.
    BehaviorTradelaneEvent block;
    block.EnteringLane = 0;
    block.ExitRequested = 0;
    block.FastExit = 0;
    block.Speed = 0.0f;
    block.Field_0x08 = 0;
    block.ShipID = shipID;
    block.EntranceID = entranceID;
    block.ExitID = 0;
    TlNotifyPlayerBehavior(&block);

    CClientGameobj* const ship = ClientObjDB_FindObject(shipID, (int)ClientGameobjKind::SHIP);
    if (ship == nullptr)
        return;
    CShip* const shipObj = TlNarrowShip(ship);
    if (shipObj != nullptr)
        shipObj->UseTradelane(false);
    TradeLaneShipStop(ship);
}
