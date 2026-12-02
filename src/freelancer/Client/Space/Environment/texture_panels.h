// The planetary ring (retail TexturePanels, IPlanetRing : Universe::IZoneImmersion, vtable
// PTR_LAB_005db1b4, 14 slots): a ring of textured segments around a planet, loaded from a
// system's [TexturePanels] section and drawn in pieces.
//
// Load creates NebulaClouds objects and links them at +0x68; DrawPanels and the Nebula slot
// both draw those clouds.
//
// Retail: freelancer.exe, class PlanetaryRings::PlanetRing (sizeof 0x78, 0050a040..0050bfa0).

#pragma once

// Not m_StarGlow (that is m_StarSphere, PTR_FUN_005db658). Load creates the NebulaClouds (0x12c)
// with FUN_00550180 / FUN_00550240; DrawPanels and the Nebula slot at 005091a0 both call
// FUN_00551500 on them.

#include "Space/Environment/nebula.h"
#include "common_universe.h"
#include "Common/Graphics/texture_shapes.h"

#include <cstddef>

// Piece record, stride 0x18, eight per ring, built by Load (LAB_0050a240):
// a run of ring segments plus the bounding sphere of their vertices.
struct TexturePanelPiece
{
    int firstSegment; // +0x00  the previous piece's lastSegment (0 for piece 0)
    int lastSegment;  // +0x04  ftol(1e-4f + (P + 1) * m_NumSegments / PieceCount)
    Vector center;  // +0x08  (bbox max + bbox min) * 0.5 -- slot 7 GetPiece
    float radius;     // +0x14  |bbox max - Center| -- slot 8 GetPieceFloat
};
static_assert(sizeof(TexturePanelPiece) == 0x18, "planet ring piece record 0x18");

struct TexturePanelsListNode
{
    TexturePanelsListNode* next; // +0x00
    TexturePanelsListNode* prev; // +0x04
    NebulaClouds* clouds;        // +0x08
};

// Retail IPlanetRing : Universe::IZoneImmersion (single primary base).
class IPlanetRing : public Universe::IZoneImmersion
{
public:
    virtual void Load(char const* iniPath, char const* nickname) = 0; // +0x04
    virtual void Clear() = 0;                                      // +0x08
    virtual void Update(ICamera* camera, float dt) = 0;                // +0x0c
    virtual void DrawPiece(ICamera* camera, int pieceIndex) = 0;       // +0x10
    virtual void DrawPanels(CSpaceCamera* camera) = 0;                  // +0x14
    virtual int GetPieceCount() = 0;                               // +0x18
    virtual float const* GetPiece(int index) = 0;                   // +0x1c
    virtual float GetPieceFloat(int index) = 0;                     // +0x20
    virtual float GetVisibility() = 0;                             // +0x24
    virtual Universe::IZone const* GetZone() = 0;                   // +0x28
    virtual double GetZonePos(float* out3) = 0;                     // +0x2c
    virtual void ApplyDetail(float detail) = 0;                    // +0x30
    virtual ~IPlanetRing();                                       // +0x34
};

// PlanetaryRings::PlanetRing; retail sizeof 0x78.
struct CTexturePanels : IPlanetRing
{
    CTexturePanels();
    double GetImmersion(Vector const& point) const override;
    void Load(char const* iniPath, char const* nickname) override;
    void Clear() override;
    void Update(ICamera* camera, float dt) override;
    void DrawPiece(ICamera* camera, int pieceIndex) override;
    void DrawPanels(CSpaceCamera* camera) override;
    int GetPieceCount() override;
    float const* GetPiece(int index) override;
    float GetPieceFloat(int index) override;
    float GetVisibility() override;
    Universe::IZone const* GetZone() override;
    double GetZonePos(float* out3) override;
    void ApplyDetail(float detail) override;
    ~CTexturePanels() override;

    ShapeDB m_Shapes;                     // +0x04, destroyed automatically on constructor failure
    unsigned char m_ShapePadding[0x18 - sizeof(ShapeDB)];
    Universe::IZone const* m_Zone;          // +0x1c  Load: Universe::get_zone(sysId, nickname)
    int m_NumSegments;                      // +0x20  default 0x20
    float m_ThicknessEdge;                  // +0x24  Exterior thickness_edge= (ctor 0.1)
    float m_InnerEdge;                      // +0x28
    float m_OuterEdge;                      // +0x2c
    float m_TransitionDist;                 // +0x30  150.0
    int m_MeshVertexCount;                          // +0x34  ring mesh vertex count, 2 * m_NumSegments (Load)
    void* m_MeshBuffer;                     // +0x38  ring mesh, m_MeshVertexCount world-space XYZ; freed on Clear
    int m_PieceCount;                       // +0x3c  Load sets 8; GetPiece bounds
    TexturePanelPiece* m_Pieces;           // +0x40  stride 0x18
    float m_ColorR;                         // +0x44
    float m_ColorG;                         // +0x48
    float m_ColorB;                         // +0x4c
    float m_Opacity;                        // +0x50  1.0
    TexShape const* m_Shape;               // +0x54  Exterior shape=
    TexShape const* m_DetailShape;         // +0x58  detail_shape=
    float m_DetailTileU;                    // +0x5c  detail_tile[0] (ctor default 10.0)
    int m_DetailTileV;                      // +0x60  ftol(detail_tile[1]) (ctor default 2)
    unsigned char m_TreeFlag;               // +0x64  allocator byte of the +0x68 list
    unsigned char Pad65[3];
    TexturePanelsListNode* m_ListSentinel; // +0x68
    int m_ListCount;                        // +0x6c
    float m_Visibility;                     // +0x70  written by Update via slot0
    unsigned char m_Loaded;                // +0x74
    unsigned char Pad75[3];

private:
    // FUN_0050b2d0 -- bind the ring's textures and states; 0 without a shape.
    int SetupPipeline();
    // A clouds node at the tail of the +0x68 list (inlined in Load, LAB_0050a240).
    void PushCloudsNode(NebulaClouds* clouds);
};

static_assert(sizeof(ShapeDB) < 0x18, "ShapeDB leaves room for reserved owner bytes");
static_assert(sizeof(CTexturePanels) == 0x78, "TexturePanels 0x78");
static_assert(offsetof(CTexturePanels, m_Shapes) == 0x04, "ShapeDB +0x04");
static_assert(offsetof(CTexturePanels, m_Zone) == 0x1c, "Zone +0x1c");
static_assert(offsetof(CTexturePanels, m_Shape) == 0x54, "Shape +0x54");
static_assert(offsetof(CTexturePanels, m_ListSentinel) == 0x68, "list +0x68");
static_assert(offsetof(CTexturePanels, m_Loaded) == 0x74, "bLoaded +0x74");

CTexturePanels* TexturePanelsCreate(); // FUN_0050bfa0

// FUN_0050c040 — destroy all TexturePanels in the global Create list.
void TexturePanelsDestroyAll();

// Node of the global TexturePanels instance list DAT_0067505c (FUN_0050bfa0 links every new
// instance at the tail).
struct TexturePanelsGlobalNode
{
    TexturePanelsGlobalNode* next;
    TexturePanelsGlobalNode* prev;
    CTexturePanels* panels;
};

// FUN_00509f20 hands out &DAT_0067505c; its callers read the root's +4, the sentinel node.
// This returns that sentinel.
TexturePanelsGlobalNode* TexturePanelsListSentinel();

// The StarSys tick's walk (FUN_00554eb0 via FUN_00509f20 = &DAT_0067505c): slot 3 update
// (camera, dt) on every live TexturePanels.
void TexturePanelsUpdateAll(ICamera* camera, float dt);

// FUN_00509f60 — DAT_00613324 = Detail, then slot 12 ApplyDetail on every live TexturePanels.
void TexturePanelsApplyDetailAll(float detail);

// FUN_00509f30 — slot 5 DrawPanels(camera) on every live TexturePanels (space draw pass).
void TexturePanelsDrawAll(CSpaceCamera* camera);

