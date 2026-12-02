// The mission board: Create, update, drawing and the accept and scroll handling. See
// nn_mission_vendor.h.
//
// Retail: freelancer.exe, Client\nn\NN_MissionVendor.cpp, class NN_MissionVendor.

#include "NeuroNet/Missions/nn_mission_vendor.h"

#include "Core/player_state.h" // GetPlayerShipArchetypeIDRetail (FUN_004c3e10)
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/event_handler.h"   // CEventHandler::PushCancelHandler (FUN_00576360)
#include "Common/Fonts/ids_rdl.h"                // AppendTextMaybeXMLRdl (FUN_0057e2c0), RdlAppendNode
#include "NeuroNet/Missions/knowledge_map.h"          // KnowledgeMapRevealFmtStr (FUN_00459950)
#include "Network/login_mgr.h"              // g_Server (DAT_0067ecd0)
#include "GameFlow/location_controller.h"     // GetClientLocationBaseMissionOffers (FUN_0043a8d0),
                                    // GetClientLocationCurrentBase (DAT_0066873c)
#include "GameFlow/mirror_property_bucket.h"
#include "GameFlow/nav_bar.h"                // NavBarCloseService (FUN_004424f0)
#include "Common/misc_util.h"              // FmtStrSprintf (FUN_0041c970),
                                    // MiscUtilLoadMaterialLibrary (FUN_0041c850)
#include "Space/player_spawn.h"           // GetPlayerConnectionID (DAT_00673344)
#include "Interface/rich_text_win.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"                  // Win3DFindByName, Win3DFindByClassName, Win3DDeleteTree
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"          // WireControlsJoinColumn (FUN_005a4b50)
#include "NeuroNet/Chat/chat_init.h"        // ChatTextStyle
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"

#include "DALib.h"
#include "common_goods.h"           // MissionVendorProperties, MissionVendorAcceptance
#include "server_pub.h"          // IServer::MissionResponse
#include "common_text.h"            // FmtStr, RenderDisplayList, StyleNode
#include "dacom.h"                  // FDUMP
#include "render/shading.h"         // IMaterialLibrary::DeleteGroup
#include "string_ids.h"

#include <new>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// Retail DAT_00671ffc -- WINFACTORY<NN_MissionVendor> static (LAB_0048b2b0 -> FUN_0048d5b0;
// Create FUN_0048d620; atexit LAB_0048b2d0 -> FUN_00579380).
CWinfactory<CNNMissionVendor> g_NNMissionVendorFactory("NN_MissionVendor");

int g_MissionVendorNoMissionsReason = 0; // DAT_00672038 (.data, zero)

namespace
{
    char const g_MissionVendorCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_MissionVendor.cpp";
    char const g_NoMaterialInVendor[] = "%s(%d) : *** ERROR: Cannot find material %s in vendor\n";
    char const g_VideoMaterialName[] = "MV_vidmaterial";
    char const g_VideoTextureLibrary[] = "Interface\\NeuroNet\\MissionVendor\\MissionVendor.txm";
    char const g_VideoScreenMesh[] = "Interface\\NeuroNet\\MissionVendor\\MV_videoscreen.3db";
    char const g_HeadlineIconMesh[] = "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineicon.3db";

    // DAT_00611bf0 -- the tooltip ids of the seven icons (MissionVendorProperties +0x10 indexes
    // it; read only at 0x0048c9cb and 0x0048d2f7).
    int const g_MissionVendorIconIDs[7] = {0, 0x32fa, 0x32fb, 0x32fc, 0x32fd, 0x32fe, 0x32ff};

    // The seven paths Create stores into m_IconPaths (0x0048c36b), in that order.
    char const* const g_MissionIconMeshes[7] = {
        g_HeadlineIconMesh,
        "Interface\\NeuroNet\\MissionVendor\\MV_missiondestroy.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missiondestroyinstall.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missionassassinate.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missiondestroycontra.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missionbounty.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missionretrieve.3db",
    };

    // DAT_00672030 / DAT_0067202c / DAT_00672028 (-0.6f / -0.6f / 0.6f, static inits
    // LAB_0048b280 / LAB_0048b290 / LAB_0048b2a0) are this TU's copies of a header float
    // constant that nothing reads; the port has no counterpart.

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // The reward line retail inlines in RefreshRows (0x0048ca54) and ShowSelected (0x0048cf03).
    void FormatReward(MissionVendorProperties const& offer, wchar_t* buffer)
    {
        FmtStr reward;
        if (offer.m_IconTextureID != 0)
        {
            reward.BeginMadLib(0x732);
            reward.AppendInt(offer.m_IconTextureID);
        }
        else
        {
            reward.BeginMadLib(0x741);
        }
        reward.EndMadLib();
        FmtStrSprintf(&reward, buffer, 0x400);
    }

    // The full-text idiom ShowSelected inlines twice (0x0048cd79 / 0x0048cfd4).
    void SetFullText(CRichTextWin* pane, wchar_t const* buffer)
    {
        RenderDisplayList text;
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        AppendTextMaybeXMLRdl(buffer, (unsigned)wcslen(buffer), text, false);
        pane->ClearContent();          // FUN_0057b370
        pane->AppendContent(text);     // FUN_0057b3e0
        pane->SetScrollOrigin(0, 0);   // FUN_005798b0
    }
}

CNNMissionVendor::CNNMissionVendor()
    : m_ResultCallback(nullptr)
    , m_ResultContext(nullptr)
    , m_CloseRequested(0)
    , m_ScrollOffset(0)
    , Field_0x374(0)
    , m_Selected(0)
    , m_Offers(nullptr)
    , m_OfferCount(0)
    , m_IconPaths(nullptr)
    , m_IconPathCount(0)
{
    // FUN_0048b2e0.
    m_StatusText.Destroy();
    memset(static_cast<void*>(&m_StatusText), 0, sizeof(m_StatusText));
    m_VideoTexture.clear();
    m_VideoMaterial.Reset(); // FUN_0042cc30
    // m_MaterialGroup (+0x348) is not written.
    m_Clicked = 0;
    m_NoMissions = 0;
    m_Hovered = -1;
}

CNNMissionVendor::~CNNMissionVendor()
{
    // FUN_0048b510.
    m_StatusText.Destroy();
    delete[] m_Offers;
    ::operator delete(static_cast<void*>(m_IconPaths));
    ResetVideo();
    DALib::g_MaterialLib->DeleteGroup(m_MaterialGroup); // slot 10
    m_MaterialGroup = -1;
}

uintptr_t CNNMissionVendor::RowDword(size_t arrayOffset, int index) const
{
    uintptr_t value = 0;
    unsigned char const* const bytes = reinterpret_cast<unsigned char const*>(this);
    memcpy(&value, bytes + arrayOffset + (ptrdiff_t)index * 4, sizeof(value));
    return value;
}

void CNNMissionVendor::ResetVideo()
{
    m_VideoTexture.clear();
    m_VideoMaterial.Release(); // FUN_0042cc50
    m_VideoTexture.clear();    // ?erase@ (0, npos)
    m_VideoMaterial.Reset();   // FUN_0042cc30
}

void CNNMissionVendor::RevealSelectedOffer()
{
    // Inlined in retail, e.g. 0x0048c3e2.
    MissionVendorProperties const& offer = m_Offers[m_Selected];
    KnowledgeMapRevealFmtStr(&offer.m_Title);
    KnowledgeMapRevealFmtStr(&offer.m_Description);
    KnowledgeMapRevealFmtStr(&offer.m_Briefing);
}

bool CNNMissionVendor::Create(CWin3D* newParent, void* data)
{
    // LAB_0048b6e0 (RET 8).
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

    {
        Vector const position = {x, y, z};
        m_Background = CreateStaticControl("MissionVendorBackground",
                                         "Interface\\NeuroNet\\NewsVendor\\NEWS_background.cmp",
                                         &position, nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x + 0.584f, y + 0.455f, z};
        Vector const half = {0.025f, 0.025f, 0.0f};
        m_CloseButton = CreateButtonControl("MissionVendorCloseButton",
                                          "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                          "ui_select_item", nullptr, &position, nullptr, &half, 0, 0,
                                          0, 0, IDS_TIP_CLOSE_JOB_BOARD, 0, 0);
    }
    {
        Vector const position = {x - 0.6f, y + 0.486f, z};
        m_Title = CreateTextControl("MissionVendorTitle", "PageHeader", &position, nullptr, 1.2f, 0.03f,
                                  2.0f, IDS_JOB_BOARD, 1, 0, 1);
    }

    // Retail counts the offers of the current room's base (FUN_0043a460's +0x34, 0x0048b8d1)
    // while LoadOffers lists those of DAT_0066873c (0x0048c788); the port counts the base
    // LoadOffers lists. Docked, the two are the same base.
    MirrorPropertyBucket<MissionVendorProperties>* const bucket =
        GetClientLocationBaseMissionOffers(GetClientLocationCurrentBase());
    int count = 0;
    MetaNode<MissionVendorProperties>* node = nullptr;
    while (bucket->m_List.Traverse(node, true))
        ++count;

    if (count == 0)
    {
        // Why there is nothing to offer.
        m_NoMissions = 1;
        unsigned ids = 0;
        if (GetPlayerShipArchetypeIDRetail() == 0)
        {
            ids = 0x3b0;
        }
        else
        {
            // Jump table 0x0048c444; above 4 keeps 0.
            switch (g_MissionVendorNoMissionsReason)
            {
            case 0: ids = 0x3d0; break;
            case 1: ids = 0x384; break;
            case 2: ids = 0x385; break;
            case 3: ids = 0x386; break;
            case 4: ids = 0x3d0; break;
            default: break;
            }
        }
        Vector const position = {-0.54f, -0.01f, m_BasePosition.z};
        CreateTextControl("MissionVendorNoMissions", "SubHeader", &position, nullptr, 1.055f, 0.03f,
                          2.0f, ids, 1, 0, 1);
        PushCancelHandler(0); // FUN_00576360
        return CWin3D::Create(newParent, data);      // FUN_004b5060
    }

    {
        Vector const position = {x - 0.215f, y + 0.217f, z};
        CreateStaticControl("MissionVendorHeadlinesFrame",
                            "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineframe.3db", &position,
                            nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x - 0.006f, y - 0.149f, z};
        CreateStaticControl("MissionVendorStoryFrame",
                            "Interface\\NeuroNet\\NewsVendor\\NEWS_textframe.3db", &position, nullptr,
                            &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x + 0.364f, y + 0.288f, z};
        CreateStaticControl("MissionVendorVideoFrame",
                            "Interface\\NeuroNet\\NewsVendor\\NEWS_videowindow.3db", &position,
                            nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    m_MaterialGroup = MiscUtilLoadMaterialLibrary(g_VideoScreenMesh);
    {
        Vector const position = {x + 0.364f, y + 0.288f, z};
        CreateStaticControl("MissionVendorVideoScreen", g_VideoScreenMesh, &position, nullptr, &zero, 0,
                            0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    {
        Vector const position = {x + 0.237f, y + 0.105f, z};
        CreateTextControl("MissionVendorAcceptText", "ButtonText", &position, nullptr, 0.277f, 0.03f,
                          2.0f, IDS_ACCEPT_JOB, 1, 0, 1);
    }
    {
        Vector const position = {x + 0.37f, y + 0.078f, z};
        Vector const half = {0.133f, 0.026f, 0.0f};
        m_AcceptButton = CreateWireButtonControl("MissionVendorAcceptButton", "ui_execute_transaction",
                                               &position, &half, 0, 0, IDS_TIP_ACCEPT_JOB, 0, 0);
    }

    float const top[3] = {x - 0.39f, y + 0.36f, z};
    char name[0x100];
    for (int row = 0; row < 5; ++row)
    {
        // Subtracted at extended precision and stored once as float.
        float const rowPos[3] = {
            top[0],
            (float)((double)top[1] -
                               (double)row * (double)0.0615f),
            top[2]};

        sprintf(name, "MissionVendorSummaryIcon%d", row);
        {
            Vector const position = {rowPos[0] - 0.125f, rowPos[1], rowPos[2]};
            m_SummaryIcons[row] = CreateStaticControl(name, g_HeadlineIconMesh, &position, nullptr, &zero, 0,
                                                    0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
        }
        sprintf(name, "MissionVendorIconFrame%d", row);
        {
            Vector const position = {rowPos[0] - 0.125f, rowPos[1], rowPos[2]};
            Vector const half = {0.03f, 0.03f, 0.0f};
            m_IconFrames[row] = CreateWireButtonControl(name, "ui_select_item", &position, &half, 0, 0,
                                                      IDS_TIP_SELECT_MISSION, 0, 0);
        }
        sprintf(name, "MissionVendorSummaryBox%d", row);
        {
            Vector const position = {rowPos[0] + 0.185f, rowPos[1], rowPos[2]};
            Vector const half = {0.245f, 0.031f, 0.0f};
            m_SummaryBoxes[row] = CreateWireButtonControl(name, nullptr, &position, &half, 0, 0, IDS_TIP_SELECT_MISSION, 0,
                                                        0);
        }
        sprintf(name, "MissionVendorSummaryDest%d", row);
        {
            Vector const position = {rowPos[0] + 0.195f, rowPos[1] + 0.017f, rowPos[2]};
            m_SummaryDests[row] = CreateTextControl(name, "NewsMission", &position, nullptr, 0.49f, 0.03f,
                                                  1.5f, 0, 0, 0, 0);
        }
        sprintf(name, "MissionVendorSummaryTitle%d", row);
        {
            Vector const position = {rowPos[0] + 0.195f, rowPos[1] - 0.009f, rowPos[2]};
            m_SummaryTitles[row] = CreateTextControl(name, "NewsMission", &position, nullptr, 0.49f,
                                                   0.03f, 1.5f, 0, 0, 0, 0);
        }
        sprintf(name, "MissionVendorSummaryReward%d", row);
        {
            Vector const position = {rowPos[0] + 0.293f, rowPos[1] + 0.004f, rowPos[2]};
            m_SummaryRewards[row] = CreateTextControl(name, "NewsMission", &position, nullptr, 0.27f,
                                                    0.03f, 1.5f, 0, 2, 0, 0);
        }
    }

    {
        Vector const position = {x + 0.09f, y + 0.397f, z};
        m_SummaryScroll = CreateUIScroll("MissionVendorSummaryScroll", &position, 0.019f, 0.317f, 0, 5,
                                       5, 0);
    }
    // The selected offer's lines. Retail sprintf's each name into the buffer first (no
    // conversions).
    {
        Vector const position = {x - 0.493f, y + 0.0085f, z};
        m_MissionReject = CreateTextControl("MissionVendorMissionReject", "Normal", &position, nullptr,
                                          0.7f, 0.03f, 1.8f, IDS_MISSION_REJECTED, 0, 0, 1);
    }
    {
        Vector const position = {x - 0.494f, y + 0.022f, z};
        m_MissionDest = CreateTextControl("MissionVendorMissionDest", "NewsMission", &position, nullptr,
                                        0.7f, 0.03f, 1.5f, 0, 0, 0, 1);
    }
    {
        Vector const position = {x - 0.494f, y - 0.006f, z};
        m_MissionTitle = CreateTextControl("MissionVendorMissionTitle", "NewsMission", &position,
                                         nullptr, 0.7f, 0.03f, 1.5f, 0, 0, 0, 1);
    }
    {
        Vector const position = {x + 0.348f, y + 0.009f, z};
        m_MissionReward = CreateTextControl("MissionVendorMissionReward", "NewsMission", &position,
                                          nullptr, 0.2f, 0.03f, 1.5f, 0, 2, 0, 1);
    }
    {
        Vector const position = {x - 0.556f, y - 0.051f, z};
        m_FullText = CreateRichTextWin("MissionVendorMissionFullText", 1.08f, 0.27f, &position, true);
    }
    // Fixed x / y, the base's z.
    {
        Vector const position = {-0.535f, -0.111f, m_BasePosition.z};
        Vector const half = {0.03f, 0.03f, 0.0f};
        m_MissionIcon = CreateStaticControl("MissionVendorIcon", g_HeadlineIconMesh, &position, nullptr,
                                          &half, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
    }

    m_DrawLayer = 0x64;
    m_IconPathCount = 7;
    m_IconPaths = static_cast<char const**>(::operator new(0x1c));
    for (int index = 0; index < 7; ++index)
        m_IconPaths[index] = g_MissionIconMeshes[index];

    LoadOffers();
    RefreshRows();
    ShowSelected();
    if (m_Selected != -1)
        RevealSelectedOffer();

    PushCancelHandler(0); // FUN_00576360
    return CWin3D::Create(newParent, data);      // FUN_004b5060
}

void CNNMissionVendor::LoadOffers()
{
    // FUN_0048c770: the offers of the base the player is in (DAT_0066873c).
    MirrorPropertyBucket<MissionVendorProperties>* const bucket =
        GetClientLocationBaseMissionOffers(GetClientLocationCurrentBase());
    int count = 0;
    MetaNode<MissionVendorProperties>* node = nullptr;
    while (bucket->m_List.Traverse(node, true))
        ++count;

    m_Offers = new MissionVendorProperties[count];
    m_OfferCount = count;

    // Retail walks from the head for each i; one walk visits the same nodes in the same order.
    node = nullptr;
    for (int index = 0; index < count; ++index)
    {
        bucket->m_List.Traverse(node, true);
        m_Offers[index] = *node->data; // ??4MissionVendorProperties@@
    }

    m_ScrollOffset = 0;
    Field_0x374 = 0;
    m_Selected = 0;
    m_SummaryScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_OfferCount - 1));
}

void CNNMissionVendor::RefreshRows()
{
    // FUN_0048c8a0.
    wchar_t buffer[0x400];
    int row = 0;
    for (int index = m_ScrollOffset; index < m_OfferCount; ++index)
    {
        MissionVendorProperties const& offer = m_Offers[index];
        CWinControl* const controls[6] = {m_SummaryIcons[row], m_IconFrames[row], m_SummaryBoxes[row],
                                         m_SummaryDests[row], m_SummaryTitles[row], m_SummaryRewards[row]};

        for (int slot = 0; slot < 6; ++slot)
            controls[slot]->Enable();
        for (int slot = 0; slot < 6; ++slot)
            controls[slot]->Show();

        // An unknown class keeps path 0 and ids 0 (unsigned compare).
        char const* path = m_IconPaths[0];
        int ids = 0;
        if (offer.m_MissionClass < m_IconPathCount)
        {
            path = m_IconPaths[offer.m_MissionClass];
            ids = g_MissionVendorIconIDs[offer.m_MissionClass];
        }
        m_SummaryIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(path), 0);
        m_IconFrames[row]->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);
        m_SummaryBoxes[row]->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);

        // The offer's +0x14 and +0x2c texts.
        FmtStrSprintf(&offer.m_Title, buffer, 0x400);
        m_SummaryDests[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
        FmtStrSprintf(&offer.m_Description, buffer, 0x400);
        m_SummaryTitles[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);

        FormatReward(offer, buffer);
        m_SummaryRewards[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);

        uintptr_t const selected = (index == m_Selected) ? 1u : 0u;
        m_IconFrames[row]->SetProperty(WIN_PROP_LIT, selected, 0);
        m_SummaryBoxes[row]->SetProperty(WIN_PROP_LIT, selected, 0);

        ++row;
        if (row >= 5)
            break;
    }

    // The unused rows.
    for (; row < 5; ++row)
    {
        CWinControl* const controls[6] = {m_SummaryIcons[row], m_IconFrames[row], m_SummaryBoxes[row],
                                         m_SummaryDests[row], m_SummaryTitles[row], m_SummaryRewards[row]};
        for (int slot = 0; slot < 6; ++slot)
            controls[slot]->Disable();
        for (int slot = 0; slot < 6; ++slot)
            controls[slot]->Hide();
        m_SummaryIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(m_IconPaths[0]), 0);
        m_SummaryBoxes[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_SummaryDests[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_SummaryTitles[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_SummaryRewards[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
    }
}

void CNNMissionVendor::ShowSelected()
{
    // FUN_0048cce0.
    wchar_t buffer[0x400];
    if (m_Selected == -1)
    {
        // The video is left as it is.
        m_MissionReject->SetProperty(TEXT_PROP_SET_IDS, 0x72f, 0);
        m_MissionDest->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_MissionTitle->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_MissionReward->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        FmtStrSprintf(&m_StatusText, buffer, 0x400);
        SetFullText(m_FullText, buffer);
        return;
    }

    // Selected is not range-checked (a click below the last offer selects past the array, as in
    // retail).
    MissionVendorProperties const& offer = m_Offers[m_Selected];
    FmtStrSprintf(&offer.m_Title, buffer, 0x400);
    m_MissionDest->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
    FmtStrSprintf(&offer.m_Description, buffer, 0x400);
    m_MissionTitle->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
    FormatReward(offer, buffer);
    m_MissionReward->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);
    m_MissionReject->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
    FmtStrSprintf(&offer.m_Briefing, buffer, 0x400);
    SetFullText(m_FullText, buffer);
    UpdateVideo(); // FUN_0048d140
}

void CNNMissionVendor::UpdateVideo()
{
    // FUN_0048d140.
    if (m_Selected < 0)
    {
        m_MissionIcon->Hide();
        return;
    }

    // Retail runs strlen on get_icon_texture's result unchecked.
    MissionVendorProperties const& offer = m_Offers[m_Selected];
    char const* const texture = offer.GetIconTexture();
    ResetVideo();
    m_VideoTexture.assign(texture, strlen(texture));

    if (!m_VideoMaterial.Init(g_VideoMaterialName))
        g_Fdump(FDUMP_ERROR, g_NoMaterialInVendor, g_MissionVendorCpp, 0x3af, g_VideoMaterialName);
    m_VideoMaterial.Swap(m_VideoTexture.c_str(), g_VideoTextureLibrary);

    char const* path = m_IconPaths[0];
    int ids = 0;
    if (offer.m_MissionClass < m_IconPathCount)
    {
        path = m_IconPaths[offer.m_MissionClass];
        ids = g_MissionVendorIconIDs[offer.m_MissionClass];
    }
    m_MissionIcon->SetProperty(WIN_PROP_MESH, PointerArg(path), 0);
    m_MissionIcon->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);
    m_MissionIcon->Show();
}

void CNNMissionVendor::Draw()
{
    // FUN_0048d360.
    if (m_NoMissions == 0)
    {
        // The hovered row's frame or box draws at 0x65, the selected row's at 0x66 (gated on
        // Clicked, indexed by Selected; the second test wins). The rows are not range-checked.
        int const selectedRow = m_Selected - m_ScrollOffset;
        int const hoveredRow = m_Hovered - m_ScrollOffset;
        size_t const framesOffset = offsetof(CNNMissionVendor, m_IconFrames);
        size_t const boxesOffset = offsetof(CNNMissionVendor, m_SummaryBoxes);
        for (CWin3D* child = childHead; child != nullptr; child = child->nextSibling)
        {
            child->m_DrawLayer = 0x64;
            if (m_Hovered >= 0)
            {
                uintptr_t const control = PointerArg(child->AsWinControl()); // slot 2
                if (control == RowDword(framesOffset, hoveredRow) ||
                    control == RowDword(boxesOffset, hoveredRow))
                    child->m_DrawLayer = 0x65;
            }
            if (m_Clicked < 0)
                continue;

            uintptr_t const control = PointerArg(child->AsWinControl());
            if (control == RowDword(framesOffset, selectedRow) ||
                control == RowDword(boxesOffset, selectedRow))
                child->m_DrawLayer = 0x66;
        }

        WireControlsJoinColumn(m_IconFrames, 5);   // FUN_005a4b50
        WireControlsJoinColumn(m_SummaryBoxes, 5);
        m_Background->m_DrawLayer = 0x63;
        m_FullText->m_DrawLayer = 0x67;
    }
    CWinControl::Draw(); // FUN_005a0760 (tail jump)
}

void CNNMissionVendor::Update()
{
    // LAB_0048d440: the frame time is fetched and dropped; then a close OnAcceptResult asked for.
    (void)GetClientFrameTimeCapped(); // FUN_0042d680
    CWin3D::Update();                  // FUN_005a17b0
    if (m_CloseRequested != 0)
    {
        m_CloseRequested = 0;
        NavBarCloseService(false); // FUN_004424f0(0)
        Win3DDeleteTree(this);
    }
}

intptr_t CNNMissionVendor::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_0048c460 (RET 0xc): byte table 0x0048c6f0 over Msg - 0x26. Every path returns 0.
    switch (msg)
    {
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
    {
        // Closed from outside: no callback, no NavBar. (Retail tests `this` first.)
        Win3DDeleteTree(this);
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
    {
        if (a == PointerArg(m_SummaryScroll) && (int)b != m_ScrollOffset)
        {
            m_ScrollOffset = (int)b;
            RefreshRows();
        }
        return 0;
    }
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        // Retail quirks kept: Hovered is written (0x2c) or cleared (0x2d) on every pass until the
        // control is found, and 0x2d compares against Row - m_ScrollOffset (0x0048c515). Then the
        // row's other wire button gets the same message.
        int row = 0;
        for (; row < 5; ++row)
        {
            if (msg == WIN_NOTIFY_HIGHLIGHT)
                m_Hovered = m_ScrollOffset + row;
            else if (m_Hovered == row - m_ScrollOffset)
                m_Hovered = -1;
            if (a == PointerArg(m_IconFrames[row]) || a == PointerArg(m_SummaryBoxes[row]))
                break;
        }
        if (row == 5)
            return 0;
        if (a != PointerArg(m_IconFrames[row]))
            m_IconFrames[row]->SetProperty(msg, 0, 0);
        if (a != PointerArg(m_SummaryBoxes[row]))
            m_SummaryBoxes[row]->SetProperty(msg, 0, 0);
        return 0;
    }
    case WIN_NOTIFY_CLICK:
    {
        if (a == PointerArg(m_CloseButton))
        {
            if (m_ResultCallback != nullptr)
                m_ResultCallback(m_ResultContext, 0);
            NavBarCloseService(false);
            Win3DDeleteTree(this);
            return 0;
        }
        if (a == PointerArg(m_AcceptButton))
        {
            // IServer slot 43 (+0xac). The window stays open until OnAcceptResult.
            if (m_Selected < 0)
                return 0;
            if (m_ResultCallback != nullptr)
                m_ResultCallback(m_ResultContext, 1);
            MissionVendorProperties const& offer = m_Offers[m_Selected];
            g_Server->MissionResponse(offer.m_OfferID, offer.m_OfferKind, true, GetPlayerConnectionID());
            return 0;
        }

        // A row clicked. No match leaves Clicked at -1 and selects m_ScrollOffset - 1, as retail
        // does.
        m_Clicked = -1;
        for (int row = 0; row < 5; ++row)
        {
            if (a == PointerArg(m_IconFrames[row]) || a == PointerArg(m_SummaryBoxes[row]))
            {
                m_Clicked = row;
                break;
            }
        }
        m_Selected = m_ScrollOffset + m_Clicked;
        RefreshRows();
        ShowSelected();
        if (m_Selected != -1)
            RevealSelectedOffer();
        return 0;
    }
    default:
        return 0;
    }
}

bool CNNMissionVendor::OnEvent(unsigned msgID)
{
    // LAB_0048d540 (RET 4), on the +0x32c face: USER_STACKABLE_CANCEL (0x10) closes the window like the
    // close button. (Retail tests the adjusted `this` for null.)
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    if (m_ResultCallback != nullptr)
        m_ResultCallback(m_ResultContext, 0);
    NavBarCloseService(false);
    Win3DDeleteTree(this);
    return true;
}

void CNNMissionVendor::CloseWindow()
{
    // FUN_0048c720. The NavBar goes first; retail then tests `this` (its caller already has).
    NavBarCloseService(false);
    Win3DDeleteTree(this);
}

void CNNMissionVendor::OnAcceptResult(MissionVendorAcceptanceInfo const& result)
{
    // FUN_0048d4a0: the open NN_MissionVendor (FUN_0059d9c0 by class name).
    CNNMissionVendor* const window =
        static_cast<CNNMissionVendor*>(Win3DFindByClassName("NN_MissionVendor"));
    if (window == nullptr)
        return;

    // Accepted (+0x08): close at the next Update.
    if (result.m_Accepted)
    {
        window->m_CloseRequested = 1;
        return;
    }

    // Refused: no selection, the reason (+0x0c) as the status text.
    window->m_Selected = -1;
    window->m_StatusText.Destroy();
    window->m_StatusText = result.m_Reason;
    window->RefreshRows();
    window->ShowSelected();
    if (window->m_Selected != -1)
        window->RevealSelectedOffer();
}
