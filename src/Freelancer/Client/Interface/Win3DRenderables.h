// The helpers Win3DDrawAll calls around its draw loop (Win3D.cpp).
//
// Retail: freelancer.exe, Win3D draw helpers.

#pragma once

class Vector;
class Vector;
struct IRPVertexBuffer;
struct IRPIndexBuffer;
struct IRPDraw;

// One vertex of the immediate batchers: position and diffuse (D3DFVF_XYZ | D3DFVF_DIFFUSE),
// 0x10 bytes.
struct ImmedVertex
{
    float x;             // +0x00
    float y;             // +0x04
    float z;             // +0x08
    unsigned long Color; // +0x0c
};

// The immediate line batchers g_ImmedBatchA (the wire controls' lines, drawn through the
// Win3D camera's perspective) and g_ImmedBatchB (the HUD's 2D lines, drawn through the
// camera's ortho box). Both start dirty.
struct ImmedBatcher
{
private:
    IRPVertexBuffer* m_VB;
    IRPIndexBuffer* m_IB;
    IRPDraw* m_Draw;
    ImmedVertex* m_VertBase;      // 0xc00 vertices
    unsigned short* m_IndexBase;   // 0x1800 indices
    ImmedVertex* m_VertCursor;
    unsigned short* m_IndexCursor;
    int m_VertCount;
    int m_IndexCount;
    unsigned char m_Dirty;         // set by every flush; Win3DImmedBatchReset rewinds on it
    unsigned char m_Ortho;        // flush through the ortho box instead of the perspective

public:
    // The static initial state: everything null or zero, m_Dirty raised.
    constexpr ImmedBatcher()
        : m_VB(nullptr), m_IB(nullptr), m_Draw(nullptr), m_VertBase(nullptr), m_IndexBase(nullptr),
          m_VertCursor(nullptr), m_IndexCursor(nullptr), m_VertCount(0), m_IndexCount(0), m_Dirty(1),
          m_Ortho(0)
    {
    }

    bool IsDirty() const { return m_Dirty != 0; }
    void SetOrtho(unsigned char value) { m_Ortho = value; }
    // m_Dirty cleared, both counts zeroed and both cursors back at the array starts.
    void Rewind();

    // One thick line a -> b: both batchers are flushed and rewound first when 12 more indices
    // or 8 more vertices would not fit, then eight vertices (a and b in color, each also pushed
    // width to either side along the perpendicular in edgeColor) and twelve indices.
    void AddLine(Vector const* a, Vector const* b, unsigned long color, unsigned long edgeColor,
                 float width);

    // m_Dirty raised, then the queued lines drawn through the Win3D
    // camera (or its ortho box when m_Ortho is set).
    void Flush();
    // The vertex and index arrays allocated, the counts zeroed and
    // the missing pipeline interfaces queried.
    void Create();
    // The arrays freed and the interfaces released.
    void Destroy();
};

extern ImmedBatcher g_ImmedBatchA;
extern ImmedBatcher g_ImmedBatchB;

// Create both batchers, then B's m_Ortho = 1.
void Win3DImmedBatchCreateAll();
void Win3DImmedBatchDestroyAll();

// Reset both immediate batchers whose dirty byte is set.
void Win3DImmedBatchReset();

// Flush A, then B.
void Win3DImmedBatchFlushAll();

// ImmedBatcher::AddLine on B. Callers: CHUDTargetableObjects' bracket
// drawer and lead-marker cross.
void Win3DImmedDrawLine(Vector const* a, Vector const* b, unsigned long color,
                        unsigned long edgeColor, float width);

// 2D overlay prep and the font-atlas screen-quad flush.
void UIOverlayPrepPipeline();

// Tip Draw and other overlay callers: flush and reset the immediate batchers,
// flush the montage buttons (NNMontageFlushButtons), make sure ButtonMontage.ini is loaded
// (ButtonMontageEnsure), then the UI overlay prep.
void Win3DFlushBeforeOverlayDraw();

// Defined in Win3DRenderables.cpp; no code writes or reads it.
extern int g_DrawCallCount;
