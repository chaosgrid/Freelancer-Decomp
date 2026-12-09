// The client's IMEFocus: the DrawRect and DrawTextW overrides that draw the IME composition and
// candidate UI, and creation and release of the singleton. Declared in ClientIMEFocus.h.
//
// Retail: freelancer.exe, the client's IMEFocus vftable.

#include "ClientIMEFocus.h"
#include "FLIMEInputBox.h"

#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Fonts/FontString.h"
#include "Core/Globals.h"
#include "Core/RenderMgr.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

#include <cstring>
#include <new>

// Helpers local to this file.
namespace
{
    IFont* g_ConfirmPlayerFont = nullptr;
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
} // namespace

// Retail: 0x0067a4a0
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

// Retail: 0x00417790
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

// Retail: 0x00564170
CClientIMEFocus::~CClientIMEFocus()
{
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
    CFontStringChild* sizeProbe = static_cast<CFLIMEInputBox*>(box)->GetCompositionString();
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

    ScreenQuadBeginBatchFrame(g_ScreenQuadDefaultFrame, SCREEN_QUAD_BLEND_OPAQUE, true);
    ScreenQuadRecord record;
    record.x0 = fx0;
    record.y0 = fy0;
    record.x1 = fx1;
    record.y1 = fy1;
    record.z = 1.0f;
    record.rhw = 1.0f;
    record.u0 = u0;
    record.v0 = v0;
    record.u1 = u1;
    record.v1 = v1;
    record.ColorBits = color;
    ScreenQuadAppendRecord(record);
}

void CClientIMEFocus::DrawTextW(const wchar_t* text, unsigned color, IMEToolbarVertex* layout,
                               unsigned count)
{
    // LAB_00563cf0 -- a triangle fan over the layout entries, then the text centred on the
    // first entry.
    Win3DBegin(WIN3D_TRIANGLE_FAN);
    Win3DVertex3f(layout[0].x, layout[0].y, 0.0f);

    if (count > 1)
    {
        for (unsigned index = 1; index < count; ++index)
        {
            const IMEToolbarVertex* const entry = &layout[index];
            // The entry's AARRGGBB color, read byte by byte: R (byte 2), G (byte 1), B (byte 0).
            const unsigned char* const colorBytes = reinterpret_cast<const unsigned char*>(&entry->Color);
            Win3DColor3Ub(colorBytes[2], colorBytes[1], colorBytes[0]);

            Win3DVertex3f(entry->x, entry->y, 0.0f);

            unsigned nextIdx = (index == count - 1) ? 1u : (index + 1);
            const IMEToolbarVertex* const next = &layout[nextIdx];
            Win3DVertex3f(next->x, next->y, 0.0f);
        }
    }

    Win3DEnd();

    unsigned prevMat = 0;
    SwapFontAtlasMaterialKey(&prevMat, (unsigned)g_IMETextKey);

    int posX = (int)layout[0].x;
    int posY = (int)layout[0].y;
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
    origin.x = (float)(double)originXBits;
    origin.y = (float)(double)originYBits;
    origin.Scale = 0.0f;
    m_ConfirmText->Paint(&origin, 0.0f, 0.0f);

    unsigned discard = 0;
    SwapFontAtlasMaterialKey(&discard, prevMat);
}

// Retail: 0x00564060
IMEFocus* EnsureClientIMEFocus()
{
    // On a failed load the current singleton is returned. The handle is never freed (the exe
    // also imports the DLL).
    if (LoadLibraryA("ImeUi.dll") == nullptr)
        return g_ClientIMEFocus;

    CClientIMEFocus* focus = new CClientIMEFocus(g_Client.Window);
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

// Retail: 0x005641d0
void ReleaseClientIMEFocus()
{
    if (g_ClientIMEFocus != nullptr)
        delete g_ClientIMEFocus;
    g_ClientIMEFocus = nullptr;
}
