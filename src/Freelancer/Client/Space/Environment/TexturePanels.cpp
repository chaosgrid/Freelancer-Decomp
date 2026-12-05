// Implementation of the planetary ring (TexturePanels): loading the [TexturePanels] ring from a
// system ini, the ring mesh and pieces, the per-frame update, and drawing the pieces and the
// panels.
//
// The classes are described in TexturePanels.h. The cloud objects it links are declared in
// Space/Environment/NebulaEffect.h and defined in NebulaClouds.cpp.
//
// Retail: freelancer.exe, Client\Space\PlanetRing.cpp (PlanetRing, 0050a040..0050bfa0).

#include "TexturePanels.h"
#include "NebulaEffectInternal.h"
#include "Port/BitCast.h"

#include "DALib/DALib.h"
#include "AsteroidBillboardBatch.h" // BillboardVertexCursor ({pointer, stride}, dtor FUN_00552b20)
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Space/Effects/EffectVertexBatch.h" // EffectVertexBatch::Destroy (FUN_0046e9c0), the atexit LAB_0050a020
#include "Common/Graphics/EngineLight.h"
#include "Common/ClientMath.h"
#include "Common/Graphics/PartCache.h"    // FvfTexcoordBlockBytes (FUN_004061a0)
#include "Core/PerfOptions.h"
#include "Render/PixelFormat.h"  // PixelFormatFromD3D / PixelFormatGetDesc (FUN_005b7010 / 005b7030)
#include "Render/RenderPipeline.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Space/Cameras/SpaceCamera.h"            // CSpaceCamera::m_Cut
#include "StarSys.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    float const COLOR_SCALE = 1.0f / 255.0f; // DAT_005c7f68 = 0x3b808081
    float const ZERO = 0.0f;                // DAT_005c7474

    // DAT_00675060 / DAT_00675064 — global TexturePanels instance list (Create).
    TexturePanelsGlobalNode g_PanelsListSentinel = {&g_PanelsListSentinel, &g_PanelsListSentinel,
                                                     nullptr};
    int g_PanelsListCount = 0;

    // DAT_00613324 — the panels detail level FUN_00509f60 stores (.data initial 1.0f).
    float g_PanelsDetail = 1.0f;

    // FUN_00554e90 — StarSys active-system id thunk (DAT_00679954).
    unsigned QueryActiveSystemIDStarSys()
    {
        return StarSysGetActiveSystemID();
    }

    // The {state, value} tables below are retail's .rdata, terminator included.
    // DAT_005db0d8 -- RS: LIGHTING (0x89) 0, SPECULARENABLE (0x1d) 0, ALPHABLENDENABLE (0x1b) 1,
    // SRCBLEND (0x13) SRCALPHA, DESTBLEND (0x14) INVSRCALPHA.
    unsigned long const g_RsPanelBoth[] = {D3DRS_LIGHTING, 0, D3DRS_SPECULARENABLE, 0,
                                          D3DRS_ALPHABLENDENABLE, 1,
                                          D3DRS_SRCBLEND, D3DBLEND_SRCALPHA,
                                          D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    // DAT_005db108 stage0 / DAT_005db140 stage1 / DAT_005db178 stage2 -- TSS COLOROP, COLORARG1,
    // COLORARG2, ALPHAOP, ALPHAARG1, ALPHAARG2.
    unsigned long const g_TssStage0[] = {D3DTSS_COLOROP, D3DTOP_MODULATE,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_DIFFUSE,
                                        D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    unsigned long const g_TssStage1[] = {D3DTSS_COLOROP, D3DTOP_MODULATE2X,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_CURRENT,
                                        D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    unsigned long const g_TssStage2[] = {D3DTSS_COLOROP, D3DTOP_DISABLE,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_CURRENT,
                                        D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    // DAT_00675018 — TexturePanels piece vertex batcher (embedded object, not a pointer).
    struct PanelVert20
    {
        float x, y, z;           // +0
        unsigned char b, g, r, a; // +0xc
        float u, v;              // +0x10
        float u1, v1;            // +0x18
    };
    static_assert(sizeof(PanelVert20) == 0x20, "panel batcher vert 0x20");

    // FUN_00405840's object: a render-state saver built in place; the destructor FUN_00405840
    // puts Old back.
    struct RenderStateRestorer
    {
        explicit RenderStateRestorer(int inState);
        // FUN_00405840
        ~RenderStateRestorer() noexcept(false);

        IRenderPipeline* pipeline; // +0
        int state;                   // +4
        int old;                     // +8
    };

    RenderStateRestorer::RenderStateRestorer(int inState)
    {
        pipeline = DALib::g_Pipeline;
        state = inState;
        pipeline->GetRenderState((D3DRENDERSTATETYPE)inState, &old);
    }

    // FUN_00405840.
    RenderStateRestorer::~RenderStateRestorer() noexcept(false)
    {
        pipeline->SetRenderState((D3DRENDERSTATETYPE)state, old);
    }

    struct PanelVertexBatcher
    {
        unsigned long m_PrimitiveType; // +0x00  ctor 1, DrawPiece writes 5 (triangle strip)
        PanelVert20* m_Verts;       // +0x04
        int m_VertCount;             // +0x08
        unsigned long m_Fvf;         // +0x0c  ctor 0x242 (XYZ|DIFFUSE|TEX2, 0x20-byte vertex)
        unsigned short* m_Indices;   // +0x10
        int m_IndexCount;            // +0x14
        // +0x18 DAT_00675030: the pipeline the batch draws through, AddRef'd while held
        // (DrawPiece swaps it in and releases it).
        IRenderPipeline* m_Pipeline;
        int m_VertGrow;              // +0x1c
        unsigned m_VertCap;          // +0x20
        unsigned m_IndexCap;         // +0x24
        unsigned char m_CloseLoop;  // +0x28  the flush repeats vertex 0 at the end
        unsigned char m_StripMode;  // +0x29  quads as one strip (PushVert's joining copies)
        int m_QuadCounter;           // +0x2c
        // DrawPiece stores the ring colour * 255 here; PushVert writes it as a D3DCOLOR (BGRA).
        unsigned char m_ColorR;      // +0x30
        unsigned char m_ColorG;      // +0x31
        unsigned char m_ColorB;      // +0x32
        unsigned char m_ColorA;      // +0x33
        float m_StageU;              // +0x34
        float m_StageV;              // +0x38
        float m_StageU1;             // +0x3c
        float m_StageV1;             // +0x40

        // FUN_0050c190 -- reset counters and ensure index capacity for one more slot.
        void Reset();
        // FUN_0050bb60 -- push one XYZ vertex from staging color/UV.
        void PushVert(float x, float y, float z);

    private:
        // FUN_0050c120 -- grow vertex buffer when m_VertCount >= m_VertCap.
        void GrowVerts();
    };

    // Static initializer LAB_00509f90: FUN_00509fb0(this = DAT_00675018, 0, 0x80). Retail then
    // registers LAB_0050a020 with atexit -- g_PanelBatcherAtExit below.
    PanelVertexBatcher g_PanelBatcher = {
        1u, nullptr, 0, 0x242u, nullptr, 0, nullptr, 0x80, 0u, 0u, 0, 0, 0,
        0xffu, 0xffu, 0xffu, 0xffu, 0.0f, 0.0f, 0.0f, 0.0f};

    // The destructor retail runs on this batch is the effect batch's FUN_0046e9c0 (one body for
    // both under /OPT:ICF): it touches only +0x04, +0x10 and +0x18, which sit at the same offsets
    // in both port types.
    static_assert(offsetof(PanelVertexBatcher, m_Verts) == offsetof(EffectVertexBatch, m_Vertices),
                  "FUN_0046e9c0 frees +0x04");
    static_assert(offsetof(PanelVertexBatcher, m_Indices) == offsetof(EffectVertexBatch, m_Indices),
                  "FUN_0046e9c0 frees +0x10");
    static_assert(offsetof(PanelVertexBatcher, m_Pipeline) == offsetof(EffectVertexBatch, m_Pipeline),
                  "FUN_0046e9c0 releases +0x18");

    // DAT_00675010 -- LAB_0050a020's once-flag.
    unsigned char g_PanelBatcherDtorOnce = 0;

    // LAB_0050a020 (the atexit entry), once-guarded by DAT_00675010. A file-scope object's
    // destructor is the port's atexit registration, as for the effect batch.
    struct PanelBatcherAtExit
    {
        ~PanelBatcherAtExit()
        {
            if ((g_PanelBatcherDtorOnce & 1) != 0)
                return;
            g_PanelBatcherDtorOnce = (unsigned char)(g_PanelBatcherDtorOnce | 1u);
            (reinterpret_cast<EffectVertexBatch*>(&g_PanelBatcher))->Destroy();
        }
    };

    PanelBatcherAtExit g_PanelBatcherAtExit;

    // FUN_0050c120 — grow vertex buffer when m_VertCount >= m_VertCap.
    void PanelVertexBatcher::GrowVerts()
    {
        if (m_VertCap > (unsigned)m_VertCount)
            return;
        int const grow = m_VertGrow;
        unsigned const newCap = m_VertCap + (unsigned)grow;
        PanelVert20* const neu =
            static_cast<PanelVert20*>(operator new(newCap * sizeof(PanelVert20)));
        if (neu == nullptr)
            return;
        if (m_Verts != nullptr)
        {
            memcpy(neu, m_Verts, m_VertCap * sizeof(PanelVert20));
            operator delete(m_Verts);
        }
        m_Verts = neu;
        m_VertCap = newCap;
    }

    // FUN_0050c190 — reset counters and ensure index capacity for one more slot.
    void PanelVertexBatcher::Reset()
    {
        m_VertCount = 0;
        m_StripMode = 0;
        m_CloseLoop = 0;
        m_QuadCounter = 0;
        m_IndexCount = 0;
        GrowVerts();
        if (m_IndexCap >= (unsigned)m_IndexCount + 1)
            return;

        int const grow = m_VertGrow * 3;
        unsigned const newCap = m_IndexCap + (unsigned)grow;
        unsigned short* const neu =
            static_cast<unsigned short*>(operator new(newCap * sizeof(unsigned short)));
        if (neu == nullptr)
            return;

        if (m_Indices != nullptr)
        {
            memcpy(neu, m_Indices, m_IndexCap * sizeof(unsigned short));
            operator delete(m_Indices);
        }
        m_Indices = neu;
        m_IndexCap = newCap;
    }

    // FUN_0050bb60 — push one XYZ vertex from staging color/UV.
    void PanelVertexBatcher::PushVert(float x, float y, float z)
    {
        if (m_StripMode != 0)
        {
            if ((m_QuadCounter & 3) == 3)
            {
                m_VertCount += 2;
                GrowVerts();
                int const c = m_VertCount;
                m_Verts[c - 2] = m_Verts[c - 5];
                m_Verts[c - 1] = m_Verts[c - 3];
            }
            m_QuadCounter += 1;
        }
        PanelVert20* const v = &m_Verts[m_VertCount];
        v->b = m_ColorB;
        v->g = m_ColorG;
        v->r = m_ColorR;
        v->a = m_ColorA;
        v->u = m_StageU;
        v->v = m_StageV;
        v->u1 = m_StageU1;
        v->v1 = m_StageV1;
        v->x = x;
        v->y = y;
        v->z = z;
        m_VertCount += 1;
        GrowVerts();
    }

    // FUN_0050bb20 (cdecl: pipeline, stage, table). Neither the pipeline nor the table is tested.
    void PipelineApplyTssPairTable(IRenderPipeline* pipe, unsigned long stage,
                                   unsigned long const* table)
    {
        unsigned long const* cursor = table;
        unsigned long state = cursor[0];
        while (state != 0)
        {
            pipe->SetTextureStageState((int)stage, (int)state,
                                       (int)cursor[1]);
            state = cursor[2];
            cursor += 2;
        }
    }

} // namespace

// The colour sum the original computes with Vector::operator+= (FUN_004d7270, thiscall,
// RET 4) on a colour it holds as a Vector; the port holds it as float[3]. Retail's operand
// order.
float* Vec3AddInPlace(float* color, float const* other)
{
    color[0] = other[0] + color[0];
    color[1] = other[1] + color[1];
    color[2] = other[2] + color[2];
    return color;
}

// FUN_0050b2d0 (__thiscall) -- bind the ring's textures and states. Only the two-texture
// path runs VerifyState (result dropped). FUN_00425640 returns null for a reference that
// holds no record, so the handles need no separate test.
int CTexturePanels::SetupPipeline()
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (m_DetailShape != nullptr && m_Shape != nullptr)
    {
        pipe->SetTextureStageTexture(0, m_Shape->GetGPUHandle(0));
        pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        pipe->SetTextureStageTexture(1, m_DetailShape->GetGPUHandle(0));
        pipe->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
        PipelineApplyTssTable(pipe, 0, g_TssStage0);
        PipelineApplyTssTable(pipe, 1, g_TssStage1);
        PipelineApplyTssTable(pipe, 2, g_TssStage2);
        PipelineApplyRsTable(pipe, g_RsPanelBoth);
        pipe->VerifyState();
        return 1;
    }
    if (m_Shape == nullptr)
        return 0;

    pipe->SetTextureStageTexture(0, m_Shape->GetGPUHandle(0));
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    PipelineApplyTssTable(pipe, 0, g_TssStage0);
    PipelineApplyTssTable(pipe, 1, g_TssStage2);
    PipelineApplyRsTable(pipe, g_RsPanelBoth);
    return 1;
}

// Helpers local to this file.
namespace
{

    // The list erase FUN_0050b170 and FUN_0050a170 (FUN_00516f70 per node) run. No null test.
    void ListUnlinkAndDelete(TexturePanelsListNode* sentinel, CTexturePanels* owner)
    {
        TexturePanelsListNode* node = sentinel->next;
        while (node != sentinel)
        {
            TexturePanelsListNode* const next = node->next;
            node->prev->next = node->next;
            node->next->prev = node->prev;
            operator delete(node);
            owner->m_ListCount -= 1;
            node = next;
        }
    }

} // namespace

void CTexturePanels::PushCloudsNode(NebulaClouds* clouds)
{
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    TexturePanelsListNode* const node =
        static_cast<TexturePanelsListNode*>(operator new(sizeof(TexturePanelsListNode)));
    node->clouds = clouds;
    node->next = sentinel;
    node->prev = sentinel->prev;
    sentinel->prev->next = node;
    sentinel->prev = node;
    m_ListCount += 1;
}

// Helpers local to this file.
namespace
{

    // Camera vt+0x0c -> world position. The slot is __stdcall with `this` on the stack, as in
    // SpaceCamera.h.
    void CameraReadPos(ICamera* camera, Vector* out3)
    {
        const Vector* const pos = camera->GetPosition();
        *out3 = *pos;
    }
} // namespace

// -------------------------------------------------------------------- FUN_0050a040

CTexturePanels::CTexturePanels()
{
    // FUN_0050a040 (thiscall). No test of `this` (FUN_0050bfa0 constructs only a non-null
    // block). The memset only covers what retail leaves as it was (the padding and the
    // allocator byte at +0x64, which retail copies from an uninitialised stack byte); every
    // field is stored below as retail stores it.
    memset(m_ShapePadding, 0, sizeof(m_ShapePadding));
    memset(&m_Zone, 0, sizeof(CTexturePanels) - offsetof(CTexturePanels, m_Zone));
    // List sentinel 0xc (Next/Prev self).
    TexturePanelsListNode* const sentinel =
        static_cast<TexturePanelsListNode*>(operator new(sizeof(TexturePanelsListNode)));
    sentinel->next = sentinel;
    sentinel->prev = sentinel;
    sentinel->clouds = nullptr;
    m_ListSentinel = sentinel;
    m_ListCount = 0;
    m_ThicknessEdge = 0.1f;
    m_InnerEdge = 0.1f;
    m_OuterEdge = 0.1f;
    m_Loaded = 0;
    m_Zone = nullptr;
    m_Visibility = 0.0f;
    m_MeshBuffer = nullptr;
    m_PieceCount = 0;
    m_Pieces = nullptr;
    m_MeshVertexCount = 0;
    m_NumSegments = 0x20;
    m_TransitionDist = 150.0f;
    m_DetailTileU = 10.0f;
    m_DetailTileV = 2;
    m_ColorR = 1.0f;
    m_ColorG = 1.0f;
    m_ColorB = 1.0f;
    m_Opacity = 1.0f;
    m_Shape = nullptr;
    m_DetailShape = nullptr;
}

// -------------------------------------------------------------------- FUN_0050a120

IPlanetRing::~IPlanetRing()
{
}

// -------------------------------------------------------------------- FUN_0050b170

void CTexturePanels::Clear()
{
    if (m_Loaded == 0)
        return;

    // FUN_005501e0 per clouds object; the node keeps its (now dangling) pointer until the
    // erase below.
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    for (TexturePanelsListNode* n = sentinel->next; n != sentinel; n = n->next)
    {
        if (n->clouds != nullptr)
        {
            n->clouds->ReleaseBits();
            operator delete(n->clouds);
        }
    }
    ListUnlinkAndDelete(sentinel, this);

    // Retail quirk: the ring mesh and the pieces are freed but neither pointer is cleared, and
    // their counts keep their values. Clear runs from Load (which reassigns all four unless
    // the zone is missing) and from the destructor.
    operator delete(m_MeshBuffer);
    operator delete(m_Pieces);

    m_Shapes.Clear(); // FUN_00425a20

    m_Zone = nullptr;
    m_Loaded = 0;
}

// -------------------------------------------------------------------- FUN_0050a170 / 0050a150

CTexturePanels::~CTexturePanels()
{
    // FUN_0050a170 (thiscall): no test of `this` or of the sentinel.
    CTexturePanels::Clear(); // direct call during destruction
    ListUnlinkAndDelete(m_ListSentinel, this);
    operator delete(m_ListSentinel);
    m_ListSentinel = nullptr;
    m_ListCount = 0;
}

// -------------------------------------------------------------------- FUN_0050bfa0

CTexturePanels* TexturePanelsCreate()
{
    // FUN_0050bfa0: the node is appended even when new(0x78) failed.
    CTexturePanels* panels = new CTexturePanels;

    TexturePanelsGlobalNode* const node =
        static_cast<TexturePanelsGlobalNode*>(operator new(sizeof(TexturePanelsGlobalNode)));
    node->panels = panels;
    node->next = &g_PanelsListSentinel;
    node->prev = g_PanelsListSentinel.prev;
    g_PanelsListSentinel.prev->next = node;
    g_PanelsListSentinel.prev = node;
    g_PanelsListCount += 1;
    return panels;
}

// The walk inlined in the StarSys tick FUN_00554eb0. Update forwards the dt as FUN_00550d40's
// SECOND argument.
void TexturePanelsUpdateAll(ICamera* camera, float dt)
{
    for (TexturePanelsGlobalNode* n = g_PanelsListSentinel.next; n != &g_PanelsListSentinel;
         n = n->next)
        n->panels->Update(camera, dt);
}

// FUN_00509f60 — store the panels detail (DAT_00613324) and hand it to slot 12 (+0x30) of
// every live TexturePanels. Caller: the Nebula perf option FUN_00509b80.
void TexturePanelsApplyDetailAll(float detail)
{
    g_PanelsDetail = detail;
    for (TexturePanelsGlobalNode* n = g_PanelsListSentinel.next; n != &g_PanelsListSentinel;
         n = n->next)
        n->panels->ApplyDetail(g_PanelsDetail);
}

// FUN_00509f30 — slot 5 (+0x14, DrawPanels) with the camera on every live TexturePanels.
// Caller: the space draw pass FUN_0051f950, between bucket 0 and FUN_00520170.
void TexturePanelsDrawAll(CSpaceCamera* camera)
{
    for (TexturePanelsGlobalNode* n = g_PanelsListSentinel.next; n != &g_PanelsListSentinel;
         n = n->next)
        n->panels->DrawPanels(camera);
}

// FUN_00509f20 (&DAT_0067505c) followed by the callers' read of +4.
TexturePanelsGlobalNode* TexturePanelsListSentinel()
{
    return &g_PanelsListSentinel;
}

// FUN_0050c040.
void TexturePanelsDestroyAll()
{
    for (TexturePanelsGlobalNode* n = g_PanelsListSentinel.next; n != &g_PanelsListSentinel;
         n = n->next)
    {
        if (n->panels != nullptr)
            delete n->panels;
    }
    TexturePanelsGlobalNode* n = g_PanelsListSentinel.next;
    while (n != &g_PanelsListSentinel)
    {
        TexturePanelsGlobalNode* const next = n->next;
        n->prev->next = n->next;
        n->next->prev = n->prev;
        operator delete(n);
        g_PanelsListCount -= 1;
        n = next;
    }
}

// -------------------------------------------------------------------- slot10 FUN_00504870

Universe::IZone const* CTexturePanels::GetZone()
{
    return m_Zone;
}

// -------------------------------------------------------------------- slot9 LAB_0050bf30

float CTexturePanels::GetVisibility()
{
    return m_Visibility;
}

// -------------------------------------------------------------------- slot6 LAB_0050bcd0

int CTexturePanels::GetPieceCount()
{
    return m_PieceCount;
}

// Constants local to this file.
namespace
{
    char const g_PlanetRingCppPath[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\PlanetRing.cpp"; // 005db2e4
    char const g_PieceOutOfRange[] = "piece num specified in plantary ring is out of range";   // 005db318
    char const g_ShapeNotFoundForRings[] =
        "%s(%d) : *** ERROR: shape \"%s\" not found for planet rings"; // 005db2a8
} // namespace

// -------------------------------------------------------------------- slot7 LAB_0050bce0

float const* CTexturePanels::GetPiece(int index)
{
    // Signed compare: a negative index is not caught.
    if (index < m_PieceCount)
        return &m_Pieces[index].center.x;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PlanetRingCppPath, 0x279, g_PieceOutOfRange);
    return nullptr;
}

// -------------------------------------------------------------------- slot8 LAB_0050bd20

float CTexturePanels::GetPieceFloat(int index)
{
    // Same bounds test.
    if (index < m_PieceCount)
        return m_Pieces[index].radius;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PlanetRingCppPath, 0x284, g_PieceOutOfRange);
    return ZERO;
}

// -------------------------------------------------------------------- slot11 FUN_0050bf40

double CTexturePanels::GetZonePos(float* out3)
{
    // FUN_0050bf40 (thiscall, RET 4): the radius is left on the FPU. Nothing is tested.
    Vector const& pos = m_Zone->GetPos();
    out3[0] = pos.x;
    out3[1] = pos.y;
    out3[2] = pos.z;
    return (double)m_Zone->GetRadius();
}

// -------------------------------------------------------------------- slot12 LAB_0050bf70

void CTexturePanels::ApplyDetail(float detail)
{
    // LAB_0050bf70 (thiscall, RET 4): FUN_005524a0 per clouds object. Nothing is tested.
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    for (TexturePanelsListNode* n = sentinel->next; n != sentinel; n = n->next)
        n->clouds->ApplyDetail(detail);
}

// Helpers local to this file.
namespace
{
    CI3DMathEngine* AcquirePanelsMath()
    {
        // DAT_00675074 — same lazy 3DMathEngine as Nebula (FUN_005b73e0).
        static CI3DMathEngine* gPanelsMath = nullptr;
        if (gPanelsMath == nullptr)
            gPanelsMath = Acquire3DMathEngine();
        return gPanelsMath;
    }

    // The zone's vt+0x0c transform (orientation, then position), as retail reads it.
    void ZoneToTransform(Universe::IZone const& zone, Transform& out)
    {
        static_assert(sizeof(Transform) == sizeof(Transform), "Transform matches Transform");
        out = zone.GetTransform();
    }
} // namespace

// -------------------------------------------------------------------- slot0 LAB_0050bd70

double CTexturePanels::GetImmersion(Vector const& point) const
{
    // LAB_0050bd70 (thiscall, RET 4: camera position). The result is left on the FPU. Nothing
    // is tested. The zone's size is fetched three times, once per component.
    float const outerRadius = m_Zone->GetSize().x;
    float const innerRadius = m_Zone->GetSize().y;
    float const halfHeight = m_Zone->GetSize().z;
    // The squares are stored as floats.
    float const outerSq = (float)((double)outerRadius * outerRadius);
    float const innerSq = (float)((double)innerRadius * innerRadius);
    double const outerPlus = (double)outerRadius + m_TransitionDist;
    float const softOuterSq = (float)(outerPlus * outerPlus);
    double const innerMinus = (double)innerRadius - m_TransitionDist;
    float const softInnerSq = (float)(innerMinus * innerMinus);

    Transform zoneXf;
    ZoneToTransform(*m_Zone, zoneXf);
    Vector local;
    AcquirePanelsMath()->InverseTransform(local, zoneXf,
                                          point);

    // The height factor (double 1.0 DAT_005c89b8); unordered compares take the ramp and the
    // early 0.
    double const absY = std::fabs((double)local.y);
    float factor = 1.0f;
    if (!(absY < (double)halfHeight))
    {
        // FST keeps the unrounded value on the FPU; FCOMP tests that one.
        double const factorExt =
            1.0 - (absY - halfHeight) / (double)m_TransitionDist;
        factor = (float)factorExt;
        if (!(factorExt > 0.0))
            return 0.0 * (double)factor;
    }

    // r^2 is compared unrounded against the soft outer square, then as the stored float.
    double const radialSq = (double)local.x * local.x +
                            (double)local.z * local.z;
    double const radialSqF = (double)(float)radialSq;
    if (radialSq > (double)softOuterSq)
        return 0.0 * (double)factor;

    if (radialSqF > (double)outerSq)
        return ((double)softOuterSq - radialSqF) /
               ((double)softOuterSq - outerSq) * factor;

    if (radialSqF > (double)innerSq)
        return 1.0 * (double)factor;

    if (radialSqF > (double)softInnerSq)
        return (radialSqF - softInnerSq) /
               ((double)innerSq - softInnerSq) * factor;
    return 0.0 * (double)factor;
}

// -------------------------------------------------------------------- slot3 LAB_0050b210

void CTexturePanels::Update(ICamera* camera, float dt)
{
    // LAB_0050b210.
    Vector camPos;
    CameraReadPos(camera, &camPos);

    // Retail computes the zone-local camera position and, outside the zone, the surface point
    // -- both into the same local, which nothing reads afterwards. Slot 0 below gets the
    // camera's WORLD position.
    {
        Vector camV;
        camV = camPos;
        Transform zoneXf;
        ZoneToTransform(*m_Zone, zoneXf);
        Vector local;
        AcquirePanelsMath()->InverseTransform(local, zoneXf, camV);
        if (!m_Zone->InZone(camV, 0.0f))
        {
            Vector const surface = m_Zone->GetSurfacePoint(camV);
            (void)surface;
        }
    }

    m_Visibility = (float)GetImmersion(camPos);

    // FUN_00550d40 per clouds object.
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    for (TexturePanelsListNode* n = sentinel->next; n != sentinel; n = n->next)
        n->clouds->Update(camera, dt, m_Visibility, nullptr);
}

// -------------------------------------------------------------------- slot4 LAB_0050b510

void CTexturePanels::DrawPiece(ICamera* camera, int pieceIndex)
{
    // LAB_0050b510 (__thiscall, RET 8).
    if (m_Loaded == 0)
        return;
    if (pieceIndex < 0)
        return;
    if (pieceIndex >= m_PieceCount)
        return;

    // Three FUN_00405840 savers.
    RenderStateRestorer save16(0x16);
    save16.pipeline->SetRenderState((D3DRENDERSTATETYPE)save16.state, 1);
    RenderStateRestorer save0e(0xe);
    save0e.pipeline->SetRenderState((D3DRENDERSTATETYPE)save0e.state, 0);
    RenderStateRestorer save17(0x17);
    save17.pipeline->SetRenderState((D3DRENDERSTATETYPE)save17.state, 4);

    // FUN_004223d0 (its argument is never read), then FUN_00422410.
    Win3DSetTextureFilterLinear(nullptr);
    Win3DSetTextureFilterPoint();

    // The zone-local camera position goes into a scratch the loop overwrites before anything
    // reads it.
    Transform zoneXf;
    ZoneToTransform(*m_Zone, zoneXf);
    Vector const camPos = *camera->GetPosition();
    Vector scratch;
    AcquirePanelsMath()->InverseTransform(scratch, zoneXf, camPos);

    // FUN_004215b0, then FUN_00422690(camera, &matrix).
    Transform world;
    TransformSetIdentity(world);
    Win3DBindModelview(camera, &world);

    // Zero skips straight to the restorers.
    if (SetupPipeline() == 0)
        return;

    TexturePanelPiece const* const piece = &m_Pieces[pieceIndex];
    int const first = piece->firstSegment;
    int const last = piece->lastSegment;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (g_PanelBatcher.m_Pipeline != nullptr)
    {
        g_PanelBatcher.m_Pipeline->Release();
        g_PanelBatcher.m_Pipeline = nullptr;
    }
    if (pipe != nullptr)
    {
        g_PanelBatcher.m_Pipeline = pipe;
        pipe->AddRef();
    }

    // Primitive 5 (triangle strip).
    g_PanelBatcher.Reset();
    g_PanelBatcher.m_PrimitiveType = 5;
    g_PanelBatcher.m_CloseLoop = 0;
    g_PanelBatcher.m_StripMode = 0;
    // Double 255.0 (.rdata 0x005c89c0), truncated, low byte kept. No clamp.
    double const k255 = 255.0;
    g_PanelBatcher.m_ColorR = (unsigned char)(int)(m_ColorR * k255);
    g_PanelBatcher.m_ColorG = (unsigned char)(int)(m_ColorG * k255);
    g_PanelBatcher.m_ColorB = (unsigned char)(int)(m_ColorB * k255);
    g_PanelBatcher.m_ColorA = (unsigned char)(int)(m_Opacity * k255);

    // 2*I indexes the ring mesh, wrapped by ONE subtraction each.
    int twice = first * 2;
    for (int i = first; i <= last; ++i)
    {
        int const meshCount = m_MeshVertexCount;
        int indexA = twice;
        if (indexA >= meshCount)
            indexA -= meshCount;
        int indexB = twice + 1;
        if (indexB >= meshCount)
            indexB -= meshCount;
        float const* const mesh = static_cast<float const*>(m_MeshBuffer);
        float const* const a = mesh + indexA * 3;
        float const* const b = mesh + indexB * 3;
        float const ax = a[0];
        float const ay = a[1];
        float const az = a[2];
        float const bx = b[0];
        float const by = b[1];
        float const bz = b[2];

        // Odd segments take the shape's right edge and the integer detail_tile V, even
        // ones the left edge and 0.
        TexShape const* const shape = this->m_Shape;
        float const u = ((i & 1) != 0) ? shape->m_U1 : shape->m_U0;
        int const detailUInt = ((i & 1) != 0) ? m_DetailTileV : 0;
        float const detailU = (float)detailUInt;

        // Vertex a (FUN_0050bb60 inlined here).
        g_PanelBatcher.m_StageV = shape->m_V0;
        g_PanelBatcher.m_StageU = u;
        g_PanelBatcher.m_StageV1 = 0.0f;
        g_PanelBatcher.m_StageU1 = detailU;
        g_PanelBatcher.PushVert(ax, ay, az);

        // Vertex b: detail V = detail_tile U.
        g_PanelBatcher.m_StageV = shape->m_V1;
        g_PanelBatcher.m_StageU = u;
        g_PanelBatcher.m_StageV1 = m_DetailTileU;
        g_PanelBatcher.m_StageU1 = detailU;
        g_PanelBatcher.PushVert(bx, by, bz);

        twice += 2;
    }

    // Flush. With bCloseLoop set vertex 0 is copied past the end (no grow). The held pipeline
    // is released either way.
    int count = g_PanelBatcher.m_VertCount;
    if (count != 0)
    {
        if (g_PanelBatcher.m_CloseLoop != 0)
        {
            g_PanelBatcher.m_Verts[count] = g_PanelBatcher.m_Verts[0];
            count += 1;
            g_PanelBatcher.m_VertCount = count;
        }
        if (g_PanelBatcher.m_Pipeline != nullptr)
        {
            g_PanelBatcher.m_Pipeline->DrawPrimitive(g_PanelBatcher.m_PrimitiveType,
                                                   (unsigned int)g_PanelBatcher.m_Fvf,
                                                   g_PanelBatcher.m_Verts,
                                                   (unsigned int)count, nullptr);
        }
    }
    if (g_PanelBatcher.m_Pipeline != nullptr)
    {
        g_PanelBatcher.m_Pipeline->Release();
        g_PanelBatcher.m_Pipeline = nullptr;
    }

    // With a detail shape, stage 1 goes back to DAT_005db178.
    if (m_DetailShape != nullptr)
        PipelineApplyTssPairTable(DALib::g_Pipeline, 1, g_TssStage2);

    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
}

// -------------------------------------------------------------------- slot5 LAB_0050bc90

// LAB_0050bc90 (__thiscall, RET 4). No null tests on `this`, the list or a node's clouds.
void CTexturePanels::DrawPanels(CSpaceCamera* camera)
{
    if (m_Loaded == 0)
        return;
    if (!(m_Visibility > ZERO))
        return;
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    for (TexturePanelsListNode* n = sentinel->next; n != sentinel; n = n->next)
        n->clouds->DrawClouds(camera, nullptr);
}

// -------------------------------------------------------------------- slot1 LAB_0050a240

void CTexturePanels::Load(char const* iniPath,
                                       char const* nickname)
{
    // LAB_0050a240.
    if (m_Loaded != 0)
        Clear();

    // GetShape's result is dropped. Retail dereferences the zone here with no null test.
    m_Zone = Universe::GetZone(QueryActiveSystemIDStarSys(), nickname);
    m_Zone->GetShape();

    // Colour and detail_tile keep whatever they held.
    m_OuterEdge = 0.1f;
    m_InnerEdge = 0.1f;
    m_ThicknessEdge = 0.1f;
    m_Opacity = 1.0f;
    m_Shape = nullptr;
    m_DetailShape = nullptr;
    m_NumSegments = 0x20;
    m_TransitionDist = 150.0f;

    // A failed open or an empty file skips the parse but NOT the rest.
    INIReader reader;
    char fullPath[0x104];
    GetFileSysPath(fullPath, iniPath, DALib::g_Data);
    if (reader.Open(fullPath, false) && reader.ReadHeader())
    {
        do
        {
            if (reader.IsHeader("TexturePanels"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                    {
                        // FUN_00425b30 with no base filesystem.
                        char const* full = GetFullFilename(reader.GetValueString());
                        m_Shapes.Load(full, nullptr);
                    }
                }
            }
            else if (reader.IsHeader("Exterior"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("color"))
                    {
                        m_ColorR = reader.GetValueFloat(0) * COLOR_SCALE;
                        m_ColorG = reader.GetValueFloat(1) * COLOR_SCALE;
                        m_ColorB = reader.GetValueFloat(2) * COLOR_SCALE;
                    }
                    else if (reader.IsValue("shape"))
                    {
                        // The inlined ShapeDB.h find warns on a miss too.
                        m_Shape = m_Shapes.Find(reader.GetValueString());
                        if (m_Shape == nullptr)
                            g_Fdump(FDUMP_ERROR, g_ShapeNotFoundForRings, g_PlanetRingCppPath, 0x108,
                                  reader.GetValueString());
                    }
                    else if (reader.IsValue("detail_shape"))
                    {
                        // Zeroed before the find.
                        m_DetailShape = nullptr;
                        m_DetailShape =
                            m_Shapes.Find(reader.GetValueString());
                        if (m_DetailShape == nullptr)
                            g_Fdump(FDUMP_ERROR, g_ShapeNotFoundForRings, g_PlanetRingCppPath, 0x10f,
                                  reader.GetValueString());
                    }
                    else if (reader.IsValue("detail_tile"))
                    {
                        m_DetailTileU = reader.GetValueFloat(0);
                        m_DetailTileV = (int)reader.GetValueFloat(1); // ftol
                    }
                    else if (reader.IsValue("opacity"))
                        m_Opacity = reader.GetValueFloat(0);
                    else if (reader.IsValue("thickness_edge"))
                        m_ThicknessEdge = reader.GetValueFloat(0);
                    else if (reader.IsValue("inner_edge"))
                        m_InnerEdge = reader.GetValueFloat(0);
                    else if (reader.IsValue("outer_edge"))
                        m_OuterEdge = reader.GetValueFloat(0);
                    else if (reader.IsValue("num_segments"))
                        m_NumSegments = (int)reader.GetValueFloat(0); // ftol
                    else if (reader.IsValue("transition_dist"))
                        m_TransitionDist = reader.GetValueFloat(0);
                }
            }
            else if (reader.IsHeader("Clouds"))
            {
                // FUN_00550180 / FUN_00550240 against the ring's own ShapeDB; owner at +0xc4.
                NebulaClouds* const clouds =
                    static_cast<NebulaClouds*>(operator new(sizeof(NebulaClouds)));
                clouds->Construct();
                clouds->ParseINI(reader, &m_Shapes);
                clouds->m_Owner = this;
                clouds->m_FullVisibility = 0.5f;   // 0x3f000000
                clouds->m_BudgetVisibility = 0.9f; // 0x3f666666
                clouds->m_AcceptVisibility = 1.1f; // 0x3f8ccccd
                PushCloudsNode(clouds);
            }
        } while (reader.ReadHeader());
    }

    // The ring counts as loaded from here on, zone or not.
    m_Loaded = 1;
    if (m_Zone == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PlanetRingCppPath, 0x135,
              "planet ring must have zone");
        return;
    }

    // GetSize three times -- x and y kept, the third result dropped.
    float const sizeX = m_Zone->GetSize().x;
    float const sizeY = m_Zone->GetSize().y;
    m_Zone->GetSize();

    // DAT_005c97f8 is the double of the float 2pi. Neither buffer is cleared.
    double const TWO_PI = 6.2831854820251465; // DAT_005c97f8
    float const angleStep = (float)(TWO_PI / (double)m_NumSegments);
    m_MeshVertexCount = m_NumSegments * 2;
    m_MeshBuffer = operator new((size_t)(m_NumSegments * 2 * 3) * 4);
    m_PieceCount = 8;
    m_Pieces = static_cast<TexturePanelPiece*>(operator new(0xc0));

    Transform zoneXf;
    ZoneToTransform(*m_Zone, zoneXf);

    // Segment I puts the ring's two edges at mesh vertices 2I and 2I+1 (the wrap is never taken
    // for I < m_NumSegments). The products are taken in extended precision off FSIN / FCOS and
    // stored as floats; the angle accumulates in a float.
    float* const mesh = static_cast<float*>(m_MeshBuffer);
    float angle = 0.0f;
    int twice = 0;
    for (int segment = 0; segment < m_NumSegments; ++segment)
    {
        double const sinValue = sin((double)angle);
        double const cosValue = cos((double)angle);
        int outerIndex = twice;
        if (outerIndex >= m_MeshVertexCount)
            outerIndex -= m_MeshVertexCount;
        int innerIndex = twice + 1;
        if (innerIndex >= m_MeshVertexCount)
            innerIndex -= m_MeshVertexCount;

        // Retail's operand order.
        Vector localY;
        localY.x = (float)(sinValue * sizeY);
        localY.y = 0.0f;
        localY.z = (float)(sizeY * cosValue);
        Vector localX;
        localX.x = (float)(sinValue * sizeX);
        localX.y = 0.0f;
        localX.z = (float)(cosValue * sizeX);

        Vector world;
        AcquirePanelsMath()->TransformXform(world, zoneXf, localX);
        mesh[outerIndex * 3 + 0] = world.x;
        mesh[outerIndex * 3 + 1] = world.y;
        mesh[outerIndex * 3 + 2] = world.z;
        AcquirePanelsMath()->TransformXform(world, zoneXf, localY);
        mesh[innerIndex * 3 + 0] = world.x;
        mesh[innerIndex * 3 + 1] = world.y;
        mesh[innerIndex * 3 + 2] = world.z;

        angle = (float)((double)angle + angleStep);
        twice += 2;
    }

    // The pieces: the running end stays on the FPU. Each piece gets the bounding box of mesh
    // vertices 2*First .. 2*Last+1.
    float const span = (float)((double)m_NumSegments /
                                          (double)m_PieceCount);
    float const LAST_BIAS = 9.99999975e-05f; // DAT_005db098 (float 1e-4)
    double end = 0.0;                         // DAT_005c7474
    int prevLast = 0;
    // The box lives across pieces: a piece with First > Last reuses the previous one.
    float minX = 0.0f;
    float minY = 0.0f;
    float minZ = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
    float maxZ = 0.0f;
    for (int pieceIndex = 0; pieceIndex < m_PieceCount; ++pieceIndex)
    {
        TexturePanelPiece* const piece = &m_Pieces[pieceIndex];
        end += span;
        piece->firstSegment = prevLast;
        piece->lastSegment = (int)((double)LAST_BIAS + end); // ftol
        prevLast = piece->lastSegment;

        int const firstVertex = piece->firstSegment * 2;
        int const lastVertex = piece->lastSegment * 2 + 1;
        for (int vertex = firstVertex; vertex <= lastVertex; ++vertex)
        {
            int meshIndex = vertex;
            if (vertex >= m_MeshVertexCount)
                meshIndex = vertex - m_MeshVertexCount;
            float const x = mesh[meshIndex * 3 + 0];
            float const y = mesh[meshIndex * 3 + 1];
            float const z = mesh[meshIndex * 3 + 2];
            if (vertex == firstVertex)
            {
                maxX = x;
                minX = x;
                maxY = y;
                minY = y;
                maxZ = z;
                minZ = z;
            }
            // Per axis: a new minimum is not also tested as a maximum.
            if (x < minX)
                minX = x;
            else if (x > maxX)
                maxX = x;
            if (y < minY)
                minY = y;
            else if (y > maxY)
                maxY = y;
            if (z < minZ)
                minZ = z;
            else if (z > maxZ)
                maxZ = z;
        }

        // DAT_005c75e8 is the double 0.5.
        piece->center.x = (float)(((double)maxX + minX) * 0.5);
        piece->center.y = (float)(((double)maxY + minY) * 0.5);
        piece->center.z = (float)(((double)maxZ + minZ) * 0.5);
        double const dx = (double)maxX - piece->center.x;
        double const dy = (double)maxY - piece->center.y;
        double const dz = (double)maxZ - piece->center.z;
        piece->radius = (float)sqrt(dx * dx + dy * dy + dz * dz);
    }

    // The perf option with IDS 0x658 (high_detail_textures, FUN_005b3770) drops the detail
    // shape when its applied value is below 0.4f (DAT_005d9638) or unordered.
    PerfOption const* const highDetail = FindPerfOptionByIDs(IDS_TEXTURE_DETAIL);
    if (highDetail != nullptr && !(highDetail->applied >= 0.4f))
        m_DetailShape = nullptr;

    // A shape whose frame-0 handle (FUN_00425640) the pipeline rejects is dropped.
    if (m_Shape != nullptr &&
        DALib::g_Pipeline->IsTexture(m_Shape->GetGPUHandle(0)) != 0)
        m_Shape = nullptr;
    if (m_DetailShape != nullptr &&
        DALib::g_Pipeline->IsTexture(m_DetailShape->GetGPUHandle(0)) != 0)
        m_DetailShape = nullptr;

    // A VerifyState failure drops the detail shape and tries again, a second failure drops the
    // shape. Without a detail shape (from the start or dropped) the opacity is halved.
    if (m_Shape == nullptr && m_DetailShape == nullptr)
        return;

    SetupPipeline();
    if (DALib::g_Pipeline->VerifyState() < 0 && m_DetailShape != nullptr)
    {
        m_DetailShape = nullptr;
        SetupPipeline();
        if (DALib::g_Pipeline->VerifyState() < 0)
            m_Shape = nullptr;
    }
    if (m_DetailShape == nullptr)
        m_Opacity = (float)((double)m_Opacity * 0.5);
}
