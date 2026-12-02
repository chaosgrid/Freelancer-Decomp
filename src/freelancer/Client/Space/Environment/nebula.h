// The nebula renderable (CNebulaEffect, operator new 0x2d0) with its cloud, puff and zone
// components. See docs/re/freelancer.md (Space section).
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp.

#pragma once

// Layout notes (trees):
//   +0x04  VC6 tree nodes 0x5c (FUN_00509c30) — root@+0x08, head@+0x0c, count@+0x14
//   +0x38  zone_shell map (FUN_004e7f60, VC6 nodes 0x18) — a real std::map in the port
//   +0x270 GameLight* ambient (FUN_00537a90), driven by FUN_005097c0

#include "common_net.h"
#include "Space/Effects/effect_base.h" // EffectCompanion
#include "common_universe.h"
#include "Common/Graphics/texture_shapes.h"
#include "color_rgb.h"

#include <cstddef>
#include <map>

struct TexShape;
struct ICamera;
struct CGameLight; // engine_light.h
struct CSpaceCamera;

// One puff of a [Clouds] block (operator new 0x58, FUN_00550b60). The lightning fields run
// while the clouds' lightning_duration is positive (FUN_00550d40).
struct NebulaCloudPuff
{
    Vector m_Position;          // +0x00
    ColorRGB m_Color;           // +0x0c lerp of puff_colora / puff_colorb
    float m_Size;               // +0x18 puff_radius * detail * [0.8, 1.2)
    int m_ShapeIndex;           // +0x1c into m_PuffShapes, by puff_weights
    float m_LightningAnchor[3]; // +0x20 position when the timer crossed zero
    float m_LightningDir[3];    // +0x2c random in-plane direction, length 5
    float m_LightningTimer;     // +0x38 negative countdown (lightning_gap), then up to the duration
    float m_LightningFlash;     // +0x3c per-frame flash intensity
    float m_LightningPhase;     // +0x40
    float m_Velocity[3];        // +0x44 random within puff_drift
    unsigned char m_Active;    // +0x50
    unsigned char m_Hidden;    // +0x51
    unsigned char Pad52[2];
    float m_ViewDepth;          // +0x54 sort key, written by the clouds draw

    // FUN_00550040 -- a new puff at Sample: size, colour between the two corners, shape by
    // the weights, timers.
    void Fill(Vector const& sample, float scale, Vector const& minCorner, Vector const& maxCorner,
              float const* weights, int weightCount);
};
static_assert(sizeof(NebulaCloudPuff) == 0x58, "cloud puff 0x58");
static_assert(offsetof(NebulaCloudPuff, m_LightningTimer) == 0x38, "puff timer +0x38");
static_assert(offsetof(NebulaCloudPuff, m_Active) == 0x50, "puff active +0x50");

// FUN_00550180 — Clouds subobject (SpaceTerrainRenderComp), sizeof 0x12c; keys from the
// [Clouds] parse FUN_00550240. Also allocated by TexturePanels::Load for nested [Clouds] /
// Exterior panels.
struct NebulaClouds
{
    NebulaCloudPuff** m_PuffTable;              // +0x00
    int m_PuffCountINI;                          // +0x04 puff_count
    float m_DetailCountScale;                    // +0x08 from the detail level (FUN_00552530)
    int m_PuffCount;                             // +0x0c table size, m_PuffCountINI * m_DetailCountScale
    int m_PuffBudget;                            // +0x10 puffs allowed active at this visibility
    int m_ActiveCount;                           // +0x14
    TexShape* m_LightningShapes[4];             // +0x18 lightning_shape
    TexShape* m_PuffShapes[8];                  // +0x28 puff_shape
    float m_PuffWeights[8];                      // +0x48 puff_weights, normalised
    int m_PuffShapeCount;                        // +0x68
    Vector m_Up;                                 // +0x6c billboard up, re-squared to the camera per draw
    Vector m_PuffColorA;                         // +0x78 puff_colora
    Vector m_PuffColorB;                         // +0x84 puff_colorb
    ColorRGB m_LightningColor;                   // +0x90 lightning_color
    float m_LightningGap;                        // +0x9c lightning_gap
    float m_LightningDuration;                   // +0xa0 lightning_duration
    float m_LightningSize;                       // +0xa4 lightning_size
    float m_PuffRadius;                          // +0xa8 puff_radius
    float m_DetailRadiusScale;                   // +0xac from the detail level (FUN_00552530)
    float m_PuffDrift;                           // +0xb0 puff_drift
    float m_PuffMaxAlpha;                        // +0xb4 puff_max_alpha
    float m_CentreAhead;                         // +0xb8 m_NearFadeReach + m_CloudRadius
    float m_NearFadeReach;                       // +0xbc
    float m_MaxDistance;                         // +0xc0 max_distance
    Universe::IZoneImmersion const* m_Owner;     // +0xc4 the nebula zone or the TexturePanels
    float m_LLightRange;                         // +0xc8 llight_range
    ColorRGB m_LLightColor;                      // +0xcc llight_color
    float Unknown_0xd8;                        // +0xd8 never read or written
    float m_LightningIntensity;                  // +0xdc lightning_intensity
    float m_Fade;                                // +0xe0 visibility / m_FullVisibility, clamped to [0, 1]
    float m_NearFadeStart;                       // +0xe4 near_fade_distance[0]
    float m_NearFadeEnd;                         // +0xe8 near_fade_distance[1]
    unsigned char m_Loaded;                     // +0xec set once the [Clouds] block is parsed
    unsigned char m_PadED[3];
    int Unknown_0xf0;                          // +0xf0 zeroed by the parse, never read
    float m_Centre[3];                           // +0xf4 camera position + m_CentreAhead along -z
    float m_CloudRadius;                         // +0x100 max_distance / 2 + puff_radius
    float m_FullVisibility;                      // +0x104 visibility at full fade
    float m_BudgetVisibility;                    // +0x108 visibility at the full puff budget
    float m_AcceptVisibility;                    // +0x10c from here up a respawn skips the zone test
    int m_NoCloudBlend;                          // +0x110 no_cloud_blend
    int m_ZWriteClouds;                          // +0x114 zwrite_clouds
    int m_DisableClouds;                         // +0x118 disable_clouds
    int m_DisableWisps;                          // +0x11c disable_wisps
    int m_DisableLightningBolts;                 // +0x120 disable_lightning_bolts
    int m_DisableLightningFlash;                 // +0x124 disable_lightning_flash
    int m_DisableBatcher;                        // +0x128 disable_batcher

    // FUN_00550180 -- the detail factors, centre, table, counts, owner and flags; the rest
    // keeps what operator new left there until the parse.
    void Construct();
    // FUN_00550240 -- the [Clouds] section; Shapes is the owner's ShapeDB.
    void ParseINI(class INIReader& reader, ShapeDB* shapes);
    // FUN_005501e0 -- with the bits loaded: free the puff table, zero puff_count and +0xec.
    void ReleaseBits();
    // FUN_00552530 -- the two detail factors (+0x08, +0xac) from the detail level.
    void SetDetail(float detail);
    // FUN_005524a0 -- free the table, set the detail factors, rebuild the puffs.
    void ApplyDetail(float detail);
    // FUN_005513b0 -- re-seed every puff of the table around the centre.
    void RegenExcluded(void* exclusionCtx);
    // FUN_00506f00 -- ReleaseBits, then free this block when bit 0 of Flags is set.
    void Destroy(unsigned char flags);

    // FUN_00550d40 (__thiscall, RET 0x10) — per-frame puff update: fade, cull, sort, respawn,
    // drift, move; active count at +0x14. Camera is an ICamera (vt+0x0c / vt+0x10).
    void Update(ICamera* camera, float dt, float visibility,
                Exclusion::CNebulaExclusionZoneMgr* exclusionMgr);

    // FUN_00551500 — shared Clouds panel draw (this = NebulaClouds).
    void DrawClouds(CSpaceCamera* camera, void* exclusionCtx);

private:
    // FUN_00550cf0 -- free every puff and the table.
    void FreePuffTable();
    // FUN_00550b60 -- rebuild the puff table while +0xec is set.
    void RebuildBits();
};

static_assert(sizeof(NebulaClouds) == 0x12c, "Clouds component 0x12c");
static_assert(offsetof(NebulaClouds, m_Up) == 0x6c, "clouds up +0x6c");
static_assert(offsetof(NebulaClouds, m_Owner) == 0xc4, "clouds owner +0xc4");
static_assert(offsetof(NebulaClouds, m_Loaded) == 0xec, "clouds loaded +0xec");
static_assert(offsetof(NebulaClouds, m_Centre) == 0xf4, "clouds centre +0xf4");
static_assert(offsetof(NebulaClouds, m_DisableBatcher) == 0x128, "clouds disable_batcher +0x128");

// DAT_00679860 -- SpaceTerrainRenderComp.cpp's lazily filled CI3DMathEngine (FUN_005b73e0 on
// first use). Readers: FUN_0054c8b0 (band rings, cli_asteroid.cpp), FUN_00550d40, FUN_00551500.
struct CI3DMathEngine;
extern CI3DMathEngine* g_CloudsMath;

struct NebulaCloudsListNode
{
    NebulaCloudsListNode* next;
    NebulaCloudsListNode* prev;
    NebulaClouds* clouds;
};
static_assert(sizeof(NebulaCloudsListNode) == 0xc, "nebula clouds list node 0xc");

struct NebulaZoneShell;
// Nebula +0x38: CreateID of the mesh name -> zone_shell. Retail's VC6 map (FUN_004e7f60 ctor,
// lower_bound FUN_0052c7a0 / FUN_0041bd10, insert FUN_004b68b0, erase FUN_00509d60); the port
// keeps a real std::map in the same bytes.
typedef std::map<unsigned, NebulaZoneShell*> NebulaZoneShellMap;

struct NebulaEffectCompanion : EffectCompanion
{
    NebulaEffectCompanion();
    ~NebulaEffectCompanion();
};

struct NebulaCloudsListStorage
{
    NebulaCloudsListStorage();
    ~NebulaCloudsListStorage();
    unsigned allocator; // Never written, as in retail's list constructor.
    NebulaCloudsListNode* sentinel;
    unsigned count;
};
static_assert(sizeof(NebulaEffectCompanion) == 0x10, "Nebula companion size");
static_assert(sizeof(NebulaCloudsListStorage) == 0xc, "Nebula clouds list size");
static_assert(sizeof(ShapeDB) < 0x18, "ShapeDB fits reserved storage");
static_assert(sizeof(NebulaZoneShellMap) < 0x14, "zone shell map fits reserved storage");

struct INebula
{
    virtual void Load(char const* filePath, char const* zoneName) = 0;
    virtual void Shutdown() = 0;
    virtual void Update(CSpaceCamera* camera, float dt) = 0;
    virtual void DrawFogOverlay(CSpaceCamera* camera) = 0;
    virtual void DrawFogShell(CSpaceCamera* camera) = 0;
    virtual void DrawExteriorBitsPass(CSpaceCamera* camera) = 0;
    virtual void DrawExclusionShell(CSpaceCamera* camera) = 0;
    virtual void DrawCloudsPanels(CSpaceCamera* camera) = 0;
    virtual float ZoneExteriorFactor(float const* camPos3) = 0;
    virtual float GetInsideFade() = 0;
    virtual float GetSunBurnthroughIntensity() = 0;
    virtual float GetSunBurnthroughScaler() = 0;
    virtual float* CopyFogRGB(float* outRGB3) = 0;
    virtual ColorRGB* FillFogRGB(ColorRGB* outRGB3) = 0;
    virtual float GetFogStart() = 0;
    virtual float FogFactor(float const* camPos3) = 0;
    virtual float GetFogEnd() = 0;
    virtual float FogFarClamp(float unused) = 0;
    virtual unsigned char const* GetAmbientBytes() = 0;
    virtual Universe::IZone* GetZone() = 0;
    virtual float GetZoneCenterRadius(float* outPos3) = 0;
    virtual void Detail(float detailLevel) = 0;
    virtual ~INebula() {}
};

// One exterior bit (0x20, the FUN_00506600 buffer): a billboard on the zone surface.
struct NebulaExteriorBit
{
    Vector offset;  // +0x00 from the zone centre
    float radius;     // +0x0c
    TexShape* shape; // +0x10 weighted pick of the [Exterior] shapes
    Vector axis;    // +0x14 billboard axis, re-aimed square to the camera (FUN_00507340)
};
static_assert(sizeof(NebulaExteriorBit) == 0x20, "exterior bit 0x20");

// One [Lightning] bolt segment (0x1c): two end points and the texture UVs.
struct NebulaLightningSegment
{
    Vector a;         // +0x00
    Vector b;         // +0x0c
    float const* uvs;   // +0x18 read at +8 / +0xc / +0x10 / +0x14
};
static_assert(sizeof(NebulaLightningSegment) == 0x1c, "lightning segment 0x1c");

// The [Lightning] member at nebula +0x100 (FUN_00552570 load, FUN_005526d0 disable,
// FUN_005529b0 draw).
struct NebulaLightning
{
    float m_Timer;                           // +0x00 countdown, only written by the load (nothing advances it)
    float Unknown_0x04[4];                 // +0x04 never read or written
    float m_Intensity;                       // +0x14
    float Unknown_0x18;                    // +0x18 zeroed by the load, never read
    ColorRGB m_Color;                        // +0x1c color
    float m_Gap;                             // +0x28 gap
    float m_Size;                            // +0x2c size
    float m_Duration;                        // +0x30 duration
    float Unknown_0x34;                    // +0x34 never read or written
    TextureRef const* m_Texture;            // +0x38 zeroed by the load
    float Unknown_0x3c[3];                 // +0x3c zeroed by the load, never read
    NebulaLightningSegment m_Segments[8];   // +0x48
    int m_SegmentAge[8];                     // +0x128 a segment draws while below 3
    Universe::IZone* m_Zone;                 // +0x148 zeroed by the load, then the nebula zone
    unsigned char m_Active;                 // +0x14c
    unsigned char Pad14D[3];

    // FUN_00552570 -- the [Lightning] section.
    void LoadINI(class INIReader& reader);
    // FUN_005526d0 -- clear the active flag (+0x14c); also run as the member's destructor.
    void Disable();
    // FUN_005529b0 -- the lightning flash draw.
    void Draw(ICamera* camera);
};
static_assert(sizeof(NebulaLightning) == 0x150, "nebula lightning 0x150");
static_assert(offsetof(NebulaLightning, m_Segments) == 0x48, "lightning segments +0x48");
static_assert(offsetof(NebulaLightning, m_SegmentAge) == 0x128, "lightning ages +0x128");
static_assert(offsetof(NebulaLightning, m_Active) == 0x14c, "lightning active +0x14c");

#pragma pack(push, 1)
struct CNebulaEffect : INebula
{
    CNebulaEffect();
    void Load(char const* filePath, char const* zoneName) override;
    void Shutdown() override;
    void Update(CSpaceCamera* camera, float dt) override;
    void DrawFogOverlay(CSpaceCamera* camera) override;
    void DrawFogShell(CSpaceCamera* camera) override;
    void DrawExteriorBitsPass(CSpaceCamera* camera) override;
    void DrawExclusionShell(CSpaceCamera* camera) override;
    void DrawCloudsPanels(CSpaceCamera* camera) override; // LAB_005091a0, texture_panels.cpp
    float ZoneExteriorFactor(float const* camPos3) override;
    float GetInsideFade() override;
    float GetSunBurnthroughIntensity() override;
    float GetSunBurnthroughScaler() override;
    float* CopyFogRGB(float* outRGB3) override;
    ColorRGB* FillFogRGB(ColorRGB* outRGB3) override;
    float GetFogStart() override;
    float FogFactor(float const* camPos3) override;
    float GetFogEnd() override;
    float FogFarClamp(float unused) override;
    unsigned char const* GetAmbientBytes() override;
    Universe::IZone* GetZone() override;
    float GetZoneCenterRadius(float* outPos3) override;
    void Detail(float detailLevel) override;
    ~CNebulaEffect() override;

    ShapeDB m_Shapes;                                 // +0x04, built there by FUN_00509c30
    unsigned char m_ShapePadding[0x18 - sizeof(ShapeDB)];
    float m_FrameDelta;                                // +0x1c
    Universe::IZone* m_Zone;                            // +0x20
    Exclusion::NebulaExclusionZone* m_ActiveExclusionZone; // +0x24
    float m_ExclusionImmersion;                        // +0x28 the camera's immersion in it
    unsigned char m_HasExclusionShell;                // +0x2c
    unsigned char Pad2D[3];
    NebulaZoneShell* m_ActiveExclusionShell;          // +0x30
    Exclusion::CNebulaExclusionZoneMgr* m_ExclusionMgr;  // +0x34
    NebulaZoneShellMap m_ZoneShells;                  // +0x38
    unsigned char m_MapPadding[0x14 - sizeof(NebulaZoneShellMap)];
    unsigned char m_ReachPending;                     // +0x4c set by Load, cleared once Update took the clouds reach
    unsigned char Pad4D[3];
    float m_ExclusionSortTimer;                        // +0x50
    float m_ExteriorSortTimer;                         // +0x54
    float m_ExteriorOrientTimer;                       // +0x58
    TexShape* m_FillShape;                            // +0x5c [Exterior] fill_shape
    TexShape* m_ExteriorShapes[8];                    // +0x60 [Exterior] shape
    float m_ExteriorShapeWeights[8];                   // +0x80 [Exterior] shape_weights
    int m_ExteriorShapeCount;                          // +0xa0
    float m_BitRadius;                                 // +0xa4 [Exterior] bit_radius
    ColorRGB m_ExteriorColor;                          // +0xa8 [Exterior] color
    float m_Opacity;                                   // +0xb4 [Exterior] opacity
    float m_BitAlpha;                                  // +0xb8 Opacity scaled by the detail level
    int m_PlaneSlices;                                 // +0xbc [Exterior] plane_slices
    int m_MinBits;                                     // +0xc0 [Exterior] min_bits
    int m_MaxBits;                                     // +0xc4 [Exterior] max_bits
    float m_BitRadiusMin;                              // +0xc8 1 - bit_radius_random_variation
    float m_BitRadiusMax;                              // +0xcc 1 + bit_radius_random_variation
    float m_EquatorBias;                               // +0xd0 1 - [Exterior] equator_bias
    float m_MoveBitPercent;                            // +0xd4 [Exterior] move_bit_percent
    int m_CullBackBits;                               // +0xd8 1 from the ctor; skips bits facing away
    int m_ExteriorBitCount;                            // +0xdc
    NebulaExteriorBit* m_ExteriorBits;                // +0xe0
    NebulaEffectCompanion m_Companion;                // +0xe4
    NebulaCloudsListStorage m_Clouds;                  // +0xf4
    NebulaLightning m_Lightning;                      // +0x100 [Lightning]
    float m_BackLightningGap;                          // +0x250 [BackgroundLightning] gap
    float m_BackLightningDuration;                     // +0x254 [BackgroundLightning] duration
    float m_BackLightningTimer;                        // +0x258
    ColorRGB m_BackLightningColor;                     // +0x25c [BackgroundLightning] color
    float m_BackLightningIntensity;                    // +0x268 [BackgroundLightning] intensity
    unsigned char m_BackLightningFlash;               // +0x26c set while the background flashes
    unsigned char Pad26D[3];
    CGameLight* m_DynamicLight;                        // +0x270 built when m_DynLightningDuration > 0
    float m_DynLightningGap;                           // +0x274 [DynamicLightning] gap
    float m_DynLightningDuration;                      // +0x278 [DynamicLightning] duration
    float m_DynLightningTimer;                         // +0x27c
    ColorRGB m_DynLightningColor;                      // +0x280 [DynamicLightning] color
    float m_DynAmbientIntensity;                       // +0x28c [DynamicLightning] ambient_intensity
    float m_DynIntensityIncrease;                      // +0x290 [DynamicLightning] intensity_increase
    float m_InsideFade;                                // +0x294 0 outside, 1 one fog span inside the zone
    float m_FogDistance;                                // +0x298 [Fog] distance
    float m_FogNear;                                    // +0x29c [Fog] near
    ColorRGB m_FogColor;                               // +0x2a0 [Fog] color
    float m_FogStart;                                  // +0x2ac current fog start
    float m_FogEnd;                                    // +0x2b0 current fog end
    float m_MaxCloudsReach;                            // +0x2b4 largest max_distance / 2 + puff_radius
    unsigned char m_FullOverlayDrawn;                 // +0x2b8 the overlay was drawn at full fade
    unsigned char Pad2B9[3];
    float m_FogFarMin;                                 // +0x2bc floor of FogFarClamp (5000)
    unsigned char m_FlagLoaded;                         // +0x2c0
    unsigned char Pad2C1[3];
    float m_SunBurnthroughIntensity;                   // +0x2c4 [NebulaLight] sun_burnthrough_intensity
    float m_SunBurnthroughScaler;                      // +0x2c8 [NebulaLight] sun_burnthrough_scaler
    unsigned char m_HasAmbient;                       // +0x2cc
    unsigned char m_Ambient[3];                        // +0x2cd [NebulaLight] ambient

    // FUN_00506600
    void Rebuild();

    // FUN_00507340 — re-aim the exterior bits' axes square to the camera
    void OrientExteriorBits(float tx, float ty, float tz);

    // FUN_005074e0 — the two crossing fog sheets textured with the fill shape (+0x5c)
    void DrawFillSheets(float camX, float camY, float camZ);

    // FUN_00507ed0 — the exterior bit billboards (Win3D quads + Pipeline RS 0x18)
    void DrawExteriorBits(CSpaceCamera* camera);

private:
    // FUN_005097c0 -- the ambient GameLight (+0x270): position, flicker, colour and enable.
    void AmbientTick(Vector const* camPos3);
    // FUN_00506600's pull-in step of one exterior bit (inlined there).
    void BitShrink(NebulaExteriorBit* bit, double len);

    // Fragments of Load (FUN_00504e60), inlined there: the clouds-list insert and the sections.
    void PushClouds(NebulaClouds* clouds);
    void ParseExteriorSection(INIReader& reader);
    void ParseFogSection(INIReader& reader);
    void ParseBackgroundLightningSection(INIReader& reader);
    void ParseDynamicLightningSection(INIReader& reader);
    void ParseNebulaLightSection(INIReader& reader);
    void ParseExclusionZonesSection(INIReader& reader, unsigned systemID);
};
#pragma pack(pop)

static_assert(sizeof(CNebulaEffect) == 0x2d0, "Nebula 0x2d0");
static_assert(offsetof(CNebulaEffect, m_ReachPending) == 0x4c, "bReachPending +0x4c");
static_assert(offsetof(CNebulaEffect, m_ExteriorBits) == 0xe0, "ExteriorBits +0xe0");
static_assert(offsetof(CNebulaEffect, m_Lightning) == 0x100, "Lightning +0x100");
static_assert(offsetof(CNebulaEffect, m_DynamicLight) == 0x270, "DynamicLight +0x270");
static_assert(offsetof(CNebulaEffect, m_InsideFade) == 0x294, "InsideFade +0x294");
static_assert(offsetof(CNebulaEffect, m_FogColor) == 0x2a0, "FogColor +0x2a0");
static_assert(offsetof(CNebulaEffect, m_SunBurnthroughIntensity) == 0x2c4, "burnthrough +0x2c4");
static_assert(offsetof(CNebulaEffect, m_Ambient) == 0x2cd, "Ambient +0x2cd");
static_assert(offsetof(CNebulaEffect, m_Shapes) == 0x04, "Shapes +0x04");
static_assert(offsetof(CNebulaEffect, m_FrameDelta) == 0x1c, "FrameDelta +0x1c");
static_assert(offsetof(CNebulaEffect, m_Companion) == 0xe4, "Companion +0xe4");
static_assert(offsetof(CNebulaEffect, m_Clouds) == 0xf4, "Clouds list +0xf4");
static_assert(offsetof(CNebulaEffect, m_Zone) == 0x20, "Zone +0x20");
static_assert(offsetof(CNebulaEffect, m_ExclusionMgr) == 0x34, "ExclusionMgr +0x34");
static_assert(offsetof(CNebulaEffect, m_ZoneShells) == 0x38, "zone_shell map +0x38");
static_assert(offsetof(CNebulaEffect, m_Clouds) + offsetof(NebulaCloudsListStorage, sentinel) == 0xf8, "CloudsList +0xf8");
static_assert(offsetof(CNebulaEffect, m_FogDistance) == 0x298, "FogDistance +0x298");
static_assert(offsetof(CNebulaEffect, m_FlagLoaded) == 0x2c0, "FlagLoaded +0x2c0");

CNebulaEffect* NebulaCreate();
void NebulaDestroy(CNebulaEffect* nebula);

// FUN_00509b80 — PerfOptions "Nebula" apply: set global detail, walk StarSys list.
void NebulaApplyGlobalDetail(float detail);

// FUN_00422440 (cdecl) — fog colour from float RGB (x255, clamped) and the raw float bits of
// FogStart / FogEnd into D3DRS 0x22 / 0x24 / 0x25, fog modes by pipeline state 0xd, FOGENABLE.
void FogApplyColorAndRange(float const* rgb3, float fogStart, float fogEnd);
