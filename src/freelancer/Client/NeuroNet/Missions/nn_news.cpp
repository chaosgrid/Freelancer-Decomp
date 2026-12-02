// The news vendor window: loading and sorting the news, Create, update, drawing, the ticker and
// the button handling. See nn_news.h.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News.

#include "NeuroNet/Missions/nn_news.h"

#include "NeuroNet/Economy/client_base_market.h"     // GetClientLocationBaseMarket (FUN_0043a510),
                                    // ClientMarketCollectCategory (FUN_00437f70),
                                    // ClientMarketGetPrice (FUN_00438060)
#include "Common/Fonts/font_string.h"            // FontString::ChildCount (FUN_004145a0)
#include "Core/widescreen.h"   // port-only (widescreen)
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680),
                                    // g_RenderSurfaceWidth (DAT_00610850)
#include "Interface/event_handler.h"   // CEventHandler::PushCancelHandler (FUN_00576360)
#include "Common/Fonts/ids_rdl.h"                // AppendTextMaybeXMLRdl (FUN_0057e2c0), RdlAppendNode
#include "Common/Fonts/ids_strings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "NeuroNet/Missions/knowledge_map.h"          // KnowledgeMapRevealFmtStr (FUN_00459950)
#include "Common/Fonts/font_imp.h"               // FindMenuFontImp (FUN_004177b0)
#include "Common/Audio/sound_arch.h"        // LookupClientSoundArch (FUN_0042ae40),
                                    // PlayClientSoundArch (FUN_00428680),
                                    // StopClientSoundArch (FUN_004285c0)
#include "GameFlow/location_controller.h"     // GetClientLocationBaseNews (FUN_0043a630),
                                    // GetClientLocationCurrentBase (DAT_0066873c)
#include "GameFlow/mirror_property_bucket.h"
#include "GameFlow/nav_bar.h"                // NavBarCloseService (FUN_004424f0)
#include "Common/misc_util.h"              // FmtStr::Sprintf (FUN_0041c970),
                                    // MiscUtilLoadMaterialLibrary (FUN_0041c850)
#include "NeuroNet/Controls/nn_montage_draw.h"        // NNMontageFlushButtons (FUN_00559c20)
#include "NeuroNet/Controls/nn_text_control.h"        // CNNTextControl::GetFontString (FUN_0058a5d0)
#include "Interface/rich_text_win.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"                  // Win3DFindByName, CWin3D::DeleteTree
#include "Interface/win3d_renderables.h"      // ButtonMontageEnsure (FUN_00559c10)
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"          // WireControlsJoinColumn (FUN_005a4b50)
#include "NeuroNet/Chat/chat_init.h"        // ChatTextStyle
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_static_control.h"

#include "DALib/DALib.h"
#include "Common/Goods.h"           // NewsBroadcastProperties, GoodList::find_by_id
#include "Common/FLIDMaker.h"              // CreateID, ID_String
#include "Common/CmnMisc.h"            // malloc_strcpy, malloc_strfree
#include "Common/Text.h"            // FmtStr, RenderDisplayList, StyleNode
#include "DACOM/DACOM.h"                  // FDUMP
#include "Common/Fonts/font.h"                   // IFont::GetCharWidths (slot 10)
#include "Shading/Shading.h"         // IMaterialLibrary::DeleteGroup
#include "Resources/StringIDs.h"
#include "Port/BitCast.h"

#include <list>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <windows.h>

// Retail DAT_006720cc -- WINFACTORY<NN_News> static (LAB_004a3fc0 -> FUN_004a5fb0; Create
// FUN_004a6020; atexit LAB_004a3fe0 -> FUN_00579380).
CWinfactory<CNNNews> g_NNNewsFactory("NN_News");

namespace
{
    char const g_NewsVendorCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_NewsVendor.cpp";
    char const g_NoMaterialInNewsVendor[] = "%s(%d) : *** ERROR: Cannot find material %s in News Vendor";
    char const g_NoStringForGood[] = "%s(%d) : *** WARNING: Failed to find string resource %d for good %s\n";
    char const g_VideoMaterialName[] = "MV_vidmaterial";
    char const g_VideoTextureLibrary[] = "Interface\\NeuroNet\\NewsVendor\\NewsVendor.txm";
    char const g_VideoScreenMesh[] = "Interface\\NeuroNet\\MissionVendor\\MV_videoscreen.3db";
    char const g_HeadlineIconMesh[] = "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineicon.3db";

    // DAT_00611d0c -- a .data pointer to "NewsTicker" (0x005d3fb8): the ticker's text style
    // (0x004a4a01) and the font whose character widths BuildTicker takes (0x004a5c12). No writer.
    char const* g_NewsTickerStyle = "NewsTicker";

    // The seven paths Create stores into m_IconPaths (0x004a4bd8), in that order.
    char const* const g_NewsIconMeshes[7] = {
        g_HeadlineIconMesh,
        "Interface\\NeuroNet\\NewsVendor\\NEWS_missioncriticalnews.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_worldnews.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_missionlead.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_system.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_faction.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_universe.3db",
    };
    // The seven tooltip ids Create stores into m_IconIDs (0x004a4c2e).
    int const g_NewsIconIDs[7] = {0x4ae, 0x4af, 0x4b0, 0x4b1, 0x67c, 0x67d, 0x67e};
    // The tooltip of an unknown category (0x004a535f / 0x004a57ee).
    int const NEWS_DEFAULT_ICON_IDS = 0x42b;

    // DAT_00672100 / DAT_006720fc / DAT_006720f8 (-0.6f / -0.6f / 0.6f, static inits
    // LAB_004a3f90 / LAB_004a3fa0 / LAB_004a3fb0) are this TU's copies of a header float
    // constant that nothing reads; the port has no counterpart.

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // The icon of a news category, inlined in RefreshRows (0x004a534e) and ShowSelected
    // (0x004a57dd); unsigned compare.
    void NewsIconFor(CNNNews const& window, unsigned category, char const** outPath, int* outIDs)
    {
        *outPath = window.m_IconPaths[0];
        *outIDs = NEWS_DEFAULT_ICON_IDS;
        if (category < window.m_IconPathCount)
        {
            *outPath = window.m_IconPaths[category];
            *outIDs = window.m_IconIDs[category];
        }
    }
}

CNNNews::CNNNews()
    : m_ResultCallback(nullptr)
    , m_ResultContext(nullptr)
    , m_TickerText(nullptr)
    , m_TickerWidths(nullptr)
    , m_TickerLength(0)
    , m_TickerScroll(0.0f)
    , m_TickerIndex(0)
    , m_VideoTexture(nullptr)
    , m_ScrollOffset(0)
    , Field_0x57c(0)
    , m_Selected(0)
    , m_News(nullptr)
    , m_NewsCount(0)
    , m_IconPaths(nullptr)
    , m_IconPathCount(0)
    , m_Hovered(-1)
    , m_Clicked(0)
    , m_OpenSoundPlaying(0)
{
    // FUN_004a3ff0. m_MaterialGroup (+0x55c) is not written.
    m_OpenSound.Clear();
    m_VideoMaterial.Reset(); // FUN_0042cc30
}

CNNNews::~CNNNews()
{
    // FUN_004a4110.
    if (m_OpenSoundPlaying != 0)
        StopClientSoundArch(LookupClientSoundArch(&m_OpenSound));
    delete[] m_News;
    ::operator delete(static_cast<void*>(m_IconPaths));
    free(m_TickerText);
    ::operator delete(static_cast<void*>(m_TickerWidths));
    m_TickerText = nullptr;
    m_TickerWidths = nullptr;
    m_TickerLength = 0;
    MallocStrfree(&m_VideoTexture);
    m_VideoMaterial.Release(); // FUN_0042cc50
    m_VideoTexture = nullptr;
    m_VideoMaterial.Reset();   // FUN_0042cc30
    DALib::g_MaterialLib->DeleteGroup(m_MaterialGroup); // slot 10
    m_MaterialGroup = -1;
}

uintptr_t CNNNews::RowDword(size_t arrayOffset, int index) const
{
    uintptr_t value = 0;
    unsigned char const* const bytes = reinterpret_cast<unsigned char const*>(this);
    memcpy(&value, bytes + arrayOffset + (ptrdiff_t)index * 4, sizeof(value));
    return value;
}

void CNNNews::RevealSelected()
{
    // Inlined at 0x004a4ca6 and 0x004a4f54. Retail does not test Selected first (a click below
    // the last item reveals past the array).
    NewsBroadcastProperties const& item = m_News[m_Selected];
    KnowledgeMapRevealFmtStr(&item.m_Headline); // +0x28, FUN_00459950
    KnowledgeMapRevealFmtStr(&item.m_Text);     // +0x40
}

bool CNNNews::Create(CWin3D* newParent, void* data)
{
    // LAB_004a4250 (RET 8). Extents, hit offset and the base position.
    m_HalfExtents.x = 0.43f; // +0xb4
    m_HalfExtents.y = 0.3f;
    m_HalfExtents.z = 0.0f;
    m_HitOffset.x = 0.0f;    // +0xc0
    m_HitOffset.y = 0.033f;
    m_HitOffset.z = -1.0f;
    m_BasePosition = {0.0f, -0.1f, -1.498f};
    float const x = m_BasePosition.x;
    float const y = m_BasePosition.y;
    float const z = m_BasePosition.z;
    Vector const zero = {0.0f, 0.0f, 0.0f};

    // FUN_00423b30 adds a zero offset here.
    {
        Vector const position = {x + 0.0f, y + 0.0f, z + 0.0f};
        m_Background = CreateStaticControl("NewsBackground",
                                         "Interface\\NeuroNet\\NewsVendor\\NEWS_background.cmp",
                                         &position, nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x + -0.215f, y + 0.217f, z + 0.0f};
        CreateStaticControl("NewsHeadlinesFrame",
                            "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineframe.3db", &position,
                            nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x - 0.006f, y - 0.149f, z};
        CreateStaticControl("NewsStoryFrame", "Interface\\NeuroNet\\NewsVendor\\NEWS_textframe.3db",
                            &position, nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x + 0.364f, y + 0.24f, z};
        CreateStaticControl("NewsVideoFrame",
                            "Interface\\NeuroNet\\NewsVendor\\NEWS_videowindow.3db", &position,
                            nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x - 0.003f, y + 0.471f, z};
        CreateTextControl("NewsTitle", "PageHeader", &position, nullptr, 1.22f, 0.03f, 2.0f, IDS_NEWS, 1,
                          0, 0);
    }
    m_MaterialGroup = MiscUtilLoadMaterialLibrary(g_VideoScreenMesh);
    {
        Vector const position = {x + 0.364f, y + 0.24f, z};
        CreateStaticControl("NewsVideoScreen", g_VideoScreenMesh, &position, nullptr, &zero, 0, 0, 0, 1,
                            1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x + 0.591f, y + 0.461f, z};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl("NewsCloseButton", "Interface\\NeuroNet\\Inventory\\x.3db",
                                          nullptr, "ui_select_item", nullptr, &position, nullptr,
                                          &half, 0, 0, 0, 0, IDS_TIP_CLOSE_THE_NEWS_WINDOW, 0, 0);
    }

    float const top[3] = {x - 0.39f, y + 0.36f, z};
    char name[0x100];
    for (int row = 0; row < 5; ++row)
    {
        // Stored once as float; the product and the difference are exact in double.
        float const rowY = (float)((double)top[1] -
                                              (double)row * (double)0.0615f);

        sprintf(name, "NewsHeadlineIcon%d", row);
        {
            Vector const position = {top[0] - 0.125f, rowY, top[2]};
            m_HeadlineIcons[row] = CreateStaticControl(name, g_HeadlineIconMesh, &position, nullptr, &zero,
                                                     0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
        }
        sprintf(name, "NewsHeadlineIconFrame%d", row);
        {
            Vector const position = {top[0] - 0.125f, rowY, top[2]};
            Vector const half = {0.03f, 0.03f, 0.0f};
            m_IconFrames[row] = CreateWireButtonControl(name, "ui_select_item", &position, &half, 0, 0,
                                                      IDS_TIP_SELECT_NEWS_STORY, 0, 0);
        }
        sprintf(name, "NewsHeadlineBox%d", row);
        {
            Vector const position = {top[0] + 0.19f, rowY, top[2]};
            Vector const half = {0.245f, 0.031f, 0.0f};
            m_HeadlineBoxes[row] = CreateWireButtonControl(name, nullptr, &position, &half, 0, 0, IDS_TIP_SELECT_NEWS_STORY, 0,
                                                         0);
        }
        sprintf(name, "NewsHeadlineHeadline%d", row);
        {
            m_HeadlinePositions[row].x = top[0] - 0.045f;
            m_HeadlinePositions[row].y = rowY + 0.036f;
            m_HeadlinePositions[row].z = top[2];
            m_Headlines[row] = CreateTextControl(name, "NewsMission", &m_HeadlinePositions[row], nullptr, 0.475f,
                                               0.03f, 1.5f, 0, 0, 0, 1);
        }
        // The headline goes multi-line (the factory's result is not tested).
        {
            FontString* const text = m_Headlines[row]->GetFontString();
            if (text->m_MultiLine != 1)
            {
                text->m_MultiLine = 1; // +0x30
                text->m_LayoutGen = 0;  // +0x28
            }
        }
    }

    {
        Vector const position = {x + 0.09f, y + 0.397f, z};
        m_Scroll = CreateUIScroll("NewsHeadlineScroll", &position, 0.019f, 0.317f, 0, 5, 5, 0);
    }
    // Style *DAT_00611d0c; 2.7f is DAT_005d3fb0.
    {
        Vector const position = {x + 0.105f, y - 0.342f, z};
        m_Ticker = CreateTextControl("NewsTicker", g_NewsTickerStyle, &position, nullptr, 1.35f, 0.03f,
                                   2.7f, 0, 0, 0, 0);
    }
    // Fixed x / y, the base's z.
    {
        Vector const position = {-0.535f, -0.111f, m_BasePosition.z};
        Vector const half = {0.03f, 0.03f, 0.0f};
        m_StoryIcon = CreateStaticControl("NewsStoryIcon", g_HeadlineIconMesh, &position, nullptr, &half, 0,
                                        0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
    }
    // Retail sprintf's the name into the buffer first (no conversion).
    sprintf(name, "NewsStoryHeadline");
    {
        Vector const position = {x + 0.02f, y - 0.006f, z};
        m_StoryHeadline = CreateTextControl(name, "Normal", &position, nullptr, 1.18f, 0.03f, 1.8f, 0, 1,
                                          0, 0);
    }
    {
        Vector const position = {x - 0.556f, y - 0.051f, z};
        m_StoryText = CreateRichTextWin("NewsStoryText", 1.08f, 0.27f, &position, true);
    }

    m_DrawLayer = 0x64;
    SetOffset(0.0f, 0.0f, 0.0f);
    SetPosition(&m_Position);

    m_IconPathCount = 7;
    m_IconPaths = static_cast<char const**>(::operator new(0x1c));
    for (int index = 0; index < 7; ++index)
        m_IconPaths[index] = g_NewsIconMeshes[index];
    for (int index = 0; index < 7; ++index)
        m_IconIDs[index] = g_NewsIconIDs[index];

    LoadNews();
    BuildTicker();
    RefreshRows();
    Field_0x57c = 0;
    ShowSelected();
    RevealSelected();

    // The open sound is stopped if it is still going, then (re)started.
    PushCancelHandler(0); // FUN_00576360
    if (m_OpenSoundPlaying != 0)
        StopClientSoundArch(LookupClientSoundArch(&m_OpenSound));
    m_OpenSound.m_ID = CreateID("news_vendor_open");
    PlayClientSoundArch(LookupClientSoundArch(&m_OpenSound), nullptr,
                        nullptr, 0);
    m_OpenSoundPlaying = 1;

    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CNNNews::LoadNews()
{
    // FUN_004a4fd0: the news of the base the player is in (DAT_0066873c).
    MirrorPropertyBucket<NewsBroadcastProperties>* const bucket =
        GetClientLocationBaseNews(GetClientLocationCurrentBase());
    int count = 0;
    MetaNode<NewsBroadcastProperties>* node = nullptr;
    while (bucket->m_List.Traverse(node, true))
        ++count;

    m_News = new NewsBroadcastProperties[count];
    m_NewsCount = count;

    unsigned char* const taken = static_cast<unsigned char*>(::operator new((size_t)count));
    if (count > 0)
        memset(taken, 0, (size_t)count);

    // Four passes over the nodes in list order, each copying the not-yet-taken nodes that pass
    // its test into the next slot. Retail finds node i by walking from the head for each i; one
    // walk per pass visits the same nodes in the same order.
    int next = 0;
    for (int pass = 0; pass < 4; ++pass)
    {
        node = nullptr;
        for (int index = 0; index < count; ++index)
        {
            bucket->m_List.Traverse(node, true);
            if (taken[index] != 0)
                continue;
            NewsBroadcastProperties const& item = *node->data;
            bool take = false;
            switch (pass)
            {
            case 0: take = item.m_Autoselect; break;      // byte +9
            case 1: take = (item.m_Icon == 1); break;      // dword +0xc
            case 2: take = item.m_Breaking; break;        // byte +8
            default: take = true; break;
            }
            if (!take)
                continue;
            m_News[next] = item;
            ++next;
            taken[index] = 1;
        }
    }

    m_ScrollOffset = 0;
    Field_0x57c = 0;
    m_Selected = 0;
    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_NewsCount - 1));
    ::operator delete(static_cast<void*>(taken));
}

void CNNNews::RefreshRows()
{
    // FUN_004a5270.
    wchar_t buffer[0x400];
    int row = 0;
    for (int index = m_ScrollOffset; index < m_NewsCount; ++index)
    {
        NewsBroadcastProperties const& item = m_News[index];
        CWinControl* const controls[4] = {m_HeadlineIcons[row], m_IconFrames[row], m_HeadlineBoxes[row],
                                         m_Headlines[row]};

        for (int slot = 0; slot < 4; ++slot)
            controls[slot]->Enable();
        for (int slot = 0; slot < 4; ++slot)
            controls[slot]->Show();

        char const* path = nullptr;
        int ids = 0;
        NewsIconFor(*this, item.m_Icon, &path, &ids);
        m_HeadlineIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(path), 0);
        m_IconFrames[row]->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);

        item.m_Headline.Sprintf(buffer, 0x400); // +0x28
        m_Headlines[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);

        // A headline of fewer than two lines (unsigned) moves 0.016 down. For each of Create's
        // five m_HeadlinePositions the double difference rounds to the same float as the extended
        // one.
        Vector const* const stored = &m_HeadlinePositions[row];
        Vector moved = {stored->x, stored->y, stored->z};
        unsigned const lines = (unsigned)(
            (m_Headlines[row]->GetFontString())->ChildCount());
        if (lines < 2)
            moved.y = (float)((double)stored->y - 0.016);
        m_Headlines[row]->SetProperty(WIN_PROP_OFFSET, PointerArg(&moved), 0);

        uintptr_t const selected = (index == m_Selected) ? 1u : 0u;
        m_IconFrames[row]->SetProperty(WIN_PROP_LIT, selected, 0);
        m_HeadlineBoxes[row]->SetProperty(WIN_PROP_LIT, selected, 0);

        ++row;
        if (row >= 5)
            return;
    }

    // The unused rows.
    for (; row < 5; ++row)
    {
        CWinControl* const controls[4] = {m_HeadlineIcons[row], m_IconFrames[row], m_HeadlineBoxes[row],
                                         m_Headlines[row]};
        for (int slot = 0; slot < 4; ++slot)
            controls[slot]->Disable();
        for (int slot = 0; slot < 4; ++slot)
            controls[slot]->Hide();
        m_HeadlineIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(m_IconPaths[0]), 0);
        m_HeadlineBoxes[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_Headlines[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
    }
}

void CNNNews::ShowSelected()
{
    // FUN_004a5580.
    if (m_Selected == -1)
        return;

    wchar_t buffer[0x1000];
    NewsBroadcastProperties const& item = m_News[m_Selected];
    item.m_Headline.Sprintf(buffer, 0x1000); // +0x28
    m_StoryHeadline->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);

    // +0x40 as the story.
    item.m_Text.Sprintf(buffer, 0x1000);
    {
        RenderDisplayList text;
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        AppendTextMaybeXMLRdl(buffer, (unsigned)wcslen(buffer), text, false);
        m_StoryText->SetScrollOrigin(0, 0); // FUN_005798b0
        m_StoryText->ClearContent();        // FUN_0057b370
        m_StoryText->AppendContent(text);   // FUN_0057b3e0

        // The logo texture is swapped into "MV_vidmaterial" unless it already is.
        char const* const texture = m_News[m_Selected].GetLogoTexture();
        if (m_VideoTexture == nullptr || strcmp(texture, m_VideoTexture) != 0)
        {
            MallocStrfree(&m_VideoTexture);
            m_VideoMaterial.Release(); // FUN_0042cc50
            m_VideoTexture = nullptr;
            m_VideoMaterial.Reset();   // FUN_0042cc30
            MallocStrcpy(&m_VideoTexture, texture);
            if (!m_VideoMaterial.Init(g_VideoMaterialName))
                g_Fdump(FDUMP_ERROR, g_NoMaterialInNewsVendor, g_NewsVendorCpp, 0x426, g_VideoMaterialName);
            m_VideoMaterial.Swap(m_VideoTexture, g_VideoTextureLibrary);
        }

        // Not shown or hidden here.
        char const* path = nullptr;
        int ids = 0;
        NewsIconFor(*this, item.m_Icon, &path, &ids);
        m_StoryIcon->SetProperty(WIN_PROP_MESH, PointerArg(path), 0);
        m_StoryIcon->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);
    }
}

void CNNNews::BuildTicker()
{
    // FUN_004a5890.
    wchar_t tickerBuffer[0x400];
    wchar_t part[0x100];
    wchar_t space[0x100];        // the headline separator shares it
    wchar_t separator[0x100];
    wchar_t number[0x100];
    tickerBuffer[0] = L'\0';
    int total = 0;

    // The base's commodities (category 0).
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, 0);

    do
    {
        // Every news item with byte +0x08 set, when it still fits.
        for (int index = 0; index < m_NewsCount; ++index)
        {
            NewsBroadcastProperties const& item = m_News[index];
            if (!item.m_Breaking)
                continue;
            item.m_Headline.Sprintf(part, 0x100);
            wcscpy(space, L" --- ");
            int const length = (int)wcslen(space) + (int)wcslen(part) + total;
            if (length >= 0x400)
                continue;
            wcscat(tickerBuffer, part);
            wcscat(tickerBuffer, space);
            total = length;
        }

        // Every commodity the base trades (TransactionType 2 or 0) with a positive price and a
        // name: "NAME price --- ", when it still fits. Retail: Good is not null-tested.
        for (std::list<ClientMarketGood const*>::const_iterator it = goods.begin();
             it != goods.end(); ++it)
        {
            ClientMarketGood const* const entry = *it;
            int const type = (int)entry->info.type;
            if (type != TRANSACTION_SALE_ONLY && type != TRANSACTION_BUY_AND_SELL)
                continue;
            unsigned const goodID = entry->info.goodID;
            int const price = (int)(
                floor((double)ClientMarketGetPrice(market, goodID)));
            CGoodInfo const* const good = GoodList::FindByID(goodID);
            if (price <= 0)
                continue;
            if (good->m_IDsName == 0) // +0x88
                continue;
            if (GetIDsStringWWithRawFallback((unsigned)good->m_IDsName, part, 0x100) == 0)
            {
                IDString goodName; // the ID_String at GoodInfo +0x48
                goodName.m_ID = good->m_ID;
                g_Fdump(FDUMP_WARNING, g_NoStringForGood, g_NewsVendorCpp, 0x35f, good->m_IDsName,
                      goodName.GetString());
            }
            // wcslen is taken again every pass, as in retail.
            for (size_t charValue = 0; charValue < wcslen(part); ++charValue)
                part[charValue] = (wchar_t)towupper(part[charValue]);
            wcscpy(space, L" ");
            _itow(price, number, 10);
            wcscpy(separator, L" --- ");
            int const length = (int)wcslen(separator) + (int)wcslen(number) +
                               (int)wcslen(space) + (int)wcslen(part) + total;
            if (length >= 0x400)
                continue;
            wcscat(tickerBuffer, part);
            wcscat(tickerBuffer, space);
            wcscat(tickerBuffer, number);
            wcscat(tickerBuffer, separator);
            total = length;
        }
    } while (total != 0 && total < 0x80);

    // A width per character from the ticker font (IFont slot 10).
    m_TickerText = _wcsdup(tickerBuffer);
    m_TickerLength = (int)wcslen(m_TickerText);
    m_TickerWidths = static_cast<int*>(::operator new((size_t)m_TickerLength * 4));
    FindMenuFontImp(g_NewsTickerStyle)->GetCharWidths(m_TickerText, -1, m_TickerWidths);

    TickerShow(0, 0.0f);
}

void CNNNews::TickerShow(int start, float offset)
{
    // FUN_004a5ca0 (RET 8).
    if (m_TickerLength == 0)
        return;

    // Every value here is exact in double (an integer-valued float, integer widths, a 24-bit
    // float times a small integer).
    double x = -(double)offset;
    // Port-only Hor+: the ticker is interface, as wide as on a 4:3 surface of this height
    // (retail: the surface width times 0.73125f).
    double const limit = WidescreenEquivalentSurfaceWidth() * (double)0.73125f;

    // Characters from Start (wrapping) while fewer than 0x100 are taken and X is below Limit
    // (unordered stops).
    int count = 0;
    if (m_TickerLength > 0)
    {
        do
        {
            int const index = (count + start) % m_TickerLength;
            if (count >= 0x100)
                break;
            if (!(x < limit))
                break;
            m_TickerView[count] = m_TickerText[index];
            x += (double)m_TickerWidths[index];
            ++count;
        } while (count < m_TickerLength);
    }

    // 0x23 takes the left trim (Offset) and right trim (Overhang) as float bits. Retail writes
    // the overhang over Start's stack slot (0x004a5d35) but still reads the original Offset.
    m_TickerView[count] = L'\0';
    float const overhang = (float)(x - limit);
    m_Ticker->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(m_TickerView), 0);
    m_Ticker->SetProperty(0x22, 0, 1);
    m_Ticker->SetProperty(0x23, BitCast<uintptr_t>(offset), BitCast<uintptr_t>(overhang));
}

void CNNNews::Draw()
{
    // FUN_004a5d80. The hovered row's frame or box draws at 0x65, the selected row's at 0x66
    // (gated on Clicked, indexed by Selected; the second test wins). The rows are not
    // range-checked.
    int const selectedRow = m_Selected - m_ScrollOffset;
    int const hoveredRow = m_Hovered - m_ScrollOffset;
    size_t const framesOffset = offsetof(CNNNews, m_IconFrames);
    size_t const boxesOffset = offsetof(CNNNews, m_HeadlineBoxes);
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        child->SetDrawLayer(0x64);
        if (m_Hovered >= 0)
        {
            uintptr_t const control = PointerArg(child->AsWinControl()); // slot 2
            if (control == RowDword(framesOffset, hoveredRow) ||
                control == RowDword(boxesOffset, hoveredRow))
                child->SetDrawLayer(0x65);
        }
        if (m_Clicked < 0)
            continue;

        uintptr_t const control = PointerArg(child->AsWinControl());
        if (control == RowDword(framesOffset, selectedRow) ||
            control == RowDword(boxesOffset, selectedRow))
            child->SetDrawLayer(0x66);
    }

    // Only the box column is joined.
    WireControlsJoinColumn(m_HeadlineBoxes, 5); // FUN_005a4b50
    m_Background->SetDrawLayer(0x63);
    m_StoryText->SetDrawLayer(0x67);

    CWinControl::Draw();     // FUN_005a0760
    NNMontageFlushButtons(); // FUN_00559c20
    ButtonMontageEnsure();   // FUN_00559c10 (tail jump)
}

void CNNNews::Update()
{
    // LAB_004a5e50: the frame time scrolls the ticker 50 pixels a second.
    double const dt = GetClientFrameTimeCapped(); // FUN_0042d680
    if (m_TickerLength != 0)
    {
        m_TickerScroll = (float)(dt * 50.0 + (double)m_TickerScroll);

        // Whole characters scrolled past are dropped.
        int width = m_TickerWidths[m_TickerIndex];
        if ((double)m_TickerScroll >= (double)width)
        {
            do
            {
                m_TickerScroll = (float)((double)m_TickerScroll -
                                                  (double)width);
                m_TickerIndex = m_TickerIndex + 1;
                if (!(m_TickerIndex < m_TickerLength))
                    m_TickerIndex = 0;
                width = m_TickerWidths[m_TickerIndex];
            } while ((double)width <= (double)m_TickerScroll);
        }

        // The remainder rounded to whole pixels.
        float const offset = (float)(
            (int)floor((double)m_TickerScroll + 0.5));
        TickerShow(m_TickerIndex, offset);
    }
    CWin3D::Update(); // FUN_005a17b0 (tail jump)
}

intptr_t CNNNews::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004a4d60 (RET 0xc): byte table 0x004a4fa0 over Msg - 0x26. Every path returns 0.
    switch (msg)
    {
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
    {
        // Closed from outside: no callback, no NavBar. (Retail tests `this` first.)
        CWin3D::DeleteTree(this);
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        // Retail's case 0x3e falls through into the hover walk below.
        if (msg == WIN_NOTIFY_SCROLL_VALUE && a == PointerArg(m_Scroll) && (int)b != m_ScrollOffset)
        {
            m_ScrollOffset = (int)b;
            RefreshRows();
        }

        // Hovered is written (0x2c) or cleared (anything else) on every pass until the control
        // is found, as in retail.
        int row = 0;
        for (; row < 5; ++row)
        {
            int const item = m_ScrollOffset + row;
            if (msg == WIN_NOTIFY_HIGHLIGHT)
                m_Hovered = item;
            else if (m_Hovered == item)
                m_Hovered = -1;
            if (a == PointerArg(m_IconFrames[row]) || a == PointerArg(m_HeadlineBoxes[row]))
                break;
        }
        if (row == 5)
            return 0;

        // The row's other wire button gets the same message.
        if (a != PointerArg(m_IconFrames[row]))
            m_IconFrames[row]->SetProperty(msg, 0, 0);
        if (a != PointerArg(m_HeadlineBoxes[row]))
            m_HeadlineBoxes[row]->SetProperty(msg, 0, 0);
        return 0;
    }
    case WIN_PROP_PLACE_AT_OFFSET:
    {
        float const* const target = reinterpret_cast<float const*>(a);
        SetOffset(target[0], target[1], target[2]);
        SetPosition(&m_Position);
        return 0;
    }
    case WIN_NOTIFY_CLICK:
    {
        if (a == PointerArg(m_CloseButton))
        {
            if (m_ResultCallback != nullptr)
                m_ResultCallback(m_ResultContext);
            NavBarCloseService(false); // FUN_004424f0(0)
            CWin3D::DeleteTree(this);
            return 0;
        }

        // A row clicked. No match leaves Clicked at -1 and selects m_ScrollOffset - 1, as retail
        // does.
        m_Clicked = -1;
        for (int row = 0; row < 5; ++row)
        {
            if (a == PointerArg(m_IconFrames[row]) || a == PointerArg(m_HeadlineBoxes[row]))
            {
                m_Clicked = row;
                break;
            }
        }
        m_Selected = m_ScrollOffset + m_Clicked;
        RefreshRows();
        Field_0x57c = 0;
        ShowSelected();
        RevealSelected();
        return 0;
    }
    default:
        return 0;
    }
}

bool CNNNews::OnEvent(unsigned msgID)
{
    // LAB_004a5f40 (RET 4), on the +0x32c face: USER_STACKABLE_CANCEL (0x10) closes the window like the
    // close button. (Retail tests the adjusted `this` for null.)
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    if (m_ResultCallback != nullptr)
        m_ResultCallback(m_ResultContext);
    NavBarCloseService(false); // FUN_004424f0(0)
    CWin3D::DeleteTree(this);
    return true;
}
