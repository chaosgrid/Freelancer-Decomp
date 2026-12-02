// The client's IMEFocus: the DrawRect and DrawTextW overrides that draw the IME composition and
// candidate UI, and creation and release of the singleton. Declared in client_ime_focus.h.
//
// Retail: freelancer.exe, the client's IMEFocus vftable.

#include "Interface/client_ime_focus.h"
#include "Interface/fl_ime_input_box.h"

#include "Common/Fonts/font_atlas.h"
#include "Common/Fonts/font_imp.h"
#include "Common/Fonts/font_string.h"
#include "Core/globals.h"
#include "Common/Graphics/screen_quad_state.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_renderables.h"   // IMEFocusDrawPass

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

#include <cstring>
#include <new>

namespace
{
    IFont* g_ConfirmPlayerFont = nullptr; // DAT_0067a4a0
    // DAT_0067a4a4.
    CClientIMEFocus* g_ClientIMEFocus = nullptr;
    // DAT_0067a480 / DAT_0067a484 -- set by static initializers LAB_00563ad0 / LAB_00563ab0.
    unsigned long g_IMEBackgroundKey = DACOM_CRC::GetCRC32("IMEbkground");
    unsigned long g_IMETextKey = DACOM_CRC::GetCRC32("IMEtext");

    // FUN_00417790 (cdecl) -- swaps DAT_00616670; no null test on OutPrev.
    void SwapFontAtlasMaterialKey(unsigned* outPrev, unsigned newKey)
    {
        unsigned const prev = FontAtlasMaterialKey();
        FontAtlasSetMaterialKey(newKey);
        *outPrev = prev;
    }

    // DrawTextW's AARRGGBB -> the byte order FontAtlasSetDrawColor takes.
    unsigned PackDrawColorBytes(unsigned color)
    {
        unsigned char bytes[4];
        bytes[0] = (unsigned char)((color >> 16) & 0xff);
        bytes[1] = (unsigned char)((color >> 8) & 0xff);
        bytes[2] = (unsigned char)(color & 0xff);
        bytes[3] = (unsigned char)((color >> 24) & 0xff);
        unsigned packed = 0;
        packed |= (unsigned)bytes[0];
        packed |= (unsigned)bytes[1] << 8;
        packed |= (unsigned)bytes[2] << 16;
        packed |= (unsigned)bytes[3] << 24;
        return packed;
    }
}

IFont* ClientConfirmPlayerFont()
{
    if (g_ConfirmPlayerFont == nullptr)
        g_ConfirmPlayerFont = FindMenuFontImp("ConfirmPlayerText");
    return g_ConfirmPlayerFont;
}

unsigned long ClientIMEBackgroundKey()
{
    return g_IMEBackgroundKey;
}

unsigned long ClientIMETextKey()
{
    return g_IMETextKey;
}

void ClientIMESwapFontMaterialKey(unsigned* outPrev, unsigned newKey)
{
    SwapFontAtlasMaterialKey(outPrev, newKey);
}

void IMEFocusDrawPass()
{
    // FUN_00563af0 (cdecl). Sole caller: the tail of Win3D's draw-all.
    IMEFocus* const focus = IMEFocus::GetSingleton();
    if (focus == nullptr)
        return;
    if (focus->NumInputBoxes() == 0)
        return;

    // Retail's glMatrixMode(0x1701) here is an empty stub.
    Win3DPushProjection();
    Win3DSetOrtho2D();

    int savedStage0Type10 = 0;
    int savedStage0Type11 = 0;
    DALib::g_Pipeline->GetTextureStageState(0, D3DTSS_MAGFILTER, &savedStage0Type10);
    DALib::g_Pipeline->GetTextureStageState(0, D3DTSS_MINFILTER, &savedStage0Type11);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);

    ScreenQuadRenderStateSaver const saverA(DALib::g_Pipeline, 0x17, 8);
    ScreenQuadRenderStateSaver const saverB(DALib::g_Pipeline, 0xe, 0);

    Win3DDisable(WIN3D_CULL_FACE);

    focus->Draw(nullptr);

    ScreenQuadFlush(DALib::g_Pipeline, g_IMEBackgroundKey);
    ScreenQuadFlush(DALib::g_Pipeline, g_IMETextKey);

    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, savedStage0Type10);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, savedStage0Type11);

    Win3DEnable(WIN3D_CULL_FACE);

    // The savers restore 0xe, then 0x17, after the projection pop.
    Win3DPopProjection();
}

CClientIMEFocus::CClientIMEFocus(HWND hwnd)
    : IMEFocus(hwnd)
    , m_ConfirmText(nullptr)
{
    // Inlined into FUN_00564060. Retail tests neither the new object nor the font.
    m_ConfirmText = new CFontStringChild();
    m_ConfirmText->BindFont(ClientConfirmPlayerFont());
    m_ConfirmText->SetShadow(0);
}

CClientIMEFocus::~CClientIMEFocus()
{
    // FUN_00564170.
    if (m_ConfirmText != nullptr)
    {
        m_ConfirmText->Release();
        m_ConfirmText = nullptr;
    }
}

void CClientIMEFocus::DrawRect(int x1, int y1, int x2, int y2, DWORD color)
{
    // LAB_00563e70 (RET 0x14; `this` is not read). The focused box is an FLImeInputBox; the x
    // extents move left by the width of its composition string (+0x9c).
    IMEInputBox* box = GetFocus();
    CFontStringChild* sizeProbe = static_cast<CFLIMEInputBox*>(box)->m_CompositionString;
    int sizeWH[2];
    sizeProbe->GetSize(sizeWH);
    int const left = x1 - sizeWH[0];
    int const right = x2 - sizeWH[0];

    ScreenQuadSetMaterialKey(g_IMEBackgroundKey);

    float fx0 = (float)left;
    float fy0 = (float)y1;
    float fx1 = (float)right;
    float fy1 = (float)y2;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;

    // Both spans are computed before the x clip.
    float const spanX = (float)((double)fx1 - fx0 + 1.0);
    float const spanY = (float)((double)fy1 - fy0 + 1.0);
    if (ScreenQuadClip1D(&fx0, &fx1, &u0, &u1, 0.0f,
                         (float)((int)g_RenderSurfaceWidth - 1),
                         spanX) == 0)
        return;
    if (ScreenQuadClip1D(&fy0, &fy1, &v0, &v1, 0.0f,
                         (float)((int)g_RenderSurfaceHeight - 1),
                         spanY) == 0)
        return;

    ScreenQuadBeginBatchFrame(g_ScreenQuadDefaultFrame, 0, true);
    ScreenQuadRecord record;
    record.x0 = fx0;
    record.y0 = fy0;
    record.x1 = fx1;
    record.y1 = fy1;
    record.depthA = 1.0f;
    record.depthB = 1.0f;
    record.u0 = u0;
    record.v0 = v0;
    record.u1 = u1;
    record.v1 = v1;
    record.colorBits = color;
    ScreenQuadAppendRecord(record);
}

void CClientIMEFocus::DrawTextW(const wchar_t* text, unsigned color, void* layout,
                               unsigned count)
{
    // LAB_00563cf0 -- a triangle fan over the 0x20-byte layout entries, then the text centred on
    // the first entry.
    float* const entries = static_cast<float*>(layout);

    Win3DBegin(WIN3D_TRIANGLE_FAN);
    Win3DVertex3f(entries[0], entries[1], 0.0f);

    if (count > 1)
    {
        unsigned char* const base = static_cast<unsigned char*>(layout);
        for (unsigned index = 1; index < count; ++index)
        {
            unsigned char* const entry = base + (index << 5);
            // The entry's AARRGGBB dword at +0x10: R (+0x12), G (+0x11), B (+0x10).
            Win3DColor3Ub(entry[0x12], entry[0x11], entry[0x10]);

            float* const cur = reinterpret_cast<float*>(entry);
            Win3DVertex3f(cur[0], cur[1], 0.0f);

            unsigned nextIdx = (index == count - 1) ? 1u : (index + 1);
            float* const next = reinterpret_cast<float*>(base + (nextIdx << 5));
            Win3DVertex3f(next[0], next[1], 0.0f);
        }
    }

    Win3DEnd();

    unsigned prevMat = 0;
    SwapFontAtlasMaterialKey(&prevMat, (unsigned)g_IMETextKey);

    int posX = (int)entries[0];
    int posY = (int)entries[1];
    FontAtlasSetDrawColor(PackDrawColorBytes(color));

    m_ConfirmText->SetText(text);
    int sizeWH[2];
    m_ConfirmText->GetSize(sizeWH);

    // Retail converts the origin as unsigned, so a negative result becomes a large positive
    // float. Paint reads only x and y.
    unsigned const originXBits =
        (unsigned)posX - ((unsigned)sizeWH[0] >> 1);
    unsigned const originYBits =
        (unsigned)posY - ((unsigned)sizeWH[1] >> 1);
    FontStringDrawOrigin origin;
    origin.m_X = (float)(double)originXBits;
    origin.m_Y = (float)(double)originYBits;
    origin.m_Scale = 0.0f;
    m_ConfirmText->Paint(&origin, 0.0f, 0.0f);

    unsigned discard = 0;
    SwapFontAtlasMaterialKey(&discard, prevMat);
}

IMEFocus* EnsureClientIMEFocus()
{
    // On a failed load the current singleton is returned. The handle is never freed (the exe
    // also imports the DLL).
    if (LoadLibraryA("ImeUi.dll") == nullptr)
        return g_ClientIMEFocus;

    CClientIMEFocus* focus = new CClientIMEFocus(g_Client.window);
    // Stored before the check.
    g_ClientIMEFocus = focus;

    // IMEFocus byte +0x17.
    if (!focus->IsIMEAvailable())
    {
        delete focus;
        g_ClientIMEFocus = nullptr;
        return nullptr;
    }
    return focus;
}

void ReleaseClientIMEFocus()
{
    // FUN_005641d0.
    if (g_ClientIMEFocus != nullptr)
        delete g_ClientIMEFocus;
    g_ClientIMEFocus = nullptr;
}
