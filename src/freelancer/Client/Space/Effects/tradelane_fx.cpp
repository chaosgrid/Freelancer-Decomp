// The client trade lane ring runtime: ships riding a lane, the ring glow and lane effects, and
// the IClient entry points that drive them.
//
// The solar activate hook is FUN_005484c0. The structures are declared in tradelane_fx.h.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp (0x005135b0..0x00516ae3).

#include "Space/Effects/tradelane_fx.h"
#include "bit_cast.h"

#include "Space/Effects/cli_launcher.h"
#include "Space/Effects/client_equip_fx.h"
#include "Common/client_cliobj.h"
#include "Space/client_objdb.h"
#include "common_cequip.h"
#include "common_cobject.h"
#include "common_csys.h"
#include "common_id.h"
#include "common_iface.h"
#include "server_types.h"
#include "common_misc.h" // SinglePlayer
#include "dacom.h"
#include "Space/HUD/hud_target.h"
#include "NeuroNet/nn_arrival_text.h"
#include "Space/Effects/particle_effect.h"
#include "Space/player_behavior.h"
#include "Common/Graphics/vis_effect_arch.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace
{
    // .rdata 005db798 / 005dec60 -- the source paths the FDUMP lines carry.
    char const g_TradeLaneCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\tradelane.cpp";
    char const g_IClientSCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\IClientS.cpp";

    // {head, tail, count} -- the live nodes DAT_006751c0/c4/c8 and the free list
    // DAT_006751b4/b8/bc.
    struct TlRingList
    {
        TradeLaneRingRuntime* head;
        TradeLaneRingRuntime* tail;
        int count;
    };
    TlRingList g_TlLiveRings = {nullptr, nullptr, 0}; // DAT_006751c0
    TlRingList g_TlFreeRings = {nullptr, nullptr, 0}; // DAT_006751b4

    // FUN_00514110's statics: DAT_006751fc (cached once), DAT_006751dc/e0/e4 (HpRightLane) and
    // DAT_006751d0/d4/d8 (HpLeftLane). DAT_006751e8 only guards the atexit registration of the two
    // vectors' (empty) destructors, LAB_00514250 / LAB_00514240 -- nothing to register here.
    bool g_TlHPCached = false;
    Vector g_TlHPRight = {};
    Vector g_TlHPLeft = {};

    // DAT_00675200 -- .bss, read by FUN_00513b40 / FUN_005163e0 and never written anywhere in the
    // exe, so the travel effect is only ever started by FUN_005142e0 / FUN_00515890.
    unsigned char g_TlStartTravelOnEnter = 0;

    // DAT_006751f8 -- tradelane.cpp's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_TlMath = nullptr;

    CI3DMathEngine* TlMath()
    {
        if (g_TlMath == nullptr)
            g_TlMath = Acquire3DMathEngine();
        return g_TlMath;
    }

    // CliEQTradeLane (client_cliobj.cpp CCliTradeLaneArchetype) -- the fields this file reads.
    enum : unsigned
    {
        TL_PLAYER_TRAVEL = 0x58,
        TL_SHIP_TRAVEL = 0x6c,
        TL_ACTIVATION_START = 0xa0,
        TL_ACTIVATION_END = 0xa4,
    };

    IDString const* TlCompanionID(Archetype::ICliObj* companion, unsigned offset)
    {
        return reinterpret_cast<IDString const*>(reinterpret_cast<unsigned char*>(companion) +
                                                  offset);
    }

    float TlCompanionFloat(Archetype::ICliObj* companion, unsigned offset)
    {
        return *reinterpret_cast<float const*>(reinterpret_cast<unsigned char*>(companion) +
                                               offset);
    }

    TlShipListNode* TlShipListHead(TradeLaneRingRuntime* ring)
    {
        return ring->shipListSentinel;
    }

    // FUN_0042a7e0: operator_new(0xc), Next / Prev as given, a null one pointing back at the
    // node itself.
    TlShipListNode* TlNewShipListNode(TlShipListNode* next, TlShipListNode* prev)
    {
        TlShipListNode* const node = static_cast<TlShipListNode*>(operator new(sizeof(TlShipListNode)));
        node->next = (next != nullptr) ? next : node;
        node->prev = (prev != nullptr) ? prev : node;
        return node;
    }

    // push_back, inlined twice in retail.
    void TlShipListPushBack(TradeLaneRingRuntime* ring, unsigned shipID)
    {
        TlShipListNode* const head = TlShipListHead(ring);
        TlShipListNode* const node = TlNewShipListNode(head, head->prev);
        head->prev = node;
        node->prev->next = node;
        node->shipID = shipID; // FUN_005999b0 (copy-construct the value)
        ++ring->shipListCount;
    }

    // FUN_00516f70 (erase) -- unlink, free (FUN_005b7e1d), size - 1.
    void TlShipListErase(TradeLaneRingRuntime* ring, TlShipListNode* node)
    {
        node->prev->next = node->next;
        node->next->prev = node->prev;
        operator delete(node);
        --ring->shipListCount;
    }

    // The find loop every leave path inlines: the node holding ShipId, or null.
    TlShipListNode* TlShipListFind(TradeLaneRingRuntime* ring, unsigned shipID)
    {
        TlShipListNode* const head = TlShipListHead(ring);
        for (TlShipListNode* node = head->next; node != head; node = node->next)
        {
            if (node->shipID == shipID)
                return node;
        }
        return nullptr;
    }

    // FUN_00404d50 -- insert Node before Before (null: at the tail).
    void TlRingListInsert(TlRingList* list, TradeLaneRingRuntime* node,
                          TradeLaneRingRuntime* before)
    {
        TradeLaneRingRuntime* prev = nullptr;
        if (before == nullptr)
        {
            prev = list->tail;
            list->tail = node;
        }
        else
        {
            prev = before->livePrev;
            before->livePrev = node;
        }
        if (prev == nullptr)
            list->head = node;
        else
            prev->liveNext = node;
        node->liveNext = before;
        node->livePrev = prev;
        ++list->count;
    }

    // FUN_00404d90 -- unlink Node; its own links are left as they are.
    void TlRingListRemove(TlRingList* list, TradeLaneRingRuntime* node)
    {
        if (node->livePrev == nullptr)
            list->head = node->liveNext;
        else
            node->livePrev->liveNext = node->liveNext;
        if (node->liveNext == nullptr)
            list->tail = node->livePrev;
        else
            node->liveNext->livePrev = node->livePrev;
        --list->count;
    }

    // The watched ring gameobj: ringWatcher's Watchable minus 8, or null.
    CClientGameobj* TlWatchedGameobj(TradeLaneRingRuntime const* ring)
    {
        CWatchable const* const watched = ring->ringWatcher.Target();
        if (watched == nullptr)
            return nullptr;
        return reinterpret_cast<CClientGameobj*>(
            reinterpret_cast<unsigned char*>(const_cast<CWatchable*>(watched)) - 8);
    }

    // The CSolar narrowing every function here inlines: null gameobj, null object or a class
    // that is not a solar ((class & 0x303) != 0x303) gives null.
    CSolar* TlNarrowSolar(CClientGameobj* gameobj)
    {
        if (gameobj == nullptr)
            return nullptr;
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SOLAR))
            return nullptr;
        return static_cast<CSolar*>(obj);
    }

    // FUN_005140c0 -- the ring solar's TradeLane equipment (0x800000) companion: the
    // CliEQTradeLane. FindFirst runs on the narrowed solar with no null test.
    Archetype::CCliTradeLaneArchetype* TlTradeLaneCompanion(CClientGameobj* ringGameobj)
    {
        CSolar* const solar = TlNarrowSolar(ringGameobj);
        CEquip const* const equip = solar->m_EquipManager.FindFirst(EQUIP_TYPE_TRADE_LANE);
        if (equip == nullptr)
            return nullptr;
        Archetype::CEquipmentArchetype const* const arch = equip->EquipArch();
        if (arch == nullptr)
            return nullptr;
        return static_cast<Archetype::CCliTradeLaneArchetype*>(arch->m_Companion);
    }

    TradeLaneRingRuntime*& TlShipRingPtr(CClientGameobj* ship)
    {
        return static_cast<CClientShipGameobj*>(ship)->m_TradeLaneRing;
    }

    unsigned char& TlShipFlags184(CClientGameobj* ship)
    {
        return static_cast<CClientShipGameobj*>(ship)->tradeLaneShipFlags;
    }

    unsigned char& TlShipFlags185(CClientGameobj* ship)
    {
        return static_cast<CClientShipGameobj*>(ship)->tradeLaneOneshotFlags;
    }

    // The +0x184 dword store, inlined at several sites.
    void TlShipClearFlags(CClientGameobj* ship)
    {
        static_cast<CClientShipGameobj*>(ship)->tradeLaneFlags = 0;
    }

    // The ship's lane effect companion (+0x164).
    EffectCompanion* TlShipLaneCompanion(CClientGameobj* ship)
    {
        return reinterpret_cast<EffectCompanion*>(
            static_cast<CClientShipGameobj*>(ship)->m_TradeLaneShipCompanion);
    }

    // The player's tunnel effect companion (+0x174).
    EffectCompanion* TlShipTunnelCompanion(CClientGameobj* ship)
    {
        return reinterpret_cast<EffectCompanion*>(
            static_cast<CClientShipGameobj*>(ship)->m_TradeLaneTunnelCompanion);
    }

    // FUN_0054baf0 -- the player's gameobj (the watchable at DAT_00679744 minus eight) or null.
    CClientGameobj* TlPlayerGameobj()
    {
        return static_cast<CClientGameobj*>(GetPlayerObjRW());
    }

    // FUN_00515640 (on a companion) -- the stop sequence, then the release FUN_00502d90
    // inlined. Also inlined at five other sites.
    void TlCompanionStopAndClear(EffectCompanion* companion)
    {
        CliEffectCompanionArmStop(companion);
        CliEffectCompanionClear(companion);
    }

    // FUN_00514070 (on the factory) -- an empty id gives false; else
    // FUN_00503070 on the same factory with FindEffectArch(Id).
    unsigned char TlCreateEffectFromID(CCliEffectFactory const* factory, IDString const* id,
                                       CClientGameobj* listOwner, int engineIndex, Transform const* xform,
                                       EffectCompanion* companionOut)
    {
        if (id->IsEmpty())
            return 0;
        return factory->CreateEffectOneShotOn(FindEffectArch(&id->m_ID), listOwner, engineIndex,
                                              xform, companionOut);
    }

    // FUN_00515dd0 (on the factory) -- the world-space twin of FUN_00514070:
    // an empty id gives false, else FUN_00503f40 with FindEffectArch(Id).
    unsigned char TlCreateWorldEffectFromID(CCliEffectFactory const* factory, IDString const* id,
                                            Transform const* xform, float const* pos3,
                                            EffectCompanion* companionOut)
    {
        if (id->IsEmpty())
            return 0;
        return factory->CreateEffectWorldOneShotOn(FindEffectArch(&id->m_ID), xform, pos3,
                                                   companionOut);
    }

    // The camera-space player one-shot of FUN_00514960 / 00514bf0 / 00514f20 / 00515b60 /
    // 00515e20: identity orientation at (0, 0, -radius) (get_physical_radius, vt+0x2c), a zero
    // velocity, on the CameraParticles factory DAT_00674c5c with no companion out.
    void TlPlayerCameraOneShot(CClientGameobj* ship, IDString const* id)
    {
        float radius = 0.0f;
        Vector center = {};
        ship->GetPhysicalRadius(radius, center);
        Transform xform;
        TransformSetIdentity(xform);
        xform.translation.z = -radius;
        float const velocity[3] = {0.0f, 0.0f, 0.0f};
        TlCreateWorldEffectFromID(&CLI_EFFECT_FACTORY_CAMERA_PARTICLES, id, &xform, velocity,
                                  nullptr);
    }

    // FUN_00513fb0 -- |V| through the 0x5f3759df inverse square root: (1.5 - y*y*s*0.5) * y * s
    // with s = V.V (DAT_005c75e0 = 0.5, DAT_005ca220 = 1.5). s stays unrounded (only its float
    // copy feeds the bit trick) and so does the result: callers that round it get a float (the
    // distance), the speed stays wide -- hence double here.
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

    // FUN_004fcbe0 (on ring + 0x20): the current glow to 1.0f.
    void TlGlowCtor(TradeLaneRingRuntime* ring)
    {
        ring->glowScale = 1.0f;
    }

    // FUN_004fcbf0 (on ring + 0x20): max / min of A and B (A > B keeps A as
    // the max, anything else -- NaN included -- B), the rate Param when above 0, else 0.
    void TlGlowSetRange(TradeLaneRingRuntime* ring, float param, float a, float b)
    {
        ring->glowMax = b;
        ring->glowMin = a;
        if (a > b)
        {
            ring->glowMin = b;
            ring->glowMax = a;
        }
        if (param > 0.0f)
            ring->glowParam = param;
        else
            ring->glowParam = 0.0f;
    }

    // FUN_004fcc40 (on ring + 0x20) -- the glow moves towards its target at
    // glowParam per second: 0 with no ship probe or the probe outside glowMax, 1 inside glowMin,
    // a linear ramp in between.
    float TlGlowUpdate(TradeLaneRingRuntime* ring, float dt, Vector const* probeA,
                       Vector const* probeB)
    {
        float* const block = &ring->glowMax;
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
        // The squared radii and the ramp target (1.0 at DAT_005c89b8) stay unrounded: double here.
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

    // FUN_00514050 (on ring + 0x30): the companion's particle (+8), when there
    // is one, gets its own vtable slot +0x0c with the glow -- a tail JMP.
    void TlNotifyGlowScale(TradeLaneRingRuntime* ring, float glow)
    {
        CEffectBase* const effect = ring->effectCompanion.effect;
        if (effect == nullptr)
            return;
        effect->SetIntensity(glow);
    }

    // FUN_00514260 -- the next ring of the lane in the node's direction (traverse_rings with the
    // side key) while the current ring's health is not exactly 0.0f (NaN goes on), from ObjDB
    // bucket 2.
    CClientGameobj* TlNextRingGameobj(TradeLaneRingRuntime* ring)
    {
        unsigned nextID = 0;
        if (TlWatchedGameobj(ring)->TraverseRings(nextID, ring->sideKey != 0) != 0)
            return nullptr;
        float health = 1.0f;
        TlWatchedGameobj(ring)->GetStatus(health);
        if (health == 0.0f)
            return nullptr;
        return ClientObjDB_FindObject(nextID, (int)ClientGameobjKind::SOLAR);
    }

    // FUN_005139d0 (the node is never read): the player's tunnel companion
    // stopped and cleared (0x40 dropped), a live lane companion taken off the ship's effect list
    // (FUN_004fcef0), then flags and the node pointer zeroed.
    void TlShipLeaveRingEffects(TradeLaneRingRuntime* /*Ring*/, CClientGameobj* ship)
    {
        if (ship == TlPlayerGameobj())
        {
            TlCompanionStopAndClear(TlShipTunnelCompanion(ship));
            TlShipFlags184(ship) = (unsigned char)(TlShipFlags184(ship) & ~TRADE_LANE_FLAG_TUNNEL_FX);
        }
        EffectCompanion* const lane = TlShipLaneCompanion(ship);
        if (CreateEffectCompanionAlive(lane) != 0)
            CliEffectListRemove(&ship->m_EffectList, lane);
        TlShipClearFlags(ship);
        TlShipRingPtr(ship) = nullptr;
    }

    // FUN_005145a0 -- the enter effect, once (+0x185 bit 1; bits
    // 0..1 set): tl_player_enter for the player when it names one, else tl_ship_enter; identity
    // at the ship's engine index, factory DAT_00674c60, no companion out.
    void TlOneshot145A0(TradeLaneRingRuntime* ring, CClientGameobj* ship)
    {
        bool const player = ship == TlPlayerGameobj();
        Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(TlWatchedGameobj(ring));
        if ((TlShipFlags185(ship) & 2) != 0)
            return;
        TlShipFlags185(ship) = (unsigned char)(TlShipFlags185(ship) | 3u);
        IDString const* id = &companion->m_ShipEnter;
        if (player && !companion->m_PlayerEnter.IsEmpty())
            id = &companion->m_PlayerEnter;
        Transform xform;
        TransformSetIdentity(xform);
        long const index = ship->GetIndex();
        if (id->IsEmpty())
            return;
        CLI_EFFECT_FACTORY_C60.CreateEffectOneShotOn(FindEffectArch(&id->m_ID), ship,
                                                    (int)index, &xform, nullptr);
    }

    // FUN_00514750 -- the travel effect, once (+0x184 bit 0x20).
    // Player: tl_player_travel on the tunnel factory DAT_006751cc, oriented like the ring (its
    // third column negated unless +0x184 bit 0 is set), at the ship's position, engine index -1,
    // into the tunnel companion +0x174. Anyone else: tl_ship_travel on DAT_00674c60, identity at
    // the ship's engine index, into the lane companion +0x164. FUN_005142e0 inlines this whole
    // body through FUN_00514070.
    void TlOneshot14750(TradeLaneRingRuntime* ring, CClientGameobj* ship)
    {
        bool const player = ship == TlPlayerGameobj();
        Archetype::ICliObj* const companion = TlTradeLaneCompanion(TlWatchedGameobj(ring));
        if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_TRAVEL_FX) != 0)
            return;
        TlShipFlags184(ship) = (unsigned char)(TlShipFlags184(ship) | TRADE_LANE_FLAG_TRAVEL_FX);
        if (player)
        {
            Transform const& ringXform = TlWatchedGameobj(ring)->GetTransform();
            Transform xform;
            xform.rotation = ringXform.rotation;
            if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_SIDE_KEY) == 0)
            {
                xform.rotation.e[0][2] = -xform.rotation.e[0][2];
                xform.rotation.e[1][2] = -xform.rotation.e[1][2];
                xform.rotation.e[2][2] = -xform.rotation.e[2][2];
            }
            Vector const& pos = ship->GetPosition();
            xform.translation = pos;
            TlCreateEffectFromID(&CLI_EFFECT_FACTORY_TUNNEL, TlCompanionID(companion, TL_PLAYER_TRAVEL),
                                 ship, -1, &xform, TlShipTunnelCompanion(ship));
            return;
        }
        Transform xform;
        TransformSetIdentity(xform);
        long const index = ship->GetIndex();
        TlCreateEffectFromID(&CLI_EFFECT_FACTORY_C60, TlCompanionID(companion, TL_SHIP_TRAVEL), ship,
                             (int)index, &xform,
                             TlShipLaneCompanion(ship));
    }

    // FUN_00514960 -- the splash ahead of the next ring, once
    // (+0x185 bit 0). The player gets tl_player_splash in camera space when it names one; else
    // tl_ship_splash in world space at the ring's lane hardpoint for the side in +0x184 bit 0
    // (FUN_00514110, then DAT_006751f8's TransformXform with the ring's transform), factory
    // DAT_00674c60 through FUN_00503f40, no companion out.
    void TlOneshot14960(TradeLaneRingRuntime* ring, CClientGameobj* ship)
    {
        if ((TlShipFlags185(ship) & 1) != 0)
            return;
        TlShipFlags185(ship) = (unsigned char)(TlShipFlags185(ship) | 1u);
        bool const player = ship == TlPlayerGameobj();
        Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(TlWatchedGameobj(ring));
        if (player && !companion->m_PlayerSplash.IsEmpty())
        {
            TlPlayerCameraOneShot(ship, &companion->m_PlayerSplash);
            return;
        }
        CClientGameobj* const ringGo = TlWatchedGameobj(ring);
        Vector hpLocal;
        TradeLaneRingLaneHardpoint(&hpLocal, ringGo,
                                   (unsigned char)(TlShipFlags184(ship) & TRADE_LANE_FLAG_SIDE_KEY));
        Transform const* const ringXform = &ringGo->GetTransform();
        Vector hpWorld;
        TlMath()->TransformXform(hpWorld, *ringXform, hpLocal);
        Transform xform;
        TransformSetIdentity(xform);
        xform.translation = hpWorld;
        float const velocity[3] = {0.0f, 0.0f, 0.0f};
        IDString const* const id = &companion->m_ShipSplash;
        if (id->IsEmpty())
            return;
        CLI_EFFECT_FACTORY_C60.CreateEffectWorldOneShotOn(FindEffectArch(&id->m_ID), &xform,
                                                         velocity, nullptr);
    }

    // FUN_00514bf0 -- the exit, once (+0x185 bit 2; bits 0 and 2
    // set). The player: with bAnnounce, the lane's space name (CSolar::get_tradelane_space_name)
    // through NN_ArrivalText (FUN_0045b340); the tunnel companion stopped and cleared (0x40
    // dropped). A live lane companion leaves the ship's effect list. Then tl_player_exit in camera
    // space for the player when it names one, else tl_ship_exit at the ship on DAT_00674c60.
    void TlOneshot14Bf0(TradeLaneRingRuntime* ring, CClientGameobj* ship, bool announce)
    {
        if ((TlShipFlags185(ship) & 4) != 0)
            return;
        TlShipFlags185(ship) = (unsigned char)(TlShipFlags185(ship) | 5u);
        bool const player = ship == TlPlayerGameobj();
        Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(TlWatchedGameobj(ring));
        if (player)
        {
            if (announce)
            {
                CSolar* const solar = TlNarrowSolar(TlWatchedGameobj(ring));
                if (solar != nullptr)
                {
                    unsigned const nameIDs = solar->GetTradelaneSpaceName();
                    if (nameIDs != 0)
                        NNArrivalTextShowNamed(nameIDs);
                }
            }
            TlCompanionStopAndClear(TlShipTunnelCompanion(ship));
            TlShipFlags184(ship) = (unsigned char)(TlShipFlags184(ship) & ~TRADE_LANE_FLAG_TUNNEL_FX);
        }
        EffectCompanion* const lane = TlShipLaneCompanion(ship);
        if (CreateEffectCompanionAlive(lane) != 0)
            CliEffectListRemove(&ship->m_EffectList, lane);
        if (player && !companion->m_PlayerExit.IsEmpty())
        {
            TlPlayerCameraOneShot(ship, &companion->m_PlayerExit);
            return;
        }
        Transform xform;
        TransformSetIdentity(xform);
        long const index = ship->GetIndex();
        IDString const* const id = &companion->m_ShipExit;
        if (id->IsEmpty())
            return;
        CLI_EFFECT_FACTORY_C60.CreateEffectOneShotOn(FindEffectArch(&id->m_ID), ship,
                                                    (int)index, &xform, nullptr);
    }

    // FUN_00514f20 -- leaving a lane early, unless the exit already
    // ran (+0x185 bit 2). The player's tunnel companion stopped and cleared (0x40 dropped first),
    // a live lane companion off the effect list. When the ring gameobj of the ship's node has
    // +0x1f0 set (no ship is using the lane, FUN_00516910) it is a normal exit: FUN_00514bf0 with
    // no announcement. Otherwise the disrupt effect: tl_player_disrupt in camera space for the
    // player when it names one, else tl_ship_disrupt at the ship. +0x185 |= 5 either way.
    void TlLeaveOneshot14F20(TradeLaneRingRuntime* ring, CClientGameobj* ship)
    {
        if ((TlShipFlags185(ship) & 4) != 0)
            return;
        // Retail reads the TradeLane equipment of the node's ring through a null narrow when the
        // ring's gameobj is gone (00514f41..00514f80: a DESTROYOBJECT before the next detach
        // tick recycles the node); the port leaves the effect out, as that tick does for the
        // ships of such a node. Every caller takes the ship off the node right after.
        if (TlWatchedGameobj(ring) == nullptr)
            return;
        bool const player = ship == TlPlayerGameobj();
        Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(TlWatchedGameobj(ring));
        if (player)
        {
            TlShipFlags184(ship) = (unsigned char)(TlShipFlags184(ship) & ~TRADE_LANE_FLAG_TUNNEL_FX);
            TlCompanionStopAndClear(TlShipTunnelCompanion(ship));
        }
        EffectCompanion* const lane = TlShipLaneCompanion(ship);
        if (CreateEffectCompanionAlive(lane) != 0)
            CliEffectListRemove(&ship->m_EffectList, lane);
        CClientSolarGameobj const* const shipRingGo =
            static_cast<CClientSolarGameobj const*>(TlWatchedGameobj(TlShipRingPtr(ship)));
        if (shipRingGo->m_TradeLaneIdle != 0)
        {
            TlOneshot14Bf0(ring, ship, false);
        }
        else if (ship == TlPlayerGameobj() &&
                 !companion->m_PlayerDisrupt.IsEmpty())
        {
            TlPlayerCameraOneShot(ship, &companion->m_PlayerDisrupt);
        }
        else
        {
            Transform xform;
            TransformSetIdentity(xform);
            long const index = ship->GetIndex();
            IDString const* const id = &companion->m_ShipDisrupt;
            if (!id->IsEmpty())
                CLI_EFFECT_FACTORY_C60.CreateEffectOneShotOn(FindEffectArch(&id->m_ID), ship,
                                                            (int)index, &xform, nullptr);
        }
        TlShipFlags185(ship) = (unsigned char)(TlShipFlags185(ship) | 5u);
    }

    void TlBadThings()
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_TradeLaneCpp, 0x367, "bad things (tm)");
    }

    // FUN_005142e0 -- put Ship on this node. Already on it: only the
    // travel effect when riding (the FUN_00514750 body inlined). On another node: off that one
    // (not listed there: FDUMP "bad things (tm)"; listed: FUN_00514f20 when riding, FUN_005139d0,
    // erase). Then +0x160 = this, +0x185 bits 0 and 2 cleared, the travel effect when riding, and
    // the ship id appended to the list.
    void TlAssignShipToRing(TradeLaneRingRuntime* ring, CClientGameobj* ship)
    {
        TradeLaneRingRuntime* const old = TlShipRingPtr(ship);
        if (old != nullptr)
        {
            if (old == ring)
            {
                if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0)
                    TlOneshot14750(ring, ship);
                return;
            }
            TlShipListNode* const node = TlShipListFind(old, ship->GetID());
            if (node == nullptr)
            {
                TlBadThings();
            }
            else
            {
                if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0)
                    TlLeaveOneshot14F20(old, ship);
                TlShipLeaveRingEffects(old, ship);
                TlShipListErase(old, node);
            }
        }
        TlShipRingPtr(ship) = ring;
        TlShipFlags185(ship) = (unsigned char)(TlShipFlags185(ship) & 0xfa);
        if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0)
            TlOneshot14750(ring, ship);
        TlShipListPushBack(ring, ship->GetID());
    }

    // FUN_005163e0 -- one pass over the node's ships; returns the nearest
    // ship not riding the lane (1e7 to start), or null. Gone ships and ships on another node are
    // erased. Each ship's time to the ring (distance over speed; 2500 while riding, 100 when the
    // speed is not above 1) triggers the enter effect (FUN_005145a0, plus FUN_00514750 under
    // DAT_00675200) below m_SecsBeforeEnter; while riding, the splash (next ring exists) below
    // m_SecsBeforeSplash or the exit (last ring) below m_SecsBeforeExit, and passing the ring
    // (get_ring_side flips) moves the ship to the next ring's node or, at the end, clears it.
    // FUN_00513b40 runs the same loop inline (calling FUN_005145a0 / FUN_00514750 where this
    // inlines them).
    CClientGameobj* TlRingUpdateShips(TradeLaneRingRuntime* ring)
    {
        CClientGameobj* nearest = nullptr;
        float nearestDist = 1.0e7f; // 0x4b189680
        TlShipListNode* const head = TlShipListHead(ring);
        TlShipListNode* node = head->next;
        while (node != head)
        {
            TlShipListNode* const next = node->next;
            CClientGameobj* const ship = ClientObjDB_FindObject(node->shipID, (int)ClientGameobjKind::SHIP);
            if (ship == nullptr)
            {
                TlShipListErase(ring, node);
                node = next;
                continue;
            }
            Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(TlWatchedGameobj(ring));
            if (TlShipRingPtr(ship) != ring)
            {
                TlShipListErase(ring, node);
                node = next;
                continue;
            }

            Vector const& ringPos = TlWatchedGameobj(ring)->GetPosition();
            Vector const& shipPos = ship->GetPosition();
            Vector delta;
            delta.x = shipPos.x - ringPos.x;
            delta.y = shipPos.y - ringPos.y;
            delta.z = shipPos.z - ringPos.z;
            float const dist = (float)TlVecLength(&delta);

            double speed = 2500.0; // DAT_005db7d8
            if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) == 0)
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

            if (ratio < companion->m_SecsBeforeEnter)
            {
                TlOneshot145A0(ring, ship);
                if (g_TlStartTravelOnEnter != 0)
                    TlOneshot14750(ring, ship);
            }

            if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) == 0)
            {
                if (dist < nearestDist)
                {
                    nearestDist = dist;
                    nearest = ship;
                }
                node = next;
                continue;
            }

            CClientGameobj* const nextRing = TlNextRingGameobj(ring);
            if (nextRing != nullptr)
            {
                if (ratio < companion->m_SecsBeforeSplash)
                    TlOneshot14960(ring, ship);
            }
            else if (ratio < companion->m_SecsBeforeExit)
            {
                TlOneshot14Bf0(ring, ship, true);
            }

            bool side = true;
            CClientGameobj* const ringGo = TlWatchedGameobj(ring);
            ringGo->GetRingSide(ship->GetTransform(), &side);
            unsigned char const wasSide =
                (unsigned char)((TlShipFlags184(ship) >> 1) & 1);
            if (wasSide != (unsigned char)(side ? 1u : 0u))
            {
                TlShipListErase(ring, node);
                TlShipRingPtr(ship) = nullptr;
                // Retail hands the next ring's node to FUN_005142e0 with no null test (00513d83..
                // 00513daa); the port ends the lane there when the next ring gets no node (a
                // solar that is no lane ring, or a lane ring without TradeLane equipment), as it
                // does at the last ring.
                TradeLaneRingRuntime* const newRing =
                    (nextRing != nullptr) ? TradeLaneRingFindOrCreate(nextRing, ring->sideKey, true) : nullptr;
                if (newRing != nullptr)
                {
                    if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_TRAVEL_FX) != 0 && ship == TlPlayerGameobj())
                        TlShipFlags184(ship) = (unsigned char)(TlShipFlags184(ship) | TRADE_LANE_FLAG_TUNNEL_FX);
                    TlAssignShipToRing(newRing, ship);
                }
                else if (nextRing != nullptr)
                {
                    // At the last ring the exit effect (FUN_00514bf0, as the ship nears it)
                    // stops the tunnel and lane effects; with a next ring the splash runs
                    // instead, so a next ring without a node ends them here as the other ways
                    // off a ring do (FUN_005139d0).
                    TlShipLeaveRingEffects(ring, ship);
                }
                else
                {
                    TlShipClearFlags(ship);
                }
            }
            node = next;
        }
        return nearest;
    }

    // The tail FUN_00513b40 and FUN_00516060's leave path share: the glow probe at the ring's
    // lane hardpoint in world space; with a nearest ship, the ring's tl_ring_active effect
    // restarted at the lane hardpoint (DAT_00674c60, into ring + 0x30) when its companion is no
    // longer alive and the node is active; the glow updated against the nearest ship's position;
    // false when the node has no ship and the glow is at or below 0.001 (double DAT_005c75f8),
    // else the glow handed to the effect (FUN_00514050) and true.
    bool TlRingGlowTail(TradeLaneRingRuntime* ring, CClientGameobj* nearest, float dt)
    {
        CClientGameobj* const ringGo = TlWatchedGameobj(ring);
        Vector hpLocal;
        TradeLaneRingLaneHardpoint(&hpLocal, ringGo, ring->sideKey);
        Vector hpWorld;
        HUDTransformPoint(&ringGo->GetTransform(), &hpWorld,
                          &hpLocal);
        Transform probe;
        TradeLaneRingMakeTranslationXform(&probe, &hpWorld);

        Vector const* probeShip = nullptr;
        if (nearest != nullptr)
        {
            probeShip = &nearest->GetPosition();
            if (CreateEffectCompanionAlive(&ring->effectCompanion) == 0 && ring->active != 0)
            {
                Archetype::CCliTradeLaneArchetype* const companion = TlTradeLaneCompanion(TlWatchedGameobj(ring));
                Vector hp;
                TradeLaneRingLaneHardpoint(&hp, TlWatchedGameobj(ring), ring->sideKey);
                Transform xform;
                TradeLaneRingMakeTranslationXform(&xform, &hp);
                CClientGameobj* const owner = TlWatchedGameobj(ring);
                long const index = TlWatchedGameobj(ring)->GetIndex();
                TlCreateEffectFromID(&CLI_EFFECT_FACTORY_C60, &companion->m_RingActive,
                                     owner, (int)index, &xform, &ring->effectCompanion);
            }
        }

        float const glow = TlGlowUpdate(ring, dt, &probe.translation, probeShip);
        if (ring->shipListCount == 0 && !((double)glow > 0.001))
            return false;
        TlNotifyGlowScale(ring, glow);
        return true;
    }

    // FUN_00513b40 -- false when the ring gameobj is gone; else the
    // ship pass (the FUN_005163e0 loop, inline in retail) and the glow tail.
    bool TlRingKeepAlive(TradeLaneRingRuntime* ring, float dt)
    {
        if (TlWatchedGameobj(ring) == nullptr)
            return false;
        CClientGameobj* const nearest = TlRingUpdateShips(ring);
        return TlRingGlowTail(ring, nearest, dt);
    }

    // FUN_005137c0 -- a node going to the free list: every listed ship
    // still in ObjDB gets the FUN_005139d0 body (inline here), every entry is erased, and the
    // ring's own companion is stopped and cleared. The watcher and the rest stay as they are.
    void TlDestroyRingRuntime(TradeLaneRingRuntime* ring)
    {
        if (ring->shipListCount != 0)
        {
            TlShipListNode* const head = TlShipListHead(ring);
            TlShipListNode* node = head->next;
            while (node != head)
            {
                CClientGameobj* const ship = ClientObjDB_FindObject(node->shipID, (int)ClientGameobjKind::SHIP);
                if (ship != nullptr)
                    TlShipLeaveRingEffects(ring, ship);
                TlShipListErase(ring, node);
                node = head->next;
            }
        }
        TlCompanionStopAndClear(&ring->effectCompanion);
    }

    // FUN_00515730 -- the node's destructor: the FUN_005137c0 ship pass
    // (with FUN_00515640 for the player's tunnel companion), the ring companion stopped and
    // cleared, then the members torn down in reverse order (companion release, watcher, list).
    void TlRingRuntimeDestruct(TradeLaneRingRuntime* ring)
    {
        if (ring->shipListCount != 0)
        {
            TlShipListNode* const head = TlShipListHead(ring);
            TlShipListNode* node = head->next;
            while (node != head)
            {
                CClientGameobj* const ship = ClientObjDB_FindObject(node->shipID, (int)ClientGameobjKind::SHIP);
                if (ship != nullptr)
                    TlShipLeaveRingEffects(ring, ship);
                TlShipListErase(ring, node);
                node = head->next;
            }
        }
        TlCompanionStopAndClear(&ring->effectCompanion);
        CliEffectCompanionClear(&ring->effectCompanion); // the member's own release
        ring->ringWatcher.Set(nullptr);
        TlShipListNode* const head = TlShipListHead(ring);
        TlShipListNode* node = head->next;
        while (node != head)
        {
            TlShipListNode* const next = node->next;
            TlShipListErase(ring, node);
            node = next;
        }
        operator delete(head);
        ring->shipListSentinel = nullptr;
        ring->shipListCount = 0;
    }

    // FUN_00515b60 -- the ship leaves its node: no node, nothing; not listed there, FDUMP
    // "bad things (tm)"; listed, the FUN_00514f20 body when riding and the exit has not run, the
    // FUN_005139d0 body (both inlined in retail), erase.
    void TlShipLeaveCurrentRing(CClientGameobj* ship)
    {
        TradeLaneRingRuntime* const ring = TlShipRingPtr(ship);
        if (ring == nullptr)
            return;
        TlShipListNode* const node = TlShipListFind(ring, ship->GetID());
        if (node == nullptr)
        {
            TlBadThings();
            return;
        }
        if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0 && (TlShipFlags185(ship) & 4) == 0)
            TlLeaveOneshot14F20(ring, ship);
        TlShipLeaveRingEffects(ring, ship);
        TlShipListErase(ring, node);
    }

    // IBehaviorManager event 4 (a trade lane) to the player's CEqObj behavior manager, when the
    // player has one (inlined in both IClient slots). The player's object is
    // narrowed to a CEqObj ((class & 0x103) == 0x103) with no null test on the result.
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
        event.type = BehaviorManagerEvent::EVENT_TRADELANE;
        event.data = block;
        behavior->OnEvent(&event);
    }

    // The CShip narrowing of the IClient handlers ((class & 0x503) == 0x503).
    CShip* TlNarrowShip(CClientGameobj* gameobj)
    {
        CObject* const obj = gameobj->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SHIP))
            return nullptr;
        return static_cast<CShip*>(obj);
    }
}

void TradeLaneRingMakeTranslationXform(Transform* out, Vector const* translation)
{
    // FUN_00514010.
    MatrixSetIdentity(out->rotation);
    out->translation = *translation;
}

void TradeLaneRingLaneHardpoint(Vector* out, CClientGameobj* ringGameobj, unsigned char side)
{
    // FUN_00514110. The hardpoints are looked up once for the
    // process, on the ring's engine index (vt+0x1c); FindHardpoint_PS's result is not tested.
    if (!g_TlHPCached)
    {
        g_TlHPCached = true;
        long hpHandle = 0;
        HardpointInfo hpInfo = {};
        FindHardpointPS(ringGameobj->GetIndex(), "HpRightLane", hpHandle, hpInfo);
        g_TlHPRight = hpInfo.position;
        FindHardpointPS(ringGameobj->GetIndex(), "HpLeftLane", hpHandle, hpInfo);
        g_TlHPLeft = hpInfo.position;
    }
    if (side != 0)
        *out = g_TlHPRight;
    else
        *out = g_TlHPLeft;
}

TradeLaneRingRuntime* TradeLaneRingFindOrCreate(CClientGameobj* ringGameobj,
                                                  unsigned char side,
                                                  bool create)
{
    // FUN_00515200. m_TypeBits bit 7 of the narrowed solar, read with no null test.
    if (!TlNarrowSolar(ringGameobj)->IsLaneRing())
        return nullptr;

    for (TradeLaneRingRuntime* node = g_TlLiveRings.head; node != nullptr; node = node->liveNext)
    {
        if (TlWatchedGameobj(node) == ringGameobj && node->sideKey == side)
            return node;
    }
    if (!create)
        return nullptr;

    // Retail makes the node for any lane ring and then reads the companion of the ring's
    // TradeLane equipment with no null test (00515434); the port makes no node for a lane ring
    // without that equipment and answers as for a solar that is no lane ring.
    if (TlTradeLaneCompanion(ringGameobj) == nullptr)
        return nullptr;

    TradeLaneRingRuntime* ring = nullptr;
    if (g_TlFreeRings.count == 0)
    {
        // operator_new(0x40) and the inlined constructor.
        ring = new TradeLaneRingRuntime;
        ring->liveNext = nullptr;
        ring->livePrev = nullptr;
        ring->side = side;
        ring->shipListSentinel = TlNewShipListNode(nullptr, nullptr);
        ring->shipListCount = 0;
        ring->ringWatcher.Set(nullptr);
        ring->active = 1;
        TlGlowCtor(ring);
        CliEffectCompanionInit(&ring->effectCompanion, nullptr, nullptr, nullptr, nullptr);
    }
    else
    {
        // The free list's head, unlinked inline.
        ring = g_TlFreeRings.head;
        TlRingListRemove(&g_TlFreeRings, ring);
    }

    ring->active = 1;
    CWatchable const* watchTarget = nullptr;
    if (ringGameobj != nullptr)
        watchTarget = reinterpret_cast<CWatchable const*>(reinterpret_cast<unsigned char*>(ringGameobj) + 8);
    ring->ringWatcher.Set(watchTarget);
    ring->sideKey = side;

    Archetype::ICliObj* const companion = TlTradeLaneCompanion(TlWatchedGameobj(ring));

    // The lane hardpoint in world space made into a transform nothing reads (FUN_00514110
    // fills its cache as a side effect).
    Vector hpLocal;
    TradeLaneRingLaneHardpoint(&hpLocal, TlWatchedGameobj(ring), ring->sideKey);
    Vector hpWorld;
    HUDTransformPoint(&TlWatchedGameobj(ring)->GetTransform(),
                      &hpWorld, &hpLocal);
    Transform unused;
    TradeLaneRingMakeTranslationXform(&unused, &hpWorld);

    ring->glowScale = 0.0f;
    TlGlowSetRange(ring, 0.0f, TlCompanionFloat(companion, TL_ACTIVATION_END),
                   TlCompanionFloat(companion, TL_ACTIVATION_START));

    // Pushed in front of the live head (FUN_00404d50's body inlined).
    TlRingListInsert(&g_TlLiveRings, ring, g_TlLiveRings.head);
    return ring;
}

bool TradeLaneStartCommand(CClientGameobj* entranceRing, CClientGameobj* exitRing,
                           CClientGameobj* ship, unsigned char sideByte)
{
    // FUN_00515890.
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
    TradeLaneRingRuntime* const newRing = TradeLaneRingFindOrCreate(anchor, laneSide, true);
    // Retail reads the new node below with no null test (005159f6); the port ignores the command
    // when the anchor ring gets no node (a solar that is no lane ring, or a lane ring without
    // TradeLane equipment), as it does for rings that do not follow each other.
    if (newRing == nullptr)
        return false;

    TradeLaneRingRuntime* old = TlShipRingPtr(ship);
    if (old != nullptr && old != newRing)
    {
        TradeLaneRingFindOrCreate(anchor, laneSide, true); // result unused
        old = TlShipRingPtr(ship);
        if (old != nullptr)
        {
            TlShipListNode* const node = TlShipListFind(old, ship->GetID());
            if (node == nullptr)
            {
                TlBadThings();
            }
            else
            {
                // The FUN_005139d0 body is inlined in retail.
                if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0)
                    TlLeaveOneshot14F20(old, ship);
                TlShipLeaveRingEffects(old, ship);
                TlShipListErase(old, node);
            }
        }
    }

    // +0x184: the ring side against the exit ring (bit 1), riding (0x80), the node's side key
    // (bit 0).
    bool ringSide = false;
    exitRing->GetRingSide(ship->GetTransform(), &ringSide);
    unsigned char flags = TlShipFlags184(ship);
    unsigned char const sideBit = (unsigned char)((ringSide ? 1u : 0u) << 1);
    flags = (unsigned char)((((sideBit ^ flags) & TRADE_LANE_FLAG_RING_SIDE) ^ flags) | TRADE_LANE_FLAG_RIDING);
    flags = (unsigned char)(((newRing->sideKey ^ flags) & TRADE_LANE_FLAG_SIDE_KEY) ^ flags);
    TlShipFlags184(ship) = flags;
    if (sideByte != 0)
        TlShipFlags185(ship) = (unsigned char)(TlShipFlags185(ship) | 2u);

    TradeLaneRingRuntime* const current = TlShipRingPtr(ship);
    if (current != nullptr)
    {
        if (current == newRing)
        {
            if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0)
                TlOneshot14750(newRing, ship);
            return true;
        }
        TlShipLeaveCurrentRing(ship);
    }

    TlShipRingPtr(ship) = newRing;
    TlShipFlags185(ship) = (unsigned char)(TlShipFlags185(ship) & 0xfa);
    if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0)
        TlOneshot14750(newRing, ship);
    TlShipListPushBack(newRing, ship->GetID());
    return true;
}

void TradeLaneShipStop(CClientGameobj* ship)
{
    // FUN_00515e20: the FUN_00515b60 body again (no node: nothing;
    // not listed: FDUMP; listed: the FUN_00514f20 body when riding and the exit has not run, the
    // FUN_005139d0 body, erase).
    TlShipLeaveCurrentRing(ship);
}

bool TradeLaneShipGoHandler(CClientGameobj* ship, CClientGameobj* ringA,
                            CClientGameobj* ringB)
{
    // LAB_00546e90's tail (0x00546f2b).
    return TradeLaneStartCommand(ringA, ringB, ship, 0);
}

void TradeLaneDetachTick(float dt)
{
    // FUN_005135b0.
    CClientGameobj* const player = TlPlayerGameobj();
    if (player != nullptr)
    {
        CShip* const playerShip = TlNarrowShip(player);
        if (playerShip != nullptr && !playerShip->IsUsingTradelane() &&
            (TlShipFlags184(player) & TRADE_LANE_FLAG_RIDING) != 0)
        {
            TradeLaneRingRuntime* const ring = TlShipRingPtr(player);
            if (ring != nullptr)
            {
                TlShipListNode* const node = TlShipListFind(ring, player->GetID());
                if (node == nullptr)
                {
                    TlBadThings();
                }
                else
                {
                    if ((TlShipFlags184(player) & TRADE_LANE_FLAG_RIDING) != 0)
                        TlLeaveOneshot14F20(ring, player);
                    TlShipLeaveRingEffects(ring, player);
                    TlShipListErase(ring, node);
                }
            }
            TlCompanionStopAndClear(TlShipLaneCompanion(player));
            TlCompanionStopAndClear(TlShipTunnelCompanion(player));
        }
    }

    // A node FUN_00513b40 rejects leaves the live list for the tail of
    // the free list and is emptied (FUN_005137c0); the walk then goes on from the node *after* the
    // rejected one's successor, and restarts at the head when the rejected node was the last --
    // retail's cursor handling, kept as is.
    TradeLaneRingRuntime* cursor = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node = (cursor == nullptr) ? g_TlLiveRings.head : cursor->liveNext;
        if (node == nullptr)
            break;
        if (TlRingKeepAlive(node, dt))
        {
            cursor = node;
            continue;
        }
        cursor = node->liveNext;
        TlRingListRemove(&g_TlLiveRings, node);
        TlRingListInsert(&g_TlFreeRings, node, nullptr);
        TlDestroyRingRuntime(node);
    }
}

void TradeLaneShutdown()
{
    // FUN_00515500. Both walks keep retail's cursor: after a node
    // is handled the next one looked at is the successor of the handled node's successor (the
    // head again once that successor is null), so they stop as soon as that lookup is null.
    TradeLaneRingRuntime* after = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node = (after == nullptr) ? g_TlLiveRings.head : after->liveNext;
        if (node == nullptr)
            break;
        after = node->liveNext;
        TlRingListRemove(&g_TlLiveRings, node);
        TlRingListInsert(&g_TlFreeRings, node, nullptr);
        if (node->shipListCount != 0)
        {
            TlShipListNode* const head = TlShipListHead(node);
            TlShipListNode* entry = head->next;
            while (entry != head)
            {
                CClientGameobj* const ship = ClientObjDB_FindObject(entry->shipID, (int)ClientGameobjKind::SHIP);
                if (ship != nullptr)
                    TlShipLeaveRingEffects(node, ship);
                TlShipListErase(node, entry);
                entry = head->next;
            }
        }
        TlCompanionStopAndClear(&node->effectCompanion);
    }

    TradeLaneRingRuntime* freeAfter = nullptr;
    for (;;)
    {
        TradeLaneRingRuntime* const node =
            (freeAfter == nullptr) ? g_TlFreeRings.head : freeAfter->liveNext;
        if (node == nullptr)
            break;
        freeAfter = node->liveNext;
        TlRingListRemove(&g_TlFreeRings, node);
        TlRingRuntimeDestruct(node);
        delete node; // FUN_005b7e1d
    }
}

void TradeLaneRingSideCommand(CClientGameobj* ringGameobj, unsigned shipID, bool activate)
{
    // FUN_00516060.
    CClientGameobj* const ship = ClientObjDB_FindObject(shipID, (int)ClientGameobjKind::SHIP);
    if (ship == nullptr)
        return;

    if (!activate)
    {
        TradeLaneRingRuntime* const ring = TlShipRingPtr(ship);
        if (ring == nullptr)
            return;
        TlShipListNode* const node = TlShipListFind(ring, ship->GetID());
        if (node == nullptr)
        {
            TlBadThings();
            return;
        }
        if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0)
            TlLeaveOneshot14F20(ring, ship);
        TlShipLeaveRingEffects(ring, ship);
        TlShipListErase(ring, node);
        if (TlWatchedGameobj(ring) == nullptr)
            return;
        CClientGameobj* const nearest = TlRingUpdateShips(ring);
        TlRingGlowTail(ring, nearest, 0.0f);
        return;
    }

    if (TlShipRingPtr(ship) != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_TradeLaneCpp, 0x424,
              "tradelane activate: server activating a tradelane twice for the same ship. ignoring. ");
        TradeLaneRingRuntime* const old = TlShipRingPtr(ship);
        if (old != nullptr)
        {
            TlShipListNode* const node = TlShipListFind(old, ship->GetID());
            if (node == nullptr)
            {
                TlBadThings();
            }
            else
            {
                if ((TlShipFlags184(ship) & TRADE_LANE_FLAG_RIDING) != 0)
                    TlLeaveOneshot14F20(old, ship);
                TlShipLeaveRingEffects(old, ship);
                TlShipListErase(old, node);
                TlRingKeepAlive(old, 0.0f); // the answer is not used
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
        TradeLaneRingFindOrCreate(ringGameobj, (unsigned char)(direction ? 1u : 0u),
                                  true);
    if (newRing != nullptr)
        TlAssignShipToRing(newRing, ship);
}

void CClientGameobj::TradeLaneSolarActivate(bool activate, unsigned shipID)
{
    // FUN_005484c0. The object is narrowed with a null test only on
    // the pointer; m_TypeBits (+0xe0) is then read with no test.
    CObject* const obj = GetObject();
    CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
    if (solar->IsLaneRing())
        TradeLaneRingSideCommand(this, shipID, activate);
    if (!SinglePlayer())
        solar->Activate(activate, shipID);
}

unsigned char TradeLaneSolarLaneSwitch(CClientGameobj* solarGo, unsigned char shipLeft)
{
    // FUN_00516910. The first equip-FX wrapper (EquippedObj +0xb8 list) whose equipment is a
    // CETradeLaneEquip.
    EquipFXListNode* const head =
        static_cast<EquipFXListNode*>(static_cast<CClientEquippedObj*>(solarGo)->m_EquipFX.head);
    CClientEquip* wrapper = nullptr;
    for (EquipFXListNode* node = head->next; node != head; node = node->next)
    {
        if (CETradeLaneEquip::Cast(node->wrapper->m_Equip) != nullptr)
        {
            wrapper = node->wrapper;
            break;
        }
    }

    // Retail reads the ship count through the null wrapper of a ring without TradeLane
    // equipment (0x00516952); the port leaves the lane and its count as they are and returns
    // the ring's current flag.
    if (wrapper == nullptr)
        return static_cast<CClientSolarGameobj*>(solarGo)->m_TradeLaneIdle;

    // The count of ships using the lane.
    int* const shipCount = CliTradeLaneEquipFXShipCount(wrapper);
    if (shipLeft != 0)
        *shipCount = *shipCount - 1;
    else
        *shipCount = *shipCount + 1;

    // Ships still on it: the host's effect list is cleared of the effects of type 0x28 (EFT_LANE_TUBE);
    // none left: the lane one-shots again (FUN_00516d10).
    if (*shipCount != 0)
        CliEffectListClear(&wrapper->m_Host->m_EffectList, 0x28);
    else
        CliTradeLaneEquipFXAttachLaneEffects(wrapper);

    // For the side-1 node, then the side-0 node, of this ring (looked up,
    // never created): +0x1d = "no ship is using the lane"; while ships use it, the node's
    // tl_ring_active effect is stopped and released when still alive (the FUN_00503330 test
    // inline, then the FUN_00515640 body inline).
    unsigned char const noShips = (*shipCount == 0) ? 1u : 0u;
    unsigned char const sides[2] = {1, 0};
    for (int index = 0; index < 2; ++index)
    {
        TradeLaneRingRuntime* const ring = TradeLaneRingFindOrCreate(solarGo, sides[index], false);
        if (ring == nullptr)
            continue;
        ring->active = noShips;
        if (noShips != 0)
            continue;
        if (CreateEffectCompanionAlive(&ring->effectCompanion) != 0)
            TlCompanionStopAndClear(&ring->effectCompanion);
    }
    return noShips;
}

void TradeLaneSPObjActivate(unsigned objectID, bool activate, unsigned shipID)
{
    // FUN_0053d940.
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
    if (go == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_IClientSCpp, 0x5f0,
              "SPObjActivate failed... probably jump-gate in old system closing?\n");
        return;
    }
    if (go->m_ManagerKind == ClientGameobjKind::SOLAR)
    {
        go->TradeLaneSolarActivate(activate, shipID);
        return;
    }
    if (go->m_ManagerKind == ClientGameobjKind::SHIP)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_IClientSCpp, 0x5e8,
              "Combat mode no longer supported! (Ignorable)");
    }
}

void TradeLaneIClientGoTradelane(GoTradelaneInfo const* info)
{
    // LAB_0053c830 (IClient slot 6).
    BehaviorTradelaneEvent block;
    block.enteringLane = 1;
    block.exitRequested = 0;
    block.fastExit = (unsigned char)info->midLane;
    block.Pad03 = 0;
    block.speed = 0.0f;
    block.Field_0x08 = 0;
    block.shipID = info->objectID;
    block.entranceID = info->tradelaneRing1;
    block.exitID = info->tradelaneRing2;
    TlNotifyPlayerBehavior(&block);

    CClientGameobj* const ship = ClientObjDB_FindObject(info->objectID, (int)ClientGameobjKind::SHIP);
    if (ship != nullptr)
    {
        CShip* const shipObj = TlNarrowShip(ship);
        if (shipObj != nullptr)
            shipObj->UseTradelane(true);
    }
    CClientGameobj* const ring1 = ClientObjDB_FindObject(info->tradelaneRing1, (int)ClientGameobjKind::SOLAR);
    CClientGameobj* const ring2 = ClientObjDB_FindObject(info->tradelaneRing2, (int)ClientGameobjKind::SOLAR);
    if (ship != nullptr && ring1 != nullptr && ring2 != nullptr)
        TradeLaneStartCommand(ring1, ring2, ship, (unsigned char)info->midLane);
}

void TradeLaneIClientStopTradelane(unsigned shipID, unsigned entranceID)
{
    // LAB_0053c760 (IClient slot 7).
    BehaviorTradelaneEvent block;
    block.enteringLane = 0;
    block.exitRequested = 0;
    block.fastExit = 0;
    block.Pad03 = 0;
    block.speed = 0.0f;
    block.Field_0x08 = 0;
    block.shipID = shipID;
    block.entranceID = entranceID;
    block.exitID = 0;
    TlNotifyPlayerBehavior(&block);

    CClientGameobj* const ship = ClientObjDB_FindObject(shipID, (int)ClientGameobjKind::SHIP);
    if (ship == nullptr)
        return;
    CShip* const shipObj = TlNarrowShip(ship);
    if (shipObj != nullptr)
        shipObj->UseTradelane(false);
    TradeLaneShipStop(ship);
}
