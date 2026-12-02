// The in-space scene draw: the light grid, the per-object LOD pick and lighting, the draw queue
// that sorts and drains the objects far to near, and CGameCamera::DrawScene.
//
// The declarations are in space_scene_obj_draw.h. The retail call chain is listed after the
// includes.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp (scene draw) and Gameobj.cpp (object draw).

#include "Space/space_scene_obj_draw.h"
#include "bit_cast.h"

#include "alchemy.h"
#include "Space/Effects/beam_effect.h"
#include "Space/client_gameobj.h"
#include "Common/client_cliobj.h" // CliObjGetArchLODGlobals (FUN_004022d0), CliObjEnvmapMaterial
#include "Space/Environment/cli_asteroid.h"
#include "Space/Environment/nebula.h"
#include "Space/Effects/cli_launcher.h" // CliEffectCompanionClear (FUN_00502d90)
#include "Space/Effects/client_equip_fx.h"   // RemoveAppearanceInstanceValue (FUN_00532170)
#include "Space/client_objdb.h"
#include "common_archetype.h"
#include "common_cobject.h"
#include "common_iface.h"
#include "common_misc.h"
#include "common_universe.h"
#include "Space/Effects/effect_base.h"
#include "Space/Effects/effect_vertex_batch.h"
#include "Common/Graphics/engine_light.h"
#include "Space/Effects/effect_type_info.h"
#include "Space/Effects/effect_type_list.h"
#include "Core/game_options.h"
#include "Space/Effects/gate_tunnel.h"    // CGateTunnel::Draw (FUN_004ffab0)
#include "Core/globals.h"
#include "Space/HUD/hud_element_list.h"
#include "Space/Effects/jump_effect.h"    // JumpShipEffect::Tunnel (+0x24)
#include "Space/HUD/hud_waypoint.h"   // HUDWaypointGetObjectCount / HUDWaypointGetObject (FUN_004c83c0 / 83e0)
#include "Common/Graphics/part_cache.h"
#include "Space/Cameras/space_camera.h"
#include "Space/Cameras/space_camera_game.h"
#include "Space/player_behavior.h"
#include "Core/perf_options.h"
#include "Common/Graphics/screen_quad_state.h"
#include "Space/Environment/star_sphere.h"    // GetStarSphereList (FUN_0050c620)
#include "Space/Environment/star_sys.h"
#include "Space/Environment/texture_panels.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"

#include "DALib.h"
#include "dacom.h"
#include "dacom_iids.h"
#include "engine/engbase.h"
#include "common_csys.h"
#include "x86math.h"
#include "render/IFLAppearance.h"
#include "render/rendcomp.h"
#include "render/IRenderPipeline.h"
#include "render/shading.h"
#include "soundmanager.h"

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <new>
#include <vector>
#include <windows.h>

// ============================================================================
// Retail chain (listing-verified entry points):
//   FUN_0051b250  camera +0x78
//   FUN_0051c200  GetBucket(0xfdff) + Fill(DAT_00613ec8) + enqueue FUN_0051f2c0
//   FUN_0051eda0  sort: MSVC6 introsort DistSq descending (far first)
//                 n<17 insertion; else FUN_0051fd90 partition + FUN_0051fc90
//   FUN_0051f810  FUN_00422910 perspective re-push, then drain nodes
//                 + g_MaterialBatcher FlushAll(+0x28) per object
//   FUN_00539980  LOD via +0x17c (FUN_00539820) → get_index → Renderer Slot7
//
// Note: +0x17c/+0x180/+0x184 on Gameobj are VTABLE slots, not data fields.
//   +0x17c = FUN_00539820 (LOD pick)
//   +0x180 = empty stub (IDPMsgHandler::OnDisconnect)
//   +0x184 = FUN_00539b40 (vtable method — lighting prep → FUN_005554d0)
// Data fields used by the draw path: +0x34/+0x38/+0x3c on CClientGameobj.
// ============================================================================

namespace
{
    // DAT_006752f0.. — five growable pointer vectors.
    constexpr unsigned DRAW_BUCKET_COUNT = 5;
    constexpr unsigned OBJ_DB_TYPE_MASK = OBJ_SOLAR_NO_WAYPOINT_MASK;
    // DAT_00613ec8 — Fill query radius.
    constexpr float OBJ_DB_FILL_RANGE = 10000.0f;
    // DAT_005dc35c — DistSq threshold for near/far bucket bit.
    constexpr float NEAR_BUCKET_DIST_SQ = 40000.0f;
    // DAT_006164d0 default (FUN_00410130); distance gate in FUN_0051f2c0.
    float g_SpaceDrawRange = 20000.0f;

    // The queue's nodes are retail's ZItem family (RTTI: abstract base `Zitem`, no vftable of
    // its own; four leaves). Two slots each; the push site stores the vftable inline:
    //   ZItemNebula        vftable 0x005dc01c {LAB_0051ba00 Draw, LAB_00517320}  size 0xc
    //   ZItemAsteroidField vftable 0x005dc034 {LAB_0051bdf0 Draw, LAB_00517320}  size 0x10
    //   ZItemPlanetRing    vftable 0x005dc06c {LAB_0051c1e0 Draw, LAB_00517320}  size 0x10
    //   ZItemGameObject    vftable 0x005dc364 {LAB_0051f7a0 Draw, LAB_0051f780}  size 0x10
    // Allocation is FUN_0051ec80 (ZItemAlloc) by size; release is plain free() (FUN_0051ed20,
    // FUN_0051fbc0) -- no destructor slot, and nothing ever returns a node to either Heap.
    // The drain FUN_0051f810 calls slot 0. Slot 1 has no caller in the draw queue; it returns
    // the item's category (game objects: ship 0, solar 1; everything else 2).
    enum DrawNodeKind : uintptr_t
    {
        DRAW_NODE_GAMEOBJ = 0,
        DRAW_NODE_ASTEROID_FAR = 1,
        DRAW_NODE_TEXTURE_PANEL_PIECE = 2,
    };
    // Zitem (abstract): vftable +0, sort key +4, the drawn object +8.
    struct CFZItem
    {
        virtual void Draw(CSpaceCamera* cam) = 0; // vt+0x00
        virtual int GetCategory() = 0;                 // vt+0x04
        float m_DistSq;           // +0x04  sort key
        void* m_Object;           // +0x08  Gameobj* / CNebulaEffect* / FCliAsteroid* / CTexturePanels*
    };
    static_assert(sizeof(CFZItem) == 0xc, "Zitem sizeof 0xc");

    // ZItemNebula, vftable 0x005dc01c; Object = the StarSys nebula.
    struct CFZItemNebula final : CFZItem
    {
        // LAB_0051ba00: Object vt+0x10 (DrawFogShell)(Cam), then Object vt+0x14
        // (DrawExteriorBitsPass)(Cam). No test of the object or either slot.
        void Draw(CSpaceCamera* cam) override;
        // LAB_00517320: return 2.
        int GetCategory() override { return 2; }
    };
    static_assert(sizeof(CFZItemNebula) == 0xc, "ZItemNebula sizeof 0xc");

    // ZItemGameObject, vftable 0x005dc364.
    struct CFZItemGameObject final : CFZItem
    {
        // LAB_0051f7a0: Object->vt+0x188(discarded OutLod, Cam, LodWord, 0, 0).
        void Draw(CSpaceCamera* cam) override;
        // LAB_0051f780: Object +0x1c (ManagerKind) 1 -> 0, 2 -> 1, anything else -> 2.
        int GetCategory() override;
        unsigned m_LODWord;       // +0x0c  packed LOD
    };
    static_assert(sizeof(CFZItemGameObject) == 0x10, "ZItemGameObject sizeof 0x10");

    // ZItemAsteroidField, vftable 0x005dc034.
    struct CFZItemAsteroidField final : CFZItem
    {
        // LAB_0051bdf0: FUN_00522850(this = Object, Cam, LodWord).
        void Draw(CSpaceCamera* cam) override;
        // LAB_00517320: return 2.
        int GetCategory() override { return 2; }
        unsigned m_LODWord;       // +0x0c  piece index
    };
    static_assert(sizeof(CFZItemAsteroidField) == 0x10, "ZItemAsteroidField sizeof 0x10");

    // ZItemPlanetRing, vftable 0x005dc06c (the object is the ring's CTexturePanels).
    struct CFZItemPlanetRing final : CFZItem
    {
        // LAB_0051c1e0: Object vt+0x10 (slot 4 DrawPiece)(Cam, LodWord), dispatched
        // through the object's vtable by TexturePanelsDrawPiece (texture_panels.h).
        void Draw(CSpaceCamera* cam) override;
        // LAB_00517320: return 2.
        int GetCategory() override { return 2; }
        unsigned m_LODWord;       // +0x0c  piece index
    };
    static_assert(sizeof(CFZItemPlanetRing) == 0x10, "ZItemPlanetRing sizeof 0x10");

    struct DrawBucket
    {
        std::vector<CFZItem*> nodes;
    };

    // DAT_00675350 / DAT_00675340 (static initializers LAB_0051ec20 / LAB_0051ec50).
    Heap g_DrawNodeHeap(0x10, -1);
    Heap g_DrawNodeHeap12(0xc, -1);
    // DAT_006752f0..0x0067533f -- five 0x10-byte vectors (LAB_0051ecb0 constructs them).
    DrawBucket g_Buckets[DRAW_BUCKET_COUNT];

    // FUN_0051ec80 -- every caller passes 0xc or 0x10.
    void* ZItemAlloc(size_t size)
    {
        if (size == 0xc)
            return g_DrawNodeHeap12.Malloc();
        if (size == 0x10)
            return g_DrawNodeHeap.Malloc();
        return malloc(size);
    }
    // DAT_0067524c / DAT_00675244 / DAT_00675248 / DAT_00675230 — field enclosure.
    // 4c: 0=none, 1=partial, 2=fully inside. 44: selected field object. 48: radius². 30: best score.
    int g_FieldEnclosure = FIELD_ENCLOSURE_NONE;
    CNebulaEffect* g_FieldController = nullptr;
    float g_FieldRadiusSq = 0.0f;
    // DAT_00675230 is seeded at load by the static initializer LAB_0051b2d0 to DAT_006164d0
    // squared, DAT_006164d0 being 20000 by then.
    float g_FieldBestScore = 20000.0f * 20000.0f;
    // DAT_0067517c (FUN_0050c620) is the live star list; it lives in star_sphere.cpp
    // (GetStarSphereList), filled by FUN_0050c630 from the solar ini reader's "star" key.

    // DAT_00675368 (draw-queue object DAT_00675360 +8) — the pass's far plane, written only by
    // FUN_0051c200 and read back by FUN_0051f2c0 / FUN_0051f950.
    float g_DrawCtxZFar = 250000.0f;
    // DAT_00675364 (draw-queue object +4) — FUN_0051c200's second argument. Nothing reads it.
    unsigned g_DrawCtxParam2 = 0;
    // DAT_00610534
    constexpr float DEFAULT_Z_FAR = 250000.0f;
    // DAT_006164d4 — FUN_00410130: 1000+20000; jump-arm SetNearFar far arg.
    float g_SpaceDrawFar = 21000.0f;
    // DAT_00675360 (draw-queue object +0) — FUN_0051c200's first argument.
    unsigned g_SceneLayerFlags = 0;

    // Effect type live lists: g_EffectTypeBuckets in effect_type_list.cpp (DAT_00674ce0..).

    // DAT_006798f8/f9/fa — [Ambient] color bytes, and DAT_0067986c/6d/6e — the working copy
    // after the AMBIENT option add. Both are StarSys globals (star_sys.cpp); FUN_005554d0
    // below is a StarSys.cpp function that reads and writes them.
    unsigned char (&g_AmbientBaseRGB)[3] = g_StarSysAmbientRGB;
    unsigned char (&g_AmbientWorkRGB)[3] = g_StarSysAmbientWorkRGB;
    // DAT_00679868/69/6a — lerped ambient when the object's nebula supplies RGB.
    unsigned char g_AmbientLerpRGB[3] = {0, 0, 0};

    // DAT_00678980..9c — embedded light-grid root node (FUN_00537c30 / FUN_00537d20).
    // Layout: Child[4] @+0, Payload @+0x10, CellX @+0x14, CellZ @+0x18, halfSize @+0x1c.
    struct FLightGridPayload
    {
        FLightGridPayload* next; // +0
        CEngineLight* light;     // +4
        int ix;                  // +8
        int iz;                  // +0xc
        int range;               // +0x10
    };
    struct FLightGridNode
    {
        FLightGridNode* child[4]; // +0,+4,+8,+0xc
        FLightGridPayload* payload; // +0x10
        int cellX;                // +0x14
        int cellZ;                // +0x18
        int halfSize;             // +0x1c
    };
    static_assert(sizeof(FLightGridPayload) == 0x14, "payload node 0x14");
    static_assert(sizeof(FLightGridNode) == 0x20, "tree node 0x20");

    FLightGridNode g_LightGridRoot = {};
    // DAT_00675578 — 256×0x14 payload pool; free head DAT_00676978.
    FLightGridPayload g_LightPayloadPool[256] = {};
    FLightGridPayload* g_LightPayloadFree = nullptr;
    // DAT_0067697c — 256×0x20 tree pool; free head DAT_0067897c.
    FLightGridNode g_LightTreePool[256] = {};
    FLightGridNode* g_LightTreeFree = nullptr;

    bool CameraHasWatchedObject(CSpaceCamera* cam)
    {
        // FUN_0051b250's head: the watcher at +0xc0 set, and the object it yields (watcher - 8)
        // non-null. There is no test of `this`; the caller test lives in SpaceApp::Update.
        CGameCamera* gc = reinterpret_cast<CGameCamera*>(cam);
        const void* watched = gc->m_Watched.Target();
        if (watched == nullptr)
            return false;
        if (reinterpret_cast<uintptr_t>(watched) == 8)
            return false;
        return true;
    }

    // FUN_0051ed20 (thiscall on the queue DAT_00675360) -- for each of the five bucket vectors:
    // free() every pointer (null included) then erase the whole range (the storage stays). The
    // nodes came from Heap::Malloc, which on an empty free list is malloc(m_ElementSize), and
    // nothing ever pushes onto those free lists, so free() is the matching release.
    void ClearBuckets()
    {
        for (unsigned b = 0; b < DRAW_BUCKET_COUNT; ++b)
        {
            DrawBucket& buck = g_Buckets[b];
            for (size_t i = 0; i < buck.nodes.size(); ++i)
                free(buck.nodes[i]);
            buck.nodes.clear();
        }
    }

    // FUN_0051f140 -- push_back of Node onto bucket vector 2 (DAT_00675310). The pointer is
    // appended as given, null too.
    void ZItemQueuePushBucket2(CFZItem* node)
    {
        g_Buckets[2].nodes.push_back(node);
    }

    // The ZItemNebula push inlined three times in FUN_0051b730; the pointer -- null when the
    // heap failed -- goes to bucket 2 through FUN_0051f140.
    void PushNebulaZItem(float score, void* nebula)
    {
        void* const mem = ZItemAlloc(0xc);
        CFZItem* node = nullptr;
        if (mem != nullptr)
        {
            node = new (mem) CFZItemNebula();
            node->m_DistSq = score;
            node->m_Object = nebula;
        }
        ZItemQueuePushBucket2(node);
    }

    // FUN_0051b730 (thiscall on the camera) -- pick the field controller DAT_00675244 among the
    // StarSys nebulae; every other one is queued as a ZItemNebula in bucket 2 (FUN_0051f140),
    // drawn by FUN_0051f8d0's far pass. No test of the camera, a nebula, its zone or any vtable
    // entry.
    void SelectFieldControllers(CSpaceCamera* cam)
    {
        // Best score = DAT_006164d0 squared (stored float).
        g_FieldBestScore = (float)((double)g_SpaceDrawRange *
                                              g_SpaceDrawRange);
        g_FieldController = nullptr;
        g_FieldEnclosure = FIELD_ENCLOSURE_NONE;
        g_FieldRadiusSq = 0.0f;

        // [EFFECTS] and NEBULA.
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;
        if (GetGameOption(GAME_OPT_NEBULA) == 0)
            return;

        ICamera* const camera = AsCamera(cam);

        // FUN_005553a0's list.
        std::list<CNebulaEffect*>& nebulae = StarSysNebulaList();
        for (std::list<CNebulaEffect*>::iterator it = nebulae.begin(); it != nebulae.end(); ++it)
        {
            CNebulaEffect* const field = *it;

            // d = zone - camera, kept unrounded.
            Universe::IZone* const zone = field->GetZone();
            const Vector* const camPos = camera->GetPosition();
            float const* const zonePos = &zone->GetPos().x;
            const double dz = (double)zonePos[2] - camPos->z;
            const double dy = (double)zonePos[1] - camPos->y;
            const double dx = (double)zonePos[0] - camPos->x;

            // |d| by one Newton step of the 0x5f3759df estimate; the sum and Dist are stored as
            // floats.
            const double sumSq = dx * dx + dy * dy + dz * dz;
            const float sumSqF = (float)sumSq;
            int sumBits = BitCast<int>(sumSqF);
            const int estimateBits = 0x5f3759df - (sumBits >> 1);
            float estimate = BitCast<float>(estimateBits);
            const double newton =
                (1.5f - (double)estimate * estimate * sumSq * 0.5f) * estimate;
            const float dist = (float)(newton * sumSq);

            // Each intermediate is stored as a float.
            const float invDist = (float)(1.0 / dist);
            Vector dir;
            dir.x = (float)(invDist * dx);
            dir.y = (float)(invDist * dy);
            dir.z = (float)(invDist * dz);

            // Dist beyond the zone's extent along that direction (greater or unordered) scores
            // (Dist - hit)^2, otherwise 0.
            const float zoneHit = (float)zone->GetRadiusAlong(dir);
            float score = 0.0f;
            if (!(dist <= zoneHit))
            {
                const double beyond = (double)dist - zoneHit;
                score = (float)(beyond * beyond);
            }

            // Once a controller level is set, every further nebula is deferred with its score.
            if (g_FieldEnclosure != FIELD_ENCLOSURE_NONE)
            {
                PushNebulaZItem(score, field);
                continue;
            }

            const float enclose = field->ZoneExteriorFactor((const float*)camera->GetPosition());

            // Fully inside: quality 2, the queue emptied (FUN_0051ed20), done.
            if (enclose >= 1.0f)
            {
                g_FieldEnclosure = FIELD_ENCLOSURE_INSIDE;
                g_FieldController = field;
                const double radius = field->GetFogEnd();
                g_FieldRadiusSq = (float)(radius * radius);
                ClearBuckets();
                return;
            }

            // Strictly above 0 (ordered) -- partial: the previous controller is deferred with
            // the best score, this one becomes it at quality 1.
            if (enclose > 0.0f)
            {
                if (g_FieldController != nullptr)
                    PushNebulaZItem(g_FieldBestScore, g_FieldController);
                g_FieldEnclosure = FIELD_ENCLOSURE_PARTIAL;
                g_FieldController = field;
                const double radius = field->GetFogEnd();
                g_FieldRadiusSq = (float)(radius * radius);
                continue;
            }

            // Outside -- a score strictly below the best (>= and unordered are deferred)
            // replaces it, deferring the previous controller.
            if (!(score < g_FieldBestScore))
            {
                PushNebulaZItem(score, field);
                continue;
            }
            if (g_FieldController != nullptr)
                PushNebulaZItem(g_FieldBestScore, g_FieldController);
            g_FieldBestScore = score;
            g_FieldController = field;
        }
    }



    // DAT_006789d0 -- Gameobj.cpp's lazily acquired math engine (FUN_005b73e0 on first use).
    CI3DMathEngine* g_GameobjMathEngine = nullptr;
}

    // FUN_00533880 -- QI DALib::g_Engine (no null test) for IFLAppearance; a failed QI still
    // releases a non-null local. Then Slot3 with no null test on the interface. The local is a
    // smart pointer in retail; nothing between QI and the release can throw.
    bool SetAppearanceInstanceValue(InstanceIndex instID, void* archPath)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) < 0)
        {
            if (ifl != nullptr)
                ifl->Release();
            return false;
        }
        bool const ok = ifl->SetInstanceValue((int)instID, archPath) >= 0;
        if (ifl != nullptr)
            ifl->Release();
        return ok;
    }

    // FUN_00533930 -- the same shape as FUN_00533880 around Slot8.
    bool GetAppearanceOverrideMaterial(unsigned long index, void** out)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) < 0)
        {
            if (ifl != nullptr)
                ifl->Release();
            return false;
        }
        bool const ok = ifl->GetOverrideMaterial(index, out) >= 0;
        if (ifl != nullptr)
            ifl->Release();
        return ok;
    }

namespace
{

    // FUN_00532170 is RemoveAppearanceInstanceValue in client_equip_fx.cpp, next to its other
    // caller, the cloak wrapper's notify.


    // FUN_004f70c0 — 1.0 - DAT_006129c8, returned on the FPU, never rounded to a float.
    double EffectPerfOneMinus()
    {
        return 1.0 - (double)GetPerfGenericEffectPerf();
    }

    // The body shared by LAB_00537ba0, FUN_00537c30 and FUN_005382f0: the root's first seven
    // dwords (DAT_00678980..98) zeroed, halfSize (DAT_0067899c) set, and each pool rethreaded
    // through its first dword only (element i -> element i-1, the head the last element).
    void LightGridResetPools(int rootHalfSize)
    {
        g_LightGridRoot.child[0] = nullptr;
        g_LightGridRoot.child[1] = nullptr;
        g_LightGridRoot.child[2] = nullptr;
        g_LightGridRoot.child[3] = nullptr;
        g_LightGridRoot.payload = nullptr;
        g_LightGridRoot.cellX = 0;
        g_LightGridRoot.cellZ = 0;
        g_LightGridRoot.halfSize = rootHalfSize;

        FLightGridPayload* payloadPrev = nullptr;
        for (int i = 0; i < 256; ++i)
        {
            g_LightPayloadPool[i].next = payloadPrev;
            payloadPrev = &g_LightPayloadPool[i];
        }
        g_LightPayloadFree = payloadPrev;

        FLightGridNode* treePrev = nullptr;
        for (int i = 0; i < 256; ++i)
        {
            g_LightTreePool[i].child[0] = treePrev;
            treePrev = &g_LightTreePool[i];
        }
        g_LightTreeFree = treePrev;
    }

    // DAT_006789a0 -- the grid extent: 0x8ca0 from the static initializer, 0x30d40 once
    // FUN_00537c30 has run. FUN_005382f0 halves it into the root's halfSize.
    int g_LightGridExtent = 0;

    // LAB_00537ba0 (XC static initializer): extent 0x8ca0, halfSize 0x4650, pools threaded.
    bool LightGridStaticInit()
    {
        g_LightGridExtent = 0x8ca0;
        LightGridResetPools(0x4650);
        return true;
    }
    bool const LIGHT_GRID_STATIC_INIT = LightGridStaticInit();

    FLightGridNode* LightGridAllocTreeNode()
    {
        FLightGridNode* node = g_LightTreeFree;
        if (node == nullptr)
            return nullptr;
        g_LightTreeFree = reinterpret_cast<FLightGridNode*>(node->child[0]);
        node->child[0] = nullptr;
        node->child[1] = nullptr;
        node->child[2] = nullptr;
        node->child[3] = nullptr;
        node->payload = nullptr;
        return node;
    }

    FLightGridPayload* LightGridAllocPayload()
    {
        FLightGridPayload* node = g_LightPayloadFree;
        if (node == nullptr)
            return nullptr;
        g_LightPayloadFree = node->next;
        node->next = nullptr;
        return node;
    }

    // FUN_00537d20 — insert light record into the XZ quadtree (thiscall on pool owner).
    void LightGridInsert(FLightGridNode* node, int const* record5)
    {
        if (node == nullptr || record5 == nullptr)
            return;

        int radius = record5[4];
        FLightGridNode* cur = node;
        while (radius <= cur->halfSize)
        {
            int relX = record5[2] - cur->cellX;
            int relZ = record5[3] - cur->cellZ;

            if (relX < radius)
            {
                if (relZ < radius)
                {
                    FLightGridNode* child = cur->child[1];
                    if (child == nullptr)
                    {
                        child = LightGridAllocTreeNode();
                        if (child == nullptr)
                            goto AfterChild1;
                        int half = cur->halfSize / 2;
                        child->halfSize = half;
                        child->cellX = cur->cellX - half;
                        child->cellZ = cur->cellZ - half;
                        cur->child[1] = child;
                    }
                    LightGridInsert(child, record5);
                }
            AfterChild1:
                if (-relZ < radius)
                {
                    FLightGridNode* child = cur->child[3];
                    if (child == nullptr)
                    {
                        child = LightGridAllocTreeNode();
                        if (child == nullptr)
                            goto AfterChild3;
                        int half = cur->halfSize / 2;
                        child->halfSize = half;
                        child->cellX = cur->cellX - half;
                        child->cellZ = cur->cellZ + half;
                        cur->child[3] = child;
                    }
                    LightGridInsert(child, record5);
                }
            }
        AfterChild3:
            if (radius <= -relX)
                return;
            if (relZ < radius)
            {
                FLightGridNode* child = cur->child[0];
                if (child == nullptr)
                {
                    child = LightGridAllocTreeNode();
                    if (child == nullptr)
                        goto AfterChild0;
                    int half = cur->halfSize / 2;
                    child->halfSize = half;
                    child->cellX = cur->cellX + half;
                    child->cellZ = cur->cellZ - half;
                    cur->child[0] = child;
                }
                LightGridInsert(child, record5);
            }
        AfterChild0:
            if (radius <= -relZ)
                return;
            {
                FLightGridNode* child = cur->child[2];
                if (child == nullptr)
                {
                    child = LightGridAllocTreeNode();
                    if (child == nullptr)
                        return;
                    int half = cur->halfSize / 2;
                    child->halfSize = half;
                    child->cellX = cur->cellX + half;
                    child->cellZ = cur->cellZ + half;
                    cur->child[2] = child;
                }
                radius = record5[4];
                cur = child;
            }
        }

        FLightGridPayload* payload = LightGridAllocPayload();
        if (payload == nullptr)
            return;
        payload->next = cur->payload;
        payload->light = reinterpret_cast<CEngineLight*>((uintptr_t)(
            (unsigned)record5[1]));
        payload->ix = record5[2];
        payload->iz = record5[3];
        payload->range = record5[4];
        cur->payload = payload;
    }

    // FUN_00537c30 — reset pools + insert every Flags&8 light from DAT_00675570.
    void LightGridRebuildImpl()
    {
        g_LightGridExtent = 0x30d40;
        LightGridResetPools(0x186a0);

        for (CEngineLight* light = EngineLightGameListHead(); light != nullptr;
             light = EngineLightGameListNext(light))
        {
            if ((light->m_Flags & LIGHT_FLAG_ENABLED) == 0)
                continue;
            int record[5];
            record[0] = 0;
            record[1] = (int)reinterpret_cast<uintptr_t>(light);
            record[2] = (int)light->m_Position.x;
            record[3] = (int)light->m_Position.z;
            record[4] = (int)light->m_D3d.range;
            LightGridInsert(&g_LightGridRoot, record);
        }
    }
} // namespace

void LightGridRebuild()
{
    LightGridRebuildImpl();
}

void LightGridReset()
{
    // FUN_005382f0: halfSize = DAT_006789a0 / 2 (signed, rounds toward zero), then the same
    // root/pool reset.
    LightGridResetPools(g_LightGridExtent / 2);
}

namespace
{
    // DAT_00674f3c -- the screen-quad list key the effects pass flushes; its static initializer
    // LAB_004f6ed0 sets it to -1 and nothing else writes it. -1 is FUN_00403ea0's "current
    // list" key DAT_0061648c: the container of the current material key is flushed.
    unsigned long g_EffectsListKey = 0xffffffff;

    // FUN_00538200 (thiscall on the pool DAT_00675578). `this` is only handed on to the
    // recursion, so the port drops it. A null node returns 0; nothing else is tested. The node
    // itself goes first when it holds a payload, then the children in retail's order (signed
    // compares); each writes after what is already collected.
    int LightTreeCollect(FLightGridNode** outSlot, FLightGridNode* node, int const* query)
    {
        if (node == nullptr)
            return 0;
        int count = 0;
        if (node->payload != nullptr)
        {
            *outSlot = node;
            count = 1;
        }
        int const relX = query[2] - node->cellX;
        int const relZ = query[3] - node->cellZ;
        int const radius = query[4];
        if (relX < radius)
        {
            if (relZ < radius)
                count += LightTreeCollect(outSlot + count, node->child[1], query);
            if (-relZ < radius)
                count += LightTreeCollect(outSlot + count, node->child[3], query);
        }
        if (-relX >= radius)
            return count;

        if (relZ < radius)
            count += LightTreeCollect(outSlot + count, node->child[0], query);
        if (-relZ < radius)
            count += LightTreeCollect(outSlot + count, node->child[2], query);
        return count;
    }

    // FUN_00537f40. Nothing is tested and nothing is capped but the sorted list (0x100).
    int CollectNearbyLights(CEngineLight** outSlots, int maxSlots, float const* pos3, float radius,
                            unsigned char flag)
    {
        // The query's first two dwords are never written or read.
        int const ix = (int)pos3[0];
        int const iz = (int)pos3[2];
        int const ir = (int)radius;
        int query[5] = {};
        query[2] = ix;
        query[3] = iz;
        query[4] = ir;

        // The root first when it holds a payload, then FUN_00538200 into its children in the
        // same order as the recursion. Retail's frame holds 0x101 slots and bounds none of the
        // appends.
        FLightGridNode* scratch[0x101];
        int collected = 0;
        if (g_LightGridRoot.payload != nullptr)
        {
            scratch[0] = &g_LightGridRoot;
            collected = 1;
        }
        int const relX = ix - g_LightGridRoot.cellX;
        int const relZ = iz - g_LightGridRoot.cellZ;
        if (relX < ir)
        {
            if (relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.child[1], query);
            if (-relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.child[3], query);
        }
        if (-relX < ir)
        {
            if (relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.child[0], query);
            if (-relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.child[2], query);
        }

        // Every payload of every collected node, skipped when a payload of the same light is
        // already listed, else inserted by binary search on the range (descending). The count
        // stops at 0x100; an insertion point at the full count is dropped.
        FLightGridPayload* sorted[0x100];
        int sortedCount = 0;
        for (int i = 0; i < collected; ++i)
        {
            for (FLightGridPayload* pay = scratch[i]->payload; pay != nullptr; pay = pay->next)
            {
                bool listed = false;
                for (int j = 0; j < sortedCount; ++j)
                {
                    if (sorted[j]->light == pay->light)
                    {
                        listed = true;
                        break;
                    }
                }
                if (listed)
                    continue;

                int lo = 0;
                int hi = sortedCount;
                while (lo < hi)
                {
                    int const mid = (lo + hi) / 2;
                    if (pay->range < sorted[mid]->range)
                        lo = mid + 1;
                    else
                        hi = mid;
                }
                if (sortedCount < 0x100)
                    ++sortedCount;
                FLightGridPayload* carry = pay;
                for (int k = hi; k < sortedCount; ++k)
                {
                    FLightGridPayload* const next = sorted[k];
                    sorted[k] = carry;
                    carry = next;
                }
            }
        }

        // In sorted order, until MaxSlots are taken: with Flag clear a light whose +0xb4 bit 0
        // is set is passed over; the rest are kept when (x - px)^2 + (z - pz)^2 is below
        // (range + radius)^2 (x87, unrounded; unordered drops the light).
        int filterCount = 0;
        for (int i = 0; i < sortedCount; ++i)
        {
            if (filterCount >= maxSlots)
                break;
            FLightGridPayload* const pay = sorted[i];
            if (flag == 0 && (pay->light->m_Flags & LIGHT_FLAG_DYNAMIC) != 0)
                continue;
            double const dx = (double)pos3[0] - (double)pay->ix;
            double const dz = (double)pos3[2] - (double)pay->iz;
            double const reach = (double)pay->range + (double)radius;
            if (reach * reach > dz * dz + dx * dx)
            {
                outSlots[filterCount] = pay->light;
                ++filterCount;
            }
        }

        // Compacted in place through FUN_00410a40 on each kept light.
        int outCount = 0;
        for (int i = 0; i < filterCount; ++i)
        {
            CEngineLight* const light = outSlots[i];
            if (light->AffectsPoint(pos3, radius))
            {
                outSlots[outCount] = light;
                ++outCount;
            }
        }
        return outCount;
    }

    // FUN_00422440 is FogApplyColorAndRange (nebula.cpp) and FUN_004102c0 is
    // EngineLightApplyList (engine_light.cpp).

    // FUN_005554d0: NebulaBits is the containing nebula (Gameobj +0x38), fogFactor the float
    // lerp factor (Gameobj +0x3c); Camera is handed on to FUN_004104e0.
    void StarSysApplyObjectLighting(float const* pos3, float radius, ICamera* camera,
                                    unsigned nebulaBits, float fogFactor,
                                    unsigned char flag)
    {
        Win3DDisable(WIN3D_FOG); // FUN_00421ed0(0xb60)

        if (GetGameOption(GAME_OPT_LIGHTING) == 0)
        {
            EngineLightClearRegisteredList();
            unsigned char white[3] = {0xff, 0xff, 0xff};
            EngineLightSetAmbientRGBBytes(white);
            return;
        }

        int const ambientOpt = GetGameOption(GAME_OPT_AMBIENT);
        for (int c = 0; c < 3; ++c)
        {
            int sum = (int)g_AmbientBaseRGB[c] + ambientOpt;
            if (sum > 0xff)
                sum = 0xff;
            g_AmbientWorkRGB[c] = (unsigned char)sum;
        }

        // No nebula -> straight to the tail.
        unsigned char const* ambientPtr = g_AmbientWorkRGB;
        CNebulaEffect* const nebula = reinterpret_cast<CNebulaEffect*>((uintptr_t)nebulaBits);
        if (nebula != nullptr)
        {

            // The nebula's ambient bytes, or null (which skips the lerp but not the fog block).
            unsigned char const* const src = nebula->GetAmbientBytes();
            if (src != nullptr)
            {
                // Per channel: (src - work) * T + work + 0.5, truncated. No clamp: the low byte
                // of the truncated int is kept. The product of a 9-bit int and a float is exact
                // in double, as in the x87 register.
                float const t = fogFactor;
                for (int c = 0; c < 3; ++c)
                {
                    int const work = (int)g_AmbientWorkRGB[c];
                    int const diff = (int)src[c] - work;
                    double const v = (double)diff * (double)t +
                                     (double)work + 0.5;
                    g_AmbientLerpRGB[c] = (unsigned char)(int)v;
                }
                ambientPtr = g_AmbientLerpRGB; // DAT_00679868
            }

            // FUN_00422440 with the arguments evaluated right to left: the fog end for a
            // position (FUN_00509680), the fog start (LAB_00509660), the fog colour
            // (LAB_00509480).
            float const fogEnd = nebula->FogFactor(pos3);
            float const fogStart = nebula->GetFogStart();
            ColorRGB fogColor;
            float const* const fogRGB = nebula->CopyFogRGB(&fogColor.r);
            FogApplyColorAndRange(fogRGB, fogStart, fogEnd);
        }

        // The shared tail: FUN_00410240, FUN_00537f40, FUN_004102c0.
        EngineLightSetAmbientRGBBytes(ambientPtr);

        CEngineLight* lightSlots[4] = {};
        int const count = CollectNearbyLights(lightSlots, 4, pos3, radius, flag);
        EngineLightApplyList(lightSlots,
                             (unsigned)count, camera, pos3);
    }

    // FUN_004fd040 (thiscall on GameObject+0x28) -- walk from the sentinel's next until the
    // node is the sentinel again. A node whose particle is live (non-null, +8 bit 1 clear) is
    // kept. So is one whose sound's IsActive returns non-zero, and one whose light's anim keys
    // (+0xd4) are null. Every other node is unlinked (prev->next = next, next->prev = prev), its companion cleared (FUN_00502d90),
    // the node freed (FUN_005b7e1d), and the count (+8) decremented. A kept node with a particle
    // gets particle +8 |= 1 and FUN_004f7af0. No test of the list or the sentinel.
    void GameobjSweepEffectList(GameobjEffectList* list)
    {
        EffectListNode* node = list->m_Head->next;
        while (node != list->m_Head)
        {
            EffectCompanion* const companion = &node->companion;
            bool keep = companion->effect != nullptr && (companion->effect->m_EffectFlags & 2) == 0;
            if (!keep && companion->sound != nullptr && companion->sound->IsActive() != 0)
                keep = true;
            if (!keep && companion->light != nullptr && companion->light->m_Anim.m_Keys == nullptr)
                keep = true;

            if (!keep)
            {
                EffectListNode* const next = node->next;
                node->prev->next = next;
                node->next->prev = node->prev;
                CliEffectCompanionClear(companion);
                ::operator delete(node);
                list->m_Count = list->m_Count - 1;
                node = next;
                continue;
            }

            if (companion->effect != nullptr)
            {
                companion->effect->m_EffectFlags = (unsigned char)(companion->effect->m_EffectFlags | 1u);
                companion->effect->LinkToTypeList();
            }
            node = node->next;
        }
    }

    // FUN_00539b40 — Gameobj vtable +0x184. No null tests. The perf value (FUN_004f70c0) stays
    // unrounded; strictly below 0.999 (DAT_005c8b68) clears the flag.
    void GameobjUpdateDrawLighting(CClientGameobj* self, CSpaceCamera* camera)
    {
        Vector center;
        float const radius = self->GetPhysicalRadiusAndCenter(center);

        unsigned type;
        self->GetType(type);
        unsigned char flag = (unsigned char)(((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_JUMP_HOLE)) == 0) ? 1 : 0);
        if (EffectPerfOneMinus() < 0.999)
            flag = 0;

        Vector const& pos = self->GetPosition();
        StarSysApplyObjectLighting(&pos.x, radius, camera,
                                   (unsigned)reinterpret_cast<uintptr_t>(self->m_CurrentNebula),
                                   self->m_NebulaFogFactor, flag);
    }


    // FUN_0051f2c0's node push (inlined twice): the pointer -- null too, when the heap failed --
    // is appended to bucket vector Bucket.
    void PushNode(unsigned bucket, IObjInspect* inspect, float distSq, unsigned lodWord)
    {
        void* const mem = g_DrawNodeHeap.Malloc();
        CFZItem* node = nullptr;
        if (mem != nullptr)
        {
            CFZItemGameObject* const gameObjectItem = new (mem) CFZItemGameObject();
            gameObjectItem->m_DistSq = distSq;
            gameObjectItem->m_Object = inspect;
            gameObjectItem->m_LODWord = lodWord;
            node = gameObjectItem;
        }
        g_Buckets[bucket].nodes.push_back(node);
    }

    // The ZItemAsteroidField / ZItemPlanetRing pushes inlined at eight sites in FUN_0051ba20 /
    // FUN_0051be10; the pointer -- null when the heap failed -- is appended to bucket 0
    // (FUN_0051efc0) or 2 (FUN_0051f140), the literal each site picks. No test of the object
    // or the bucket; Kind stands for the vftable constant the site stores.
    void PushTypedNode(unsigned bucket, DrawNodeKind kind, void* object, float distSq,
                       unsigned pieceOrLOD)
    {
        void* const mem = ZItemAlloc(0x10);
        CFZItem* node = nullptr;
        if (mem != nullptr)
        {
            if (kind == DRAW_NODE_ASTEROID_FAR)
            {
                CFZItemAsteroidField* const fieldItem = new (mem) CFZItemAsteroidField();
                fieldItem->m_LODWord = pieceOrLOD;
                node = fieldItem;
            }
            else
            {
                CFZItemPlanetRing* const ringItem = new (mem) CFZItemPlanetRing();
                ringItem->m_LODWord = pieceOrLOD;
                node = ringItem;
            }
            node->m_DistSq = distSq;
            node->m_Object = object;
        }
        g_Buckets[bucket].nodes.push_back(node);
    }

    // FUN_0040fb60 — write ZNear (+0xa4) and ZFar (+0xa8). No test of `this`.
    void CameraSetNearFar(CSpaceCamera* cam, float zNear, float zFar)
    {
        cam->m_ZNear = zNear;
        cam->m_ZFar = zFar;
    }

    // FUN_0051f2c0 (thiscall on the queue DAT_00675360). No test of either pointer.
    void EnqueueObject(CClientGameobj* go, CSpaceCamera* cam)
    {
        ICamera* const camera = AsCamera(cam);

        // The difference built through FUN_00422b80 from three float-rounded components
        // (z, y, x in that order).
        const Vector* const camPosPtr = camera->GetPosition();
        const float camX = camPosPtr->x;
        const float camY = camPosPtr->y;
        const float camZ = camPosPtr->z;
        Vector const& objPos = go->GetPosition();
        const float dz = (float)((double)objPos.z - camZ);
        const float dy = (float)((double)objPos.y - camY);
        const float dx = (float)((double)objPos.x - camX);

        // x87: the unrounded sum is compared with DAT_006164d0 squared; below (or unordered)
        // is near.
        const double distSqRaw = (double)dy * dy + (double)dz * dz +
                                 (double)dx * dx;
        float distSq = (float)distSqRaw;
        const double rangeSq = (double)g_SpaceDrawRange * g_SpaceDrawRange;

        if (distSqRaw >= rangeSq)
        {
            // Far -- only a ManagerKind 2 object (a solar), and only outside a field's core.
            if (go->m_ManagerKind != ClientGameobjKind::SOLAR)
                return;
            if (g_FieldEnclosure == FIELD_ENCLOSURE_INSIDE)
                return;

            // The LOD pick (no cached LOD) against the 250000 far plane, then the plane back to
            // the pass's far.
            CameraSetNearFar(cam, camera->GetZNear(), DEFAULT_Z_FAR);
            unsigned lod = 0;
            go->PickLOD(&lod, cam, nullptr);
            CameraSetNearFar(cam, camera->GetZNear(), g_DrawCtxZFar);

            if (static_cast<unsigned short>(lod) < 3)
                return;
            if (static_cast<short>(lod >> 16) >= 2)
                return;

            // vt+0x18c (the nebula) must be 0.
            float fogFactor = 0.0f;
            if (go->GetNebula(&fogFactor) != 0)
                return;

            PushNode(2, go, distSq, lod); // DAT_00675310, bucket 2
            return;
        }

        // A solar whose narrowed CSolar (null read unchecked) has any of m_TypeBits 0..2 and no
        // star sphere: DistSq -= r * r, stored float.
        if (go->m_ManagerKind == ClientGameobjKind::SOLAR)
        {
            CObject* const obj = go->m_Object;
            CSolar* solar = nullptr;
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SOLAR))
                solar = static_cast<CSolar*>(obj);
            if ((static_cast<unsigned char>(solar->m_TypeBits) & 7) != 0 &&
                static_cast<CClientSolarGameobj*>(go)->m_StarSphere == 0)
            {
                Vector center;
                const double radius = go->GetPhysicalRadiusAndCenter(center);
                distSq = (float)((double)distSq - radius * radius);
            }
        }

        // With a field controller, vt+0x18c's second word (into a float local that starts at
        // 0) is the enclosure E.
        unsigned bucket = 0;
        if (g_FieldController != nullptr)
        {
            float enclose = 0.0f;
            const unsigned nebulaBits = go->GetNebula(&enclose);

            float e;
            if (reinterpret_cast<void*>(static_cast<uintptr_t>(nebulaBits)) != g_FieldController)
            {
                // Another nebula -- above 0.25 (double 0x005cbf58) is dropped.
                if ((double)enclose > 0.25)
                    return;
                e = 0.0f;
            }
            else
            {
                // This controller's enclosure -- strictly above 0 picks bucket 1.
                e = enclose;
                if (enclose > 0.0f)
                    bucket = 1;
            }

            if (g_FieldEnclosure == FIELD_ENCLOSURE_INSIDE)
            {
                // Above (or unordered) goes on.
                if (e <= 0.0f)
                    return;
            }
            else if (g_FieldEnclosure == FIELD_ENCLOSURE_NONE)
            {
                if (e >= 1.0f)
                    return;
            }
            else
            {
                // E below 1.0f (or unordered) goes on.
                if (e >= 1.0f && distSq > g_FieldRadiusSq)
                    return;
            }
        }

        // The LOD pick, no cached LOD.
        unsigned lod = 0;
        go->PickLOD(&lod, cam, nullptr);
        if (static_cast<unsigned short>(lod) < 3)
            return;
        if (static_cast<short>(lod >> 16) >= 2)
            return;

        // >= and unordered keep the bucket.
        if (distSq < NEAR_BUCKET_DIST_SQ)
            bucket = (g_FieldEnclosure != FIELD_ENCLOSURE_NONE) ? 1u : 0u;

        // A CEqObj whose archetype has the nomad byte (+0x80) set goes three buckets up.
        CObject* const obj = go->m_Object;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        {
            Archetype::CEqObjArchetype const* const arch =
                static_cast<Archetype::CEqObjArchetype const*>(obj->m_Archetype);
            if (arch != nullptr && arch->m_Nomad)
                bucket += 3;
        }

        PushNode(bucket, go, distSq, lod);
    }

    // FUN_0051f7d0: the ObjDB bucket head for ManagerKind (FUN_00540fc0), then every Gameobj
    // down the +0x14 chain to FUN_0051f2c0. No other test.
    void EnqueueByManagerKind(ClientGameobjKind managerKind, CSpaceCamera* cam)
    {
        int kind = (int)managerKind;
        CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
        for (; go != nullptr; go = go->m_ListNext)
            EnqueueObject(go, cam);
    }

    // MSVC6 _ISORT_MAX — retail compares element count to 0x11 / byte span to 0x40.
    constexpr int SORT_INSERT_THRESHOLD = 0x11; // 17

    float NodeKey(CFZItem* node)
    {
        return node->m_DistSq;
    }

    // Median of {A,B,C} by DistSq, inlined in FUN_0051fc90 and FUN_0051eda0.
    CFZItem* MedianOfThree(CFZItem* firstNode, CFZItem* midNode,
                                  CFZItem* lastNode)
    {
        float const kFirst = NodeKey(firstNode);
        float const kMid = NodeKey(midNode);
        float const kLast = NodeKey(lastNode);
        CFZItem* pivot = firstNode;
        if (kFirst <= kMid)
        {
            if (kFirst <= kLast)
            {
                pivot = midNode;
                if (kLast < kMid)
                    pivot = lastNode;
            }
        }
        else
        {
            pivot = midNode;
            if (kMid <= kLast)
            {
                pivot = firstNode;
                if (kLast < kFirst)
                    pivot = lastNode;
            }
        }
        return pivot;
    }

    // FUN_0051fd90 — Hoare-style partition, DistSq descending (far first).
    // Pivot is a node object*; returns the split iterator.
    CFZItem** PartitionDescending(CFZItem** first, CFZItem** last,
                                         CFZItem* pivot)
    {
        float const pivotKey = NodeKey(pivot);
        while (true)
        {
            while (pivotKey < NodeKey(*first))
                ++first;
            do
            {
                --last;
            } while (NodeKey(*last) < pivotKey);
            if (last <= first)
                break;
            CFZItem* tmp = *first;
            *first = *last;
            *last = tmp;
            ++first;
        }
        return first;
    }

    // Guarded insertion for [First, Last): rotate-to-front when key > *First.
    // Used for n < 17 and for the first 16 of the introsort finish.
    void InsertionSortGuarded(CFZItem** first, CFZItem** last)
    {
        if (first == last)
            return;
        CFZItem** next = first + 1;
        while (next != last)
        {
            CFZItem* key = *next;
            CFZItem** hole = next;
            if (NodeKey(*first) < NodeKey(key))
            {
                for (; first != hole; --hole)
                    *hole = *(hole - 1);
                *first = key;
            }
            else
            {
                while (true)
                {
                    if (!(NodeKey(*(hole - 1)) < NodeKey(key)))
                        break;
                    *hole = *(hole - 1);
                    --hole;
                }
                *hole = key;
            }
            ++next;
        }
    }

    // Unguarded insertion from First to Last (retail final pass after first 16 sorted).
    void InsertionSortUnguarded(CFZItem** first, CFZItem** last)
    {
        for (CFZItem** next = first; next != last; ++next)
        {
            CFZItem* key = *next;
            CFZItem** hole = next;
            while (true)
            {
                if (!(NodeKey(*(hole - 1)) < NodeKey(key)))
                    break;
                *hole = *(hole - 1);
                --hole;
            }
            *hole = key;
        }
    }

    // FUN_0051fc90 — recursive introsort body; leaves runs < 17 for the top finish.
    void SortRangeIntrosort(CFZItem** first, CFZItem** last)
    {
        for (;;)
        {
            int const count = (int)(last - first);
            if (count < SORT_INSERT_THRESHOLD)
                return;

            CFZItem* pivot = MedianOfThree(*first, *(first + count / 2), *(last - 1));

            CFZItem** mid = last;
            CFZItem** left = first;
            float const pivotKey = NodeKey(pivot);
            while (true)
            {
                while (pivotKey < NodeKey(*left))
                    ++left;
                do
                {
                    --mid;
                } while (NodeKey(*mid) < pivotKey);
                if (mid <= left)
                    break;
                CFZItem* tmp = *left;
                *left = *mid;
                *mid = tmp;
                ++left;
            }

            // Recurse on the smaller partition; iterate on the larger (retail).
            if ((left - first) < (last - left))
            {
                SortRangeIntrosort(first, left);
                first = left;
            }
            else
            {
                SortRangeIntrosort(left, last);
                last = left;
            }
        }
    }

    // FUN_0051eda0 — per-bucket DistSq descending. n<17: guarded insertion;
    // else partition (FUN_0051fd90) + recurse (FUN_0051fc90) until ≤16, then
    // guarded insertion of first 16 + unguarded insertion of the rest.
    void SortBucketNodes(std::vector<CFZItem*>& nodes)
    {
        CFZItem** first = nodes.empty() ? nullptr : &nodes[0];
        CFZItem** last = first + (int)nodes.size();
        int const count = (int)nodes.size();
        if (count < 2)
            return;

        if (count < SORT_INSERT_THRESHOLD)
        {
            InsertionSortGuarded(first, last);
            return;
        }

        CFZItem** lo = first;
        CFZItem** hi = last;
        while ((hi - lo) > 16)
        {
            int const span = (int)(hi - lo);
            CFZItem* pivot = MedianOfThree(*lo, *(lo + span / 2), *(hi - 1));
            CFZItem** mid = PartitionDescending(lo, hi, pivot);
            if ((mid - lo) < (hi - mid))
            {
                SortRangeIntrosort(lo, mid);
                lo = mid;
            }
            else
            {
                SortRangeIntrosort(mid, hi);
                hi = mid;
            }
        }

        InsertionSortGuarded(first, first + 16);
        InsertionSortUnguarded(first + 16, last);
    }

    void SortBuckets()
    {
        for (unsigned b = 0; b < DRAW_BUCKET_COUNT; ++b)
            SortBucketNodes(g_Buckets[b].nodes);
    }

    // FUN_00422910 — re-push Win3D perspective (FUN_00422820) from camera slots before each
    // drain, read in this order.
    void CameraApplyPerspective(CSpaceCamera* cam)
    {
        float const zFar = cam->GetZFar();
        float const zNear = cam->GetZNear();
        float const aspect = cam->GetAspect();
        float const fovY = cam->GetFovYDeg();
        Win3DSetPerspective(fovY, aspect, zNear, zFar);
    }

    // FUN_004ffab0 / FUN_004ffbb0 / FUN_004ffe50 (GateTunnel draw, frame, layer strips) are
    // CGateTunnel::Draw / BuildFrame / EmitLayer in gate_tunnel.cpp.

    // FUN_004f7db0 lives in effect_base.cpp as CEffectBase::FreezeToWorld.

    // FUN_004f7810 — walk DAT_00674ce4[Type] with death/LOD arms.
    void EffectTypeBucketWalk(CSpaceCamera* cam, float dt, int typeIndex)
    {
        // No range test.
        void* node = g_EffectTypeBuckets[typeIndex].m_Head;
        while (node != nullptr)
        {
            EffectTypeLink* const n = static_cast<EffectTypeLink*>(node);
            void* const next = n->next;
            void* const effect = n->owner;
            node = next;

            // No null test on the node's effect or on anything read through it.
            CEffectBase* const e = static_cast<CEffectBase*>(effect);
            if ((e->m_EffectFlags & 2) != 0)
            {
                // LAB_004f7910 — already dead: unlink + release (signed DEC, slot +0x20 at <= 0).
                EffectTypeListUnlinkAndRelease(effect);
                continue;
            }

            // EngineIndex == -1 -> translation += Dt * velocity. x87: the x and y products stay
            // unrounded; the z product is stored to a float first.
            if (e->m_EngineIndex == -1)
            {
                Vector* const pos = &e->m_LocalXform.translation;
                Vector const* const vel = &e->m_FrozenVelocity;
                float const stepZ = dt * vel->z;
                pos->x = (float)((double)dt * vel->x + pos->x);
                pos->y = (float)((double)dt * vel->y + pos->y);
                pos->z = stepZ + pos->z;
            }

            // Slot +0x14 (update/visibility).
            CEffectBase* const typedEffect = static_cast<CEffectBase*>(effect);
            unsigned char const updateOk = typedEffect->UpdateVisibility(dt, cam);

            // FUN_004fd560 (EXIST_OFFSCREEN), read without a null test.
            EffectTypeInfo const* const info =
                EffectTypeInfoByIndex(e->m_EffectTypeID);
            if (info->visibilityOffscreen == 0 && updateOk == 0)
            {
                // The inlined FUN_004f7af0 link.
                e->LinkToTypeList();
                static_cast<CEffectBase*>(effect)->FreezeToWorld();
                e->m_EffectFlags = (unsigned char)(e->m_EffectFlags | 2u);
            }
            else
            {
                // Slot +0x18 (tick/draw); slot +0x1c only when both it and the +0x14 result are
                // non-zero.
                unsigned char const drawOk =
                    typedEffect->TickDraw(dt, cam);
                if (drawOk != 0 && updateOk != 0)
                {
                    typedEffect->BuildGeometry(cam);
                }
            }

            // A dead effect goes straight to the unlink; a live one asks slot +0x10 (IsAlive)
            // and is unlinked only when that returns 0.
            if ((e->m_EffectFlags & 2) == 0)
            {
                if (typedEffect->IsAlive() != 0)
                    continue;
            }
            EffectTypeListUnlinkAndRelease(effect);   // LAB_004f7910
        }
    }

    // FUN_004f7480 — effects RS/Alchemy frame; beam batch reset+flush. FUN_0051c200 calls it
    // with TypeIndex 0x25, 0x1b and -1.
    void SpaceEffectsDrawFrame(CSpaceCamera* cam, float dt, int typeIndex)
    {
        // No camera / pipeline null checks in retail.
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;

        CameraApplyPerspective(cam);   // FUN_00422910

        // Two render-state savers (retail RAII objects): 0x17 -> 4, 0x1a -> 0.
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        int savedRs17 = 0;
        int savedRs1a = 0;
        pipe->GetRenderState(D3DRS_ZFUNC, &savedRs17);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        pipe->GetRenderState(D3DRS_DITHERENABLE, &savedRs1a);
        pipe->SetRenderState(D3DRS_DITHERENABLE, 0);

        ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("effects"));

        IAlchemy* alchemy = DALib::g_Alchemy;
        if (alchemy != nullptr)
        {
            unsigned char const useBatcher =
                (unsigned char)(GetGameOption(GAME_OPT_BATCH_PARTICLES) != 0 ? 1 : 0);
            alchemy->SetUseMaterialBatcher(useBatcher);

            unsigned char flags[2];
            flags[0] = (unsigned char)(GetGameOption(GAME_OPT_USE_DYN_VB) == 1 ? 1 : 0);
            flags[1] = (unsigned char)(GetGameOption(GAME_OPT_COPY_TO_DYN_VB) == 1 ? 1 : 0);
            alchemy->SetDrawFlags(flags);
        }

        // No null check on the batcher.
        DALib::g_MaterialBatcher->SetBinOrder(1, -1);

        float clampedDt = dt;
        if (clampedDt > 0.1f)
            clampedDt = 0.1f;

        unsigned char didBeamBatch = 0;

        if (typeIndex < EFT_CUSTOM_EFFECTS && GetGameOption(GAME_OPT_PARTICLES) != 0 && alchemy != nullptr)
        {
            Genresult const beginHr = alchemy->BeginDraw();
            if ((long)beginHr >= 0)
            {
                if (typeIndex >= 0)
                {
                    EffectTypeBucketWalk(cam, clampedDt, typeIndex);
                }
                else
                {
                    for (int t = 0; t < EFT_CUSTOM_EFFECTS; ++t)
                        EffectTypeBucketWalk(cam, clampedDt, t);
                }
                alchemy->EndDraw();
            }
        }

        // TypeIndex < 0 (signed) walks types 0x2c..0x2e. With DAT_00674f58 (live beams) and
        // DAT_00674f54 (the "code_beam" shape) both non-zero the batch DAT_00674c7c is reset
        // inline first, then FUN_0046ecd0 and FUN_004fcb40(1), and FUN_004f9de0 flushes it
        // after the walk.
        if (typeIndex < 0)
        {
            if (g_BeamEffectLiveCount != 0 && g_BeamEffectTexture != nullptr)
            {
                didBeamBatch = 1;
                g_EffectVertexBatch.m_VertCount = 0;
                g_EffectVertexBatch.m_StripMode = 0;
                g_EffectVertexBatch.m_CloseLoop = 0;
                g_EffectVertexBatch.m_StripCounter = 0;
                g_EffectVertexBatch.m_IndexCount = 0;
                g_EffectVertexBatch.GrowVertices();
                g_EffectVertexBatch.EnsureIndices(1);
            }
            for (int t = EFT_CODE_PROJ_EFFECT; t < EFFECT_TYPE_COUNT; ++t)
                EffectTypeBucketWalk(cam, clampedDt, t);
            if (didBeamBatch != 0)
            {
                EffectVertexBatchFlush(AsCamera(cam));
            }
        }

        // Two more savers: 0x17 -> 4, 0xe -> 0.
        int savedRs17Inner = 0;
        pipe->GetRenderState(D3DRS_ZFUNC, &savedRs17Inner);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        int savedRs0e = 0;
        pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedRs0e);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);

        ScreenQuadFlush(pipe, g_EffectsListKey); // FUN_00403ea0(Pipeline, DAT_00674f3c)

        pipe->SetRenderState(D3DRS_ZWRITEENABLE, savedRs0e);
        pipe->SetRenderState(D3DRS_ZFUNC, savedRs17Inner);

        // The sort kind is a literal, not the beam flag. No null check.
        DALib::g_MaterialBatcher->SetBinSortKind(
            1, reinterpret_cast<void*>((uintptr_t)BATCH_SORT_ASCENDING));

        pipe->SetRenderState(D3DRS_DITHERENABLE, savedRs1a);
        pipe->SetRenderState(D3DRS_ZFUNC, savedRs17);
    }

    void CFZItemGameObject::Draw(CSpaceCamera* cam)
    {
        // The OutLod written by the slot is never read.
        unsigned outLOD = 0;
        static_cast<CClientGameobj*>(static_cast<IObjInspect*>(m_Object))
            ->SubmitDraw(&outLOD, cam, m_LODWord, nullptr, nullptr);
    }

    int CFZItemGameObject::GetCategory()
    {
        ClientGameobjKind const managerKind =
            static_cast<CClientGameobj*>(static_cast<IObjInspect*>(m_Object))->m_ManagerKind;
        if (managerKind == ClientGameobjKind::SHIP)
            return 0;
        return (managerKind != ClientGameobjKind::SOLAR) ? 2 : 1;
    }

    void CFZItemNebula::Draw(CSpaceCamera* cam)
    {
        // LAB_0051ba00
        static_cast<CNebulaEffect*>(m_Object)->DrawFogShell(cam);
        static_cast<CNebulaEffect*>(m_Object)->DrawExteriorBitsPass(cam);
    }

    void CFZItemAsteroidField::Draw(CSpaceCamera* cam)
    {
        (static_cast<CliAsteroid*>(m_Object))->DrawFarPiece(cam, (int)m_LODWord);
    }

    void CFZItemPlanetRing::Draw(CSpaceCamera* cam)
    {
        static_cast<CTexturePanels*>(m_Object)->DrawPiece(cam, (int)m_LODWord);
    }

    // FUN_0051f810 -- the bucket's begin / end are read once. No test of the bucket index, a
    // node, the pipeline or the batcher.
    void DrainBucket(CSpaceCamera* cam, unsigned bucket, bool toggleDepthRs)
    {
        CameraApplyPerspective(cam);

        std::vector<CFZItem*>& nodes = g_Buckets[bucket].nodes;
        size_t const count = nodes.size();
        for (size_t i = 0; i < count; ++i)
        {
            if (toggleDepthRs)
            {
                DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
                DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
            }
            nodes[i]->Draw(cam);
            DALib::g_MaterialBatcher->FlushAll(1);
        }
        if (toggleDepthRs)
        {
            DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 1);
            DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        }
    }

    // FUN_0051f8d0 -- the far drain of bucket 2 at the 250000 far plane. No test of the camera
    // or the pipeline.
    void DrainBucket2Special(CSpaceCamera* cam)
    {
        if (g_Buckets[2].nodes.empty())
            return;
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        pipe->SetRenderState(D3DRS_ZENABLE, 0);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        CameraSetNearFar(cam, AsCamera(cam)->GetZNear(), DEFAULT_Z_FAR);
        DrainBucket(cam, 2, true);
    }

    // FUN_0051f950 -- the near drain around the field controller DAT_00675244. Every near/far
    // switch is FUN_0040fb60 with far = DAT_00610534 (250000) or the pass far plane
    // (DAT_00675368). No test of the camera, the pipeline, the controller's vtable entries, a
    // star entry or its slot.
    void DrainMeshAndAsteroids(CSpaceCamera* cam)
    {
        ICamera* const camera = AsCamera(cam);
        IRenderPipeline* const pipe = DALib::g_Pipeline;

        CameraSetNearFar(cam, camera->GetZNear(), g_DrawCtxZFar);
        pipe->SetRenderState(D3DRS_ZENABLE, 1);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

        // DAT_0067524c non-zero -> the in-field path.
        if (g_FieldEnclosure == FIELD_ENCLOSURE_NONE)
        {
            if (g_FieldController != nullptr)
            {
                CameraSetNearFar(cam, camera->GetZNear(), DEFAULT_Z_FAR);
                g_FieldController->DrawFogShell(cam);
                CameraSetNearFar(cam, camera->GetZNear(), g_DrawCtxZFar);
                DrainBucket(cam, 1, false);
                CameraSetNearFar(cam, camera->GetZNear(), DEFAULT_Z_FAR);
                g_FieldController->DrawExteriorBitsPass(cam);
                CameraSetNearFar(cam, camera->GetZNear(), g_DrawCtxZFar);
            }
            // FUN_00509f30 (TexturePanels list), FUN_00520170.
            DrainBucket(cam, 0, false);
            TexturePanelsDrawAll(cam);
            CliAsteroidTickFields(cam);
            DrainBucket(cam, 3, false);
            return;
        }

        DrainBucket(cam, 0, false);
        DrainBucket(cam, 3, false);

        // Partial enclosure.
        if (g_FieldEnclosure == FIELD_ENCLOSURE_PARTIAL)
        {
            CameraSetNearFar(cam, camera->GetZNear(), DEFAULT_Z_FAR);
            g_FieldController->DrawFogShell(cam);
            CameraSetNearFar(cam, camera->GetZNear(), g_DrawCtxZFar);
        }

        g_FieldController->DrawFogOverlay(cam);

        // FUN_0050c620's star list. Arguments are evaluated right to left (B first, then the
        // two factors of A); then the star's DrawBillboard (LAB_005118d0).
        StarSphereListNode* const sentinel = GetStarSphereList()->sentinel;
        for (StarSphereListNode* node = sentinel->next; node != sentinel; node = node->next)
        {
            CStarSphere* const star = node->sphere;
            float const b = g_FieldController->GetSunBurnthroughScaler();
            float const scale28 = g_FieldController->GetSunBurnthroughIntensity();
            float const factor24 = g_FieldController->GetInsideFade();
            float const a = (float)((double)factor24 * scale28);
            star->DrawBillboard(cam, a, b);
        }

        if (g_FieldEnclosure == FIELD_ENCLOSURE_PARTIAL)
        {
            CameraSetNearFar(cam, camera->GetZNear(), DEFAULT_Z_FAR);
            g_FieldController->DrawExteriorBitsPass(cam);
            CameraSetNearFar(cam, camera->GetZNear(), g_DrawCtxZFar);
        }

        DrainBucket(cam, 1, false);
        g_FieldController->DrawExclusionShell(cam);
        CliAsteroidTickFields(cam);
        DrainBucket(cam, 4, false);
        g_FieldController->DrawCloudsPanels(cam);
    }

    // DAT_00675240 -- the lazily acquired 3DMathEngine (FUN_005b73e0) shared by FUN_0051ba20
    // and FUN_0051be10 only.
    CI3DMathEngine* g_PanelPieceMath = nullptr;

    // FUN_0051ba20 (thiscall on the camera; caller FUN_0051c200): every CliAsteroid field (FUN_005201d0's registry) becomes ZItemAsteroidField nodes. A one-piece
    // field is one node scored by its zone's exterior distance; a multi-piece field is one node
    // per piece that survives the camera's sphere test. Near go to bucket 0 (FUN_0051efc0), far
    // to bucket 2 (FUN_0051f140).
    void EnqueueAsteroidFarHelpers(CSpaceCamera* cam)
    {
        // 0.25 is the double DAT_005cbf58; both are computed before the option tests.
        float const rangeSq = (float)((double)g_SpaceDrawRange *
                                                 g_SpaceDrawRange);
        double const nearRange = (double)g_SpaceDrawRange * 0.25;
        float const nearThresh = (float)(nearRange * nearRange);

        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;
        if (GetGameOption(GAME_OPT_ASTEROID_EXT) == 0)
            return;

        struct Ctx
        {
            CSpaceCamera* cam;
            float rangeSq;
            float nearThresh;
        } ctx = {cam, rangeSq, nearThresh};

        // The registry's node payload is read unchecked, as CliAsteroidForEach does.
        CliAsteroidForEach(
            [](CliAsteroid* field, void* raw) {

                Ctx* const c = static_cast<Ctx*>(raw);
                CSpaceCamera* const localCam = c->cam;
                // No test of the zone.
                Universe::IZone* const zone = field->m_Zone;

                int const pieces = field->PieceCount(); // FUN_00524730
                if (pieces == 1)
                {
                    // The difference built as a float Vector (FUN_00422b80).
                    Vector const& zonePos = zone->GetPos();
                    float const zoneX = zonePos.x;
                    float const zoneY = zonePos.y;
                    float const zoneZ = zonePos.z;
                    const float* const camPos = (const float*)
                        localCam->GetPosition();
                    float const dz = zoneZ - camPos[2];
                    float const dy = zoneY - camPos[1];
                    float const dx = zoneX - camPos[0];

                    // The sum stays unrounded (stored as a float only for the bits); one Newton
                    // step of the 0x5f3759df estimate times the sum gives the length.
                    double const sumSq = ((double)dy * dy +
                                          (double)dz * dz) +
                                         (double)dx * dx;
                    float const sumSqF = (float)sumSq;
                    int bits = BitCast<int>(sumSqF);
                    bits = 0x5f3759df - (bits >> 1);
                    float estimate = BitCast<float>(bits);
                    float const length = (float)(
                        (1.5 - (double)estimate * estimate * sumSq * 0.5) *
                        estimate * sumSq);

                    // 1 / Length stays unrounded; each component is stored as a float.
                    double const invLength = 1.0 / (double)length;
                    Vector dir;
                    dir.x = (float)(dx * invLength);
                    dir.y = (float)(dy * invLength);
                    dir.z = (float)(dz * invLength);

                    // Greater or unordered -> (Length - hit)^2; otherwise NearThresh.
                    float const surface = zone->GetRadiusAlong(dir);
                    float score = c->nearThresh;
                    if (!(length <= surface))
                    {
                        double const over = (double)length - surface;
                        score = (float)(over * over);
                    }

                    if (score < c->nearThresh)
                        score = c->nearThresh;

                    // >= RangeSq or unordered to bucket 2, strictly below to bucket 0.
                    if (score < c->rangeSq)
                        PushTypedNode(0, DRAW_NODE_ASTEROID_FAR, field, score, 0);
                    else
                        PushTypedNode(2, DRAW_NODE_ASTEROID_FAR, field, score, 0);
                    return;
                }

                // A count <= 0 enqueues nothing.
                const float* const camPos = (const float*)
                    localCam->GetPosition();
                Transform const* const view =
                    localCam->GetViewTransform();
                for (int piece = 0; piece < pieces; ++piece)
                {
                    // FUN_00524740; the result is not tested.
                    Vector world = {};
                    field->GetPiecePos(piece, &world.x);

                    if (g_PanelPieceMath == nullptr)
                        g_PanelPieceMath = Acquire3DMathEngine();
                    Vector viewPoint;
                    g_PanelPieceMath->TransformXform(viewPoint, *view,
                                                     world);
                    Vector viewPoint3 = {viewPoint.x, viewPoint.y, viewPoint.z};

                    // FUN_005247f0 radius; a sphere class below 3 skips the piece.
                    float const radius = field->GetPieceRadius(piece);
                    unsigned short const classValue =
                        (unsigned short)localCam->ClassifySphere((const Vector*)&viewPoint3, radius);
                    if (classValue < 3)
                        continue;

                    // Kept as a double.
                    double const px = (double)world.x - camPos[0];
                    double const py = (double)world.y - camPos[1];
                    double const pz = (double)world.z - camPos[2];
                    double distSq = (pz * pz + px * px) + py * py;

                    // RangeSq strictly below DistSq -> bucket 2.
                    if ((double)c->rangeSq < distSq)
                    {
                        PushTypedNode(2, DRAW_NODE_ASTEROID_FAR, field, (float)distSq,
                                      (unsigned)piece);
                        continue;
                    }

                    // Only NearThresh strictly above DistSq rescales. DAT_005dc028 is 0.05f
                    // widened to a double, not 0.05. Then bucket 0.
                    if ((double)c->nearThresh > distSq)
                        distSq = ((double)c->nearThresh - distSq) *
                                     (double)0.05f +
                                 c->nearThresh;
                    PushTypedNode(0, DRAW_NODE_ASTEROID_FAR, field, (float)distSq,
                                  (unsigned)piece);
                }
            },
            &ctx);
    }

    char const g_GamecamCppPath[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Gamecam.cpp"; // 005dbfe8

    // FUN_0051be10 (thiscall on the camera, called from FUN_0051c200): every TexturePanels
    // instance (FUN_00509f20's list) becomes draw nodes of kind PTR_LAB_005dc06c.
    // A one-piece ring is one node scored by its zone's exterior distance; a multi-piece ring
    // is one node per piece that survives the camera's sphere test. Near pieces go to bucket 0
    // (FUN_0051efc0), far ones to bucket 2 (FUN_0051f140). CTexturePanels has no live vtable in
    // the port, so slots 10 / 6 / 7 / 8 (+0x28 / +0x18 / +0x1c / +0x20) are called by name.
    void EnqueueTexturePanelPieces(CSpaceCamera* cam)
    {
        // 5000.0f is DAT_005d3d24. The difference of two floats squared is exact in a double.
        double const rangeDiff = (double)g_SpaceDrawRange - 5000.0;
        float const thresh = (float)(rangeDiff * rangeDiff);

        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;


        // FUN_00509f20's list.
        TexturePanelsGlobalNode* const sentinel = TexturePanelsListSentinel();
        for (TexturePanelsGlobalNode* node = sentinel->next; node != sentinel; node = node->next)
        {
            CTexturePanels* const panels = node->panels;
            Universe::IZone const* const zone = panels->GetZone(); // vt+0x28
            int const pieces = panels->GetPieceCount();            // vt+0x18

            if (pieces == 1)
            {
                // The difference built as a float Vector (FUN_00422b80).
                const float* const camPos = (const float*)cam->GetPosition();
                Vector const& zonePos = zone->GetPos();
                float const dx = zonePos.x - camPos[0];
                float const dy = zonePos.y - camPos[1];
                float const dz = zonePos.z - camPos[2];

                // The sum stays unrounded (stored as a float only for the bits); one Newton
                // step of the 0x5f3759df estimate times the sum gives the length.
                double const sumSq = (double)dz * dz + (double)dy * dy +
                                     (double)dx * dx;
                float const sumSqF = (float)sumSq;
                int bits = BitCast<int>(sumSqF);
                bits = 0x5f3759df - (bits >> 1);
                float estimate = BitCast<float>(bits);
                float const length = (float)(
                    (1.5 - (double)estimate * estimate * sumSq * 0.5) * estimate *
                    sumSq);
                double const invLength = 1.0 / (double)length;
                Vector dir;
                dir.x = (float)(dx * invLength);
                dir.y = (float)(dy * invLength);
                dir.z = (float)(dz * invLength);

                // Past the zone surface (or unordered) the
                // score is the squared overshoot, floored at 1.0f; otherwise 1.0f.
                float const surface = zone->GetRadiusAlong(dir);
                float score = 1.0f;
                if (!(length <= surface))
                {
                    double const over = (double)length - surface;
                    score = (float)(over * over);
                    if (score < 1.0f)
                        score = 1.0f;
                }

                // Below the threshold -> bucket 0, else (or unordered) bucket 2.
                if (score < thresh)
                    PushTypedNode(0, DRAW_NODE_TEXTURE_PANEL_PIECE, panels, score, 0);
                else
                    PushTypedNode(2, DRAW_NODE_TEXTURE_PANEL_PIECE, panels, score, 0);
                continue;
            }

            const Vector* const camPos = cam->GetPosition();
            Transform const* const view = cam->GetViewTransform();
            for (int piece = 0; piece < pieces; ++piece)
            {
                // A null centre is only reported -- retail goes on and reads through it.
                float const radius = panels->GetPieceFloat(piece);
                float const* const center = panels->GetPiece(piece);
                if (center == nullptr)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_GamecamCppPath, 0x1ca,
                          "ring piece returned null position pointer");
                }

                // A sphere class below 3 (unsigned) skips the piece.
                if (g_PanelPieceMath == nullptr)
                    g_PanelPieceMath = Acquire3DMathEngine();
                Vector viewCenter;
                g_PanelPieceMath->TransformXform(viewCenter, *view,
                                                 *reinterpret_cast<Vector const*>(center));
                Vector viewCenter3 = {viewCenter.x, viewCenter.y, viewCenter.z};
                unsigned short const classValue =
                    (unsigned short)cam->ClassifySphere(&viewCenter3, radius);
                if (classValue < SPHERE_STRADDLING)
                    continue;

                // Kept as a double.
                double const px = (double)center[0] - camPos->x;
                double const py = (double)center[1] - camPos->y;
                double const pz = (double)center[2] - camPos->z;
                double const distSq = px * px + pz * pz + py * py;

                // Strictly past the threshold -> bucket 2.
                if (distSq > (double)thresh)
                {
                    PushTypedNode(2, DRAW_NODE_TEXTURE_PANEL_PIECE, panels, (float)distSq,
                                  (unsigned)piece);
                    continue;
                }

                // Otherwise bucket 0 with the distance past the piece
                // radius (radius^2 subtracted), 0 when inside it.
                double const radiusSq = (double)radius * radius;
                double nearValue = 0.0;
                if (!(distSq < radiusSq))
                    nearValue = distSq - radiusSq;
                PushTypedNode(0, DRAW_NODE_TEXTURE_PANEL_PIECE, panels, (float)nearValue,
                              (unsigned)piece);
            }
        }
    }
}

CI3DMathEngine* GameobjMathEngine()
{
    if (g_GameobjMathEngine == nullptr)
        g_GameobjMathEngine = Acquire3DMathEngine();
    return g_GameobjMathEngine;
}

void GameobjEffectList::Sweep()
{
    // FUN_004fd040 -- the body is GameobjSweepEffectList above.
    GameobjSweepEffectList(this);
}

// FUN_00539b40 -- the body is CClientGameobj::UpdateDrawLighting (space_scene_obj_draw.cpp).
void CClientGameobj::UpdateDrawLighting(CSpaceCamera* camera)
{
    // FUN_00539b40 -- the body is GameobjUpdateDrawLighting above.
    GameobjUpdateDrawLighting(this, camera);
}

double SpaceEffectPerfOneMinus()
{
    // FUN_004f70c0 -- the body is EffectPerfOneMinus above.
    return EffectPerfOneMinus();
}

void SpaceApplyObjectLighting(Vector const* pos3, float radius, ICamera* camera, unsigned nebulaBits,
                              float fogFactor, unsigned char flag)
{
    // FUN_005554d0 -- the body is StarSysApplyObjectLighting above.
    StarSysApplyObjectLighting(&pos3->x, radius, camera, nebulaBits, fogFactor, flag);
}

void CSpaceCamera::SetNearFar(float zNear, float zFar)
{
    // FUN_0040fb60 -- the body is CameraSetNearFar above.
    CameraSetNearFar(this, zNear, zFar);
}

// FUN_00539820 -- the body is CClientGameobj::PickLOD (space_scene_obj_draw.cpp), which
unsigned* CClientGameobj::PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD)
{
    // FUN_00539820. A cached LOD whose low word is non-zero is the answer.
    if (cachedLOD != nullptr && static_cast<unsigned short>(*cachedLOD) != 0)
    {
        *outLOD = *cachedLOD;
        return outLOD;
    }

    Vector center;
    const float radius = GetPhysicalRadiusAndCenter(center);

    // Center into view space through DAT_006789d0.
    Transform const* const view = camera->GetViewTransform();
    CI3DMathEngine* const math = GameobjMathEngine();
    Vector local;
    math->TransformXform(local, *view, center);
    const Vector viewPoint = local;

    // ClassifySphere -> low word; the high word is 0xffff and stays so when the class is below
    // 3.
    const int classify = camera->ClassifySphere(&viewPoint, radius);
    unsigned short lodLow = static_cast<unsigned short>(classify);
    unsigned short lodHigh = 0xffff;
    if (lodLow >= SPHERE_STRADDLING)
    {
        lodHigh = 0;
        const float distSq = (float)(
            (double)viewPoint.y * viewPoint.y +
            (double)viewPoint.z * viewPoint.z +
            (double)viewPoint.x * viewPoint.x);

        // The archetype's companion, or 0 without an object or an archetype; its +0x08 / +0x0c
        // are read with no further test.
        Archetype::CCliObjArchetype const* companion = nullptr;
        if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
            companion = static_cast<Archetype::CCliObjArchetype const*>(
                m_Object->GetArchetype()->m_Companion);
        const float distRender = companion->m_DistanceRender;
        const float distLOD = companion->m_LODPick;

        // +0x08 > 0 (ordered): DistSq strictly below its square ends the pick; otherwise
        // high = 1.
        bool done = false;
        if (distRender > 0.0f)
        {
            const double renderSq = (double)distRender * distRender;
            if (distSq < renderSq)
                done = true;
            else
                lodHigh = 1;
        }
        // +0x0c > 0 and DistSq strictly above its square -> high = 2.
        if (!done && distLOD > 0.0f)
        {
            const double lodSq = (double)distLOD * distLOD;
            if (distSq > lodSq)
                lodHigh = 2;
        }
    }

    *outLOD = static_cast<unsigned>(lodLow) | (static_cast<unsigned>(lodHigh) << 16);
    return outLOD;
}

// FUN_00539980 -- the body is CClientGameobj::SubmitDraw (space_scene_obj_draw.cpp).
unsigned* CClientGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                  Transform const* xform, void* extra)
{
    // FUN_00539980
    PreSubmitDraw();

    // The pick is written back over the CachedLod argument, which every later read uses.
    unsigned pickedLOD = 0;
    cachedLOD = *PickLOD(&pickedLOD, camera, &cachedLOD);
    unsigned short const lo = (unsigned short)cachedLOD;
    short const hi = (short)(cachedLOD >> 16);

    // Low word unsigned, high word signed.
    if (lo < 3 || hi >= 2)
    {
        *outLOD = cachedLOD;
        return outLOD;
    }

    if (hi < 1)
        GameobjSweepEffectList(&m_EffectList);

    UpdateDrawLighting(camera);

    // 8 unless this object is the player's IObjRW. For the player, FUN_004022d0 (DAT_006101d4)
    // above 0.75 (or unordered) -> 0; otherwise FUN_00402580 with its result unused, and 0x80.
    unsigned long flags = 0;
    if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
    {
        flags = 8;
    }
    else
    {
        float scale = 0.0f;
        Archetype::CliObjGetArchLODGlobals(&scale);
        if (!((double)scale <= 0.75))
        {
            flags = 0;
        }
        else
        {
            BindRendererLods((intptr_t)GetIndex(), 1,
                             nullptr);
            flags = 0x80;
        }
    }

    if (lo == 4 && hi <= 0)
        flags |= 0x100;

    Transform const* submitXform = nullptr;
    if (xform != nullptr)
    {
        submitXform = xform;
        flags |= 0x120;
    }

    long const inst = GetIndex();

    // FUN_005b3510(0) above 0 (NaN skips).
    if (GetPerfOptionSlot(PERF_SLOT_USE_ENVIRONMENT_MAPS) > 0.0f && hi < 1 && extra == nullptr)
    {
        // The companion's envmap name is read with no test; an empty name skips.
        Archetype::ICliObj* companion = nullptr;
        if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
            companion = m_Object->GetArchetype()->m_Companion;
        if (Archetype::CliObjEnvmapMaterial(companion)[0] != '\0')
        {
            // The same lookup again for the name that is passed on.
            Archetype::ICliObj* nameCompanion = nullptr;
            if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
                nameCompanion = m_Object->GetArchetype()->m_Companion;
            char const* const envmap = Archetype::CliObjEnvmapMaterial(nameCompanion);

            if (GetAppearanceOverrideMaterial(4, &extra))
                SetAppearanceInstanceValue((intptr_t)inst,
                                   const_cast<char*>(envmap));
        }
    }

    // Renderer Slot7; no test of the renderer.
    int const result = DALib::g_Renderer->RenderInstance(camera, (intptr_t)inst,
                                              1.0f, flags, submitXform, extra);

    // Signed compare.
    if (result >= 3)
        DALib::g_MaterialBatcher->FlushAll(1);

    *outLOD = (unsigned)(unsigned short)result | 0xffff0000;
    return outLOD;
}

namespace
{
    // The CEqObj fetch inlined twice in FUN_00533780.
    CEqObj* EquippedObjEqObj(CClientEquippedObj* self)
    {
        CObject* const obj = self->m_Object;
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return nullptr;
        return static_cast<CEqObj*>(obj);
    }
}

// FUN_00533780 -- the body is CClientEquippedObj::SubmitDraw (space_scene_obj_draw.cpp).
unsigned* CClientEquippedObj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                      Transform const* xform, void* extra)
{
    // FUN_00533780. Retail also tests `this` for null; a virtual call cannot arrive with a null
    // `this`. The CEqObj's +0x140 is read with no test; not above 0 (NaN included) takes the
    // else branch.
    CEqObj* const eqObj = EquippedObjEqObj(this);
    float const fade = eqObj->m_CloakPercent;
    if (fade > 0.0f)
    {
        // FUN_00533880 with the float's bits.
        float const opacity = (float)(1.0 - (double)fade);
        m_CloakOverrideActive = 1;
        long const inst = GetIndex();
        SetAppearanceInstanceValue((intptr_t)inst, AsOpaqueDword(opacity));

        // A non-nomad archetype -> FUN_00533930(3, &Extra), the result ignored.
        CEqObj* const again = EquippedObjEqObj(this);
        if (again != nullptr)
        {
            Archetype::CEqObjArchetype* const arch = again->Eqobjarch();
            if (arch != nullptr && !arch->m_Nomad)
                GetAppearanceOverrideMaterial(3, &extra);
        }
    }
    else if (m_CloakOverrideActive != 0)
    {
        m_CloakOverrideActive = 0;
        long const inst = GetIndex();
        if (inst != -1)
            RemoveAppearanceInstanceValue((int)inst);
    }

    // FUN_00539980 called directly (not through the vtable), Extra as possibly rewritten above.
    CClientGameobj::SubmitDraw(outLOD, camera, cachedLOD, xform, extra);
    return outLOD;
}

namespace
{
    // FUN_00504890 (thiscall on the Ship's +0x188 JumpShipEffect object): the gate tunnel at
    // +0x24, when there is one, draws for Cam (FUN_004ffab0).
    void JumpShipEffectDrawTunnel(void* jumpFX, CSpaceCamera* cam)
    {
        CGateTunnel* const tunnel = static_cast<JumpShipEffect*>(jumpFX)->m_Tunnel;
        if (tunnel != nullptr)
            tunnel->Draw(cam);
    }

    // FUN_00504880: the dword at +0x20. On the JumpShipEffect object it is the descriptor's
    // colour bytes (descriptor + 0x63). The nebula's vtable shares the same body as its
    // GetZone slot.
    unsigned char const* JumpShipEffectColor(void* jumpFX)
    {
        return static_cast<JumpShipEffect*>(jumpFX)->m_Color;
    }
}

void CGameCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    CSpaceCamera* cam = this;
    // FUN_0051c200. No test of `this`: the callers -- GameCamera slot 0x78, FUN_0051b250 and
    // the first-person scene slot FUN_00518420 -- run on a live camera.
    CGameCamera* const gc = reinterpret_cast<CGameCamera*>(cam);
    ICamera* const camera = AsCamera(cam);
    IRenderPipeline* const pipe = DALib::g_Pipeline;

    // The player's +0x158 state 2 or 3 takes the jump arm. The state is read without a class
    // test.
    IObjRW* const playerRW = GetPlayerObjRW();
    if (playerRW != nullptr)
    {
        CClientShipGameobj* const ship =
            static_cast<CClientShipGameobj*>(playerRW);
        if (ship->m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL || ship->m_JumpState == JUMP_STATE_JUMP_IN_TUNNEL)
        {
            g_FieldController = nullptr;
            CameraSetNearFar(cam, camera->GetZNear(), g_SpaceDrawFar);

            // Anything but equal (NaN included) re-applies the base through FUN_0040f8c0.
            if (camera->GetHalfFovXDeg() != gc->m_BaseHalfFovXDeg)
                cam->SetHalfFovX(gc->m_BaseHalfFovXDeg);

            // The +0x188 object is used unchecked.
            JumpShipEffectDrawTunnel(ship->m_JumpEffect, cam);

            // The player's own draw -- the Ship's override FUN_00546050.
            unsigned lod = 0xffff0000;
            ship->SubmitDraw(&lod, cam, lod, nullptr, nullptr);

            // FUN_0042d680 is read afresh for each call.
            if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
            {
                SpaceEffectsDrawFrame(cam, (float)GetClientFrameTimeCapped(), EFT_JUMP_EFFECTS);
                SpaceEffectsDrawFrame(cam, (float)GetClientFrameTimeCapped(), EFT_ENGINE_FIRE);
            }

            // FUN_00504880's colour, when there is one, becomes the clear colour; +0xbc = 0 on
            // both exits.
            unsigned char const* const rgb = JumpShipEffectColor(ship->m_JumpEffect);
            if (rgb != nullptr)
            {
                const unsigned char b2 = rgb[2];
                const unsigned char b1 = rgb[1];
                const unsigned char b0 = rgb[0];
                gc->m_Flags = (unsigned char)(gc->m_Flags | GAME_CAMERA_CLEAR_COLOUR);
                gc->m_ClearColor[0] = b0;
                gc->m_ClearColor[1] = b1;
                gc->m_ClearColor[2] = b2;
            }
            cam->m_Cut = 0;
            return;
        }
    }

    // FUN_0051ed20 empties the queue object DAT_00675360, which then takes both arguments;
    // FUN_0051b730 picks the field controller.
    ClearBuckets();
    g_SceneLayerFlags = layerFlags;
    g_DrawCtxParam2 = param2;
    SelectFieldControllers(cam);

    // Outside a field's core, the far helpers enqueue against the
    // 250000 far plane (DAT_00610534), which then drops back to DAT_006164d4.
    if (g_FieldEnclosure != FIELD_ENCLOSURE_INSIDE)
    {
        CameraSetNearFar(cam, camera->GetZNear(), DEFAULT_Z_FAR);
        EnqueueAsteroidFarHelpers(cam);   // FUN_0051ba20
        EnqueueTexturePanelPieces(cam);   // FUN_0051be10
        CameraSetNearFar(cam, camera->GetZNear(), g_SpaceDrawFar);
    }

    // The result is unread.
    camera->GetZFar();

    // The pass's far plane -- DAT_006164d4, or inside a field's core the controller's vt+0x44
    // (handed DAT_006164d4, which it ignores); only a strictly larger value is cut back.
    float farValue;
    if (g_FieldEnclosure != FIELD_ENCLOSURE_INSIDE)
    {
        farValue = g_SpaceDrawFar;
    }
    else
    {
        farValue = g_FieldController->FogFarClamp(g_SpaceDrawFar);
        if (farValue > g_SpaceDrawFar)
            farValue = g_SpaceDrawFar;
    }

    // The queue keeps it at +8.
    CameraSetNearFar(cam, camera->GetZNear(), farValue);
    g_DrawCtxZFar = farValue;

    // [OBJECTS] and SOLAR -- the object DB's spatial bucket filled around the camera position
    // out to DAT_00613ec8 = 10000.
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 && GetGameOption(GAME_OPT_SOLAR) != 0)
    {
        ISpatialPartition* const bucket =
            GetClientObjDB()->GetBucket(OBJ_DB_TYPE_MASK);
        if (bucket != nullptr)
        {
            Geometry::Sphere query;
            query.radius = OBJ_DB_FILL_RANGE;
            const float* const camPos = (const float*)camera->GetPosition();
            query.center = {camPos[0], camPos[1], camPos[2]};
            SpatialQueryResult result; // on the stack in retail too
            result.capacity = 0x800;
            result.count = 0;
            if (SpatialFill(bucket, &query, &result) != 0 && result.count != 0)
            {
                for (unsigned index = 0; index < result.count; ++index)
                {
                    // A hit that is a GameObject and not one of the large solars (FUN_00540a40,
                    // walked below) goes to FUN_0051f2c0.
                    CClientGameobj* const go = dynamic_cast<CClientGameobj*>(
                        static_cast<IObjRW*>(result.items[index]));
                    if (go != nullptr && !ClientObjDB_IsLargeSolar(go))
                        EnqueueObject(go, cam);
                }
            }
        }

        // Then the HUD "Waypoint" item's watched object, one at most (FUN_004c83c0 /
        // FUN_004c83e0). Reached also when the bucket or its fill came back empty.
        int const waypointObjects = HUDWaypointGetObjectCount();
        for (int index = 0; index < waypointObjects; ++index)
        {
            IObjRW* const waypointObj = HUDWaypointGetObject(index);
            EnqueueObject(static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(waypointObj)),
                          cam);
        }
    }

    // Layer bit 0x40 with SOLAR and [OBJECTS] -- every large solar (FUN_00540a00 /
    // FUN_00540a20); with PLANETS off, one whose solar m_TypeBits has any of bits 0..2 is left
    // out. The narrowed solar pointer is read without a test.
    if ((layerFlags & SCENE_LAYER_SOLARS) != 0 && GetGameOption(GAME_OPT_SOLAR) != 0 &&
        GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0)
    {
        size_t it = 0;
        for (CClientGameobj* go = ClientObjDB_LargeSolarFirst(&it); go != nullptr;
             go = ClientObjDB_LargeSolarNext(&it))
        {
            if (GetGameOption(GAME_OPT_PLANETS) == 0)
            {
                CObject* const obj = go->m_Object;
                CSolar* solar = nullptr;
                if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SOLAR))
                    solar = static_cast<CSolar*>(obj);
                if (((unsigned char)solar->m_TypeBits & 7) != 0)
                    continue;
            }
            EnqueueObject(go, cam);
        }
    }

    // With [OBJECTS], the ManagerKind walks FUN_0051f7d0 -- each one behind its own option
    // read: bit 0x20 + SHIPS -> 1; bit 0x80 + PROJECTILES -> 4, 5, 6;
    // bit 0x800 + DEBRIS -> 7; bit 0x400 + DEBRIS -> 10.
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0)
    {
        if ((layerFlags & SCENE_LAYER_SHIPS) != 0 && GetGameOption(GAME_OPT_SHIPS) != 0)
            EnqueueByManagerKind(ClientGameobjKind::SHIP, cam);
        const unsigned projectileLayer = layerFlags & SCENE_LAYER_PROJECTILES; // kept across the calls
        if (projectileLayer != 0 && GetGameOption(GAME_OPT_PROJECTILES) != 0)
            EnqueueByManagerKind(ClientGameobjKind::GUIDED, cam);
        if (projectileLayer != 0)
        {
            if (GetGameOption(GAME_OPT_PROJECTILES) != 0)
                EnqueueByManagerKind(ClientGameobjKind::MINE, cam);
            if (GetGameOption(GAME_OPT_PROJECTILES) != 0)
                EnqueueByManagerKind(ClientGameobjKind::COUNTER_MEASURE, cam);
        }
        if ((layerFlags & SCENE_LAYER_LOOT) != 0 && GetGameOption(GAME_OPT_DEBRIS) != 0)
            EnqueueByManagerKind(ClientGameobjKind::LOOT, cam);
        if ((layerFlags & SCENE_LAYER_DEBRIS) != 0 && GetGameOption(GAME_OPT_DEBRIS) != 0)
            EnqueueByManagerKind(ClientGameobjKind::DEBRIS, cam);
    }

    SortBuckets(); // FUN_0051eda0
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);

    // The background star sphere, unless the camera sits fully inside a
    // nebula (DAT_0067524c == 2), BACKGROUND (option 0x19) is off, or layer bit 0 is clear.
    if (g_FieldEnclosure != FIELD_ENCLOSURE_INSIDE && GetGameOption(GAME_OPT_BACKGROUND_GROUP) != 0 && (layerFlags & SCENE_LAYER_BACKGROUND) != 0)
        StarSphereDraw(cam); // FUN_00552e70

    DrainBucket2Special(cam);   // FUN_0051f8d0
    DrainMeshAndAsteroids(cam); // FUN_0051f950


    // Layer bit 0x100 -- the effects.
    if ((layerFlags & SCENE_LAYER_EFFECTS) != 0)
    {
        EngineLightClearRegisteredList(); // FUN_004101e0
        pipe->SetRenderState(D3DRS_LIGHTING, 0);
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
        {
            if (g_FieldEnclosure != FIELD_ENCLOSURE_NONE)
            {
                // FUN_00422440 with a black fog colour; the fog end is evaluated first.
                ColorRGB rgb = {0.0f, 0.0f, 0.0f};
                float* const camPos = (float*)camera->GetPosition();
                const float fogEnd =
                    g_FieldController->FogFactor(camPos);
                const float fogStart =
                    g_FieldController->GetFogStart();
                FogApplyColorAndRange(&rgb.r, fogStart, fogEnd);
            }
            else
            {
                Win3DDisable(WIN3D_FOG); // FUN_00421ed0(0xb60)
            }
            // Back to the pass's far plane.
            CameraSetNearFar(cam, camera->GetZNear(), farValue);
            SpaceEffectsDrawFrame(cam, (float)GetClientFrameTimeCapped(), -1);
            Win3DDisable(WIN3D_FOG);
        }
        // GameCamera slot 0x50 -- FUN_0051c8b0, or the empty 0x00401e90 on m_FirstPerson.
        static_cast<CGameCamera*>(cam)->ScaleEnvironmentEffects();
    }

    pipe->SetRenderState(D3DRS_AMBIENT, -1);

    // The clear colour -- the system's space_color (FUN_00555460), or, with a field
    // controller whose vt+0x24 is >= 1.0f (ordered), its fog colour * 255.0f through ftol.
    unsigned char const* const spaceColor = StarSysSpaceColor();
    unsigned char clearR = spaceColor[0];
    unsigned char clearG = spaceColor[1];
    unsigned char clearB = spaceColor[2];
    if (g_FieldController != nullptr && g_FieldController->GetInsideFade() >= 1.0f)
    {
        ColorRGB col;
        g_FieldController->FillFogRGB(&col);
        clearR = (unsigned char)(long)((double)col.r * 255.0f);
        clearG = (unsigned char)(long)((double)col.g * 255.0f);
        clearB = (unsigned char)(long)((double)col.b * 255.0f);
    }
    gc->m_Flags = (unsigned char)(gc->m_Flags | GAME_CAMERA_CLEAR_COLOUR);
    gc->m_ClearColor[0] = clearR;
    gc->m_ClearColor[1] = clearG;
    gc->m_ClearColor[2] = clearB;
    cam->m_Cut = 0;
}

void SpaceCameraRenderSlot78(CHUDCamera* cam, unsigned layerFlags, unsigned param2)
{
    // FUN_0051b250. In-space frame: 0xffff, 0.
    if (!CameraHasWatchedObject(cam))
        return;

    cam->CGameCamera::DrawScene(layerFlags, param2);


    if (GetGameOption(GAME_OPT_HUD) != 0)
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);

    // A direct (non-virtual) call of FUN_0051daa0 -- HUDCamera's slot 0x78 body, which reads
    // only GameCamera fields. Its two stack arguments are never read.
    cam->CHUDCamera::DrawScene(layerFlags, param2);
}

void CSpaceCamera::EnvFXBeginCockpitPass()
{
    // FUN_0051c970 (thiscall on the camera). Only with options 0x25, 0x24 and 0x28 all on, in
    // that order, each result tested before the next is read.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN_EFFECTS) == 0)
        return;

    // Every entry of FUN_0050c620()'s list. Fully inside a
    // field (DAT_0067524c == 2) the entry's +0x34 is set to 1.0f; otherwise its slot 0x10 is
    // called with (camera, 1.0f).
    StarSphereListNode* const sent = GetStarSphereList()->sentinel;
    for (StarSphereListNode* n = sent->next; n != sent; n = n->next)
    {
        CStarSphere* const item = n->sphere;
        if (g_FieldEnclosure == FIELD_ENCLOSURE_INSIDE)
        {
            item->m_ZoneOcclusion = 1.0f;
        }
        else
        {
            item->Draw(this, 1.0f);
        }
    }
}

void CSpaceCamera::EnvFXEndCockpitPass()
{
    // FUN_0051c9e0 (thiscall on the camera): the same three option tests, then slot 0x14 with
    // (camera, 1.0f) on every entry -- no field-quality branch here.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN_EFFECTS) == 0)
        return;

    StarSphereListNode* const sent = GetStarSphereList()->sentinel;
    for (StarSphereListNode* n = sent->next; n != sent; n = n->next)
    {
        CStarSphere* const item = n->sphere;
        item->DrawFlare(this, 1.0f);
    }
}

int SpaceCollectNearbyLights(CEngineLight** outSlots, int maxSlots, float const* pos3, float radius,
                             unsigned char flag)
{
    return CollectNearbyLights(outSlots, maxSlots, pos3, radius, flag);
}

void SpaceResetFarClip()
{
    // FUN_00410130: DAT_006164d0 = 20000 (DAT_005c8910), DAT_006164d4 = 1000 + 20000.
    g_SpaceDrawRange = 20000.0f;
    g_SpaceDrawFar = 1000.0f + 20000.0f;
}

void SpaceSetFarClip(float farClip)
{
    // FUN_00410150: FarClip is kept when it is > 1000 (or unordered); otherwise it becomes
    // 1000.
    if (farClip < 1000.0f)
        farClip = 1000.0f;
    g_SpaceDrawFar = farClip;
    g_SpaceDrawRange = farClip - 1000.0f;
}

CNebulaEffect* GetSpaceFieldController()
{
    // DAT_00675244.
    return g_FieldController;
}

int GetSpaceFieldEnclosure()
{
    // DAT_0067524c.
    return g_FieldEnclosure;
}

float GetSpaceFieldRadiusSq()
{
    // DAT_00675248.
    return g_FieldRadiusSq;
}

void SpaceDrawQueueRelease()
{
    // FUN_0051fbc0: Heap::Shrink on both heaps; then, per bucket vector, free() every pointer
    // and erase the whole range. A second pass erases every bucket again -- a no-op after the
    // first. Neither pass releases the vectors' storage.
    g_DrawNodeHeap.Shrink();
    g_DrawNodeHeap12.Shrink();
    for (unsigned b = 0; b < DRAW_BUCKET_COUNT; ++b)
    {
        DrawBucket& buck = g_Buckets[b];
        for (size_t i = 0; i < buck.nodes.size(); ++i)
            free(buck.nodes[i]);
        buck.nodes.clear();
    }
    for (unsigned b = 0; b < DRAW_BUCKET_COUNT; ++b)
        g_Buckets[b].nodes.clear();
}
