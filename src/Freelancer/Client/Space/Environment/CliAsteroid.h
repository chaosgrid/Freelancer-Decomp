// The client asteroid field object, one per [Asteroids] entry of the system, kept in the
// CliAsteroid.cpp field registry.
//
// Distinct from Archetype::CliAsteroid (the ICliObj companion) and from
// CmnAsteroid::AsteroidField (the Common.dll field simulation, m_CmnField).
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "Common/AsteroidSystem.h"
#include "Common/INIReader.h"
#include "Common/Universe.h"
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/CliVc6Vector.h"
#include "Common/ColorRGB.h"

#include <cstddef>
#include <map>

struct IMaterial;
struct CSpaceCamera;
struct CNebulaEffect;
struct CliAsteroidCube;    // CliAsteroidMed.h
struct CliDynamicAsteroid; // below

// One billboard rock: an element of the array EnsureRocks allocates and Draw / EmitRock walk.
struct AsteroidBillboardRock
{
    Vector Pos;                     // zeroed by EnsureRocks, placed by Draw
    float HalfSize;                   // (rand * (m_SizeMax - m_SizeMin) / 32768 + m_SizeMin) / 2
    float Alpha;                      // 1.0 at creation, recomputed every draw
    unsigned char Visible;
    unsigned char FlipU;             // corner-UV / corner-colour index, bit 0
    unsigned char FlipV;             // corner-UV / corner-colour index, bit 1
    unsigned char SwapAxes;          // EmitRock: which of right/up spans the base
    unsigned char NegateApex;        // EmitRock: apex offset negated
    float Phase;                      // index / m_RockCount, the density-cull threshold
};

// The field's billboard rocks (CliAsteroid::m_Billboard): a sphere of sprite rocks ahead of the
// camera, drawn beyond the real asteroid cubes. Original source: Client\Space\
// SpaceTerrainRenderComp.cpp.
struct AsteroidBillboardBlock
{
private:
    // The field sets up the block in its constructor and loader and frees the rocks itself.
    friend struct CliAsteroid;

    float m_SphereRadius;              // ctor 2500; EnsureRocks: the rock sphere's
                                      // R = Q*start_dist*tan(35deg) / (1 - tan(35deg))
    float m_SphereAhead;                // ctor 4000; EnsureRocks: R + Q*start_dist,
                                      // the distance of the rock sphere's centre ahead
    float m_StartDist;                  // ctor 1500 / start_dist
    AsteroidBillboardRock* m_Rocks;    // EnsureRocks operator new
    int m_Count;                        // count
    int m_RockCount;                    // ftol(m_Count * m_CountScale), ctor 100
    Universe::IZone* m_ZoneRef;
    float m_DensityScale;               // rocks with Phase above it are culled
    TexShape const* m_Shape;           // shape
    float m_SizeMin;
    float m_SizeMax;
    float m_SphereFadeWidth;            // ctor 700; EnsureRocks: R * fade pct, the
                                      // shell of the sphere the rocks fade out in
    float m_FadeDistPercent;            // fade_dist_percent (def 0.3)
    float m_Up[3];                      // ctor (0, 1, 0); Draw rewrites it
                                      // every draw as normalise(right x forward)
    float m_NearFadeEnd;                // SetFadePlanes max(fade planes): fully drawn
                                      // from this depth on
    float m_NearFadeStart;              // SetFadePlanes min(fade planes): hidden
                                      // below this depth
    int m_MaxLights;                    // ctor 4, ComputeLighting's light cap
    float m_TintedDiffuse0;             // ApplyTints out
    float m_TintedDiffuse1;
    float m_TintedDiffuse2;
    float m_TintedAmbient0;
    float m_TintedAmbient1;
    float m_TintedAmbient2;
    float m_ColorShift0;                // color_shift
    float m_ColorShift1;
    float m_ColorShift2;
    float m_AmbientIntensity;
    float m_CountScale;
    float m_StartDistScale;
    unsigned char m_Parsed;            // ParseINI; EnsureRocks builds no rocks
                                      // while it is clear

public:
    // The ambient colour (D3DRS_AMBIENT * ambient_intensity / 255 * tinted ambient *
    // color_shift) into all five outputs, then for up to m_MaxLights directional lights within
    // 100 of pos, each light's ambient share and its tinted diffuse colour weighted by how far
    // the light faces each of the five directions forward + right, forward - right,
    // forward + up, forward - up and forward; each output clamped to 1.0 per component.
    void ComputeLighting(Vector const* pos, Vector const* forward, float const* up,
                         Vector const* right, float* outCenter, float* outCorner0, float* outCorner1,
                         float* outCorner2, float* outCorner3);

    // The field tick passes the field's m_ExclusionMgr and exclude type 2 (billboards).
    void Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl, int excludeType);
    // Draw's phases.
    Vector UpdateBasis(Vector const& forward);
    bool PlaceRock(AsteroidBillboardRock* rock, Vector const& farCenter, unsigned char scatterAll,
                   double radiusSq, Exclusion::CAsteroidExclusionZoneMgr* excl, int excludeType,
                   double& distSq);
    bool FadeRock(AsteroidBillboardRock* rock, Vector const& camPos, Vector const& forward, double distSq,
                  double radiusSq, double innerSq, double invFadeSq);

    // The [AsteroidBillboards] values; `shape` is found in Shapes.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // Rebuild the rock array.
    void EnsureRocks();
    // Zone-proximity gate of the billboard draw.
    bool NearCamera(Vector const& camPos);
    // One rock as a single triangle into g_AsteroidBillboardBatch; the
    // block itself is not read (AsteroidBillboardBatch.cpp).
    void EmitRock(AsteroidBillboardRock* rock, Vector const* right, float const* up,
                  ColorRGB const* cornerColor, float const* centerColor);
    // m_NearFadeEnd = max(a, b), m_NearFadeStart = min(a, b).
    void SetFadePlanes(float a, float b);
    // The tinted colours from the field's diffuse and ambient.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // The two quality scalars, then EnsureRocks.
    void SetQuality(float detail);
};

// One band particle: an element of the ring AsteroidBand::BuildExclusionRings allocates.
struct AsteroidBandParticle
{
    Vector Pos;                     // on the ring, in world space
    float HalfHeight;                 // 1000 at creation, then the band's halved height
    Vector Normal;                  // from the two neighbours
    float ColorFront[3];              // BakeLighting: drawn when facing (1.0 at creation)
    float ColorBack[3];               // BakeLighting: drawn otherwise (0.2 at creation)
    float Fade;                       // UpdateFade (1.0 at creation)
    unsigned char Facing;            // UpdateFade: the camera on the normal's side

    // The fade and facing flag from the camera position and the band's four
    // squared fade distances.
    void UpdateFade(Vector const* camPos, float innerSq, float nearSq, float farSq, float outerSq);
};

// One band piece: an element of the render_parts table AsteroidBand::BuildExclusionRings
// allocates. A piece is one far-draw unit (CliAsteroid::DrawFarPiece).
#pragma pack(push, 1)
struct AsteroidBandPiece
{
    int FirstParticle;
    int EndParticle;                  // one past the last; may equal the particle count
    Vector Center;                  // the middle particle, or the middle two averaged
    float Radius;                     // the larger distance to the two end particles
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

// A [Band] / [ExclusionBand] ring: embedded in CliAsteroid (m_Band) and allocated per
// exclusion band. Init initialises it, ParseINI parses it.
struct AsteroidBand
{
private:
    TexShape const* m_Shape;           // shape
    Universe::IZone* m_Zone;            // the field's zone, or the exclusion band's "zone"
    float m_AmbientIntensity;           // ambient_intensity
    float m_TintedDiffuse[3];           // ApplyTints: color_shift * field diffuse
    ColorRGB m_TintedAmbient;           // ApplyTints: color_shift * field ambient
    ColorRGB m_ColorShift;              // color_shift
    ColorRGB m_AmbientIncrease;         // SetAmbientIncrease: the field's ambient_increase / 255
    AsteroidBandParticle* m_Particles;
    float m_TextureAspect;              // texture_aspect * 1.15
    int m_ParticleCount;
    float m_Height;                     // height; halved by BuildExclusionRings
    int m_VertIncrease;                 // vert_increase (at least 1)
    int m_CullMode;                     // AsteroidBandCull, the cull_mode key
    float m_MaxAlpha;                   // 1.0; an exclusion band's near-field fraction
    int m_RenderParts;                  // render_parts: the piece count
public:
    int FirstPiece;                   // the field-wide index of piece 0
private:
    AsteroidBandPiece* m_Pieces;
    float m_FadeDist[4];                // fade; multiplied by height in BuildExclusionRings
    unsigned char m_OffsetPercent;     // offset_percent (1) or offset_dist (0)
    float m_Offset;
    unsigned char m_Lit;               // BakeLighting has baked the particle colours
    int m_UpdateCount;                  // Update calls while m_Lit is clear

public:
    void SetZone(Universe::IZone* value) { m_Zone = value; }
    void SetMaxAlpha(float value) { m_MaxAlpha = value; }
    int GetRenderParts() const { return m_RenderParts; }

    // The initial values (a subset of the fields; see the body), for the band embedded in
    // CliAsteroid and for the exclusion bands on the heap. Not a constructor: the embedded
    // band is set up in the order of the field's constructor.
    void Init();
    // [Band] / [ExclusionBand] values; `shape` is looked up in shapes.
    void ParseINI(INIReader& reader, ShapeDB* shapes);
    // Free the particles and pieces.
    void FreeRingMesh();
    // The particle ring around the zone and its pieces.
    void BuildExclusionRings();
    // Bake the particle colours from the lights near the zone.
    void BakeLighting();
    // Per frame: the lighting once, then every particle's fade.
    void Update(Vector const* camPos);
    // The quads of one piece.
    void DrawPiece(int pieceIndex);
    // A piece's centre and radius.
    float* GetPiecePos(int pieceIndex, float* outXYZ);
    float GetPieceRadius(int pieceIndex);
    // The tinted colours from the field's diffuse and ambient.
    void ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient);
    // Copies the three floats; the caller has divided the field's
    // ambient_increase by 255.
    void SetAmbientIncrease(ColorRGB const* rgb);
};

// CliAsteroidFillVertexSource fills the vertex-source descriptor m_MeshDesc: the published
// RpVertexSrcDesc (Render/IRenderPipeline.h), interleaved, five streams into the merged
// 0x2C-byte vertices -- position +0 (0xc), normal +0xc (0xc), diffuse +0x18 (4),
// texcoord 0 +0x1c (8), texcoord 1 +0x24 (8) -- XYZ | NORMAL | DIFFUSE | TEX2.
static_assert(sizeof(RpVertexSrcDesc) == 0x70, "MeshDesc 0x70 at +0x30");

// One client asteroid field: the near-field asteroid cubes, the bands, the billboards and the
// dynamic asteroids of one [Asteroids] zone.
struct CliAsteroid
{
private:
    unsigned char m_TestPlacement;                     // +0x00  test_asteroid_placement: no near draw
    CmnAsteroid::AsteroidField* m_CmnField;             // +0x04
    unsigned char m_CubeMapStorage[0x14];                // +0x08  CliAsteroidCubeMap in place
public:
    Universe::IZone* Zone;                             // +0x1C
private:
    int m_CubeSize;                                      // +0x20  cube_size
    int m_FillDist;                                      // +0x24  fill_dist
    float m_EmptyCubeFreq;                               // +0x28  empty_cube_frequency
    unsigned char m_Loaded;                             // +0x2C  the field ini opened
    RpVertexSrcDesc m_MeshDesc;                         // +0x30  CliAsteroidFillVertexSource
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
    CNebulaEffect* m_FogNebula;                          // +0xD4  the nebula the lighting pass fogs with
    float m_ExclusionSortTimer;                          // +0xD8
    Exclusion::CAsteroidExclusionZoneMgr* m_ExclusionMgr; // +0xDC
    unsigned char m_ShapeDBStorage[0x18];                // +0xE0  the field's ShapeDB (ShapeDB in place)
    unsigned char m_HasBand;                            // +0xF8  [Band]
    AsteroidBand m_Band;                                // +0xFC  [Band]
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
    float m_FillDetailScale;                             // +0x230  ApplyDetail: (1 - d) * 0.65 + d
    unsigned char m_DrawFarBands;                       // +0x234  1 from the constructor, no writer

    struct LayoutCheck;

public:
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    // The diffuse colour's red, green and blue components.
    float GetDiffuseColor0() const { return m_DiffuseColor0; }
    float GetDiffuseColor1() const { return m_DiffuseColor1; }
    float GetDiffuseColor2() const { return m_DiffuseColor2; }
    // The three ambient colour floats from m_AmbientColor0 on.
    float const* GetAmbientColor() const { return &m_AmbientColor0; }

    // Writes no byte of +0x00, +0x30..+0x9f, +0xb0 or the padding bytes (see the body).
    CliAsteroid();

    // The asteroid detail level (m_FillDetailScale, the common field's fill
    // distance, the billboards, the exclusion distance, the dynamic asteroid slots).
    void ApplyDetail(float detail);

    // One field's draw for the frame: billboards, near field, dynamic asteroids.
    void Tick(CSpaceCamera* cam);

    // The field destructor (only CliAsteroidDestroyAll calls it).
    void Destruct();

    // Resolves zones against the active system itself.
    void LoadFieldINI(char const* fieldINIRel);

    // m_Band's m_RenderParts + m_ExclusionPieceCount.
    int PieceCount();

    // Piece world position; returns outXYZ (zeroed, with an FDUMP warning, for a
    // piece no band holds).
    float* GetPiecePos(int pieceIndex, float* outXYZ);

    // Piece radius (1.0f, with an FDUMP warning, for a piece no band holds).
    float GetPieceRadius(int pieceIndex);

    // Light the field around the point scale along the camera's view axis (the dynamic
    // asteroid draw calls it with 100.0f).
    void LightAround(CSpaceCamera* cam, float scale);

    // The per-frame update: the nebula lookup once, the exclusion re-sort, the CmnAsteroid
    // change events into the cube map (CCliMedAsteroidGameobj objects), empty cubes dropped,
    // the dynamic asteroid managers, then the band fades.
    void Update(CSpaceCamera* cam, float dt);

    // The far band draw for one piece index from the deferred node.
    void DrawFarPiece(CSpaceCamera* cam, int pieceIndex);

    // Placement construction into m_CubeMapStorage.
    void CubeMapConstruct();

    // The map in m_CubeMapStorage (CliAsteroidMed.h: CliAsteroidCubeMap).
    std::map<unsigned long, CliAsteroidCube>& CubeMap();

    // Erase every cube (each value's destructor runs), then the map's own destructor.
    void CubeMapDestruct();

private:
    // Fragments of LoadFieldINI.
    // Every non-null exclusion band freed, then the vector erased; the storage is kept.
    void ClearExclusionBands();
    void PushExclusionBand(AsteroidBand* band);
    void PushDynamicAsteroid(CliDynamicAsteroid* dyn);
    // Every non-null dynamic asteroid manager destroyed and freed, then the vector erased.
    void ClearDynamicAsteroids();
    // The [Field] section. lod is a local of the caller.
    void ParseFieldSection(INIReader& reader, int& lod);
    // The tail: the archetype mesh merge into +0xa0..+0xac and the vertex source.
    void MergeCubeMesh(int lod, char const* fieldINIRel);

    // The near-field cube draw.
    void DrawNearField(CSpaceCamera* cam);
    // Fragments of DrawNearField, each used there twice: the mesh upload and one cube's draw.
    bool UploadMesh(VertexMemoryLock* desc, int line);
    void DrawCube(D3DMATERIAL8 const* material, unsigned char* blendState, const VertexMemoryLock* desc);
};

static_assert(sizeof(CliAsteroid) == 0x238, "FCliAsteroid must match retail operator_new(0x238)");
struct CliAsteroid::LayoutCheck
{
    static_assert(offsetof(CliAsteroid, m_CmnField) == 0x04, "CmnField +0x04");
    static_assert(offsetof(CliAsteroid, Zone) == 0x1C, "Zone +0x1C");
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

// The dynamic asteroid mesh copy CliDynamicAsteroid::ParseINI builds (zeroed): the
// IRenderableMesh vertices (stride 0x2c, XYZ | NORMAL | DIFFUSE | TEX2) and ushort indices.
struct CliDynamicAsteroidMesh
{
    unsigned char* Verts;      // operator new(VertCount * 0x2c)
    int VertCount;
    unsigned short* Indices;   // operator new(IndexCount * 2)
    int IndexCount;
};

// Client [DynamicAsteroids] manager: scatters, fades and recycles the dynamic asteroid
// gameobjs around the camera. Distinct from Archetype::CDynamicAsteroidArchetype and
// CDynamicAsteroid (CObject). Stored in CliAsteroid's m_DynamicAsteroids vector; its functions
// are in CliDynamicAsteroidGameobj.cpp, ResizeSlots in CliAsteroid.cpp.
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
    Vector m_CameraPos;                            // +0x28  Draw: the camera's position
    unsigned char m_SpawnAllowed;                 // +0x34  Update (zone, tradelane, exclusion)
    unsigned char m_AnyVisible;                   // +0x35  Update: some slot above alpha 0.005
    RpVertexSrcDesc m_MeshDesc;                   // +0x38  CliAsteroidFillVertexSource (same fill as field)
    IMaterial* m_Material;                         // +0xA8  IMesh::GetFaceGroupMaterial; released
    unsigned m_PrimitiveType;                      // +0xAC  IMesh::GetFaceGroupPrimitiveType
    CliDynamicAsteroidMesh* m_Mesh;               // +0xB0  ParseINI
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
public:
    float InvDetailScale;                        // +0xE4

private:
    struct LayoutCheck;

public:
    void SetZone(Universe::IZone* zone) { m_Zone = zone; }
    CmnAsteroid::AsteroidField* GetCmnField() const { return m_CmnField; }
    Vector const& GetCameraPos() const { return m_CameraPos; }
    void SetDetailScale(float detailScale) { m_DetailScale = detailScale; }

    // Called from CliAsteroid::ApplyDetail after ReleaseSlots: the slot array freed, the detail
    // scales stored, the slot count recomputed from m_CountINI and a new zeroed slot array
    // allocated (operator new even for 0 slots).
    void ResizeSlots(float detailScale, float invDetailScale);

    // The manager constructor over raw operator new memory: only the fields it names are
    // written. Called from CliAsteroid::LoadFieldINI.
    CliDynamicAsteroid* Construct(CmnAsteroid::AsteroidField* cmnField);

    // Release the archetype, the slots (MarkForRemoval(true)), the slot array,
    // the material and the mesh copy. The record itself is freed by the caller
    // (CliAsteroid::Destruct, CliAsteroid::LoadFieldINI).
    void Destroy();

    // The [DynamicAsteroids] keys, the slot array rebuilt, the archetype's mesh
    // copied (IMesh / IRenderableMesh), then the vertex source descriptor. Called from
    // CliAsteroid::LoadFieldINI.
    void ParseINI(INIReader& reader);

    // Called from CliAsteroid::LoadFieldINI: the tints from the parent field --
    // diffuse = color_shift * the field's diffuse, ambient = color_shift * the field's ambient,
    // both clamped to 1.0 from above only.
    void ApplyParentTints(CliAsteroid* parent);

    // Every live slot gets MarkForRemoval(true) and is cleared. Called from
    // CliDynamicAsteroid::ParseINI and CliAsteroid::ApplyDetail.
    void ReleaseSlots();

    // The per-frame spawn / recycle / fade of the slots around a point ahead of
    // the camera. Called from CliAsteroid::Update.
    void Update(CSpaceCamera* cam, float dt, Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr);

    // The draw: the mesh copy into a locked vertex buffer, then every visible
    // slot with its alpha, the field's ambient pass run once (*ambientDone). Called from the
    // per-field tick.
    void Draw(CSpaceCamera* cam, unsigned char* ambientDone, CliAsteroid* field);

    // A new DynamicAsteroid gameobj for this manager: created from the
    // archetype, init'ed in the active system, collisions off, PostCreateInit, into the ObjDB.
    // Called from CliDynamicAsteroid::Update.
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
    static_assert(offsetof(CliDynamicAsteroid, InvDetailScale) == 0xE4, "Dyn InvDetailScale +0xE4");
};

// Called from the [Asteroids] arm of the system INI load.
bool CliAsteroidCreateAndLoad(char const* fieldINIRel, char const* zoneNickname);
// StarSys tick: with ASTEROIDS on, CliAsteroid::Update on every field. camera is the active
// CSpaceCamera.
void CliAsteroidUpdateFields(CSpaceCamera* camera, float dt);
// Every registered field destroyed and freed, then the list emptied. Called
// from the StarSys system unload.
void CliAsteroidDestroyAll();
// Each of the three floats not below 1.0 (NaN included) becomes 1.0; nothing
// is clamped from below. Used for the dynamic asteroid tints and the billboard centre colour.
void CliAsteroidClampColorToOne(float* rgb);
// out = a * b per component; returns out.
ColorRGB* CliAsteroidMulColor(ColorRGB* out, float const* a, float const* b);
// The vertex source descriptor over stride-0x2c XYZ | NORMAL | DIFFUSE | TEX2 vertices. Used by
// the field mesh merge and the dynamic asteroid parse.
void CliAsteroidFillVertexSource(RpVertexSrcDesc* desc, void* verts, unsigned short vertCount);
// CliAsteroid.cpp's 3DMathEngine, acquired on first use.
struct CI3DMathEngine;
CI3DMathEngine* CliAsteroidMathEngine();
// Asteroids perf option: the detail setting stored, the active camera's cut flag raised, then
// CliAsteroid::ApplyDetail on every field.
void CliAsteroidApplyGlobalDetail(float detail);
// The number of registered fields.
unsigned CliAsteroidRegistryCount();

// g_RsAsteroidOpaque: LIGHTING on, SPECULARENABLE off, ALPHABLENDENABLE off (the opaque
// asteroid draw state). g_RsAsteroidBlend: the same with ALPHABLENDENABLE on, SRCBLEND
// SRCALPHA, DESTBLEND INVSRCALPHA. {state, value} pairs ending in 0, read by the field's near
// draw and the dynamic asteroid draw.
extern unsigned const g_RsAsteroidOpaque[7];
extern unsigned const g_RsAsteroidBlend[11];

typedef void (*CliAsteroidVisitFn)(CliAsteroid* field, void* ctx);
// Walk of the field registry.
void CliAsteroidForEach(CliAsteroidVisitFn fn, void* ctx);

// Per-frame walk of the field registry, gated on ASTEROIDS: per field the billboards, the
// near-field cube mesh draw and the dynamic asteroids.
void CliAsteroidTickFields(CSpaceCamera* cam);
