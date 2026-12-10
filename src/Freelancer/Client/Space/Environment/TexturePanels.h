// The planetary ring (TexturePanels, an IPlanetRing): a ring of textured segments around a
// planet, loaded from a system's [TexturePanels] section and drawn in pieces.
//
// Load creates NebulaClouds objects and links them into the ring's clouds list; DrawPanels and
// the nebula draw both draw those clouds.
//
// Retail: freelancer.exe, Client\Space\PlanetRing.cpp (PlanetaryRings::PlanetRing).

#pragma once

#include "NebulaEffect.h"
#include "Common/Universe.h"
#include "Common/Graphics/ShapeDB.h"

#include <cstddef>

// Piece record, eight per ring, built by Load: a run of ring segments plus the bounding sphere
// of their vertices.
struct TexturePanelPiece
{
    int FirstSegment; // the previous piece's LastSegment (0 for piece 0)
    int LastSegment;  // int(1e-4f + (p + 1) * m_NumSegments / m_PieceCount)
    Vector Center;  // (bbox max + bbox min) * 0.5, returned by GetPiece
    float Radius;     // |bbox max - Center|, returned by GetPieceFloat
};

struct TexturePanelsListNode
{
    TexturePanelsListNode* Next;
    TexturePanelsListNode* Prev;
    NebulaClouds* Clouds;
};

// Retail IPlanetRing : Universe::IZoneImmersion (single primary base).
class IPlanetRing : public Universe::IZoneImmersion
{
public:
    virtual void Load(char const* iniPath, char const* nickname) = 0;
    virtual void Clear() = 0;
    virtual void Update(ICamera* camera, float dt) = 0;
    virtual void DrawPiece(ICamera* camera, int pieceIndex) = 0;
    virtual void DrawPanels(CSpaceCamera* camera) = 0;
    virtual int GetPieceCount() = 0;
    virtual Vector const* GetPiece(int index) = 0;
    virtual float GetPieceFloat(int index) = 0;
    virtual float GetVisibility() = 0;
    virtual Universe::IZone const* GetZone() = 0;
    virtual double GetZonePos(float* out3) = 0;
    virtual void ApplyDetail(float detail) = 0;
    virtual ~IPlanetRing();
};

// The planetary ring (PlanetaryRings::PlanetRing in the original).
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
    Vector const* GetPiece(int index) override;
    float GetPieceFloat(int index) override;
    float GetVisibility() override;
    Universe::IZone const* GetZone() override;
    double GetZonePos(float* out3) override;
    void ApplyDetail(float detail) override;
    ~CTexturePanels() override;

private:
    ShapeDB m_Shapes;                     // destroyed automatically on constructor failure
    unsigned char m_ShapePadding[0x18 - sizeof(ShapeDB)];
    Universe::IZone const* m_Zone;          // Load: Universe::GetZone(system id, nickname)
    int m_NumSegments;                      // default 0x20
    float m_ThicknessEdge;                  // Exterior thickness_edge= (ctor 0.1)
    float m_InnerEdge;
    float m_OuterEdge;
    float m_TransitionDist;
    int m_MeshVertexCount;                          // ring mesh vertex count, 2 * m_NumSegments (Load)
    Vector* m_MeshBuffer;                   // ring mesh, m_MeshVertexCount world-space points; freed on Clear
    int m_PieceCount;                       // Load sets 8; GetPiece bounds
    TexturePanelPiece* m_Pieces;
    float m_ColorR;
    float m_ColorG;
    float m_ColorB;
    float m_Opacity;
    TexShape const* m_Shape;               // Exterior shape=
    TexShape const* m_DetailShape;         // detail_shape=
    float m_DetailTileU;                    // detail_tile[0] (ctor default 10.0)
    int m_DetailTileV;                      // int(detail_tile[1]) (ctor default 2)
    unsigned char m_TreeFlag;               // allocator byte of the clouds list
    TexturePanelsListNode* m_ListSentinel;
    int m_ListCount;
    float m_Visibility;                     // written by Update from GetImmersion
    unsigned char m_Loaded;

private:
    // Bind the ring's textures and states; 0 without a shape.
    int SetupPipeline();
    // A clouds node at the tail of the clouds list (inlined in Load).
    void PushCloudsNode(NebulaClouds* clouds);
    // The list erase Clear and the destructor run: every node after sentinel unlinked and
    // freed, m_ListCount stepped down per node. No null test.
    void UnlinkAndDeleteList(TexturePanelsListNode* sentinel);
};

static_assert(sizeof(ShapeDB) < 0x18, "ShapeDB leaves room for reserved owner bytes");

CTexturePanels* TexturePanelsCreate();

// Destroy all TexturePanels in the global Create list.
void TexturePanelsDestroyAll();

// Node of the global TexturePanels instance list (TexturePanelsCreate links every new instance
// at the tail).
struct TexturePanelsGlobalNode
{
    TexturePanelsGlobalNode* Next;
    TexturePanelsGlobalNode* Prev;
    CTexturePanels* Panels;
};

// The original hands out the list root and its callers read the sentinel node from it. This
// returns that sentinel.
TexturePanelsGlobalNode* TexturePanelsListSentinel();

// The StarSys tick's walk: Update(camera, dt) on every live TexturePanels.
void TexturePanelsUpdateAll(ICamera* camera, float dt);

// Store the panels detail, then ApplyDetail on every live TexturePanels.
void TexturePanelsApplyDetailAll(float detail);

// DrawPanels(camera) on every live TexturePanels (space draw pass).
void TexturePanelsDrawAll(CSpaceCamera* camera);

