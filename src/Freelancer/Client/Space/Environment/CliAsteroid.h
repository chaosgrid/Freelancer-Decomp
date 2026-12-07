// The client asteroid field object (operator new 0x238), registered in DAT_006753c4.
//
// Distinct from Archetype::CliAsteroid (the ICliObj companion) and from
// CmnAsteroid::CAsteroidField (the Common.dll field simulation at this+0x04). No vtable at +0
// (m_TestPlacement).
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

// Subobjects:
//   +0xFC  AsteroidBand 0x84 (FUN_0054c580 / [Band] FUN_0054c630)
//   +0x19C AsteroidBillboardBlock ([AsteroidBillboards] FUN_0054dbe0 / 00550000 / 0054fee0)

#include "Common/AsteroidSystem.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "Render/IRenderPipeline.h"  // RpVertexSrcDesc
#include "Common/Graphics/ShapeDB.h"
#include "Common/CliVc6Vector.h" // Archetype::CliVc6Vector
#include "Common/ColorRGB.h"

#include <cstddef>
#include <map>

struct IMaterial;
struct CSpaceCamera;
struct CliAsteroidCube;    // CliAsteroidMed.h
struct CliDynamicAsteroid; // below

// One billboard rock, 0x20 bytes: the array FUN_0054de10 allocates at block +0x0C (operator new
// of m_RockCount << 5) and FUN_0054e900 / FUN_0054f9f0 walk.
struct AsteroidBillboardRock
{
    Vector Pos;                     // +0x00 zeroed by FUN_0054de10, placed by FUN_0054e900
    float HalfSize;                   // +0x0C (rand * (m_SizeMax - m_SizeMin) / 32768 + m_SizeMin) / 2
    float Alpha;                      // +0x10 1.0 at creation, recomputed every draw
    unsigned char Visible;           // +0x14
    unsigned char FlipU;             // +0x15 corner-UV / corner-colour index, bit 0
    unsigned char FlipV;             // +0x16 corner-UV / corner-colour index, bit 1
    unsigned char SwapAxes;          // +0x17 FUN_0054f9f0: which of right/up spans the base
    unsigned char NegateApex;        // +0x18 FUN_0054f9f0: apex offset negated
    float Phase;                      // +0x1C Index / m_RockCount, the density-cull threshold
};

// Billboard subobject at FCliAsteroid+0x19C, 0x80 bytes (the parent's m_NebulaLookupPending
// follows at +0x21C). Retail source: Client\Space\SpaceTerrainRenderComp.cpp (the FDUMP path at
// .rdata:005e0b08).
struct AsteroidBillboardBlock
{
private:
    // The field sets up the block in its constructor and loader and frees the rocks itself.
    friend struct CliAsteroid;

    float m_SphereRadius;              // +0x00 (+0x19C) ctor 2500; FUN_0054de10: the rock sphere's
                                      //        R = Q*start_dist*tan(35deg) / (1 - tan(35deg))
    float m_SphereAhead;                // +0x04 (+0x1A0) ctor 4000; FUN_0054de10: R + Q*start_dist,
                                      //        the distance of the rock sphere's centre ahead
    float m_StartDist;                  // +0x08 (+0x1A4) ctor 1500 / start_dist
    AsteroidBillboardRock* m_Rocks;    // +0x0C (+0x1A8) FUN_0054de10 operator new
    int m_Count;                        // +0x10 (+0x1AC) count
    int m_RockCount;                    // +0x14 (+0x1B0) ftol(Count * m_QualityA), ctor 100
    Universe::IZone* m_ZoneRef;         // +0x18 (+0x1B4)
    float m_DensityScale;               // +0x1C (+0x1B8) rocks with Phase above it are culled
    TexShape const* m_Shape;           // +0x20 (+0x1BC) shape
    float m_SizeMin;                    // +0x24 (+0x1C0) size[0]
    float m_SizeMax;                    // +0x28 (+0x1C4) size[1]
    float m_SphereFadeWidth;            // +0x2C (+0x1C8) ctor 700; FUN_0054de10: R * fade pct, the
                                      //        shell of the sphere the rocks fade out in
    float m_FadeDistPercent;            // +0x30 (+0x1CC) fade_dist_percent (def 0.3)
    float m_Up[3];                      // +0x34 (+0x1D0) ctor (0, 1, 0); FUN_0054e900 rewrites it
                                      //        every draw as normalise(right x forward)
    float m_NearFadeEnd;                // +0x40 (+0x1DC) FUN_0054feb0 max(fade planes): fully drawn
                                      //        from this depth on
    float m_NearFadeStart;              // +0x44 (+0x1E0) FUN_0054feb0 min(fade planes): hidden
                                      //        below this depth
    int m_MaxLights;                    // +0x48 (+0x1E4) ctor 4, FUN_0054e130's light cap
    float m_TintedDiffuse0;             // +0x4C (+0x1E8) FUN_0054fee0 out
    float m_TintedDiffuse1;
    float m_TintedDiffuse2;
    float m_TintedAmbient0;             // +0x58 (+0x1F4)
    float m_TintedAmbient1;
    float m_TintedAmbient2;
    float m_ColorShift0;                // +0x64 (+0x200) color_shift
    float m_ColorShift1;
    float m_ColorShift2;
    float m_AmbientIntensity;           // +0x70 (+0x20C)
    float m_QualityA;                   // +0x74 (+0x210) FUN_00550000
    float m_QualityB;                   // +0x78 (+0x214)
    unsigned char m_Parsed;            // +0x7C (+0x218) FUN_0054dbe0; FUN_0054de10 builds no rocks
                                      //        while it is clear

public:
    // FUN_0054e130 (thiscall on the billboard block): the ambient colour (D3DRS_AMBIENT *
    // ambient_intensity / 255 * tinted ambient * color_shift) into all five outputs, then for up
    // to m_MaxLights directional (type 3) lights within 100 of Pos, each light's ambient share and
    // its tinted diffuse colour weighted by how far the light faces each of the five directions
    // Forward + Right, Forward - Right, Forward + Up, Forward - Up and Forward; each output
    // clamped to 1.0 per component.
    void ComputeLighting(Vector const* pos, Vector const* forward, float const* up,
                         Vector const* right, float* outCenter, float* outCorner0, float* outCorner1,
                         float* outCorner2, float* outCorner3);

    // FUN_0054e900 (thiscall on the billboard block). The field tick passes the field's
    // ExclusionMgr (+0xdc) and ExcludeType 2 (billboards).
    void Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl, int excludeType);
    // Draw's phases (FUN_0054e900 runs them inline).
    Vector UpdateBasis(Vector const& forward);
    bool PlaceRock(AsteroidBillboardRock* rock, Vector const& farCenter, unsigned char scatterAll,
                   double radiusSq, Exclusion::CAsteroidExclusionZoneMgr* excl, int excludeType,
                   double& distSq);
    bool FadeRock(AsteroidBillboardRock* rock, Vector const& camPos, Vector const& forward, double distSq,
                  double radiusSq, double innerSq, double invFadeSq);

    // FUN_0054dbe0 -- the [AsteroidBillboards] values; `shape` is found in Shapes.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // FUN_0054de10 -- rebuild the rock array.
    void EnsureRocks();
    // FUN_0054e040 -- zone-proximity gate of the billboard draw.
    bool NearCamera(Vector const& camPos);
    // FUN_0054f9f0 -- one rock as a single triangle into g_AsteroidBillboardBatch; the
    // block itself is not read (AsteroidBillboardBatch.cpp).
    void EmitRock(AsteroidBillboardRock* rock, Vector const* right, float const* up,
                  ColorRGB const* cornerColor, float const* centerColor);
    // FUN_0054feb0 -- m_NearFadeEnd = max(A, B), m_NearFadeStart = min(A, B).
    void SetFadePlanes(float a, float b);
    // FUN_0054fee0 -- the tinted colours from the field's diffuse and ambient.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // FUN_00550000 -- the two quality scalars, then EnsureRocks.
    void SetQuality(float detail);
};

// One band particle, 0x3c bytes: the ring FUN_0054c8b0 allocates at band +0x3C.
struct AsteroidBandParticle
{
    Vector Pos;                     // +0x00 on the ring, in world space
    float HalfHeight;                 // +0x0C 1000 at creation, then the band's halved height
    Vector Normal;                  // +0x10 from the two neighbours
    float ColorFront[3];              // +0x1C FUN_0054cfb0: drawn when facing (1.0 at creation)
    float ColorBack[3];               // +0x28 FUN_0054cfb0: drawn otherwise (0.2 at creation)
    float Fade;                       // +0x34 FUN_0054c420 (1.0 at creation)
    unsigned char Facing;            // +0x38 FUN_0054c420: the camera on the normal's side

    // FUN_0054c420 -- the fade and facing flag from the camera position and the band's four
    // squared fade distances.
    void UpdateFade(Vector const* camPos, float innerSq, float nearSq, float farSq, float outerSq);
};

// One band piece, 0x18 bytes: the render_parts table FUN_0054c8b0 allocates at band +0x60.
// A piece is one far-draw unit (FCliAsteroid::DrawFarPiece).
#pragma pack(push, 1)
struct AsteroidBandPiece
{
    int FirstParticle;                // +0x00
    int EndParticle;                  // +0x04 one past the last; may equal the particle count
    Vector Center;                  // +0x08 the middle particle, or the middle two averaged
    float Radius;                     // +0x14 the larger distance to the two end particles
};
#pragma pack(pop)

// AsteroidBand::m_CullMode, the cull_mode key: the side of the ring that is not drawn (a
// particle faces front when the camera is on its normal's side).
enum AsteroidBandCull
{
    ASTEROID_BAND_CULL_NONE = 0,
    ASTEROID_BAND_CULL_BACK = 1,
    ASTEROID_BAND_CULL_FRONT = 2,
};

// A [Band] / [ExclusionBand] ring, 0x84 bytes: embedded at FCliAsteroid+0xFC and allocated
// (operator new(0x84)) per exclusion band. FUN_0054c580 initialises it, FUN_0054c630 parses it.
struct AsteroidBand
{
private:
    TexShape const* m_Shape;           // +0x00 shape
    Universe::IZone* m_Zone;            // +0x04 the field's zone, or the exclusion band's "zone"
    float m_AmbientIntensity;           // +0x08 ambient_intensity
    float m_TintedDiffuse[3];           // +0x0C FUN_0054d970: color_shift * field diffuse
    ColorRGB m_TintedAmbient;           // +0x18 FUN_0054d970: color_shift * field ambient
    ColorRGB m_ColorShift;              // +0x24 color_shift
    ColorRGB m_AmbientIncrease;         // +0x30 FUN_0054dab0: the field's ambient_increase / 255
    AsteroidBandParticle* m_Particles; // +0x3C
    float m_TextureAspect;              // +0x40 texture_aspect * 1.15
    int m_ParticleCount;                // +0x44
    float m_Height;                     // +0x48 height; halved by FUN_0054c8b0
    int m_VertIncrease;                 // +0x4C vert_increase (at least 1)
    int m_CullMode;                     // +0x50 AsteroidBandCull, the cull_mode key
    float m_MaxAlpha;                   // +0x54 1.0; an exclusion band's near-field fraction
    int m_RenderParts;                  // +0x58 render_parts: the piece count
    int m_FirstPiece;                   // +0x5C the field-wide index of piece 0
    AsteroidBandPiece* m_Pieces;       // +0x60
    float m_FadeDist[4];                // +0x64 fade; multiplied by height in FUN_0054c8b0
    unsigned char m_OffsetPercent;     // +0x74 offset_percent (1) or offset_dist (0)
    float m_Offset;                     // +0x78
    unsigned char m_Lit;               // +0x7C FUN_0054cfb0 has baked the particle colours
    int m_UpdateCount;                  // +0x80 FUN_0054d410 calls while m_Lit is clear

public:
    void SetZone(Universe::IZone* value) { m_Zone = value; }
    void SetMaxAlpha(float value) { m_MaxAlpha = value; }
    int GetRenderParts() const { return m_RenderParts; }
    int GetFirstPiece() const { return m_FirstPiece; }
    void SetFirstPiece(int value) { m_FirstPiece = value; }

    // FUN_0054c580 -- the initial values (a subset of the fields; see the body). Called
    // where retail calls it, for the band embedded in FCliAsteroid and for the exclusion
    // bands on the heap. Not a constructor: the embedded band is set up in the order of
    // the field's constructor.
    void Init();
    // FUN_0054c630 -- [Band] / [ExclusionBand] values; `shape` is looked up in Shapes.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // FUN_0054c600 -- free the particles and pieces.
    void FreeRingMesh();
    // FUN_0054c8b0 -- the particle ring around the zone and its pieces.
    void BuildExclusionRings();
    // FUN_0054cfb0 -- bake the particle colours from the lights near the zone.
    void BakeLighting();
    // FUN_0054d410 -- per frame: the lighting once, then every particle's fade.
    void Update(Vector const* camPos);
    // FUN_0054d4e0 -- the quads of one piece.
    void DrawPiece(int pieceIndex);
    // FUN_0054d920 / FUN_0054d950 -- a piece's centre and radius.
    float* GetPiecePos(int pieceIndex, float* outXYZ);
    float GetPieceRadius(int pieceIndex);
    // FUN_0054d970 -- the tinted colours from the field's diffuse and ambient.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // FUN_0054dab0 -- copies the three floats; the caller has divided the field's
    // ambient_increase by 255.
    void SetAmbientIncrease(ColorRGB const* rgb);
};

// FUN_0051feb0 fills the vertex-source descriptor at FCliAsteroid+0x30 (0x70 bytes): the
// published RpVertexSrcDesc (Render/IRenderPipeline.h), flags 2, five streams into the
// merged 0x2C-byte vertices -- position +0 (0xc), normal +0xc (0xc), diffuse +0x18 (4),
// texcoord 0 +0x1c (8), texcoord 1 +0x24 (8) -- FVF 0x252 (XYZ | NORMAL | DIFFUSE | TEX2).
static_assert(sizeof(RpVertexSrcDesc) == 0x70, "MeshDesc 0x70 at +0x30");

struct CliAsteroid
{
private:
    unsigned char m_TestPlacement;                     // +0x00  test_asteroid_placement: no near draw
    CmnAsteroid::AsteroidField* m_CmnField;             // +0x04
    unsigned char m_CubeMapStorage[0x14];                // +0x08  CliAsteroidCubeMap in place
    Universe::IZone* m_Zone;                             // +0x1C
    int m_CubeSize;                                      // +0x20  cube_size
    int m_FillDist;                                      // +0x24  fill_dist
    float m_EmptyCubeFreq;                               // +0x28  empty_cube_frequency
    unsigned char m_Loaded;                             // +0x2C  the field ini opened
    RpVertexSrcDesc m_MeshDesc;                         // +0x30  FUN_0051feb0
    IMaterial* m_Material;                               // +0xA0 first IMesh material
    void* m_MeshVerts;                                   // +0xA4  merged stride-0x2C verts
    void* m_MeshIndices;                                 // +0xA8  ushort indices
    unsigned m_MeshIndexCount;                           // +0xAC
    unsigned m_PrimitiveType;                            // +0xB0  IMesh face-group primitive type
    float m_DiffuseColor0;                               // +0xB4  diffuse_color / tint_field / 255
    float m_DiffuseColor1;
    float m_DiffuseColor2;
    float m_AmbientColor0;                               // +0xC0  ambient_color / tint_field / 255
    float m_AmbientColor1;
    float m_AmbientColor2;
    float m_MaxAlpha;                                    // +0xCC  max_alpha
    unsigned char m_AmbientIncrease0;                    // +0xD0  ambient_increase
    unsigned char m_AmbientIncrease1;
    unsigned char m_AmbientIncrease2;
    unsigned char m_ContainsFogZone;                    // +0xD3  contains_fog_zone
    unsigned m_FogNebula;                                // +0xD4  the nebula the lighting pass fogs with
    float m_ExclusionSortTimer;                          // +0xD8
    Exclusion::CAsteroidExclusionZoneMgr* m_ExclusionMgr; // +0xDC
    unsigned char m_ShapeDBStorage[0x18];                // +0xE0  the field's ShapeDB (ShapeDB in place)
    unsigned char m_HasBand;                            // +0xF8  [Band]
    AsteroidBand m_Band;                                // +0xFC  FUN_0054c580 / [Band]
    unsigned char m_HasExclusionBands;                  // +0x180
    // +0x184 the [ExclusionBand] bands, a VC6 vector (the ctor zeroes the three pointers; the
    // allocator byte is never read; LoadFieldINI inserts through it).
    Archetype::CliVc6Vector<AsteroidBand*> m_ExclusionBands;
    unsigned m_ExclusionPieceCount;                      // +0x194  the exclusion bands' m_RenderParts
    unsigned char m_HasBillboards;                      // +0x198  [AsteroidBillboards]
    AsteroidBillboardBlock m_Billboard;                 // +0x19C
    unsigned char m_NebulaLookupPending;                // +0x21C  the first update's nebula lookup
    // +0x220 the field's CliDynamicAsteroid managers, a VC6 vector of pointers (same handling
    // as m_ExclusionBands).
    Archetype::CliVc6Vector<void*> m_DynamicAsteroids;
    float m_FillDetailScale;                             // +0x230  FUN_00524880: (1 - d) * 0.65 + d
    unsigned char m_DrawFarBands;                       // +0x234  1 from the constructor, no writer

    struct LayoutCheck;

public:
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    Universe::IZone* GetZone() const { return m_Zone; }
    void SetZone(Universe::IZone* zone) { m_Zone = zone; }
    float GetDiffuseColor0() const { return m_DiffuseColor0; }
    float GetDiffuseColor1() const { return m_DiffuseColor1; }
    float GetDiffuseColor2() const { return m_DiffuseColor2; }
    // The three ambient colour floats from m_AmbientColor0 on.
    float const* GetAmbientColor() const { return &m_AmbientColor0; }

    // FUN_005201e0. Writes no byte of +0x00, +0x30..+0x9f, +0xb0 or the padding bytes (see the body).
    CliAsteroid();

    // FUN_00524880 — the asteroid detail level (m_FillDetailScale, the common field's fill
    // distance, the billboards, the exclusion distance, the dynamic asteroid slots).
    void ApplyDetail(float detail);

    // FUN_005225d0 — one field's draw for the frame: billboards, near field, dynamic asteroids.
    void Tick(CSpaceCamera* cam);

    // FUN_005205d0 — the field destructor (only CliAsteroidDestroyAll calls it).
    void Destruct();

    // FUN_00520850. Resolves zones against the active system itself.
    void LoadFieldINI(char const* fieldINIRel);

    // FUN_00524730 — Band.m_RenderParts (+0x154) + m_ExclusionPieceCount (+0x194).
    int PieceCount();

    // FUN_00524740 — piece world position; returns OutXYZ (zeroed, with an FDUMP warning, for a
    // piece no band holds).
    float* GetPiecePos(int pieceIndex, float* outXYZ);

    // FUN_005247f0 — piece radius (1.0f, with an FDUMP warning, for a piece no band holds).
    float GetPieceRadius(int pieceIndex);

    // FUN_00522700 (thiscall on the field) — light the field around the point Scale along the
    // camera's view axis (the dynamic asteroid draw calls it with 100.0f).
    void LightAround(CSpaceCamera* cam, float scale);

    // FUN_00522070 (thiscall on the field) -- the per-frame update: the nebula lookup once, the
    // exclusion re-sort, the CmnAsteroid change events into the cube map (MedAsteroid gameobjs),
    // empty cubes dropped, the dynamic asteroid managers, then the band fades.
    void Update(CSpaceCamera* cam, float dt);

    // FUN_00522850 (thiscall on the field, reached through LAB_0051bdf0) — the far band draw for
    // one piece index from the deferred node.
    void DrawFarPiece(CSpaceCamera* cam, int pieceIndex);

    // FUN_005274a0, inlined in the field constructor -- placement construction into m_CubeMapStorage.
    void CubeMapConstruct();

    // The map in m_CubeMapStorage (CliAsteroidMed.h: CliAsteroidCubeMap).
    std::map<unsigned long, CliAsteroidCube>& CubeMap();

    // The field destructor's FUN_00527310 and inline head free -- erase every cube (each value's
    // destructor runs), then the map's own destructor. FUN_00520500 is the EH-unwind copy of the
    // same body.
    void CubeMapDestruct();

private:
    // Fragments of FUN_00520850 (LoadFieldINI), inlined there.
    // Every non-null exclusion band freed, then the vector erased; the storage is kept.
    void ClearExclusionBands();
    void PushExclusionBand(AsteroidBand* band);
    void PushDynamicAsteroid(CliDynamicAsteroid* dyn);
    // Every non-null dynamic asteroid manager destroyed and freed, then the vector erased.
    void ClearDynamicAsteroids();
    // The [Field] section. Lod is a local of the caller.
    void ParseFieldSection(INIReader& reader, int& lod);
    // The tail: the archetype mesh merge into +0xa0..+0xac and the vertex source.
    void MergeCubeMesh(int lod, char const* fieldINIRel);

    // FUN_00522a60 — the near-field cube draw.
    void DrawNearField(CSpaceCamera* cam);
    // Fragments of FUN_00522a60, each inlined there twice: the mesh upload and one cube's draw.
    bool UploadMesh(VertexMemoryLock* desc, int line);
    void DrawCube(D3DMATERIAL8 const* material, unsigned char* blendState, const VertexMemoryLock* desc);
};

static_assert(sizeof(CliAsteroid) == 0x238, "FCliAsteroid must match retail operator_new(0x238)");
struct CliAsteroid::LayoutCheck
{
    static_assert(offsetof(CliAsteroid, m_CmnField) == 0x04, "CmnField +0x04");
    static_assert(offsetof(CliAsteroid, m_Zone) == 0x1C, "Zone +0x1C");
    static_assert(offsetof(CliAsteroid, m_CubeSize) == 0x20, "CubeSize +0x20");
    static_assert(offsetof(CliAsteroid, m_FillDist) == 0x24, "FillDist +0x24");
    static_assert(offsetof(CliAsteroid, m_EmptyCubeFreq) == 0x28, "EmptyCubeFreq +0x28");
    static_assert(offsetof(CliAsteroid, m_Loaded) == 0x2C, "bLoaded +0x2C");
    static_assert(offsetof(CliAsteroid, m_MeshDesc) == 0x30, "MeshDesc +0x30");
    static_assert(offsetof(CliAsteroid, m_Material) == 0xA0, "Material +0xA0");
    static_assert(offsetof(CliAsteroid, m_MeshVerts) == 0xA4, "MeshVerts +0xA4");
    static_assert(offsetof(CliAsteroid, m_MeshIndices) == 0xA8, "MeshIndices +0xA8");
    static_assert(offsetof(CliAsteroid, m_MeshIndexCount) == 0xAC, "MeshIndexCount +0xAC");
    static_assert(offsetof(CliAsteroid, m_DiffuseColor0) == 0xB4, "DiffuseColor +0xB4");
    static_assert(offsetof(CliAsteroid, m_MaxAlpha) == 0xCC, "MaxAlpha +0xCC");
    static_assert(offsetof(CliAsteroid, m_FogNebula) == 0xD4, "FogNebula +0xD4");
    static_assert(offsetof(CliAsteroid, m_HasBand) == 0xF8, "bHasBand +0xF8");
    static_assert(offsetof(CliAsteroid, m_Band) == 0xFC, "Band +0xFC");
    static_assert(offsetof(CliAsteroid, m_HasExclusionBands) == 0x180, "bHasExclusionBands +0x180");
    static_assert(offsetof(CliAsteroid, m_ExclusionBands) == 0x184, "ExclusionBands +0x184");
    static_assert(offsetof(CliAsteroid, m_ExclusionBands.Begin) == 0x188, "ExclusionBands first +0x188");
    static_assert(offsetof(CliAsteroid, m_HasBillboards) == 0x198, "bHasBillboards +0x198");
    static_assert(offsetof(CliAsteroid, m_Billboard) == 0x19C, "Billboard +0x19C");
    static_assert(offsetof(CliAsteroid, m_Billboard.m_StartDist) == 0x1A4, "StartDist +0x1A4");
    static_assert(offsetof(CliAsteroid, m_Billboard.m_Count) == 0x1AC, "Count +0x1AC");
    static_assert(offsetof(CliAsteroid, m_Billboard.m_ColorShift0) == 0x200, "ColorShift +0x200");
    static_assert(offsetof(CliAsteroid, m_NebulaLookupPending) == 0x21C, "bNebulaLookupPending +0x21C");
    static_assert(offsetof(CliAsteroid, m_DynamicAsteroids) == 0x220, "DynamicAsteroids +0x220");
    static_assert(offsetof(CliAsteroid, m_DynamicAsteroids.Begin) == 0x224, "DynamicAsteroids first +0x224");
    static_assert(offsetof(CliAsteroid, m_FillDetailScale) == 0x230, "FillDetailScale +0x230");
    static_assert(offsetof(CliAsteroid, m_DrawFarBands) == 0x234, "bDrawFarBands +0x234");
};

class CCliDynamicAsteroidGameobj; // CliDynamicAsteroidGameobj.h
struct IMaterial;                 // Render/IMaterial.h

// The dynamic asteroid mesh copy FUN_00525800 builds (operator new(0x10), zeroed): the
// IRenderableMesh vertices (stride 0x2c, FVF 0x252) and ushort indices.
struct CliDynamicAsteroidMesh
{
    unsigned char* Verts;      // +0x00  operator new(VertCount * 0x2c)
    int VertCount;             // +0x04
    unsigned short* Indices;   // +0x08  operator new(IndexCount * 2)
    int IndexCount;            // +0x0c
};

// Client DynamicAsteroids manager — operator new(0xE8), ctor FUN_005256a0.
// Distinct from Archetype::DynamicAsteroid (0x5C Root) and CDynamicAsteroid (CObject).
// Stored in FCliAsteroid's m_DynamicAsteroids vector (+0x220); its functions are in
// CliDynamicAsteroidGameobj.cpp, ApplyParentTints in CliAsteroid.cpp.
struct CliDynamicAsteroid
{
private:
    Universe::IZone* m_Zone;                       // +0x00
    CmnAsteroid::AsteroidField* m_CmnField;       // +0x04
    Archetype::CDynamicAsteroidArchetype* m_Arch;            // +0x08
    CCliDynamicAsteroidGameobj** m_SlotPtrs;       // +0x0C  m_SlotCount gameobjs (null = free)
    int m_CountINI;                                // +0x10  "count" (default 10)
    int m_SlotCount;                               // +0x14  ftol(m_CountINI * m_DetailScale + 0.5)
    float m_MaxVelocity;                           // +0x18  default 50
    float m_MaxAngularVelocity;                    // +0x1C  default 5
    float m_PlacementRadius;                       // +0x20  default 150
    float m_PlacementRadiusInner;                  // +0x24  default 75 / radius*0.7
    Vector m_CameraPos;                            // +0x28  FUN_005261b0: the camera's position
    unsigned char m_SpawnAllowed;                 // +0x34  FUN_00525c80 (zone, tradelane, exclusion)
    unsigned char m_AnyVisible;                   // +0x35  FUN_00525c80: some slot above alpha 0.005
    RpVertexSrcDesc m_MeshDesc;                   // +0x38  FUN_0051feb0 (same fill as field)
    IMaterial* m_Material;                         // +0xA8  IMesh slot 14; released (vt+8)
    unsigned m_PrimitiveType;                      // +0xAC  IMesh slot 13 out
    CliDynamicAsteroidMesh* m_Mesh;               // +0xB0  FUN_00525800
    unsigned m_MeshVertTotal;                      // +0xB4
    unsigned m_MeshIndexTotal;                     // +0xB8
    float m_TintedDiffuse0;                        // +0xBC
    float m_TintedDiffuse1;                        // +0xC0
    float m_TintedDiffuse2;                        // +0xC4
    float m_TintedAmbient0;                        // +0xC8
    float m_TintedAmbient1;                        // +0xCC
    float m_TintedAmbient2;                        // +0xD0
    float m_ColorShift0;                           // +0xD4
    float m_ColorShift1;                           // +0xD8
    float m_ColorShift2;                           // +0xDC
    float m_DetailScale;                           // +0xE0
    float m_InvDetailScale;                        // +0xE4

    struct LayoutCheck;

public:
    void SetZone(Universe::IZone* zone) { m_Zone = zone; }
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    Vector const& GetCameraPos() const { return m_CameraPos; }
    void SetDetailScale(float detailScale) { m_DetailScale = detailScale; }
    float GetInvDetailScale() const { return m_InvDetailScale; }
    void SetInvDetailScale(float invDetailScale) { m_InvDetailScale = invDetailScale; }

    // Inlined in FUN_00524880 (FCliAsteroid::ApplyDetail), after ReleaseSlots: the slot array
    // freed, the detail scales stored, the slot count recomputed from m_CountINI and a new
    // zeroed slot array allocated (operator new even for 0 slots).
    void ResizeSlots(float detailScale, float invDetailScale);

    // FUN_005256a0 -- the manager constructor over raw operator new(0xe8) memory: only the
    // fields it names are written. Called from FCliAsteroid::LoadFieldINI.
    CliDynamicAsteroid* Construct(CmnAsteroid::AsteroidField* cmnField);

    // FUN_00525760 -- release the archetype, the slots (MarkForRemoval(true)), the slot array,
    // the material and the mesh copy. The record itself is freed by the caller
    // (FCliAsteroid::Destruct, FCliAsteroid::LoadFieldINI).
    void Destroy();

    // FUN_00525800 -- the [DynamicAsteroids] keys, the slot array rebuilt, the archetype's mesh
    // copied (IMesh / IRenderableMesh), then the vertex source descriptor. Called from
    // FCliAsteroid::LoadFieldINI.
    void ParseINI(INIReader& reader);

    // Inlined in FUN_00520850 (FCliAsteroid::LoadFieldINI): the tints from the parent field --
    // diffuse = color_shift * the field's diffuse, ambient = color_shift * the field's ambient,
    // both clamped to 1.0 from above only.
    void ApplyParentTints(CliAsteroid* parent);

    // FUN_005267b0 -- every live slot gets MarkForRemoval(true) and is cleared. Called from
    // FCliDynamicAsteroid::ParseINI and (inlined) FCliAsteroid::ApplyDetail.
    void ReleaseSlots();

    // FUN_00525c80 -- the per-frame spawn / recycle / fade of the slots around a point ahead of
    // the camera. Called from FCliAsteroid::Update.
    void Update(CSpaceCamera* cam, float dt, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);

    // FUN_005261b0 -- the draw: the mesh copy into a locked vertex buffer, then every visible
    // slot with its alpha, the field's ambient pass run once (*bAmbientDone). Called from the
    // per-field tick.
    void Draw(CSpaceCamera* cam, unsigned char* ambientDone, CliAsteroid* field);

    // FUN_00526650 -- a new DynamicAsteroid gameobj for this manager: created from the
    // archetype, init'ed in the active system, collisions off, slot 92, into the ObjDB. Called
    // from FCliDynamicAsteroid::Update.
    CCliDynamicAsteroidGameobj* Spawn();
};

static_assert(sizeof(CliDynamicAsteroid) == 0xE8, "FCliDynamicAsteroid must be 0xE8");
struct CliDynamicAsteroid::LayoutCheck
{
    static_assert(offsetof(CliDynamicAsteroid, m_CmnField) == 0x04, "Dyn CmnField +0x04");
    static_assert(offsetof(CliDynamicAsteroid, m_Arch) == 0x08, "Dyn Arch +0x08");
    static_assert(offsetof(CliDynamicAsteroid, m_SlotPtrs) == 0x0C, "Dyn SlotPtrs +0x0C");
    static_assert(offsetof(CliDynamicAsteroid, m_CountINI) == 0x10, "Dyn CountIni +0x10");
    static_assert(offsetof(CliDynamicAsteroid, m_SlotCount) == 0x14, "Dyn SlotCount +0x14");
    static_assert(offsetof(CliDynamicAsteroid, m_MaxVelocity) == 0x18, "Dyn MaxVelocity +0x18");
    static_assert(offsetof(CliDynamicAsteroid, m_PlacementRadius) == 0x20, "Dyn PlacementRadius +0x20");
    static_assert(offsetof(CliDynamicAsteroid, m_CameraPos) == 0x28, "Dyn CameraPos +0x28");
    static_assert(offsetof(CliDynamicAsteroid, m_SpawnAllowed) == 0x34, "Dyn +0x34");
    static_assert(offsetof(CliDynamicAsteroid, m_AnyVisible) == 0x35, "Dyn +0x35");
    static_assert(offsetof(CliDynamicAsteroid, m_MeshDesc) == 0x38, "Dyn MeshDesc +0x38");
    static_assert(offsetof(CliDynamicAsteroid, m_Material) == 0xA8, "Dyn Material +0xA8");
    static_assert(offsetof(CliDynamicAsteroid, m_PrimitiveType) == 0xAC, "Dyn PrimitiveType +0xAC");
    static_assert(offsetof(CliDynamicAsteroid, m_Mesh) == 0xB0, "Dyn Mesh +0xB0");
    static_assert(offsetof(CliDynamicAsteroid, m_MeshVertTotal) == 0xB4, "Dyn +0xB4");
    static_assert(offsetof(CliDynamicAsteroid, m_MeshIndexTotal) == 0xB8, "Dyn +0xB8");
    static_assert(offsetof(CliDynamicAsteroid, m_TintedDiffuse0) == 0xBC, "Dyn TintedDiffuse +0xBC");
    static_assert(offsetof(CliDynamicAsteroid, m_ColorShift0) == 0xD4, "Dyn ColorShift +0xD4");
    static_assert(offsetof(CliDynamicAsteroid, m_DetailScale) == 0xE0, "Dyn DetailScale +0xE0");
    static_assert(offsetof(CliDynamicAsteroid, m_InvDetailScale) == 0xE4, "Dyn InvDetailScale +0xE4");
};

// FUN_0051ff50 — called from the [Asteroids] arm of the system INI load (FUN_00553740).
bool CliAsteroidCreateAndLoad(char const* fieldINIRel, char const* zoneNickname);
// FUN_00520130 — StarSys tick: with ASTEROIDS on, FCliAsteroid::Update on every field. Camera is
// the CSpaceCamera FUN_0040f130 hands out.
void CliAsteroidUpdateFields(CSpaceCamera* camera, float dt);
// FUN_005200b0 — every registered field destroyed and freed, then the list emptied. Called
// from the StarSys system unload.
void CliAsteroidDestroyAll();
// FUN_00521fa0 — each of the three floats not below 1.0 (NaN included) becomes 1.0; nothing
// is clamped from below. Used for the dynamic asteroid tints and the billboard centre colour.
void CliAsteroidClampColorToOne(float* rgb);
// FUN_00522000 — Out = A * B per component; returns Out.
ColorRGB* CliAsteroidMulColor(ColorRGB* out, float const* a, float const* b);
// FUN_0051feb0 — the vertex source descriptor over stride-0x2c FVF 0x252 vertices. Used by
// the field mesh merge and the dynamic asteroid parse.
void CliAsteroidFillVertexSource(RpVertexSrcDesc* desc, void* verts, unsigned short vertCount);
// DAT_006753d8 — CliAsteroid.cpp's 3DMathEngine, acquired (FUN_005b73e0) on first use.
struct CI3DMathEngine;
CI3DMathEngine* CliAsteroidMathEngine();
// LAB_005267f0 — Asteroids perf option (IDS 0x57c): DAT_00613844 = Detail, the active camera's
// cut flag raised, then FCliAsteroid::ApplyDetail on every field.
void CliAsteroidApplyGlobalDetail(float detail);
// FUN_005201c0.
unsigned CliAsteroidRegistryCount();

// DAT_005dc374: LIGHTING (0x89) on, SPECULARENABLE (0x1d) off, ALPHABLENDENABLE (0x1b) off
// (the opaque asteroid draw state). DAT_005dc394: the same with ALPHABLENDENABLE on, SRCBLEND
// (0x13) SRCALPHA (5), DESTBLEND (0x14) INVSRCALPHA (6). {state, value} pairs ending in 0, read
// by the field's near draw and the dynamic asteroid draw.
extern unsigned const g_RsAsteroidOpaque[7];
extern unsigned const g_RsAsteroidBlend[11];

typedef void (*CliAsteroidVisitFn)(CliAsteroid* field, void* ctx);
// Walk of the DAT_006753c4 registry, as FUN_0051ba20 and FUN_00511b90 inline it.
void CliAsteroidForEach(CliAsteroidVisitFn fn, void* ctx);

// FUN_00520170 — per-frame walk of DAT_006753c4, gated on ASTEROIDS: per field the billboards,
// the near-field cube mesh draw (FUN_00522a60) and the dynamic asteroids.
void CliAsteroidTickFields(CSpaceCamera* cam);
