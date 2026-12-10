// The nebula renderable (CNebulaEffect) with its cloud, puff and zone
// components. See docs/re/freelancer.md (Space section).
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp.

#pragma once

#include "Common/ExclusionZoneMgr.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Universe.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/ColorRGB.h"

#include <cstddef>
#include <map>

struct TexShape;
struct ICamera;
struct CGameLight;
struct CSpaceCamera;

// One puff of a [Clouds] block. The lightning fields run while the clouds'
// lightning_duration is positive (NebulaClouds::Update).
struct NebulaCloudPuff
{
    Vector Position;
    ColorRGB Color;           // lerp of puff_colora / puff_colorb
    float Size;               // puff_radius * detail * [0.8, 1.2)
    int ShapeIndex;           // into m_PuffShapes, by puff_weights
    float LightningAnchor[3]; // position when the timer crossed zero
    float LightningDir[3];    // random in-plane direction, length 5
    float LightningTimer;     // negative countdown (lightning_gap), then up to the duration
    float LightningFlash;     // per-frame flash intensity
    float LightningPhase;
    float Velocity[3];        // random within puff_drift
    unsigned char Active;
    unsigned char Hidden;
    float ViewDepth;          // sort key, written by the clouds draw

    // A new puff at sample: size, colour between the two corners, shape by
    // the weights, timers.
    void Fill(Vector const& sample, float scale, Vector const& minCorner, Vector const& maxCorner,
              float const* weights, int weightCount);
};

// A [Clouds] block: the puff table, its shapes and the keys of the [Clouds] parse. Also
// allocated by TexturePanels::Load for nested [Clouds] / Exterior panels.
struct NebulaClouds
{
private:
    // The port leaves out the unused members noted below.
    NebulaCloudPuff** m_PuffTable;
    int m_PuffCountINI;                          // puff_count
    float m_DetailCountScale;                    // from the detail level (SetDetail)
    int m_PuffCount;                             // table size, m_PuffCountINI * m_DetailCountScale
    int m_PuffBudget;                            // puffs allowed active at this visibility
    int m_ActiveCount;
    TexShape* m_LightningShapes[4];             // lightning_shape
    TexShape* m_PuffShapes[8];                  // puff_shape
    float m_PuffWeights[8];                      // puff_weights, normalised
    int m_PuffShapeCount;
    Vector m_Up;                                 // billboard up, re-squared to the camera per draw
    Vector m_PuffColorA;                         // puff_colora
    Vector m_PuffColorB;                         // puff_colorb
    ColorRGB m_LightningColor;                   // lightning_color
    float m_LightningGap;                        // lightning_gap
    float m_LightningDuration;                   // lightning_duration
    float m_LightningSize;                       // lightning_size
    float m_PuffRadius;                          // puff_radius
    float m_DetailRadiusScale;                   // from the detail level (SetDetail)
    float m_PuffDrift;                           // puff_drift
    float m_PuffMaxAlpha;                        // puff_max_alpha
    float m_CentreAhead;                         // m_NearFadeReach + m_CloudRadius
    float m_NearFadeReach;
    float m_MaxDistance;                         // max_distance
    Universe::IZoneImmersion const* m_Owner;     // the nebula zone or the TexturePanels
    float m_LLightRange;                         // llight_range
    ColorRGB m_LLightColor;                      // llight_color
    // The original has a float here that nothing writes or reads.
    float m_LightningIntensity;                  // lightning_intensity
    float m_Fade;                                // visibility / m_FullVisibility, clamped to [0, 1]
    float m_NearFadeStart;                       // near_fade_distance[0]
    float m_NearFadeEnd;                         // near_fade_distance[1]
    unsigned char m_Loaded;                     // set once the [Clouds] block is parsed
    // The original has an int here that the parse zeroes; nothing reads it.
    float m_Centre[3];                           // camera position + m_CentreAhead along -z
    float m_CloudRadius;                         // max_distance / 2 + puff_radius
    float m_FullVisibility;                      // visibility at full fade
    float m_BudgetVisibility;                    // visibility at the full puff budget
    float m_AcceptVisibility;                    // from here up a respawn skips the zone test
    int m_NoCloudBlend;                          // no_cloud_blend
    int m_ZWriteClouds;                          // zwrite_clouds
    int m_DisableClouds;                         // disable_clouds
    int m_DisableWisps;                          // disable_wisps
    int m_DisableLightningBolts;                 // disable_lightning_bolts
    int m_DisableLightningFlash;                 // disable_lightning_flash
    int m_DisableBatcher;                        // disable_batcher

public:
    float GetPuffRadius() const { return m_PuffRadius; }
    float GetMaxDistance() const { return m_MaxDistance; }
    void SetOwner(Universe::IZoneImmersion const* owner) { m_Owner = owner; }
    void SetFullVisibility(float fullVisibility) { m_FullVisibility = fullVisibility; }
    void SetBudgetVisibility(float budgetVisibility) { m_BudgetVisibility = budgetVisibility; }
    void SetAcceptVisibility(float acceptVisibility) { m_AcceptVisibility = acceptVisibility; }

    // The detail factors, centre, table, counts, owner and flags; the rest
    // keeps what operator new left there until the parse.
    void Construct();
    // The [Clouds] section; shapes is the owner's ShapeDB.
    void ParseINI(class INIReader& reader, ShapeDB* shapes);
    // With the bits loaded: free the puff table, zero puff_count and m_Loaded.
    void ReleaseBits();
    // The two detail factors (m_DetailCountScale, m_DetailRadiusScale) from the detail level.
    void SetDetail(float detail);
    // Free the table, set the detail factors, rebuild the puffs.
    void ApplyDetail(float detail);
    // Re-seed every puff of the table around the centre.
    void RegenExcluded(void* exclusionCtx);
    // ReleaseBits, then free this block when bit 0 of flags is set.
    void Destroy(unsigned char flags);

    // Per-frame puff update: fade, cull, sort, respawn, drift, move; the active count goes to
    // m_ActiveCount.
    void Update(ICamera* camera, float dt, float visibility,
                Exclusion::CNebulaExclusionZoneMgr* exclusionMgr);

    // The shared Clouds panel draw.
    void DrawClouds(CSpaceCamera* camera, void* exclusionCtx);

private:
    // DrawClouds' phases.
    void AlignUp(Vector const& w);
    unsigned PuffDiffuse(NebulaCloudPuff const* puff, float const* wisp2, float alpha2,
                         unsigned char alphaFlag);
    // Free every puff and the table.
    void FreePuffTable();
    // Rebuild the puff table while m_Loaded is set.
    void RebuildBits();
};

// SpaceTerrainRenderComp.cpp's CI3DMathEngine, acquired on first use. Readers: the asteroid
// band rings (CliAsteroid.cpp), NebulaClouds::Update and NebulaClouds::DrawClouds.
struct CI3DMathEngine;
extern CI3DMathEngine* g_CloudsMath;

struct NebulaCloudsListNode
{
    NebulaCloudsListNode* Next;
    NebulaCloudsListNode* Prev;
    NebulaClouds* Clouds;
};

struct NebulaZoneShell;
// CreateID of the mesh name -> zone_shell.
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
    unsigned Allocator; // Never written, as in the original's list constructor.
    NebulaCloudsListNode* Sentinel;
    unsigned Count;
};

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
    virtual float ZoneExteriorFactor(Vector const* camPos) = 0;
    virtual float GetInsideFade() = 0;
    virtual float GetSunBurnthroughIntensity() = 0;
    virtual float GetSunBurnthroughScaler() = 0;
    virtual float* CopyFogRGB(float* outRGB3) = 0;
    virtual ColorRGB* FillFogRGB(ColorRGB* outRGB3) = 0;
    virtual float GetFogStart() = 0;
    virtual float FogFactor(Vector const* camPos) = 0;
    virtual float GetFogEnd() = 0;
    virtual float FogFarClamp(float unused) = 0;
    virtual unsigned char const* GetAmbientBytes() = 0;
    virtual Universe::IZone* GetZone() = 0;
    virtual float GetZoneCenterRadius(float* outPos3) = 0;
    virtual void Detail(float detailLevel) = 0;
    virtual ~INebula() {}
};

// One exterior bit: a billboard on the zone surface, in the buffer Rebuild fills.
struct NebulaExteriorBit
{
    Vector Offset;  // from the zone centre
    float Radius;
    TexShape* Shape; // weighted pick of the [Exterior] shapes
    Vector Axis;    // billboard axis, re-aimed square to the camera (OrientExteriorBits)
};

// One [Lightning] bolt segment: two end points and the texture UVs.
struct NebulaLightningSegment
{
    Vector a;
    Vector b;
    float const* UVs;   // read at indices 2..5
};

// The nebula's [Lightning] member (load, disable and draw).
struct NebulaLightning
{
    // The port leaves out the unused members noted below.
    float Timer;                           // countdown, only written by the load (nothing advances it)
    // The original has four floats here that nothing writes or reads.
    float Intensity;
    // The original has a float here that the load zeroes; nothing reads it.
    ColorRGB Color;                        // color
    float Gap;                             // gap
    float Size;
    float Duration;                        // duration
    // The original has a float here that nothing writes or reads.
    TextureRef const* Texture;            // zeroed by the load
    // The original has three floats here that the load zeroes; nothing reads them.
    NebulaLightningSegment Segments[8];
    int SegmentAge[8];                     // a segment draws while below 3
    Universe::IZone* Zone;                 // zeroed by the load, then the nebula zone
    unsigned char Active;

    // The [Lightning] section.
    void LoadINI(class INIReader& reader);
    // Clear the active flag (Active); also run as the member's destructor.
    void Disable();
    // The lightning flash draw.
    void Draw(ICamera* camera);
};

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
    void DrawCloudsPanels(CSpaceCamera* camera) override;
    float ZoneExteriorFactor(Vector const* camPos) override;
    float GetInsideFade() override;
    float GetSunBurnthroughIntensity() override;
    float GetSunBurnthroughScaler() override;
    float* CopyFogRGB(float* outRGB3) override;
    ColorRGB* FillFogRGB(ColorRGB* outRGB3) override;
    float GetFogStart() override;
    float FogFactor(Vector const* camPos) override;
    float GetFogEnd() override;
    float FogFarClamp(float unused) override;
    unsigned char const* GetAmbientBytes() override;
    Universe::IZone* GetZone() override;
    float GetZoneCenterRadius(float* outPos3) override;
    void Detail(float detailLevel) override;
    ~CNebulaEffect() override;

private:
    // The port leaves out the unused members noted below.
    ShapeDB m_Shapes;
    // The original reserves more bytes for the shape table; nothing touches the bytes past it.
    float m_FrameDelta;
    Universe::IZone* m_Zone;
    Exclusion::NebulaExclusionZone* m_ActiveExclusionZone;
    float m_ExclusionImmersion;                        // the camera's immersion in it
    unsigned char m_HasExclusionShell;
    NebulaZoneShell* m_ActiveExclusionShell;
    Exclusion::CNebulaExclusionZoneMgr* m_ExclusionMgr;
    NebulaZoneShellMap m_ZoneShells;
    // The original reserves more bytes for the zone shell map; nothing touches the bytes past
    // it.
    unsigned char m_ReachPending;                     // set by Load, cleared once Update took the clouds reach
    float m_ExclusionSortTimer;
    float m_ExteriorSortTimer;
    float m_ExteriorOrientTimer;
    TexShape* m_FillShape;                            // [Exterior] fill_shape
    TexShape* m_ExteriorShapes[8];                    // [Exterior] shape
    float m_ExteriorShapeWeights[8];                   // [Exterior] shape_weights
    int m_ExteriorShapeCount;
    float m_BitRadius;                                 // [Exterior] bit_radius
    ColorRGB m_ExteriorColor;                          // [Exterior] color
    float m_Opacity;                                   // [Exterior] opacity
    float m_BitAlpha;                                  // m_Opacity scaled by the detail level
    int m_PlaneSlices;                                 // [Exterior] plane_slices
    int m_MinBits;                                     // [Exterior] min_bits
    int m_MaxBits;                                     // [Exterior] max_bits
    float m_BitRadiusMin;                              // 1 - bit_radius_random_variation
    float m_BitRadiusMax;                              // 1 + bit_radius_random_variation
    float m_EquatorBias;                               // 1 - [Exterior] equator_bias
    float m_MoveBitPercent;                            // [Exterior] move_bit_percent
    int m_CullBackBits;                               // 1 from the ctor; skips bits facing away
    int m_ExteriorBitCount;
    NebulaExteriorBit* m_ExteriorBits;
    NebulaEffectCompanion m_Companion;
    NebulaCloudsListStorage m_Clouds;
    NebulaLightning m_Lightning;
    float m_BackLightningGap;                          // [BackgroundLightning] gap
    float m_BackLightningDuration;                     // [BackgroundLightning] duration
    float m_BackLightningTimer;
    ColorRGB m_BackLightningColor;                     // [BackgroundLightning] color
    float m_BackLightningIntensity;                    // [BackgroundLightning] intensity
    unsigned char m_BackLightningFlash;               // set while the background flashes
    CGameLight* m_DynamicLight;                        // built when m_DynLightningDuration > 0
    float m_DynLightningGap;                           // [DynamicLightning] gap
    float m_DynLightningDuration;                      // [DynamicLightning] duration
    float m_DynLightningTimer;
    ColorRGB m_DynLightningColor;                      // [DynamicLightning] color
    float m_DynAmbientIntensity;                       // [DynamicLightning] ambient_intensity
    float m_DynIntensityIncrease;                      // [DynamicLightning] intensity_increase
    float m_InsideFade;                                // 0 outside, 1 one fog span inside the zone
    float m_FogDistance;                                // [Fog] distance
    float m_FogNear;                                    // [Fog] near
    ColorRGB m_FogColor;                               // [Fog] color
    float m_FogStart;                                  // current fog start
    float m_FogEnd;                                    // current fog end
    float m_MaxCloudsReach;                            // largest max_distance / 2 + puff_radius
    unsigned char m_FullOverlayDrawn;                 // the overlay was drawn at full fade
    float m_FogFarMin;                                 // floor of FogFarClamp (5000)
    unsigned char m_FlagLoaded;
    float m_SunBurnthroughIntensity;                   // [NebulaLight] sun_burnthrough_intensity
    float m_SunBurnthroughScaler;                      // [NebulaLight] sun_burnthrough_scaler
    unsigned char m_HasAmbient;
    unsigned char m_Ambient[3];                        // [NebulaLight] ambient

public:
    void Rebuild();

    // Re-aim the exterior bits' axes square to the camera
    void OrientExteriorBits(float tx, float ty, float tz);

    // The two crossing fog sheets textured with the fill shape (m_FillShape)
    void DrawFillSheets(float camX, float camY, float camZ);

    // The exterior bit billboards (Win3D quads and the alpha reference render state)
    void DrawExteriorBits(CSpaceCamera* camera);

private:
    // The ambient light (m_DynamicLight): position, flicker, colour and enable.
    void AmbientTick(Vector const* camPos3);
    // Rebuild's pull-in step of one exterior bit.
    void BitShrink(NebulaExteriorBit* bit, double len);

    // Fragments of Load: the clouds-list insert and the sections.
    void PushClouds(NebulaClouds* clouds);
    void ParseExteriorSection(INIReader& reader);
    void ParseFogSection(INIReader& reader);
    void ParseBackgroundLightningSection(INIReader& reader);
    void ParseDynamicLightningSection(INIReader& reader);
    void ParseNebulaLightSection(INIReader& reader);
    void ParseExclusionZonesSection(INIReader& reader, unsigned systemID);
};

CNebulaEffect* NebulaCreate();
void NebulaDestroy(CNebulaEffect* nebula);

// PerfOptions "Nebula" apply: set global detail, walk StarSys list.
void NebulaApplyGlobalDetail(float detail);

// Fog colour from float RGB (x255, clamped) and the raw float bits of fogStart / fogEnd into
// the fog render states, fog modes by the W-fog device ability, then FOGENABLE.
void FogApplyColorAndRange(float const* rgb3, float fogStart, float fogEnd);
