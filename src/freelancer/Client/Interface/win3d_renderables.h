// The helpers Win3DDrawAll calls around its draw loop (win3d.cpp).
//
// Retail: freelancer.exe, Win3D draw helpers (FUN_0059e300 and neighbours).

#pragma once

class Vector;
class Vector;
struct IRPVertexBuffer;
struct IRPIndexBuffer;
struct IRPDraw;

// One vertex of the immediate batchers: position and diffuse, FVF 0x42, 0x10 bytes.
struct ImmedVertex
{
    float x;             // +0x00
    float y;             // +0x04
    float z;             // +0x08
    unsigned long color; // +0x0c
};

// The immediate line batchers DAT_0067dd90 (A, the wire controls' lines, drawn through the
// Win3D camera's perspective) and DAT_0067dd68 (B, the HUD's 2D lines, drawn through the
// camera's ortho box). 0x28 bytes. The static initializers set Dirty 1.
struct ImmedBatcher
{
    IRPVertexBuffer* m_VB;         // +0x00  QI "1.11_IRPVertexBuffer"
    IRPIndexBuffer* m_IB;          // +0x04  QI "1.11_IRPIndexBuffer"
    IRPDraw* m_Draw;               // +0x08  QI "1.11_IRPDraw"
    ImmedVertex* m_VertBase;      // +0x0c  0xc00 vertices
    unsigned short* m_IndexBase;   // +0x10  0x1800 indices
    ImmedVertex* m_VertCursor;    // +0x14
    unsigned short* m_IndexCursor; // +0x18
    int m_VertCount;               // +0x1c
    int m_IndexCount;              // +0x20
    unsigned char m_Dirty;         // +0x24  set by every flush; Win3DImmedBatchReset rewinds on it
    unsigned char m_Ortho;        // +0x25  flush through the ortho box instead of the perspective
    unsigned char Pad26[2];

    // FUN_005a2a40 (thiscall on a batcher, RET 0x14) -- one thick line A -> B: both batchers are
    // flushed and rewound first when 12 more indices or 8 more vertices would not fit, then eight
    // vertices (A and B in Color, each also pushed Width to either side along the perpendicular in
    // EdgeColor) and twelve indices.
    void AddLine(Vector const* a, Vector const* b, unsigned long color, unsigned long edgeColor,
                 float width);

    // FUN_005a2ee0 (thiscall) -- Dirty raised, then the queued lines drawn through the Win3D
    // camera (or its ortho box when m_Ortho is set).
    void Flush();
    // FUN_005a2df0 (thiscall) -- the vertex and index arrays allocated, the counts zeroed and
    // the missing pipeline interfaces queried.
    void Create();
    // FUN_005a2e80 (thiscall) -- the arrays freed and the interfaces released.
    void Destroy();
};

extern ImmedBatcher g_ImmedBatchA; // DAT_0067dd90
extern ImmedBatcher g_ImmedBatchB; // DAT_0067dd68

// FUN_005a2970 -- create both batchers, then B's m_Ortho = 1.
void Win3DImmedBatchCreateAll();
// FUN_005a2990
void Win3DImmedBatchDestroyAll();

// FUN_005a29b0 -- reset both immediate batchers whose dirty byte is set.
void Win3DImmedBatchReset();

// FUN_005a2a20 -- flush A, then B.
void Win3DImmedBatchFlushAll();

// FUN_005a2940 (cdecl) -- ImmedBatcher::AddLine on B. Callers: HUD_Targetable_Objects' bracket
// drawer and lead-marker cross.
void Win3DImmedDrawLine(Vector const* a, Vector const* b, unsigned long color,
                        unsigned long edgeColor, float width);

// FUN_00559c10 -- ButtonMontage.ini loaded once.
void ButtonMontageEnsure();

// FUN_00559c20 -- flush the "buttons" material batch with RS 0x17 / 0xe saved around it.
void ButtonMontageFlushBatch();

// FUN_00417f10 -- 2D overlay prep and the font-atlas screen-quad flush.
void UIOverlayPrepPipeline();

// FUN_00563af0 -- IME focus overlay pass (defined in client_ime_focus.cpp): with a singleton that
// has input boxes, IMEFocus::Draw(0) under a 2D projection, point filtering, depth func ALWAYS /
// no depth write and no culling, then the "IMEbkground" and "IMEtext" screen-quad lists flushed.
void IMEFocusDrawPass();

// FUN_0045a9f0 -- Tip Draw and other overlay callers: flush and reset the immediate batchers,
// flush the montage buttons, make sure ButtonMontage.ini is loaded, then the UI overlay prep.
void Win3DFlushBeforeOverlayDraw();

// Defined in win3d_renderables.cpp; no code writes or reads it.
extern int g_DrawCallCount;
