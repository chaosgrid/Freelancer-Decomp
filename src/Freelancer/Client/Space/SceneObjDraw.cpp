// The in-space scene draw: the light grid, the per-object lighting, the draw queue that sorts
// and drains the objects far to near, and CGameCamera::DrawScene.
//
// The declarations are in SceneObjDraw.h.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp (scene draw) and Gameobj.cpp (object draw).

#include "SceneObjDraw.h"
#include "Port/BitCast.h"

#include "Alchemy/Alchemy.h"
#include "Space/Effects/BeamEffect.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Common/Geometry.h"
#include "Common/Heap.h"
#include "Common/Solar.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/CliArch.h"
#include "Space/Environment/CliAsteroid.h"
#include "Space/Environment/NebulaEffect.h"
#include "Space/Effects/CliLauncher.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Space/Effects/EffectBase.h"
#include "Space/Effects/EffectVertexBatch.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Space/Effects/EffectTypes.h"
#include "Space/Effects/EffectTypeBucket.h"
#include "Core/GameOptions.h"
#include "Space/Effects/GateTunnel.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUD.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Graphics/PartCache.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Cameras/GameCam.h"
#include "PlayerBehavior.h"
#include "Core/PerfOptions.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/TexturePanels.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Render/IFLAppearance.h"
#include "RendComp/RendComp.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "SoundManager/SoundManager.h"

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

// Types and helpers local to this file.
namespace
{
    // Five growable pointer vectors.
    constexpr unsigned DRAW_BUCKET_COUNT = 5;
    constexpr unsigned OBJ_DB_TYPE_MASK = OBJ_SOLAR_NO_WAYPOINT_MASK;
    // The ObjDB fill query radius.
    constexpr float OBJ_DB_FILL_RANGE = 10000.0f;
    // DistSq threshold for the near/far bucket bit.
    constexpr float NEAR_BUCKET_DIST_SQ = 40000.0f;
    // The draw range (SpaceResetFarClip's default); the distance gate in EnqueueObject.
    float g_SpaceDrawRange = 20000.0f;

    // The queue's nodes: an abstract base and four leaves, each with Draw and GetCategory.
    // Allocation is ZItemAlloc by size; release is plain free() (ClearBuckets,
    // SpaceDrawQueueRelease) -- there is no destructor, and nothing ever returns a node to
    // either Heap. The drain calls Draw. GetCategory has no caller in the draw queue; it returns
    // the item's category (game objects: ship 0, solar 1; everything else 2).
    enum DrawNodeKind : uintptr_t
    {
        DRAW_NODE_GAMEOBJ = 0,
        DRAW_NODE_ASTEROID_FAR = 1,
        DRAW_NODE_TEXTURE_PANEL_PIECE = 2,
    };
    // The abstract queue node: the sort key and the drawn object.
    struct CFZItem
    {
        virtual void Draw(CSpaceCamera* cam) = 0;
        virtual int GetCategory() = 0;
        float DistSq;           // sort key
        void* Object;           // Gameobj* / CNebulaEffect* / FCliAsteroid* / CTexturePanels*
    };

    // A nebula node; Object is the StarSys nebula.
    struct CFZItemNebula final : CFZItem
    {
        // The nebula's DrawFogShell(cam), then its DrawExteriorBitsPass(cam). No test of the
        // object or either method.
        void Draw(CSpaceCamera* cam) override;
        // Return 2.
        // Retail: 0x00517320
        int GetCategory() override { return 2; }
        CNebulaEffect* Nebula() const { return static_cast<CNebulaEffect*>(Object); }
    };

    // A game object node.
    struct CFZItemGameObject final : CFZItem
    {
        // The gameobj's SubmitDraw(discarded out LOD, cam, LODWord, null, null).
        void Draw(CSpaceCamera* cam) override;
        // The object's ClientGameobjKind: SHIP -> 0, SOLAR -> 1, anything else -> 2.
        int GetCategory() override;
        CClientGameobj* Gameobj() const
        {
            return static_cast<CClientGameobj*>(static_cast<IObjInspect*>(Object));
        }
        unsigned LODWord;       // packed LOD
    };

    // An asteroid field node.
    struct CFZItemAsteroidField final : CFZItem
    {
        // The field's far-piece draw for (cam, LODWord).
        void Draw(CSpaceCamera* cam) override;
        // Return 2.
        // Retail: 0x00517320
        int GetCategory() override { return 2; }
        CliAsteroid* Field() const { return static_cast<CliAsteroid*>(Object); }
        unsigned LODWord;       // piece index
    };

    // A planet ring node (the object is the ring's CTexturePanels).
    struct CFZItemPlanetRing final : CFZItem
    {
        // The panels' DrawPiece(cam, LODWord), reached through TexturePanelsDrawPiece
        // (TexturePanels.h).
        void Draw(CSpaceCamera* cam) override;
        // Return 2.
        // Retail: 0x00517320
        int GetCategory() override { return 2; }
        CTexturePanels* Panels() const { return static_cast<CTexturePanels*>(Object); }
        unsigned LODWord;       // piece index
    };

    struct DrawBucket
    {
        std::vector<CFZItem*> Nodes;
    };

    // The node heaps by size.
    Heap g_DrawNodeHeap(0x10, -1);
    Heap g_DrawNodeHeap12(0xc, -1);
    // The five bucket vectors.
    DrawBucket g_Buckets[DRAW_BUCKET_COUNT];

    // Every caller passes 0xc or 0x10.
    // Retail: 0x0051ec80
    void* ZItemAlloc(size_t size)
    {
        if (size == 0xc)
            return g_DrawNodeHeap12.Malloc();
        if (size == 0x10)
            return g_DrawNodeHeap.Malloc();
        return malloc(size);
    }
    // The field enclosure: 0 none, 1 partial, 2 fully inside; the selected field object; its
    // radius squared; the best score.
    int g_FieldEnclosure = FIELD_ENCLOSURE_NONE;
    CNebulaEffect* g_FieldController = nullptr;
    float g_FieldRadiusSq = 0.0f;
    // Seeded at load to the draw range squared, the draw range being 20000 by then.
    float g_FieldBestScore = 20000.0f * 20000.0f;
    // The live star list lives in StarSphere.cpp (GetStarSphereList), filled from the solar ini
    // reader's "star" key.

    // The pass's far plane, written only by the scene draw and read back by EnqueueObject and
    // the drain.
    float g_DrawCtxZFar = 250000.0f;
    // The scene draw's second argument. Nothing reads it.
    unsigned g_DrawCtxParam2 = 0;
    constexpr float DEFAULT_Z_FAR = 250000.0f;
    // The far clip: SpaceResetFarClip sets 1000+20000; the jump arm's SetNearFar far argument.
    float g_SpaceDrawFar = 21000.0f;
    // The scene draw's first argument.
    unsigned g_SceneLayerFlags = 0;

    // Effect type live lists: g_EffectTypeBuckets in EffectTypeBucket.cpp.

    // The [Ambient] color bytes, and the working copy after the AMBIENT option add. Both are
    // StarSys globals (StarSys.cpp); StarSysApplyObjectLighting below reads and writes them.
    unsigned char (&g_AmbientBaseRGB)[3] = g_StarSysAmbientRGB;
    unsigned char (&g_AmbientWorkRGB)[3] = g_StarSysAmbientWorkRGB;
    // The lerped ambient when the object's nebula supplies RGB.
    unsigned char g_AmbientLerpRGB[3] = {0, 0, 0};

    bool CameraHasWatchedObject(CSpaceCamera* cam)
    {
        // The scene draw's head: the camera's watcher set, and the object it yields non-null.
        // There is no test of `this`; the caller test lives in the space frame update.
        CGameCamera* gc = static_cast<CGameCamera*>(cam);
        return IsWatcherLive(gc->GetWatched());
    }

    // For each of the five bucket vectors: free() every pointer (null included) then erase the
    // whole range (the storage stays). The nodes came from Heap::Malloc, which on an empty free
    // list is malloc(m_ElementSize), and nothing ever pushes onto those free lists, so free() is
    // the matching release.
    // Retail: 0x0051ed20
    void ClearBuckets()
    {
        for (unsigned b = 0; b < DRAW_BUCKET_COUNT; ++b)
        {
            DrawBucket& buck = g_Buckets[b];
            for (size_t i = 0; i < buck.Nodes.size(); ++i)
                free(buck.Nodes[i]);
            buck.Nodes.clear();
        }
    }

    // push_back of node onto bucket vector 2. The pointer is appended as given, null too.
    // Retail: 0x0051f140
    void ZItemQueuePushBucket2(CFZItem* node)
    {
        g_Buckets[2].Nodes.push_back(node);
    }

    // SelectFieldControllers' nebula node push; the pointer -- null when the heap failed --
    // goes to bucket 2.
    void PushNebulaZItem(float score, void* nebula)
    {
        void* const mem = ZItemAlloc(sizeof(CFZItemNebula));
        CFZItem* node = nullptr;
        if (mem != nullptr)
        {
            node = new (mem) CFZItemNebula();
            node->DistSq = score;
            node->Object = nebula;
        }
        ZItemQueuePushBucket2(node);
    }
} // namespace

// Pick the field controller among the StarSys nebulae; every other one is queued as a nebula
// node in bucket 2, drawn by the far pass. No test of the camera, a nebula, its zone or any
// virtual call.
// Retail: 0x0051b730
void CGameCamera::SelectFieldControllers()
{
    // Best score = the draw range squared (stored float).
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

    ICamera* const camera = AsCamera(this);

    // The StarSys nebula list.
    std::list<CNebulaEffect*>& nebulae = StarSysNebulaList();
    for (std::list<CNebulaEffect*>::iterator it = nebulae.begin(); it != nebulae.end(); ++it)
    {
        CNebulaEffect* const field = *it;

        // d = zone - camera, kept unrounded.
        Universe::IZone* const zone = field->GetZone();
        const Vector* const camPos = camera->GetPosition();
        Vector const& zonePos = zone->GetPos();
        const double dz = (double)zonePos.z - camPos->z;
        const double dy = (double)zonePos.y - camPos->y;
        const double dx = (double)zonePos.x - camPos->x;

        // |d| by one Newton step of the fast inverse square root estimate; the sum and dist are
        // stored as floats.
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

        const float enclose = field->ZoneExteriorFactor(camera->GetPosition());

        // Fully inside: quality 2, the queue emptied, done.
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

// Variables local to this file.
namespace
{
    // Gameobj.cpp's math engine, acquired on first use.
    CI3DMathEngine* g_GameobjMathEngine = nullptr;
} // namespace

    // Query DALib::g_Engine (no null test) for IFLAppearance; a failed query still releases a
    // non-null local. Then SetInstanceValue with no null test on the interface. The local is a
    // smart pointer in the original; nothing between the query and the release can throw.
    // Retail: 0x00533880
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

    // The same shape as SetAppearanceInstanceValue around GetOverrideMaterial.
    // Retail: 0x00533930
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

// Helpers local to this file.
namespace
{

    // RemoveAppearanceInstanceValue is in ClientEquipFX.cpp, next to its other caller, the
    // cloak wrapper's notify.

    // 1.0 - the generic effect perf, returned on the FPU, never rounded to a float.
    // Retail: 0x004f70c0
    double EffectPerfOneMinus()
    {
        return 1.0 - (double)GetPerfGenericEffectPerf();
    }

    // The light grid's static initialiser; LightGridStaticInit is in GameLight.cpp with the
    // grid.
    bool const LIGHT_GRID_STATIC_INIT = LightGridStaticInit();

} // namespace

// Helpers local to this file.
namespace
{
    // The screen-quad list key the effects pass flushes; it starts at -1 and nothing else
    // writes it. -1 is the "current list" key: the container of the current material key is
    // flushed.
    unsigned long g_EffectsListKey = 0xffffffff;

    // The original's `this` (the light pool) is only handed on to the recursion, so it is left
    // out here. A null node returns 0; nothing else is tested. The node itself goes first when
    // it holds a payload, then the children in the original's order (signed compares); each
    // writes after what is already collected.
    // Retail: 0x00538200
    int LightTreeCollect(FLightGridNode** outSlot, FLightGridNode* node, int const* query)
    {
        if (node == nullptr)
            return 0;
        int count = 0;
        if (node->Payload != nullptr)
        {
            *outSlot = node;
            count = 1;
        }
        int const relX = query[2] - node->CellX;
        int const relZ = query[3] - node->CellZ;
        int const radius = query[4];
        if (relX < radius)
        {
            if (relZ < radius)
                count += LightTreeCollect(outSlot + count, node->Child[1], query);
            if (-relZ < radius)
                count += LightTreeCollect(outSlot + count, node->Child[3], query);
        }
        if (-relX >= radius)
            return count;

        if (relZ < radius)
            count += LightTreeCollect(outSlot + count, node->Child[0], query);
        if (-relZ < radius)
            count += LightTreeCollect(outSlot + count, node->Child[2], query);
        return count;
    }

    // Nothing is tested and nothing is capped but the sorted list (0x100).
    // Retail: 0x00537f40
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

        // The root first when it holds a payload, then LightTreeCollect into its children in the
        // same order as the recursion. As in the original, the scratch array holds 0x101 slots
        // and none of the appends is bounded.
        FLightGridNode* scratch[0x101];
        int collected = 0;
        if (g_LightGridRoot.Payload != nullptr)
        {
            scratch[0] = &g_LightGridRoot;
            collected = 1;
        }
        int const relX = ix - g_LightGridRoot.CellX;
        int const relZ = iz - g_LightGridRoot.CellZ;
        if (relX < ir)
        {
            if (relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.Child[1], query);
            if (-relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.Child[3], query);
        }
        if (-relX < ir)
        {
            if (relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.Child[0], query);
            if (-relZ < ir)
                collected += LightTreeCollect(scratch + collected, g_LightGridRoot.Child[2], query);
        }

        // Every payload of every collected node, skipped when a payload of the same light is
        // already listed, else inserted by binary search on the range (descending). The count
        // stops at 0x100; an insertion point at the full count is dropped.
        FLightGridPayload* sorted[0x100];
        int sortedCount = 0;
        for (int i = 0; i < collected; ++i)
        {
            for (FLightGridPayload* pay = scratch[i]->Payload; pay != nullptr; pay = pay->Next)
            {
                bool listed = false;
                for (int j = 0; j < sortedCount; ++j)
                {
                    if (sorted[j]->Light == pay->Light)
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
                    if (pay->Range < sorted[mid]->Range)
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

        // In sorted order, until maxSlots are taken: with flag clear a LIGHT_FLAG_DYNAMIC light
        // is passed over; the rest are kept when (x - px)^2 + (z - pz)^2 is below
        // (range + radius)^2 (x87, unrounded; unordered drops the light).
        int filterCount = 0;
        for (int i = 0; i < sortedCount; ++i)
        {
            if (filterCount >= maxSlots)
                break;
            FLightGridPayload* const pay = sorted[i];
            if (flag == 0 && (pay->Light->GetFlags() & LIGHT_FLAG_DYNAMIC) != 0)
                continue;
            double const dx = (double)pos3[0] - (double)pay->Ix;
            double const dz = (double)pos3[2] - (double)pay->Iz;
            double const reach = (double)pay->Range + (double)radius;
            if (reach * reach > dz * dz + dx * dx)
            {
                outSlots[filterCount] = pay->Light;
                ++filterCount;
            }
        }

        // Compacted in place through AffectsPoint on each kept light.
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

    // FogApplyColorAndRange is in NebulaEffect.cpp and EngineLightApplyList in EngineLight.cpp.

    // nebula is the containing nebula, fogFactor the float lerp factor; camera is handed on to
    // the light list.
    // Retail: 0x005554d0
    void StarSysApplyObjectLighting(Vector const* pos, float radius, ICamera* camera,
                                    CNebulaEffect* nebula, float fogFactor,
                                    unsigned char flag)
    {
        Win3DDisable(WIN3D_FOG);

        if (GetGameOption(GAME_OPT_LIGHTING) == 0)
        {
            CEngineLight::ClearRegisteredList();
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
                ambientPtr = g_AmbientLerpRGB;
            }

            // FogApplyColorAndRange with the arguments evaluated right to left: the fog end for
            // a position, the fog start, the fog colour.
            float const fogEnd = nebula->FogFactor(pos);
            float const fogStart = nebula->GetFogStart();
            ColorRGB fogColor;
            float const* const fogRGB = nebula->CopyFogRGB(&fogColor.r);
            FogApplyColorAndRange(fogRGB, fogStart, fogEnd);
        }

        // The shared tail: the ambient, the nearby lights, the light list.
        EngineLightSetAmbientRGBBytes(ambientPtr);

        CEngineLight* lightSlots[4] = {};
        int const count = CollectNearbyLights(lightSlots, 4, &pos->x, radius, flag);
        EngineLightApplyList(lightSlots,
                             (unsigned)count, camera, &pos->x);
    }

    // EnqueueObject's node push: the pointer -- null too, when the heap failed -- is appended to
    // bucket vector bucket.
    void PushNode(unsigned bucket, IObjInspect* inspect, float distSq, unsigned lodWord)
    {
        void* const mem = g_DrawNodeHeap.Malloc();
        CFZItem* node = nullptr;
        if (mem != nullptr)
        {
            CFZItemGameObject* const gameObjectItem = new (mem) CFZItemGameObject();
            gameObjectItem->DistSq = distSq;
            gameObjectItem->Object = inspect;
            gameObjectItem->LODWord = lodWord;
            node = gameObjectItem;
        }
        g_Buckets[bucket].Nodes.push_back(node);
    }

    // The asteroid field / planet ring node pushes of EnqueueAsteroidFarHelpers and
    // EnqueueTexturePanelPieces; the pointer -- null when the heap failed -- is appended to
    // bucket 0 or 2, the literal each site picks. No test of the object or the bucket; kind
    // picks the node class.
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
                fieldItem->LODWord = pieceOrLOD;
                node = fieldItem;
            }
            else
            {
                CFZItemPlanetRing* const ringItem = new (mem) CFZItemPlanetRing();
                ringItem->LODWord = pieceOrLOD;
                node = ringItem;
            }
            node->DistSq = distSq;
            node->Object = object;
        }
        g_Buckets[bucket].Nodes.push_back(node);
    }

    // No test of either pointer.
    // Retail: 0x0051f2c0
    void EnqueueObject(CClientGameobj* go, CSpaceCamera* cam)
    {
        ICamera* const camera = AsCamera(cam);

        // The difference built from three float-rounded components (z, y, x in that order).
        const Vector* const camPosPtr = camera->GetPosition();
        const float camX = camPosPtr->x;
        const float camY = camPosPtr->y;
        const float camZ = camPosPtr->z;
        Vector const& objPos = go->GetPosition();
        const float dz = (float)((double)objPos.z - camZ);
        const float dy = (float)((double)objPos.y - camY);
        const float dx = (float)((double)objPos.x - camX);

        // x87: the unrounded sum is compared with the draw range squared; below (or unordered)
        // is near.
        const double distSqRaw = (double)dy * dy + (double)dz * dz +
                                 (double)dx * dx;
        float distSq = (float)distSqRaw;
        const double rangeSq = (double)g_SpaceDrawRange * g_SpaceDrawRange;

        if (distSqRaw >= rangeSq)
        {
            // Far -- only a solar, and only outside a field's core.
            if (go->GetManagerKind() != ClientGameobjKind::SOLAR)
                return;
            if (g_FieldEnclosure == FIELD_ENCLOSURE_INSIDE)
                return;

            // The LOD pick (no cached LOD) against the 250000 far plane, then the plane back to
            // the pass's far.
            cam->SetNearFar(camera->GetZNear(), DEFAULT_Z_FAR);
            unsigned lod = 0;
            go->PickLOD(&lod, cam, nullptr);
            cam->SetNearFar(camera->GetZNear(), g_DrawCtxZFar);

            if (static_cast<unsigned short>(lod) < 3)
                return;
            if (static_cast<short>(lod >> 16) >= 2)
                return;

            // GetNebula must give null.
            float fogFactor = 0.0f;
            if (go->GetNebula(&fogFactor) != nullptr)
                return;

            PushNode(2, go, distSq, lod); // bucket 2
            return;
        }

        // A solar whose narrowed CSolar (null read unchecked) has any of the three lowest type
        // bits and no star sphere: distSq -= r * r, stored float.
        if (go->GetManagerKind() == ClientGameobjKind::SOLAR)
        {
            CObject* const obj = go->GetObject();
            CSolar* solar = nullptr;
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SOLAR))
                solar = static_cast<CSolar*>(obj);
            if ((static_cast<unsigned char>(solar->GetType()) & 7) != 0 &&
                static_cast<CClientSolarGameobj*>(go)->StarSphere == 0)
            {
                Vector center;
                const double radius = go->GetPhysicalRadiusAndCenter(center);
                distSq = (float)((double)distSq - radius * radius);
            }
        }

        // With a field controller, GetNebula's out value (into a float local that starts at 0)
        // is the enclosure e.
        unsigned bucket = 0;
        if (g_FieldController != nullptr)
        {
            float enclose = 0.0f;
            CNebulaEffect* const nebula = go->GetNebula(&enclose);

            float e;
            if (nebula != g_FieldController)
            {
                // Another nebula -- above 0.25 (compared as double) is dropped.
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
                // e below 1.0f (or unordered) goes on.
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

        // A CEqObj whose archetype has Nomad set goes three buckets up.
        CObject* const obj = go->GetObject();
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        {
            Archetype::CEqObjArchetype const* const arch =
                static_cast<Archetype::CEqObjArchetype const*>(obj->GetArchetype());
            if (arch != nullptr && arch->Nomad)
                bucket += 3;
        }

        PushNode(bucket, go, distSq, lod);
    }

    // The ObjDB bucket head for managerKind, then every Gameobj down the list to EnqueueObject.
    // No other test.
    // Retail: 0x0051f7d0
    void EnqueueByManagerKind(ClientGameobjKind managerKind, CSpaceCamera* cam)
    {
        int kind = (int)managerKind;
        CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
        for (; go != nullptr; go = go->GetListNext())
            EnqueueObject(go, cam);
    }

    // The insertion-sort threshold of the MSVC6 std::sort the original uses.
    constexpr int SORT_INSERT_THRESHOLD = 0x11; // 17

    float NodeKey(CFZItem* node)
    {
        return node->DistSq;
    }

    // Median of three nodes by DistSq, for SortRangeIntrosort and SortBucketNodes.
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

    // Hoare-style partition, DistSq descending (far first).
    // Pivot is a node object*; returns the split iterator.
    // Retail: 0x0051fd90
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

    // Guarded insertion for [first, last): rotate-to-front when key > *first.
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

    // Unguarded insertion from first to last (the final pass after the first 16 are sorted).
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

    // Recursive introsort body; leaves runs < 17 for the top finish.
    // Retail: 0x0051fc90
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

            // Recurse on the smaller partition; iterate on the larger.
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

    // Per-bucket DistSq descending. n<17: guarded insertion; else partition
    // (PartitionDescending) + recurse (SortRangeIntrosort) until ≤16, then guarded insertion
    // of the first 16 + unguarded insertion of the rest.
    // Retail: 0x0051eda0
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
            SortBucketNodes(g_Buckets[b].Nodes);
    }

    // Re-push the Win3D perspective from the camera before each drain, read in this order.
    // Retail: 0x00422910
    void CameraApplyPerspective(CSpaceCamera* cam)
    {
        float const zFar = cam->GetZFar();
        float const zNear = cam->GetZNear();
        float const aspect = cam->GetAspect();
        float const fovY = cam->GetFovYDeg();
        Win3DSetPerspective(fovY, aspect, zNear, zFar);
    }

    // The gate tunnel draw, frame and layer strips are CGateTunnel::Draw / BuildFrame /
    // EmitLayer in GateTunnel.cpp.

    // CEffectBase::FreezeToWorld lives in EffectBase.cpp.

    // Walk g_EffectTypeBuckets[typeIndex] with death/LOD arms.
    // Retail: 0x004f7810
    void EffectTypeBucketWalk(CSpaceCamera* cam, float dt, int typeIndex)
    {
        // No range test.
        EffectTypeLink* node = g_EffectTypeBuckets[typeIndex].Head;
        while (node != nullptr)
        {
            EffectTypeLink* const next = node->Next;
            void* const effect = node->Owner;
            node = next;

            // No null test on the node's effect or on anything read through it.
            CEffectBase* const e = static_cast<CEffectBase*>(effect);
            if ((e->EffectFlags & 2) != 0)
            {
                // Already dead: unlink + release (the count drops; released at <= 0).
                e->UnlinkFromTypeListAndRelease();
                continue;
            }

            // EngineIndex == -1 -> translation += Dt * velocity.
            if (e->EngineIndex == -1)
                e->ApplyFrozenVelocity(dt);

            // The update / visibility step.
            CEffectBase* const typedEffect = static_cast<CEffectBase*>(effect);
            unsigned char const updateOk = typedEffect->UpdateVisibility(dt, cam);

            // The type's EXIST_OFFSCREEN info, read without a null test.
            EffectTypeInfo const* const info =
                EffectTypeInfoByIndex(e->EffectTypeID);
            if (info->VisibilityOffscreen == 0 && updateOk == 0)
            {
                // The type-list link.
                e->LinkToTypeList();
                static_cast<CEffectBase*>(effect)->FreezeToWorld();
                e->EffectFlags |= 2u;
            }
            else
            {
                // TickDraw; BuildGeometry only when both it and the UpdateVisibility result are
                // non-zero.
                unsigned char const drawOk =
                    typedEffect->TickDraw(dt, cam);
                if (drawOk != 0 && updateOk != 0)
                {
                    typedEffect->BuildGeometry(cam);
                }
            }

            // A dead effect goes straight to the unlink; a live one asks IsAlive and is
            // unlinked only when that returns 0.
            if ((e->EffectFlags & 2) == 0)
            {
                if (typedEffect->IsAlive() != 0)
                    continue;
            }
            e->UnlinkFromTypeListAndRelease();
        }
    }

    // The effects render-state / Alchemy frame; beam batch reset + flush. DrawScene calls it
    // with typeIndex 0x25, 0x1b and -1.
    // Retail: 0x004f7480
    void SpaceEffectsDrawFrame(CSpaceCamera* cam, float dt, int typeIndex)
    {
        // No camera / pipeline null checks.
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;

        CameraApplyPerspective(cam);

        // Two render-state savers (RAII objects in the original): D3DRS_ZFUNC ->
        // D3DCMP_LESSEQUAL, D3DRS_DITHERENABLE -> 0.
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

        // typeIndex < 0 (signed) walks the types from EFT_CODE_PROJ_EFFECT on. With live beams
        // and the "code_beam" shape both present the vertex batch is reset first (counts
        // cleared, vertices grown, indices ensured), and EffectVertexBatch::Flush flushes it
        // after the walk.
        if (typeIndex < 0)
        {
            if (g_BeamEffectLiveCount != 0 && g_BeamEffectTexture != nullptr)
            {
                didBeamBatch = 1;
                g_EffectVertexBatch.ClearCounts();
                g_EffectVertexBatch.GrowVertices();
                g_EffectVertexBatch.EnsureIndices(1);
            }
            for (int t = EFT_CODE_PROJ_EFFECT; t < EFFECT_TYPE_COUNT; ++t)
                EffectTypeBucketWalk(cam, clampedDt, t);
            if (didBeamBatch != 0)
            {
                EffectVertexBatch::Flush(AsCamera(cam));
            }
        }

        // Two more savers: D3DRS_ZFUNC -> D3DCMP_LESSEQUAL, D3DRS_ZWRITEENABLE -> 0.
        int savedRs17Inner = 0;
        pipe->GetRenderState(D3DRS_ZFUNC, &savedRs17Inner);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        int savedRs0e = 0;
        pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedRs0e);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);

        ScreenQuadFlush(pipe, g_EffectsListKey);

        pipe->SetRenderState(D3DRS_ZWRITEENABLE, savedRs0e);
        pipe->SetRenderState(D3DRS_ZFUNC, savedRs17Inner);

        // The sort kind is a literal, not the beam flag. No null check.
        DALib::g_MaterialBatcher->SetBinSortKind(
            1, reinterpret_cast<void*>((uintptr_t)BATCH_SORT_ASCENDING));

        pipe->SetRenderState(D3DRS_DITHERENABLE, savedRs1a);
        pipe->SetRenderState(D3DRS_ZFUNC, savedRs17);
    }

    // Retail: 0x0051f7a0
    void CFZItemGameObject::Draw(CSpaceCamera* cam)
    {
        // The out LOD SubmitDraw writes is never read.
        unsigned outLOD = 0;
        Gameobj()->SubmitDraw(&outLOD, cam, LODWord, nullptr, nullptr);
    }

    // Retail: 0x0051f780
    int CFZItemGameObject::GetCategory()
    {
        ClientGameobjKind const managerKind =
            Gameobj()->GetManagerKind();
        if (managerKind == ClientGameobjKind::SHIP)
            return 0;
        return (managerKind != ClientGameobjKind::SOLAR) ? 2 : 1;
    }

    // Retail: 0x0051ba00
    void CFZItemNebula::Draw(CSpaceCamera* cam)
    {
        Nebula()->DrawFogShell(cam);
        Nebula()->DrawExteriorBitsPass(cam);
    }

    // Retail: 0x0051bdf0
    void CFZItemAsteroidField::Draw(CSpaceCamera* cam)
    {
        Field()->DrawFarPiece(cam, (int)LODWord);
    }

    // Retail: 0x0051c1e0
    void CFZItemPlanetRing::Draw(CSpaceCamera* cam)
    {
        Panels()->DrawPiece(cam, (int)LODWord);
    }

    // The bucket's begin / end are read once. No test of the bucket index, a
    // node, the pipeline or the batcher.
    // Retail: 0x0051f810
    void DrainBucket(CSpaceCamera* cam, unsigned bucket, bool toggleDepthRs)
    {
        CameraApplyPerspective(cam);

        std::vector<CFZItem*>& nodes = g_Buckets[bucket].Nodes;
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

    // The far drain of bucket 2 at the 250000 far plane. No test of the camera
    // or the pipeline.
    // Retail: 0x0051f8d0
    void DrainBucket2Special(CSpaceCamera* cam)
    {
        if (g_Buckets[2].Nodes.empty())
            return;
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        pipe->SetRenderState(D3DRS_ZENABLE, 0);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        cam->SetNearFar(AsCamera(cam)->GetZNear(), DEFAULT_Z_FAR);
        DrainBucket(cam, 2, true);
    }

    // The near drain around the field controller. Every near/far switch is SetNearFar with far
    // = DEFAULT_Z_FAR (250000) or the pass far plane (g_DrawCtxZFar). No test of the camera,
    // the pipeline, the controller's virtual calls, a star entry or its methods.
    // Retail: 0x0051f950
    void DrainMeshAndAsteroids(CSpaceCamera* cam)
    {
        ICamera* const camera = AsCamera(cam);
        IRenderPipeline* const pipe = DALib::g_Pipeline;

        cam->SetNearFar(camera->GetZNear(), g_DrawCtxZFar);
        pipe->SetRenderState(D3DRS_ZENABLE, 1);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

        // Any field enclosure -> the in-field path.
        if (g_FieldEnclosure == FIELD_ENCLOSURE_NONE)
        {
            if (g_FieldController != nullptr)
            {
                cam->SetNearFar(camera->GetZNear(), DEFAULT_Z_FAR);
                g_FieldController->DrawFogShell(cam);
                cam->SetNearFar(camera->GetZNear(), g_DrawCtxZFar);
                DrainBucket(cam, 1, false);
                cam->SetNearFar(camera->GetZNear(), DEFAULT_Z_FAR);
                g_FieldController->DrawExteriorBitsPass(cam);
                cam->SetNearFar(camera->GetZNear(), g_DrawCtxZFar);
            }
            // The TexturePanels list, then the asteroid fields.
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
            cam->SetNearFar(camera->GetZNear(), DEFAULT_Z_FAR);
            g_FieldController->DrawFogShell(cam);
            cam->SetNearFar(camera->GetZNear(), g_DrawCtxZFar);
        }

        g_FieldController->DrawFogOverlay(cam);

        // The star list. Arguments are evaluated right to left (b first, then the two factors
        // of a); then the star's DrawBillboard.
        StarSphereListNode* const sentinel = GetStarSphereList()->Sentinel;
        for (StarSphereListNode* node = sentinel->Next; node != sentinel; node = node->Next)
        {
            CStarSphere* const star = node->Sphere;
            float const b = g_FieldController->GetSunBurnthroughScaler();
            float const scale28 = g_FieldController->GetSunBurnthroughIntensity();
            float const factor24 = g_FieldController->GetInsideFade();
            float const a = (float)((double)factor24 * scale28);
            star->DrawBillboard(cam, a, b);
        }

        if (g_FieldEnclosure == FIELD_ENCLOSURE_PARTIAL)
        {
            cam->SetNearFar(camera->GetZNear(), DEFAULT_Z_FAR);
            g_FieldController->DrawExteriorBitsPass(cam);
            cam->SetNearFar(camera->GetZNear(), g_DrawCtxZFar);
        }

        DrainBucket(cam, 1, false);
        g_FieldController->DrawExclusionShell(cam);
        CliAsteroidTickFields(cam);
        DrainBucket(cam, 4, false);
        g_FieldController->DrawCloudsPanels(cam);
    }

    // The 3D math engine, acquired on first use, shared by EnqueueAsteroidFarHelpers and
    // EnqueueTexturePanelPieces only.
    CI3DMathEngine* g_PanelPieceMath = nullptr;
} // namespace

// Caller: DrawScene. Every CliAsteroid field of the registry becomes asteroid field nodes. A
// one-piece field is one node scored by its zone's exterior distance; a multi-piece field is
// one node per piece that survives the camera's sphere test. Near go to bucket 0, far to
// bucket 2.
// Retail: 0x0051ba20
void CGameCamera::EnqueueAsteroidFarHelpers()
{
    // 0.25 is a double; both are computed before the option tests.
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
        CSpaceCamera* Cam;
        float RangeSq;
        float NearThresh;
    } ctx = {this, rangeSq, nearThresh};

    // The registry's node payload is read unchecked, as CliAsteroidForEach does.
    CliAsteroidForEach(
        [](CliAsteroid* field, void* raw) {

            Ctx* const c = static_cast<Ctx*>(raw);
            CSpaceCamera* const localCam = c->Cam;
            // No test of the zone.
            Universe::IZone* const zone = field->Zone;

            int const pieces = field->PieceCount();
            if (pieces == 1)
            {
                // The difference built as a float Vector.
                Vector const& zonePos = zone->GetPos();
                float const zoneX = zonePos.x;
                float const zoneY = zonePos.y;
                float const zoneZ = zonePos.z;
                Vector const* const camPos = localCam->GetPosition();
                float const dz = zoneZ - camPos->z;
                float const dy = zoneY - camPos->y;
                float const dx = zoneX - camPos->x;

                // The sum stays unrounded (stored as a float only for the bits); one Newton
                // step of the fast inverse square root estimate times the sum gives the length.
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

                // 1 / length stays unrounded; each component is stored as a float.
                double const invLength = 1.0 / (double)length;
                Vector dir;
                dir.x = (float)(dx * invLength);
                dir.y = (float)(dy * invLength);
                dir.z = (float)(dz * invLength);

                // Greater or unordered -> (length - hit)^2; otherwise NearThresh.
                float const surface = zone->GetRadiusAlong(dir);
                float score = c->NearThresh;
                if (!(length <= surface))
                {
                    double const over = (double)length - surface;
                    score = (float)(over * over);
                }

                if (score < c->NearThresh)
                    score = c->NearThresh;

                // >= RangeSq or unordered to bucket 2, strictly below to bucket 0.
                if (score < c->RangeSq)
                    PushTypedNode(0, DRAW_NODE_ASTEROID_FAR, field, score, 0);
                else
                    PushTypedNode(2, DRAW_NODE_ASTEROID_FAR, field, score, 0);
                return;
            }

            // A count <= 0 enqueues nothing.
            Vector const* const camPos = localCam->GetPosition();
            Transform const* const viewXform =
                localCam->GetViewTransform();
            for (int piece = 0; piece < pieces; ++piece)
            {
                // GetPiecePos's result is not tested.
                Vector piecePos = {};
                field->GetPiecePos(piece, &piecePos.x);

                if (g_PanelPieceMath == nullptr)
                    g_PanelPieceMath = Acquire3DMathEngine();
                Vector viewPoint;
                g_PanelPieceMath->TransformXform(viewPoint, *viewXform,
                                                 piecePos);
                Vector viewPoint3 = {viewPoint.x, viewPoint.y, viewPoint.z};

                // The piece radius; a sphere class below 3 skips the piece.
                float const radius = field->GetPieceRadius(piece);
                unsigned short const classValue =
                    (unsigned short)localCam->ClassifySphere(&viewPoint3, radius);
                if (classValue < 3)
                    continue;

                // Kept as a double.
                double const px = (double)piecePos.x - camPos->x;
                double const py = (double)piecePos.y - camPos->y;
                double const pz = (double)piecePos.z - camPos->z;
                double distSq = (pz * pz + px * px) + py * py;

                // RangeSq strictly below DistSq -> bucket 2.
                if ((double)c->RangeSq < distSq)
                {
                    PushTypedNode(2, DRAW_NODE_ASTEROID_FAR, field, (float)distSq,
                                  (unsigned)piece);
                    continue;
                }

                // Only NearThresh strictly above distSq rescales. The factor is 0.05f widened
                // to a double, not the double 0.05. Then bucket 0.
                if ((double)c->NearThresh > distSq)
                    distSq = ((double)c->NearThresh - distSq) *
                                 (double)0.05f +
                             c->NearThresh;
                PushTypedNode(0, DRAW_NODE_ASTEROID_FAR, field, (float)distSq,
                              (unsigned)piece);
            }
        },
        &ctx);
}

// Constants local to this file.
namespace
{
    char const g_GamecamCppPath[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Gamecam.cpp";
} // namespace

// Caller: DrawScene. Every TexturePanels instance of the list becomes planet ring nodes. A
// one-piece ring is one node scored by its zone's exterior distance; a multi-piece ring is one
// node per piece that survives the camera's sphere test. Near pieces go to bucket 0, far ones
// to bucket 2. The CTexturePanels methods are called directly, not virtually.
// Retail: 0x0051be10
void CGameCamera::EnqueueTexturePanelPieces()
{
    // The difference of two floats squared is exact in a double.
    double const rangeDiff = (double)g_SpaceDrawRange - 5000.0;
    float const thresh = (float)(rangeDiff * rangeDiff);

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;

    // The TexturePanels list.
    TexturePanelsGlobalNode* const sentinel = TexturePanelsListSentinel();
    for (TexturePanelsGlobalNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        CTexturePanels* const panels = node->Panels;
        Universe::IZone const* const zone = panels->GetZone();
        int const pieces = panels->GetPieceCount();

        if (pieces == 1)
        {
            // The difference built as a float Vector.
            Vector const* const camPos = GetPosition();
            Vector const& zonePos = zone->GetPos();
            float const dx = zonePos.x - camPos->x;
            float const dy = zonePos.y - camPos->y;
            float const dz = zonePos.z - camPos->z;

            // The sum stays unrounded (stored as a float only for the bits); one Newton
            // step of the fast inverse square root estimate times the sum gives the length.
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

        const Vector* const camPos = GetPosition();
        Transform const* const viewXform = GetViewTransform();
        for (int piece = 0; piece < pieces; ++piece)
        {
            // A null centre is only reported -- as in the original, it is read through anyway.
            float const radius = panels->GetPieceFloat(piece);
            Vector const* const center = panels->GetPiece(piece);
            if (center == nullptr)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_GamecamCppPath, 0x1ca,
                      "ring piece returned null position pointer");
            }

            // A sphere class below 3 (unsigned) skips the piece.
            if (g_PanelPieceMath == nullptr)
                g_PanelPieceMath = Acquire3DMathEngine();
            Vector viewCenter;
            g_PanelPieceMath->TransformXform(viewCenter, *viewXform,
                                             *center);
            Vector viewCenter3 = {viewCenter.x, viewCenter.y, viewCenter.z};
            unsigned short const classValue =
                (unsigned short)ClassifySphere(&viewCenter3, radius);
            if (classValue < SPHERE_STRADDLING)
                continue;

            // Kept as a double.
            double const px = (double)center->x - camPos->x;
            double const py = (double)center->y - camPos->y;
            double const pz = (double)center->z - camPos->z;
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

CI3DMathEngine* GameobjMathEngine()
{
    if (g_GameobjMathEngine == nullptr)
        g_GameobjMathEngine = Acquire3DMathEngine();
    return g_GameobjMathEngine;
}

// Retail: 0x00539b40
void CClientGameobj::UpdateDrawLighting(CSpaceCamera* camera)
{
    // No null tests. The perf value stays unrounded; strictly below 0.999 clears the flag.
    Vector center;
    float const radius = GetPhysicalRadiusAndCenter(center);

    unsigned type;
    GetType(type);
    unsigned char flag = (unsigned char)(((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_JUMP_HOLE)) == 0) ? 1 : 0);
    if (EffectPerfOneMinus() < 0.999)
        flag = 0;

    Vector const& pos = GetPosition();
    StarSysApplyObjectLighting(&pos, radius, camera, m_CurrentNebula, m_NebulaFogFactor, flag);
}

double SpaceEffectPerfOneMinus()
{
    // The body is EffectPerfOneMinus above.
    return EffectPerfOneMinus();
}

void SpaceApplyObjectLighting(Vector const* pos3, float radius, ICamera* camera, CNebulaEffect* nebula,
                              float fogFactor, unsigned char flag)
{
    // The body is StarSysApplyObjectLighting above.
    StarSysApplyObjectLighting(pos3, radius, camera, nebula, fogFactor, flag);
}

// Helpers local to this file.
namespace
{
    // On the Ship's JumpShipEffect object: the gate tunnel, when there is one, draws for cam.
    // Retail: 0x00504890
    void JumpShipEffectDrawTunnel(void* jumpFX, CSpaceCamera* cam)
    {
        CGateTunnel* const tunnel = static_cast<JumpShipEffect*>(jumpFX)->Tunnel;
        if (tunnel != nullptr)
            tunnel->Draw(cam);
    }

    // The JumpShipEffect's Color: the descriptor's colour bytes. The original shares the body
    // with the nebula's GetZone.
    // Retail: 0x00504880
    unsigned char const* JumpShipEffectColor(void* jumpFX)
    {
        return static_cast<JumpShipEffect*>(jumpFX)->Color;
    }
} // namespace

// Retail: 0x0051c200
void CGameCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    CSpaceCamera* cam = this;
    // No test of `this`: the callers -- the game camera's scene draw and the first-person scene
    // draw -- run on a live camera.
    CGameCamera* const gc = static_cast<CGameCamera*>(cam);
    ICamera* const camera = AsCamera(cam);
    IRenderPipeline* const pipe = DALib::g_Pipeline;

    // The player's jump state JUMP_STATE_JUMP_OUT_TUNNEL or JUMP_STATE_JUMP_IN_TUNNEL takes the
    // jump arm. The state is read without a class test.
    IObjRW* const playerRW = GetPlayerObjRW();
    if (playerRW != nullptr)
    {
        CClientShipGameobj* const ship =
            static_cast<CClientShipGameobj*>(playerRW);
        if (ship->GetJumpState() == JUMP_STATE_JUMP_OUT_TUNNEL || ship->GetJumpState() == JUMP_STATE_JUMP_IN_TUNNEL)
        {
            g_FieldController = nullptr;
            cam->SetNearFar(camera->GetZNear(), g_SpaceDrawFar);

            // Anything but equal (NaN included) re-applies the base half FOV.
            if (camera->GetHalfFovXDeg() != gc->m_BaseHalfFovXDeg)
                cam->SetHalfFovX(gc->m_BaseHalfFovXDeg);

            // The jump effect is used unchecked.
            JumpShipEffectDrawTunnel(ship->GetJumpEffect(), cam);

            // The player's own draw -- the Ship's SubmitDraw override.
            unsigned lod = 0xffff0000;
            ship->SubmitDraw(&lod, cam, lod, nullptr, nullptr);

            // The frame time is read afresh for each call.
            if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
            {
                SpaceEffectsDrawFrame(cam, (float)GetClientFrameTimeCapped(), EFT_JUMP_EFFECTS);
                SpaceEffectsDrawFrame(cam, (float)GetClientFrameTimeCapped(), EFT_ENGINE_FIRE);
            }

            // The jump effect's colour, when there is one, becomes the clear colour; the cut is
            // cleared on both exits.
            unsigned char const* const rgb = JumpShipEffectColor(ship->GetJumpEffect());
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
            cam->ClearCut();
            return;
        }
    }

    // ClearBuckets empties the queue, which then takes both arguments; SelectFieldControllers
    // picks the field controller.
    ClearBuckets();
    g_SceneLayerFlags = layerFlags;
    g_DrawCtxParam2 = param2;
    SelectFieldControllers();

    // Outside a field's core, the far helpers enqueue against the
    // 250000 far plane, which then drops back to the far clip.
    if (g_FieldEnclosure != FIELD_ENCLOSURE_INSIDE)
    {
        cam->SetNearFar(camera->GetZNear(), DEFAULT_Z_FAR);
        EnqueueAsteroidFarHelpers();
        EnqueueTexturePanelPieces();
        cam->SetNearFar(camera->GetZNear(), g_SpaceDrawFar);
    }

    // The result is unread.
    camera->GetZFar();

    // The pass's far plane -- the far clip, or inside a field's core the controller's
    // FogFarClamp (handed the far clip, which it ignores); only a strictly larger value is cut
    // back.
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

    // The queue keeps it.
    cam->SetNearFar(camera->GetZNear(), farValue);
    g_DrawCtxZFar = farValue;

    // [OBJECTS] and SOLAR -- the object DB's spatial bucket filled around the camera position
    // out to OBJ_DB_FILL_RANGE.
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 && GetGameOption(GAME_OPT_SOLAR) != 0)
    {
        ISpatialPartition* const bucket =
            GetClientObjDB()->GetBucket(OBJ_DB_TYPE_MASK);
        if (bucket != nullptr)
        {
            Geometry::Sphere query;
            query.radius = OBJ_DB_FILL_RANGE;
            Vector const* const camPos = camera->GetPosition();
            query.center = {camPos->x, camPos->y, camPos->z};
            SpatialQueryResult result; // on the stack in retail too
            result.Capacity = 0x800;
            result.Count = 0;
            if (SpatialFill(bucket, &query, &result) != 0 && result.Count != 0)
            {
                for (unsigned index = 0; index < result.Count; ++index)
                {
                    // A hit that is a CClientGameobj and not one of the large solars (walked
                    // below) goes to EnqueueObject.
                    CClientGameobj* const go = dynamic_cast<CClientGameobj*>(
                        static_cast<IObjRW*>(result.Items[index]));
                    if (go != nullptr && !ClientObjDB_IsLargeSolar(go))
                        EnqueueObject(go, cam);
                }
            }
        }

        // Then the HUD "Waypoint" item's watched object, one at most. Reached also when the
        // bucket or its fill came back empty.
        int const waypointObjects = CHUD_Waypoint::GetObjectCount();
        for (int index = 0; index < waypointObjects; ++index)
        {
            IObjRW* const waypointObj = CHUD_Waypoint::GetObjectAt(index);
            EnqueueObject(static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(waypointObj)),
                          cam);
        }
    }

    // SCENE_LAYER_SOLARS with SOLAR plus [OBJECTS] -- every large solar; with PLANETS off, one
    // whose solar type has any of the three lowest type bits is left out. The narrowed solar pointer
    // is read without a test.
    if ((layerFlags & SCENE_LAYER_SOLARS) != 0 && GetGameOption(GAME_OPT_SOLAR) != 0 &&
        GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0)
    {
        size_t it = 0;
        for (CClientGameobj* go = ClientObjDB_LargeSolarFirst(&it); go != nullptr;
             go = ClientObjDB_LargeSolarNext(&it))
        {
            if (GetGameOption(GAME_OPT_PLANETS) == 0)
            {
                CObject* const obj = go->GetObject();
                CSolar* solar = nullptr;
                if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SOLAR))
                    solar = static_cast<CSolar*>(obj);
                if (((unsigned char)solar->GetType() & 7) != 0)
                    continue;
            }
            EnqueueObject(go, cam);
        }
    }

    // With [OBJECTS], the walks by ClientGameobjKind -- each one behind its own option read:
    // SCENE_LAYER_SHIPS + SHIPS -> SHIP; SCENE_LAYER_PROJECTILES + PROJECTILES -> GUIDED, MINE,
    // COUNTER_MEASURE; SCENE_LAYER_LOOT + DEBRIS -> LOOT; SCENE_LAYER_DEBRIS + DEBRIS -> DEBRIS.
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

    SortBuckets();
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);

    // The background star sphere, unless the camera sits fully inside a nebula, BACKGROUND is
    // off, or SCENE_LAYER_BACKGROUND is clear.
    if (g_FieldEnclosure != FIELD_ENCLOSURE_INSIDE && GetGameOption(GAME_OPT_BACKGROUND_GROUP) != 0 && (layerFlags & SCENE_LAYER_BACKGROUND) != 0)
        StarSphereDraw(cam);

    DrainBucket2Special(cam);
    DrainMeshAndAsteroids(cam);

    // SCENE_LAYER_EFFECTS -- the effects.
    if ((layerFlags & SCENE_LAYER_EFFECTS) != 0)
    {
        CEngineLight::ClearRegisteredList();
        pipe->SetRenderState(D3DRS_LIGHTING, 0);
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
        {
            if (g_FieldEnclosure != FIELD_ENCLOSURE_NONE)
            {
                // FogApplyColorAndRange with a black fog colour; the fog end is evaluated first.
                ColorRGB rgb = {0.0f, 0.0f, 0.0f};
                const float fogEnd =
                    g_FieldController->FogFactor(camera->GetPosition());
                const float fogStart =
                    g_FieldController->GetFogStart();
                FogApplyColorAndRange(&rgb.r, fogStart, fogEnd);
            }
            else
            {
                Win3DDisable(WIN3D_FOG);
            }
            // Back to the pass's far plane.
            cam->SetNearFar(camera->GetZNear(), farValue);
            SpaceEffectsDrawFrame(cam, (float)GetClientFrameTimeCapped(), -1);
            Win3DDisable(WIN3D_FOG);
        }
        // Empty on the first-person camera.
        static_cast<CGameCamera*>(cam)->ScaleEnvironmentEffects();
    }

    pipe->SetRenderState(D3DRS_AMBIENT, -1);

    // The clear colour -- the system's space_color, or, with a field controller whose
    // GetInsideFade is >= 1.0f (ordered), its fog colour * 255.0f, truncated.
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
    cam->ClearCut();
}

// Retail: 0x0051b250
void CHUDCamera::DrawSceneAndHUD(unsigned layerFlags, unsigned param2)
{
    // The in-space frame passes 0xffff, 0.
    if (!CameraHasWatchedObject(this))
        return;

    CGameCamera::DrawScene(layerFlags, param2);

    if (GetGameOption(GAME_OPT_HUD) != 0)
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);

    // A direct (non-virtual) call of CHUDCamera::DrawScene, which reads only CGameCamera
    // fields. Its two arguments are never read.
    CHUDCamera::DrawScene(layerFlags, param2);
}

// Retail: 0x0051c970
void CSpaceCamera::EnvFXBeginCockpitPass()
{
    // Only with EFFECTS_GROUP, SUN and SUN_EFFECTS all on, in that order, each result tested
    // before the next is read.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN_EFFECTS) == 0)
        return;

    // Every entry of the star list. Fully inside a field the entry's zone occlusion is set to
    // 1.0f; otherwise it draws with (camera, 1.0f).
    StarSphereListNode* const sent = GetStarSphereList()->Sentinel;
    for (StarSphereListNode* n = sent->Next; n != sent; n = n->Next)
    {
        CStarSphere* const item = n->Sphere;
        if (g_FieldEnclosure == FIELD_ENCLOSURE_INSIDE)
        {
            item->SetZoneOcclusion(1.0f);
        }
        else
        {
            item->Draw(this, 1.0f);
        }
    }
}

// Retail: 0x0051c9e0
void CSpaceCamera::EnvFXEndCockpitPass()
{
    // The same three option tests, then DrawFlare with (camera, 1.0f) on every entry -- no
    // field-quality branch here.
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN) == 0)
        return;
    if (GetGameOption(GAME_OPT_SUN_EFFECTS) == 0)
        return;

    StarSphereListNode* const sent = GetStarSphereList()->Sentinel;
    for (StarSphereListNode* n = sent->Next; n != sent; n = n->Next)
    {
        CStarSphere* const item = n->Sphere;
        item->DrawFlare(this, 1.0f);
    }
}

int SpaceCollectNearbyLights(CEngineLight** outSlots, int maxSlots, float const* pos3, float radius,
                             unsigned char flag)
{
    return CollectNearbyLights(outSlots, maxSlots, pos3, radius, flag);
}

// Retail: 0x00410130
void SpaceResetFarClip()
{
    // Draw range 20000, far clip 1000 + 20000.
    g_SpaceDrawRange = 20000.0f;
    g_SpaceDrawFar = 1000.0f + 20000.0f;
}

// Retail: 0x00410150
void SpaceSetFarClip(float farClip)
{
    // farClip is kept when it is > 1000 (or unordered); otherwise it becomes 1000.
    if (farClip < 1000.0f)
        farClip = 1000.0f;
    g_SpaceDrawFar = farClip;
    g_SpaceDrawRange = farClip - 1000.0f;
}

CNebulaEffect* GetSpaceFieldController()
{
    return g_FieldController;
}

int GetSpaceFieldEnclosure()
{
    return g_FieldEnclosure;
}

float GetSpaceFieldRadiusSq()
{
    return g_FieldRadiusSq;
}

// Retail: 0x0051fbc0
void SpaceDrawQueueRelease()
{
    // Heap::Shrink on both heaps; then, per bucket vector, free() every pointer
    // and erase the whole range. A second pass erases every bucket again -- a no-op after the
    // first. Neither pass releases the vectors' storage.
    g_DrawNodeHeap.Shrink();
    g_DrawNodeHeap12.Shrink();
    for (unsigned b = 0; b < DRAW_BUCKET_COUNT; ++b)
    {
        DrawBucket& buck = g_Buckets[b];
        for (size_t i = 0; i < buck.Nodes.size(); ++i)
            free(buck.Nodes[i]);
        buck.Nodes.clear();
    }
    for (unsigned b = 0; b < DRAW_BUCKET_COUNT; ++b)
        g_Buckets[b].Nodes.clear();
}
