// The rollover window and its factory: loading the rollover table, ticking the hold and grace
// times, mapping a hover through the table and showing it. See nn_rollover.h.
//
// Retail: freelancer.exe, class Rollover.

#include "NeuroNet/Controls/nn_rollover.h"

#include "Interface/cargo_bar_control.h" // ToolTipHoverSetCaption
#include "Core/client_state.h"
#include "common_ini.h"
#include "common_misc.h" // GetFileSysPath
#include "Common/Fonts/font_atlas.h"
#include "Common/Fonts/font_imp.h"
#include "Common/Fonts/font_string.h"
#include "Core/game_options.h"
#include "Common/Fonts/ids_strings.h"
#include "Common/mouse.h"
#include "NeuroNet/Missions/knowledge_map.h"
#include "NeuroNet/Controls/nn_text_scratch.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Core/perf_options.h"
#include "Space/space_letterbox.h"
#include "Interface/win3d_immediate.h"

#include <math.h>
#include <string.h>
#include <wchar.h>

namespace
{
    CNNRolloverControl* g_RolloverSingleton = nullptr; // DAT_00672288
    int g_RolloverCursorX = 0;                        // DAT_0067228c
    int g_RolloverCursorY = 0;                        // DAT_00672290

    // The applied value (+0x14) of "enable_rollover" against 0.999 (DAT_005c8b68, a double):
    // only a value below it bails (equal and unordered go on). No null test in retail.
    bool IsRolloverEnabled()
    {
        PerfOption const* const option = FindPerfOption("enable_rollover");
        return !((double)option->applied < 0.999);
    }

    // A record {Ids, Ids, empty caption} as FUN_004b62f0 / FUN_004b6440 build it on the stack
    // (0x004b6319): FUN_004963a0 inlined, then Ids = m_IDsAlt = the argument.
    void BuildIDsRecord(ToolTipHoverInfo* record, int ids)
    {
        record->Reset();
        record->m_IDs = ids;
        record->m_IDsAlt = ids;
    }
}

// WINFACTORY<Rollover> DAT_0067224c: static initializer LAB_004b6260 -> FUN_004b65c0(&DAT_0067224c,
// "Rollover") + atexit(LAB_004b6280 -> FUN_00579380).
CRolloverFactory g_RolloverFactory("Rollover");

CNNRolloverControl::CNNRolloverControl()
    : m_HoldSeconds(0.0f)
    , m_WasVisible(0)
    , m_HiddenGrace(0.0f)
    , m_CursorStillSeconds(0.0f)
    , m_AnchorXSpace(0.0f)
    , m_AnchorXIntro(0.0f)
{
    // Inlined into FUN_004b6630 (0x004b66cd). Retail leaves the anchor (+0x16c) unset until
    // Create; the port zeroes it.
    m_Entry.Reset();
    m_Anchor = {0.0f, 0.0f, 0.0f};
    InitRolloverDefaults();
}

CNNRolloverControl::~CNNRolloverControl()
{
    // FUN_004b5340; the members' own dtors run in retail's order (map, then the record).
    if (g_RolloverSingleton == this)
        g_RolloverSingleton = nullptr;
}

void CNNRolloverControl::InitRolloverDefaults()
{
    // FUN_004b4f10.
    m_DrawLayer = 10;                // +0x70
    m_HoldSeconds = 0.0f;            // +0x164
    m_HiddenGrace = 0.0f;            // +0x17c
    m_CursorStillSeconds = 0.0f;     // +0x180
    m_AnchorXSpace = -0.51f;         // +0x184 = 0xbf028f5c
    m_AnchorXIntro = 0.2f;           // +0x188 = 0x3e4ccccd
    m_WasVisible = 0;               // +0x178

    // TextWin::SetFont's body without the scale store.
    IFont* const font = FindMenuFontImp("Rollover");
    if (m_Text.m_FontIface != font)
    {
        m_Text.m_FontIface = font;
        for (unsigned index = 0;
             m_Text.m_ChildBegin != nullptr &&
             index < (unsigned)(m_Text.m_ChildEnd - m_Text.m_ChildBegin);
             ++index)
        {
            // vt+8 with +0x98 re-read, no null test.
            m_Text.m_ChildBegin[index].child->BindFont(m_Text.m_FontIface);
        }
        m_Text.m_LayoutGen = 0; // +0xa4
    }
    m_Text.m_MaxLines = 4; // +0x84
    if (m_Text.m_MultiLine != 1)
    {
        m_Text.m_MultiLine = 1; // +0xac
        m_Text.m_LayoutGen = 0;
    }
}

bool CNNRolloverControl::HitTest(Vector const* /*Ray*/)
{
    return false;
}

bool CNNRolloverControl::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_004b54d0 (RET 8).
    Win3DReparent(this, newParent); // FUN_0059dd00
    Win3DRegister(this);            // FUN_0059dbf0
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    InitTextDefaults(); // FUN_005a1c50
    m_Width = 0.1f;       // +0xb4 = 0x3dcccccd
    m_Height = 0.1f;      // +0xb8
    m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
    m_DrawSubLayer = 7;         // +0x78
    m_FlagE0 = 0;               // +0xe0
    m_TextScale = 0.0011f;      // +0xb0 = 0x3a902de0
    m_DrawBackground = 1;      // +0xe1
    m_BackgroundColor = 0xff434343; // +0xd8, bytes 43 43 43 ff
    m_ColorIdle = 0xffe0c387;  // +0xcc, bytes 87 c3 e0 ff

    // FUN_005b0880: in the intro menu +0x188, else +0x184.
    m_Anchor.x = IsClientIntroEnvironment() ? m_AnchorXIntro : m_AnchorXSpace;
    m_Anchor.y = 0.385f; // 0x3ec51eb8
    m_Anchor.z = -1.0f;  // 0xbf800000

    LoadRolloverTable(); // FUN_004b59b0
    return true;
}

void CNNRolloverControl::LoadRolloverTable()
{
    // FUN_004b59b0.
    char fullPath[0x104];
    GetFileSysPath(fullPath, "interface\\Rollover.ini", nullptr);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return;
    if (!reader.ReadHeader())
        return;
    do
    {
        if (!reader.IsHeader("RolloverTable") || !reader.ReadValue())
            continue;

        do
        {
            if (reader.IsValue("map"))
            {
                // Both values are read as floats and truncated, key first.
                int const key = (int)reader.GetValueFloat(0);
                int const value = (int)reader.GetValueFloat(1);
                // A repeated key keeps its first value.
                m_Table.insert(std::pair<int const, int>(key, value));
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

bool CNNRolloverControl::ProcessMessage(unsigned msg, unsigned /*A*/, unsigned /*B*/)
{
    // LAB_004b5700 (RET 0xc).
    if (msg != WIN_MSG_HIDE)
        return false;
    m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
    return true;
}

void CNNRolloverControl::TickRollover(double deltaSeconds)
{
    // FUN_004b5600 (RET 8, the frame time as a double).
    if (GetClientMouseCursorDrawFlag() == 0) // FUN_0041dd90
    {
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
        m_HoldSeconds = 0.0f;
        return;
    }

    if ((m_Flags & WIN3D_VISIBLE) == 0)
    {
        // Hidden: the grace time runs down while positive and is clamped to 0 when the
        // unrounded difference goes below 0.
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_ACTIVE);
        if (m_HiddenGrace > 0.0f)
        {
            double const left = (double)m_HiddenGrace - deltaSeconds;
            m_HiddenGrace = (float)left;
            if (left < 0.0)
                m_HiddenGrace = 0.0f;
        }
    }
    else
    {
        m_HiddenGrace = 0.5f;
    }

    m_WasVisible = (unsigned char)((m_Flags >> 1) & 1); // +0x178

    // The cursor (DAT_00616840 / DAT_00616844) against the last one seen.
    int cursorX = 0;
    int cursorY = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
    if (g_RolloverCursorX == cursorX && g_RolloverCursorY == cursorY)
    {
        m_CursorStillSeconds =
            (float)((double)m_CursorStillSeconds + deltaSeconds);
    }
    else
    {
        g_RolloverCursorX = cursorX;
        g_RolloverCursorY = cursorY;
        m_CursorStillSeconds = 0.0f;
    }

    // The hold time runs down; at or below 0 the rollover hides.
    if (m_HoldSeconds > 0.0f)
    {
        double const left = (double)m_HoldSeconds - deltaSeconds;
        m_HoldSeconds = (float)left;
        if (left > 0.0)
            return;
        m_HoldSeconds = 0.0f;
    }
    m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
}

void CNNRolloverControl::FeedHover(ToolTipHoverInfo const* info)
{
    // FUN_004b5ca0 (RET 4).
    if (info->m_IDsAlt == 0)
        return;
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
        return;
    }
    if (!IsRolloverEnabled())
        return;
    // A record still held is not replaced.
    if (m_HoldSeconds > 0.0f)
        return;
    // The same record while it was visible goes straight on; otherwise, once the grace time is
    // over, the cursor must have rested for 0.25s (DAT_005c94f8).
    if (m_Entry.m_IDs != info->m_IDs || m_WasVisible == 0)
    {
        if (!(m_HiddenGrace > 0.0f) && m_CursorStillSeconds < 0.25f)
            return;
    }

    // The table maps the hover's m_IDsAlt to the ids shown.
    std::map<int, int>::const_iterator const found = m_Table.find(info->m_IDsAlt);
    if (found == m_Table.end())
        return;

    ToolTipHoverInfo record;   // dtor FUN_00444ee0
    record.Reset();
    record.m_IDsAlt = found->second;
    record.m_IDs = info->m_IDs;
    if (info->m_CaptionW != nullptr)
    {
        ToolTipHoverSetCaption(&record, info->m_CaptionW);
    }
    else if (record.m_CaptionW != nullptr && record.m_CaptionW[0] != L'\0')
    {
        record.m_CaptionW[0] = L'\0';
    }

    m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE);
    if (m_Entry.m_IDs == record.m_IDs)
    {
        m_Flags = (unsigned char)(m_Flags | WIN3D_VISIBLE);
        return;
    }

    m_Anchor.x = IsClientIntroEnvironment() ? m_AnchorXIntro : m_AnchorXSpace;
    m_Anchor.y = 0.385f;
    m_Anchor.z = -1.0f;
    m_Entry.m_IDs = record.m_IDs;
    m_Flags = (unsigned char)(m_Flags | WIN3D_VISIBLE);
    m_Entry.m_IDsAlt = record.m_IDsAlt;
    if (record.m_IDsAlt != 0)
    {
        GetIDsStringWWithRawFallback((unsigned)record.m_IDsAlt, g_NNTextScratchB,
                                     g_NNTextScratchCapacity); // FUN_004347e0
        SetText(g_NNTextScratchB);                             // slot 28 (+0x70)
    }
    else
    {
        SetText(record.m_CaptionW);
    }
    SetPosition(&m_Anchor); // slot 5 (+0x14)
    KnowledgeMapReveal((unsigned)record.m_IDsAlt); // FUN_00459930
}

void CNNRolloverControl::ShowHover(ToolTipHoverInfo const* info, float hold)
{
    // FUN_004b5fd0 (RET 8).
    if (info->m_IDsAlt == 0)
        return;
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
        return;
    }
    if (!IsRolloverEnabled())
        return;
    m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE);
    // The same record while it is still held only turns visible again.
    if (m_Entry.m_IDs == info->m_IDs && m_HoldSeconds > 0.0f)
    {
        m_Flags = (unsigned char)(m_Flags | WIN3D_VISIBLE);
        return;
    }

    m_Anchor.x = IsClientIntroEnvironment() ? m_AnchorXIntro : m_AnchorXSpace;
    m_Anchor.y = 0.385f; // 0x3ec51eb8
    m_Anchor.z = -1.0f;  // 0xbf800000
    m_HoldSeconds = hold; // +0x164
    m_Flags = (unsigned char)(m_Flags | WIN3D_VISIBLE);
    m_Entry.m_IDs = info->m_IDs;       // +0xec
    m_Entry.m_IDsAlt = info->m_IDsAlt; // +0xf0
    if (info->m_IDsAlt != 0)
    {
        GetIDsStringWWithRawFallback((unsigned)info->m_IDsAlt, g_NNTextScratchB,
                                     g_NNTextScratchCapacity); // FUN_004347e0
        SetText(g_NNTextScratchB);                             // slot 28 (+0x70)
    }
    else
    {
        SetText(info->m_CaptionW);
    }
    SetPosition(&m_Anchor); // slot 5 (+0x14)
    KnowledgeMapReveal((unsigned)info->m_IDsAlt); // FUN_00459930
}

void CNNRolloverControl::ShowHoverAt(ToolTipHoverInfo const* info, float hold, float anchorX)
{
    // FUN_004b6130 (RET 0xc): FUN_004b5fd0 with the anchor X passed in.
    if (info->m_IDsAlt == 0)
        return;
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
        return;
    }
    if (!IsRolloverEnabled())
        return;
    m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE);
    if (m_Entry.m_IDs == info->m_IDs && m_HoldSeconds > 0.0f)
    {
        m_Flags = (unsigned char)(m_Flags | WIN3D_VISIBLE);
        return;
    }

    m_Anchor = {anchorX, 0.385f, -1.0f};
    m_HoldSeconds = hold;
    m_Flags = (unsigned char)(m_Flags | WIN3D_VISIBLE);
    m_Entry.m_IDs = info->m_IDs;
    m_Entry.m_IDsAlt = info->m_IDsAlt;
    if (info->m_IDsAlt != 0)
    {
        GetIDsStringWWithRawFallback((unsigned)info->m_IDsAlt, g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        SetText(g_NNTextScratchB);
    }
    else
    {
        SetText(info->m_CaptionW);
    }
    SetPosition(&m_Anchor);
    KnowledgeMapReveal((unsigned)info->m_IDsAlt);
}

void CNNRolloverControl::Draw()
{
    // LAB_004b5720.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0) // FUN_005792b0(6)
        return;
    if ((m_Flags & WIN3D_VISIBLE) == 0)
        return;
    if (IsLetterboxVisible()) // FUN_0041a3e0
        return;

    Win3DSetDepthWrite(0);           // FUN_00422190(0)
    Win3DDisable(WIN3D_DEPTH_TEST);   // FUN_00421ed0(0xb71)
    Win3DDisable(WIN3D_CULL_FACE);    // FUN_00421ed0(0xb44)

    m_Text.SetScale(0.29f, m_Position.z); // FUN_004145d0(0x3e947ae1, +0x68)
    int extent[2];
    m_Text.GetExtent(extent); // FUN_00414570
    // Both extents are widened as unsigned.
    float const extentW = (float)(unsigned)extent[0];
    float const extentH = (float)(unsigned)extent[1];
    m_Width = extentW;
    m_Bounds[0] = 0.0f;
    m_Bounds[1] = 0.0f;
    m_Height = extentH;
    m_Bounds[2] = extentW;
    m_Bounds[3] = -extentH;

    float screenX = 0.0f;
    float screenY = 0.0f;
    TextWinProjectPoint(&m_Position, &screenX, &screenY); // FUN_00417730(+0x60)

    if (m_DrawBackground != 0)
    {
        // The box: floored origin, extent + {3, 2} (DAT_005d4f28 / DAT_005d55b4), in the 2D
        // projection. Retail's OnDisconnect(0x1701) calls around it are the ICF-folded bare RET
        // 0x00401e90 and are not ported.
        float const x0 = (float)floor((double)screenX);
        float const y0 = (float)floor((double)screenY);
        float const padW = m_Width + 3.0f;
        float const padH = m_Height + 2.0f;
        Win3DPushProjection(); // FUN_00422a70
        Win3DSetOrtho2D();     // FUN_004225e0
        // FUN_00421ba0(+0xd8)
        Win3DColor4Ubv(reinterpret_cast<unsigned char const*>(&m_BackgroundColor));
        Win3DDisable(WIN3D_TEXTURE2D); // FUN_00421ed0(0xde1)
        float const x1 = x0 + padW;
        float const y1 = y0 + padH;
        Win3DBegin(WIN3D_QUADS); // FUN_00421670(8)
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd(); // FUN_00421690
        Win3DColor4Ubv(g_HUDChromeColorRGBA); // DAT_00679bb4
        Win3DBegin(WIN3D_LINE_LOOP);           // FUN_00421670(7)
        Win3DVertex3f(x0, y0, 0.0f);
        Win3DVertex3f(x1, y0, 0.0f);
        Win3DVertex3f(x1, y1, 0.0f);
        Win3DVertex3f(x0, y1, 0.0f);
        Win3DEnd();
        Win3DPopProjection(); // FUN_00422ab0
    }

    FontAtlasSetDrawColor((unsigned)m_ColorIdle); // FUN_00417780(+0xcc)

    // FUN_004143c0(+0x7c, 0, 0).
    FontStringDrawOrigin origin;
    origin.m_X = screenX + 1.0f;
    origin.m_Y = screenY;
    origin.m_Scale = extentW;
    origin.m_Height = extentH;
    origin.m_HAlign = 0;
    origin.m_VAlign = 0;
    origin.DrawChildren(&m_Text, 0.0f, 0.0f);

    Win3DEnable(WIN3D_DEPTH_TEST); // FUN_00421dd0(0xb71)
    Win3DSetDepthWrite(1);        // FUN_00422190(1)
}

void CNNRolloverControl::HideRollover()
{
    m_HoldSeconds = 0.0f;
    m_Flags = (unsigned char)(m_Flags & ~WIN3D_VISIBLE);
}

CWin3D* CRolloverFactory::Create(CWin3D* parent, void* payload)
{
    // FUN_004b6630: operator new(0x18c); the singleton is DAT_00672288.
    CNNRolloverControl* const tip = new CNNRolloverControl();
    tip->m_Flags = (unsigned char)(tip->m_Flags & ~WIN3D_VISIBLE);
    g_RolloverSingleton = tip;
    tip->m_ClassName = m_ClassName;
    if (!tip->Create(parent, payload))
    {
        delete tip;
        return nullptr;
    }
    return tip;
}

void NNRolloverTickGlobal(double deltaSeconds)
{
    // FUN_004b6290.
    if (g_RolloverSingleton == nullptr)
        return;
    g_RolloverSingleton->TickRollover(deltaSeconds);
}

void NNRolloverFeedHoverGlobal(ToolTipHoverInfo const* info)
{
    // FUN_004b62b0.
    if (g_RolloverSingleton == nullptr)
        return;
    g_RolloverSingleton->FeedHover(info);
}

void NNRolloverShowHoverGlobal(ToolTipHoverInfo const* info, float holdSeconds)
{
    // FUN_004b62d0.
    if (g_RolloverSingleton == nullptr)
        return;
    g_RolloverSingleton->ShowHover(info, holdSeconds);
}

void NNRolloverShowIDsGlobal(int ids, float holdSeconds)
{
    // FUN_004b62f0.
    if (g_RolloverSingleton == nullptr)
        return;
    ToolTipHoverInfo record;
    BuildIDsRecord(&record, ids);
    g_RolloverSingleton->ShowHover(&record, holdSeconds);
}

void NNRolloverShowHoverAtGlobal(ToolTipHoverInfo const* info, float holdSeconds,
                                 float anchorX)
{
    // FUN_004b6420 (Ghidra splits it at LAB_004b6425).
    if (g_RolloverSingleton == nullptr)
        return;
    g_RolloverSingleton->ShowHoverAt(info, holdSeconds, anchorX);
}

void NNRolloverShowIDsAtGlobal(int ids, float holdSeconds, float anchorX)
{
    // FUN_004b6440: FUN_004b62f0's shape around FUN_004b6130.
    if (g_RolloverSingleton == nullptr)
        return;
    ToolTipHoverInfo record;
    BuildIDsRecord(&record, ids);
    g_RolloverSingleton->ShowHoverAt(&record, holdSeconds, anchorX);
}

void NNRolloverHideGlobal()
{
    // FUN_004b65a0.
    if (g_RolloverSingleton == nullptr)
        return;
    g_RolloverSingleton->HideRollover();
}

void NNRolloverDestroyGlobal()
{
    // FUN_004b6580. The singleton is re-read between Destroy and delete.
    if (g_RolloverSingleton == nullptr)
        return;
    g_RolloverSingleton->Destroy();
    if (g_RolloverSingleton == nullptr)
        return;
    delete g_RolloverSingleton;
}
