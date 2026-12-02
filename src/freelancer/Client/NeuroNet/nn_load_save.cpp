// The load / save window: building the save list, the buttons, the confirmation flows and the
// loading and saving of a character. See nn_load_save.h.
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_LoadSave.

#include "NeuroNet/nn_load_save.h"

#include "Core/client_state.h"          // QueueLoadGameCharacter (FUN_005b2c70)
#include "Common/Graphics/fade_to_black.h"         // FadeIn (FUN_004120d0)
#include "Interface/event_handler.h"  // HUDPostCommand (FUN_005763b0)
#include "Common/Fonts/ids_strings.h"           // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h"         // Get/SetClientMouseCursorDrawFlag (FUN_0041dd90 / FUN_0041dda0)
#include "Network/login_mgr.h"             // g_LoginMgr (DAT_0067e7b8), g_Server (DAT_0067ecd0)
#include "NeuroNet/Controls/nn_button_control.h"     // CNNButtonControl::SetMontageMode (FUN_0055bfc0)
#include "NeuroNet/Dialogs/nn_confirm.h"            // NNConfirmOpen (FUN_004889e0)
#include "NeuroNet/Dialogs/nn_error.h"              // NNErrorOpen (FUN_00473c00)
#include "NeuroNet/nn_modal.h"              // NNModalPauseGame / NNModalResumeGame, NNFloatBits
#include "NeuroNet/Controls/nn_text_control.h"       // CNNTextControl (+0x381 / +0x385)
#include "NeuroNet/Controls/nn_ui_pulse.h"           // g_HUDChromeColorRGBA (DAT_00679bb4), g_NNPaletteAmber
#include "Space/player_spawn.h"          // GetPlayerConnectionID (DAT_00673344)
#include "Interface/rich_text_win.h"         // RichTextEditWin
#include "Interface/UIPage/ui_scroll.h"             // CUIScroll::SetRange (FUN_00595d60)
#include "Interface/win3d.h"
#include "Interface/win3d_renderables.h"     // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"

#include "common_archetype.h"      // Archetype::GetShip
#include "common_misc.h"           // filetime_to_wstring
#include "server_pub.h"         // IServer::SaveGame
#include "common_universe.h"       // Universe::get_system
#include "dacom.h"                 // FDUMP
#include "string_ids.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// Retail DAT_00671f14 -- WINFACTORY<NN_LoadSave> static (LAB_00485930 -> FUN_00488ca0; Create
// FUN_00488d10; atexit LAB_00485950 -> FUN_00579380).
CWinfactory<CNNLoadSave> g_NNLoadSaveFactory("NN_LoadSave");

wchar_t g_NNLoadSaveText[0x100];

namespace
{
    char const g_NNLoadSaveCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_LoadSave.cpp"; // 005d1e40
    char const g_BlackPlaneMesh[] = "Interface\\NeuroNet\\MISC_bigblackplane.3db";         // 005d21b0
    char const g_FrameMesh[] = "Interface\\LoadSave\\LS_background.cmp";                   // 005d2174
    char const g_ButtonMesh[] = "Interface\\LoadSave\\FRONT_button.cmp";                   // 005d2130
    char const g_InfoFrameMesh[] = "Interface\\LoadSave\\FRONT_infowindow.cmp";            // 005d2018
    char const g_DescripButtonMesh[] = "Interface\\LoadSave\\LS_bottomframe.3db";          // 005d1ecc
    char const g_CloseMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";                    // 005d01d0
    // DAT_005c8ce0 -- an empty wide string.
    wchar_t const g_EmptyText[] = L"";

    // Win3D +0x6c bits 0..1 (FUN_005a0c30's pair): set = shown.
    void ShowControl(CWin3D* control)
    {
        control->m_Flags = (unsigned char)(control->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    }

    void HideControl(CWin3D* control)
    {
        control->m_Flags = (unsigned char)(control->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }
}

CNNLoadSave::CNNLoadSave()
    : m_CursorDrawFlag(0)
    , m_Mode(0)
    , m_ConfirmMode(LOAD_SAVE_CONFIRM_NONE)
    , m_ExitToMainMenu(0)
    , m_SaveAllowed(1)
    , m_ListRefreshed(1)
    , Pad33f(0)
    , m_EntriesAllocator(0)
    , m_SaveNamePrefixLength(0)
    , m_NextSaveNumber(0)
    , m_Title(nullptr)
    , m_VisibleRows(0)
    , m_Scroll(nullptr)
    , m_DescripText(nullptr)
    , m_DescripButton(nullptr)
    , m_DescripEdit(nullptr)
    , m_CloseButton(nullptr)
{
    // FUN_00485960. Retail leaves the rest to Create, which writes it before it is read; the
    // port zeroes it here.
    Pad331[0] = 0;
    Pad331[1] = 0;
    Pad331[2] = 0;
    m_SaveName[0] = 0;
    for (int index = 0; index < 5; ++index)
    {
        m_Buttons[index] = nullptr;
        m_ButtonTexts[index] = nullptr;
        m_ButtonEnabled[index] = 0;
    }
    Pad5d9[0] = 0;
    Pad5d9[1] = 0;
    Pad5d9[2] = 0;
    for (int index = 0; index < 3; ++index)
    {
        m_NameListOffset[index] = 0.0f;
        m_TimeListOffset[index] = 0.0f;
    }
    for (int index = 0; index < 4; ++index)
    {
        m_InfoTitles[index] = nullptr;
        m_InfoValues[index] = nullptr;
    }
}

CNNLoadSave::~CNNLoadSave()
{
    // FUN_00485a60; the member and base destructors do the work.
}

bool CNNLoadSave::Create(CWin3D* newParent, void* data)
{
    // LAB_00485be0 (RET 8, 0x26c-byte frame). No null test on Data (0x00485c07).
    m_Mode = *static_cast<int const*>(data);

    Vector const zero = {0.0f, 0.0f, 0.0f};
    float const zFar = NNFloatBits(0xbf866666); // -1.05

    Vector const planePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl("LoadSave_BlackPlane", g_BlackPlaneMesh, &planePosition, nullptr, &zero, 0, 0,
                        0, 1, 1, 0, 1, 0, 0, 0, &zero); // FUN_005a0db0

    // {0.14, 0, -1.05}
    Vector const framePosition = {NNFloatBits(0x3e0f5c29), 0.0f, zFar};
    CreateStaticControl("LoadSave_Frame", g_FrameMesh, &framePosition, nullptr, &zero, 0, 0, 0, 1, 1,
                        0, 1, 0, 0, 0, &zero);

    // {0.145, 0.25, -1.05}, 0.27 x 0.03 (FUN_005a0e30).
    Vector const titlePosition = {NNFloatBits(0x3e147ae1), NNFloatBits(0x3e800000), zFar};
    m_Title = CreateTextControl("LoadSave_Title", "PageHeader", &titlePosition, nullptr,
                              NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f), 1.0f, 0, 1, 0, 0);
    m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x586, 0);

    // The five buttons (FUN_005a0c90). Save and Load share {-0.33, 0.27, -1.05}; Delete, Main
    // Menu and Resume step down by 0.0916 / 0.1832 / 0.2748 (one float subtraction each). Half
    // extents {0.089, 0.021, 0}.
    float const buttonX = NNFloatBits(0xbea8f5c2);
    float const buttonY = NNFloatBits(0x3e8a3d71);
    Vector const buttonHalf = {NNFloatBits(0x3db645a2), NNFloatBits(0x3cac0831), 0.0f};
    Vector const savePosition = {buttonX, buttonY, zFar};
    m_Buttons[0] = CreateButtonControl("LoadSave_SaveGame", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &savePosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_SAVE_GAME_TYPED_DESCRIPTION, 0, 0);
    m_Buttons[1] = CreateButtonControl("LoadSave_LoadGame", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &savePosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_LOAD_THE_SELECTED_SAVEGAME, 0, 0);
    Vector const deletePosition = {buttonX, buttonY - NNFloatBits(0x3dbb98c8), zFar};
    m_Buttons[2] = CreateButtonControl("LoadSave_Delete", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &deletePosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_DELETE_THE_SELECTED_SAVEGAME, 0, 0);
    Vector const mainMenuPosition = {buttonX, buttonY - NNFloatBits(0x3e3b98c8), zFar};
    m_Buttons[3] = CreateButtonControl("LoadSave_MainMenu", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &mainMenuPosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_RETURN_MAIN_MENU, 0,
                                     0);
    Vector const resumePosition = {buttonX, buttonY - NNFloatBits(0x3e8cb296), zFar};
    m_Buttons[4] = CreateButtonControl("LoadSave_ResumeGame", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &resumePosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_RETURN_TO_GAME, 0, 0);

    // No null test.
    for (int index = 0; index < 5; ++index)
        m_Buttons[index]->SetMontageMode(1);

    // The captions (FUN_005a0e30): Y = the button row's Y + 0.0018 (Save, Load), - 0.0898,
    // - 0.1814, - 0.273.
    Vector const saveTextPosition = {buttonX, buttonY + NNFloatBits(0x3aebedfa), zFar};
    m_ButtonTexts[0] = CreateTextControl("LoadSave_SaveGameText", "ButtonText", &saveTextPosition,
                                       nullptr, NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f),
                                       1.0f, 0, 1, 0, 0);
    m_ButtonTexts[1] = CreateTextControl("LoadSave_LoadGameText", "ButtonText", &saveTextPosition,
                                       nullptr, NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f),
                                       1.0f, 0, 1, 0, 0);
    Vector const deleteTextPosition = {buttonX, buttonY - NNFloatBits(0x3db7e910), zFar};
    m_ButtonTexts[2] = CreateTextControl("LoadSave_DeleteText", "ButtonText", &deleteTextPosition,
                                       nullptr, NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f),
                                       1.0f, 0, 1, 0, 0);
    Vector const mainMenuTextPosition = {buttonX, buttonY - NNFloatBits(0x3e39c0ec), zFar};
    m_ButtonTexts[3] = CreateTextControl("LoadSave_MainMenuText", "ButtonText",
                                       &mainMenuTextPosition, nullptr, NNFloatBits(0x3e8a3d71),
                                       NNFloatBits(0x3cf5c28f), 1.0f, 0, 1, 0, 0);
    Vector const resumeTextPosition = {buttonX, buttonY - NNFloatBits(0x3e8bc6a8), zFar};
    m_ButtonTexts[4] = CreateTextControl("LoadSave_ResumeGameText", "ButtonText",
                                       &resumeTextPosition, nullptr, NNFloatBits(0x3e8a3d71),
                                       NNFloatBits(0x3cf5c28f), 1.0f, 0, 1, 0, 0);

    for (int index = 0; index < 5; ++index)
        m_ButtonTexts[index]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)(0x587 + index), 0);

    // Each caption's +0x381 = DAT_00679bb4 and +0x385 = DAT_00679ba4 (two unaligned dwords).
    for (int index = 0; index < 5; ++index)
        m_ButtonEnabled[index] = 0;
    for (int index = 0; index < 5; ++index)
    {
        CNNTextControl* const text = m_ButtonTexts[index];
        memcpy(text->m_BlinkColourOn, g_HUDChromeColorRGBA, sizeof(text->m_BlinkColourOn));
        memcpy(text->m_BlinkColourOff, &g_NNPaletteAmber, sizeof(g_NNPaletteAmber));
    }

    // {-0.33, -0.2, -1.05}
    Vector const infoFramePosition = {buttonX, NNFloatBits(0xbe4ccccd), zFar};
    CreateStaticControl("LoadSave_InfoFrame", g_InfoFrameMesh, &infoFramePosition, nullptr, &zero, 0,
                        0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);

    // The info texts, from {-0.32, -0.125, -1.05} down by 0, 0.02, 0.0425, 0.0625, 0.085, 0.105,
    // 0.1275, 0.1475; created title, data, title, data...
    float const infoX = NNFloatBits(0xbea3d70a);
    float const infoY = NNFloatBits(0xbe000000);
    float const infoWidth = NNFloatBits(0x3e800000);
    float const infoHeight = NNFloatBits(0x3ca3d70a);
    char const* const infoTitleNames[4] = {"LoadSave_InfoLocationTitle",
                                           "LoadSave_InfoCreditsTitle", "LoadSave_InfoRankTitle",
                                           "LoadSave_InfoShipTitle"};
    char const* const infoDataNames[4] = {"LoadSave_InfoLocationData", "LoadSave_InfoCreditsData",
                                          "LoadSave_InfoRankData", "LoadSave_InfoShipData"};
    {
        // Spelled out per text so every subtraction is retail's single float FSUB.
        Vector const locationTitlePosition = {infoX, infoY, zFar};
        m_InfoTitles[0] = CreateTextControl(infoTitleNames[0], "Normal", &locationTitlePosition,
                                          nullptr, infoWidth, infoHeight, 1.0f, 0, 0, 0, 0);
        Vector const locationDataPosition = {infoX, infoY - NNFloatBits(0x3ca3d70a), zFar};
        m_InfoValues[0] = CreateTextControl(infoDataNames[0], "Normal", &locationDataPosition,
                                          nullptr, infoWidth, infoHeight, 1.0f, 0, 0, 0, 0);
        Vector const creditsTitlePosition = {infoX, infoY - NNFloatBits(0x3d2e147b), zFar};
        m_InfoTitles[1] = CreateTextControl(infoTitleNames[1], "Normal", &creditsTitlePosition,
                                          nullptr, infoWidth, infoHeight, 1.0f, 0, 0, 0, 0);
        Vector const creditsDataPosition = {infoX, infoY - NNFloatBits(0x3d800000), zFar};
        m_InfoValues[1] = CreateTextControl(infoDataNames[1], "Normal", &creditsDataPosition,
                                          nullptr, infoWidth, infoHeight, 1.0f, 0, 0, 0, 0);
        Vector const rankTitlePosition = {infoX, infoY - NNFloatBits(0x3dae147b), zFar};
        m_InfoTitles[2] = CreateTextControl(infoTitleNames[2], "Normal", &rankTitlePosition, nullptr,
                                          infoWidth, infoHeight, 1.0f, 0, 0, 0, 0);
        Vector const rankDataPosition = {infoX, infoY - NNFloatBits(0x3dd70a3e), zFar};
        m_InfoValues[2] = CreateTextControl(infoDataNames[2], "Normal", &rankDataPosition, nullptr,
                                          infoWidth, infoHeight, 1.0f, 0, 0, 0, 0);
        Vector const shipTitlePosition = {infoX, infoY - NNFloatBits(0x3e028f5c), zFar};
        m_InfoTitles[3] = CreateTextControl(infoTitleNames[3], "Normal", &shipTitlePosition, nullptr,
                                          infoWidth, infoHeight, 1.0f, 0, 0, 0, 0);
        Vector const shipDataPosition = {infoX, infoY - NNFloatBits(0x3e170a3e), zFar};
        m_InfoValues[3] = CreateTextControl(infoDataNames[3], "Normal", &shipDataPosition, nullptr,
                                          infoWidth, infoHeight, 1.0f, 0, 0, 0, 0);
    }

    m_InfoTitles[0]->SetProperty(TEXT_PROP_SET_IDS, 0x593, 0);
    m_InfoTitles[1]->SetProperty(TEXT_PROP_SET_IDS, 0x594, 0);
    m_InfoTitles[2]->SetProperty(TEXT_PROP_SET_IDS, 0x5ec, 0);
    m_InfoTitles[3]->SetProperty(TEXT_PROP_SET_IDS, 0x591, 0);
    for (int index = 0; index < 4; ++index)
        m_InfoValues[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_EmptyText), 0);

    // Height and text scale are computed in double (DAT_005d1f10 / DAT_005d1f08) and stored as
    // float.
    m_VisibleRows = m_Mode == NN_LOAD_SAVE_MODE_SAVE ? 0x10 : 0x14;
    float const listHeight = (float)(0.032538 * (double)m_VisibleRows);
    float const listTextScale = (float)(0.01773 / (double)m_VisibleRows);
    float listY = NNFloatBits(0x3de147ae);
    if (m_Mode != NN_LOAD_SAVE_MODE_SAVE)
        listY = NNFloatBits(0x3e570a3d);

    // Width 0.4, offset {-0.142, Y, -1.05}.
    m_NameList.Create(this, nullptr);
    m_NameList.m_Height = listHeight;
    m_NameList.m_VisibleRows = m_VisibleRows;
    m_NameList.m_DrawFrame = 0;
    m_NameList.m_DrawRowRules = 1;
    m_NameList.m_Width = NNFloatBits(0x3ecccccd);
    m_NameList.m_TextScale = listTextScale;
    m_NameListOffset[0] = NNFloatBits(0xbe116873);
    m_NameListOffset[1] = listY;
    m_NameListOffset[2] = zFar;

    // Width 0.14, offset {0.258, Y, -1.05}.
    m_TimeList.Create(this, nullptr);
    m_TimeList.m_Height = listHeight;
    m_TimeList.m_DrawFrame = 0;
    m_TimeList.m_DrawRowRules = 1;
    m_TimeList.m_Width = NNFloatBits(0x3e0f5c2a);
    m_TimeList.m_VisibleRows = m_VisibleRows;
    m_TimeList.m_TextScale = listTextScale;
    m_TimeListOffset[0] = NNFloatBits(0x3e841894);
    m_TimeListOffset[1] = listY;
    m_TimeListOffset[2] = zFar;

    if (m_Mode == NN_LOAD_SAVE_MODE_SAVE)
    {
        // FUN_005a1900; the edit is not null-tested.
        float const descripX = NNFloatBits(0x3e000000);
        float const descripY = NNFloatBits(0x3e21cac1);
        Vector const editPosition = {descripX - NNFloatBits(0x3e851eb8),
                                     descripY + NNFloatBits(0x3c75c28f), zFar};
        m_DescripEdit = CreateUITextEdit("LoadSave_Edit2", &editPosition, NNFloatBits(0x3f051eb8),
                                       NNFloatBits(0x3cf5c28f), const_cast<wchar_t*>(g_EmptyText));
        m_DescripEdit->SetMaxLength(0x1e);
        m_DescripEdit->Activate();

        Vector const descripPosition = {descripX, descripY, zFar};
        Vector const descripHalf = {NNFloatBits(0x3e8a3d71), NNFloatBits(0x3ced9168), 0.0f};
        m_DescripButton = CreateButtonControl("LoadSave_DescripButton", g_DescripButtonMesh, nullptr,
                                            nullptr, nullptr, &descripPosition, nullptr,
                                            &descripHalf, 0, 0, 1, 0, IDS_TIP_SPECIFIES_DESCRIPTION_SAVEGAME, 0, 0);
        m_DescripButton->SetMontageMode(1);
        m_DescripButton->SetProperty(BUTTON_PROP_NO_MESH_RENDER, 1, 0);

        Vector const descripTextPosition = {NNFloatBits(0xbc1374bc), NNFloatBits(0x3e50e560),
                                            zFar};
        m_DescripText = CreateTextControl("LoadSave_DescripText", "ListText", &descripTextPosition,
                                        nullptr, NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f),
                                        1.0f, 0, 0, 0, 0);
        m_DescripText->SetProperty(TEXT_PROP_SET_IDS, 0x592, 0);
    }
    else
    {
        m_DescripEdit = nullptr;
        m_DescripButton = nullptr;
        m_DescripText = nullptr;
    }

    // FUN_005a17e0; Y / H 0.107 / 0.37 in save mode, else 0.21 / 0.465.
    float scrollY = NNFloatBits(0x3e570a3d);
    float scrollHeight = NNFloatBits(0x3eee147b);
    if (m_Mode == NN_LOAD_SAVE_MODE_SAVE)
    {
        scrollY = NNFloatBits(0x3ddb22d1);
        scrollHeight = NNFloatBits(0x3ebd70a4);
    }
    Vector const scrollPosition = {NNFloatBits(0x3ecfdf3c), scrollY, zFar};
    m_Scroll = CreateUIScroll("LoadSave_Scroll", &scrollPosition, NNFloatBits(0x3ca3d70a),
                            scrollHeight, 0, 100, m_VisibleRows, 0);

    // {0.415, 0.26, -1.05}
    Vector const closePosition = {NNFloatBits(0x3ed47ae2), NNFloatBits(0x3e851eb8), zFar};
    Vector const closeHalf = {NNFloatBits(0x3ca3d70a), NNFloatBits(0x3ca3d70a), 0.0f};
    m_CloseButton = CreateButtonControl("LoadSave_Close", g_CloseMesh, nullptr, nullptr, nullptr,
                                      &closePosition, nullptr, &closeHalf, 0, 1, 0, 0, IDS_TIP_CLOSE, 0, 0);
    m_CloseButton->SetMontageMode(1);

    // The buffer is used even after a failed lookup.
    wchar_t prefixText[0x100];
    if (GetIDsStringWWithRawFallback(IDS_SAVE_LOWERCASE, prefixText, 0x100) == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find string resource %d\n", g_NNLoadSaveCpp,
              0x18e, 0x65d);
    }
    m_SaveNamePrefix.assign(prefixText, wcslen(prefixText));
    m_SaveNamePrefixLength = (int)wcslen(m_SaveNamePrefix.c_str());
    m_NextSaveNumber = 1;

    if (m_Mode == NN_LOAD_SAVE_MODE_LOAD)
    {
        m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x588, 0);
        HideControl(m_Buttons[0]);
        ShowControl(m_Buttons[1]);
        HideControl(m_ButtonTexts[0]);
        ShowControl(m_ButtonTexts[1]);
    }
    else if (m_Mode == NN_LOAD_SAVE_MODE_SAVE)
    {
        m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x587, 0);
        ShowControl(m_Buttons[0]);
        HideControl(m_Buttons[1]);
        ShowControl(m_ButtonTexts[0]);
        HideControl(m_ButtonTexts[1]);
    }
    else if (m_Mode == NN_LOAD_SAVE_MODE_STORY_STAR)
    {
        m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x588, 0);
        HideControl(m_Buttons[0]);
        ShowControl(m_Buttons[1]);
        HideControl(m_ButtonTexts[0]);
        ShowControl(m_ButtonTexts[1]);
        HideControl(m_Buttons[2]);
        HideControl(m_Buttons[4]);
        HideControl(m_ButtonTexts[2]);
        HideControl(m_ButtonTexts[4]);
        HideControl(m_CloseButton);
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid load/save mode %d\n", g_NNLoadSaveCpp, 0x1bc,
              m_Mode);
    }

    m_DrawLayer = 0x6e;
    m_DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame(); // FUN_004a7670
    RegisterEvent(USER_CANCEL); // FUN_005760d0 on the +0x32c face
    RefreshSaveList();
    SelectSave(-1);
    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CNNLoadSave::ResumeAndDelete()
{
    NNModalResumeGame(m_CursorDrawFlag);
    m_NameList.Destroy();
    m_TimeList.Destroy();
    ReleaseMouse();
    Win3DDeleteTree(this); // FUN_0043d2a0, inlined in retail
}

void CNNLoadSave::ClearListsAndSelection()
{
    m_NameList.m_ItemCount = 0;
    m_NameList.m_SelectedIndex = -1;
    m_TimeList.m_ItemCount = 0;
    m_TimeList.m_SelectedIndex = -1;
    SelectSave(-1);
}

CWinControl* CNNLoadSave::ButtonTextFor(uintptr_t button) const
{
    // Port-only helper for the lookup retail inlines at 0x00487067 and 0x004870f0.
    for (int index = 0; index < 5; ++index)
    {
        if (button == reinterpret_cast<uintptr_t>(m_Buttons[index]))
            return m_ButtonTexts[index];
    }
    return nullptr;
}

bool CNNLoadSave::OnEvent(unsigned msgID)
{
    // LAB_00486b80 (RET 4): only USER_CANCEL (0xf), which is consumed either way; mode 3 keeps
    // the window.
    if (msgID != USER_CANCEL)
        return false;
    if (m_Mode != NN_LOAD_SAVE_MODE_STORY_STAR)
        ResumeAndDelete();
    return true;
}

void CNNLoadSave::Draw()
{
    // FUN_00486c10: the software cursor is forced on.
    if (GetClientMouseCursorDrawFlag() == 0)
        SetClientMouseCursorDrawFlag(1);
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
    if (m_ListRefreshed != 0)
        m_SaveAllowed = 1;
}

bool CNNLoadSave::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_00486c50 (RET 0xc): the list clicks (0xf001 / 0xf002), NN_Confirm's answer (0x3006)
    // and USER_CANCEL / USER_ENTER relays (0xf003 / 0xf004) go on to slot 42; always false.
    if (msg == WIN_MSG_PRESS || msg == WIN_MSG_DOUBLE_CLICK || msg == WIN_MSG_CONFIRM_ANSWER || msg == WIN_MSG_ESCAPE || msg == WIN_MSG_ENTER)
        SetProperty((int)msg, a, b);
    return false;
}

intptr_t CNNLoadSave::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00486ca0 (RET 0xc). Every path returns 0; nothing reaches WinControl's switch.
    wchar_t format[0x400];
    wchar_t text[0x400];

    if ((unsigned)msg > 0x3006)
    {
        // 0xf001..0xf004 (jump table 0x00487534).
        int const row = (int)b;
        switch ((unsigned)msg)
        {
        case WIN_MSG_PRESS:
        {
            // A list click; the date list follows the name list.
            if (row >= -1)
            {
                if (row < m_NameList.m_ItemCount)
                    m_NameList.m_SelectedIndex = row;
                if (row >= -1 && row < m_TimeList.m_ItemCount)
                    m_TimeList.m_SelectedIndex = row;
            }
            int const selected = m_NameList.m_SelectedIndex;
            if (selected >= -1 && selected < m_TimeList.m_ItemCount)
                m_TimeList.m_SelectedIndex = selected;
            SelectSave(selected);
            return 0;
        }
        case WIN_MSG_DOUBLE_CLICK:
        {
            // A double click loads, in modes 1 and 3.
            if (m_Mode != NN_LOAD_SAVE_MODE_LOAD && m_Mode != NN_LOAD_SAVE_MODE_STORY_STAR)
                return 0;
            if (row >= -1)
            {
                if (row < m_NameList.m_ItemCount)
                    m_NameList.m_SelectedIndex = row;
                if (row >= -1 && row < m_TimeList.m_ItemCount)
                    m_TimeList.m_SelectedIndex = row;
            }
            int const selected = m_NameList.m_SelectedIndex;
            if (selected >= -1 && selected < m_TimeList.m_ItemCount)
                m_TimeList.m_SelectedIndex = selected;
            SelectSave(selected);
            if (selected == -1)
                return 0;
            LoadSave(selected);
            return 0;
        }
        case WIN_MSG_ESCAPE:
            // USER_CANCEL through the Event::Handler face's slot 0.
            OnEvent(0xf);
            return 0;
        case WIN_MSG_ENTER:
            if (m_SaveAllowed != 0 && m_Mode == NN_LOAD_SAVE_MODE_SAVE)
                SaveGame();
            return 0;
        default:
            return 0;
        }
    }

    if (msg == WIN_MSG_CONFIRM_ANSWER)
    {
        // NN_Confirm answered (A == 1 yes) the question +0x338 names.
        switch (m_ConfirmMode)
        {
        case LOAD_SAVE_CONFIRM_DELETE:
            // Delete the selected save (FUN_005aa8f0 on DAT_0067e7b8).
            if (a == 1 && m_NameList.m_SelectedIndex != -1)
            {
                CharacterID id;
                memcpy(&id, &m_Entries[m_NameList.m_SelectedIndex].info->id, sizeof(CharacterID));
                m_Entries.clear();
                ClearListsAndSelection();
                if (g_LoginMgr.DestroyCharacter(id) != 1)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_NNLoadSaveCpp, 0x3ab,
                          "Failed to delete character\n");
                }
                RefreshSaveList();
            }
            break;
        case LOAD_SAVE_CONFIRM_MAIN_MENU:
            // Back to the main menu at the next Update.
            if (a == 1)
                m_ExitToMainMenu = 1;
            break;
        case LOAD_SAVE_CONFIRM_SAVE_FAILED:
            break;
        case LOAD_SAVE_CONFIRM_OVERWRITE:
            // Overwrite: the save FUN_00487550 would have made, with +0x368 as the character.
            if (a == 1)
            {
                CharacterID id;
                memcpy(&id, &m_OverwriteID, sizeof(CharacterID));
                m_Entries.clear(); // FUN_00488c20
                ClearListsAndSelection();
                m_SaveAllowed = 0;
                m_ListRefreshed = 0;
                if (g_Server != nullptr)
                {
                    g_Server->SaveGame(id, m_SaveName, GetPlayerConnectionID()); // +0xe8
                }
                else
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_NNLoadSaveCpp, 0x366,
                          "No server, cannot save\n");
                }
                RefreshSaveList();
                m_ListRefreshed = 1;
            }
            break;
        default:
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid confirmation mode %d\n", g_NNLoadSaveCpp,
                  0x2dc, m_ConfirmMode);
            break;
        }
        m_ConfirmMode = LOAD_SAVE_CONFIRM_NONE;
        if (m_DescripEdit != nullptr)
            m_DescripEdit->Activate();
        m_NameList.m_Selectable = 1;
        m_TimeList.m_Selectable = 1;
        return 0;
    }

    switch (msg)
    {
    case WIN_PROP_PLACE_AT_OFFSET:
    {
        // Each list goes to the window position plus its offset (float adds).
        float const* const offset3 = reinterpret_cast<float const*>(a);
        SetOffset(offset3[0], offset3[1], offset3[2]);
        SetPosition(&m_Position);
        Vector const namePosition = {m_Position.x + m_NameListOffset[0],
                                     m_Position.y + m_NameListOffset[1],
                                     m_Position.z + m_NameListOffset[2]};
        m_NameList.SetPosition(&namePosition);
        Vector const timePosition = {m_Position.x + m_TimeListOffset[0],
                                     m_Position.y + m_TimeListOffset[1],
                                     m_Position.z + m_TimeListOffset[2]};
        m_TimeList.SetPosition(&timePosition);
        return 0;
    }
    case WIN_NOTIFY_CLICK:
    {
        // A button was pressed (A = the sender).
        if (a == reinterpret_cast<uintptr_t>(m_Buttons[0]))
        {
            if (m_ButtonEnabled[0] != 0)
                SaveGame();
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_Buttons[1]))
        {
            if (m_ButtonEnabled[1] == 0 || m_NameList.m_SelectedIndex == -1)
                return 0;
            LoadSave(m_NameList.m_SelectedIndex);
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_Buttons[2]))
        {
            // "Delete <name>?"
            if (m_ButtonEnabled[2] == 0 || m_NameList.m_SelectedIndex == -1)
                return 0;
            wchar_t const* const name = m_Entries[m_NameList.m_SelectedIndex].name.c_str();
            m_ConfirmMode = LOAD_SAVE_CONFIRM_DELETE;
            if (m_DescripEdit != nullptr)
                m_DescripEdit->Deactivate(false); // FUN_0057c7d0(0)
            GetIDsStringWWithRawFallback(IDS_CONFIRM_DELETE_FORMAT, format, 0x400);
            // MSVCRT swprintf has no count in retail; the port bounds it by the buffer.
            swprintf(text, 0x400, format, name);
            NNConfirmOpen(this, text, "ConfirmPlayerText");
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_Buttons[3]))
        {
            // "Quit to the main menu?"; both lists stop taking clicks while it is up.
            if (m_ButtonEnabled[3] == 0)
                return 0;
            GetIDsStringWWithRawFallback(IDS_QUIT_TO_MAIN_MENU, text, 0x400);
            m_ConfirmMode = LOAD_SAVE_CONFIRM_MAIN_MENU;
            if (m_DescripEdit != nullptr)
                m_DescripEdit->Deactivate(false);
            m_NameList.m_Selectable = 0;
            m_TimeList.m_Selectable = 0;
            NNConfirmOpen(this, text, nullptr);
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_Buttons[4]))
        {
            // Resume: ResumeAndDelete's steps; here retail calls FUN_0043d2a0(this) rather than
            // inlining it.
            if (m_ButtonEnabled[4] == 0)
                return 0;
            NNModalResumeGame(m_CursorDrawFlag);
            m_NameList.Destroy();
            m_TimeList.Destroy();
            ReleaseMouse();
            Win3DDeleteTree(this);
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_DescripButton))
            return 0;
        if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
        {
            ResumeAndDelete();
            return 0;
        }
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_NNLoadSaveCpp, 0x260, "Unknown button\n");
        return 0;
    }
    case WIN_NOTIFY_HIGHLIGHT:
    {
        // The pointer entered a button: its caption, when shown, highlights.
        CWinControl* const caption = ButtonTextFor(a);
        if (caption == nullptr || (caption->m_Flags & WIN3D_ACTIVE) == 0)
            return 0;
        caption->SetProperty(WIN_PROP_BLINK, 1, 0);
        return 0;
    }
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        // It left: the colour goes back to DAT_00679bb4.
        CWinControl* const caption = ButtonTextFor(a);
        if (caption == nullptr || (caption->m_Flags & WIN3D_ACTIVE) == 0)
            return 0;
        caption->SetProperty(WIN_PROP_BLINK, 0, 0);
        caption->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(g_HUDChromeColorRGBA), 0);
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
        // The scroll bar moved: B is the first visible row of both lists.
        m_NameList.m_FirstVisible = (int)b;
        m_TimeList.m_FirstVisible = (int)b;
        return 0;
    default:
        return 0;
    }
}

void CNNLoadSave::SaveGame()
{
    // FUN_00487550.
    NNLoadSaveEntry const* selected = nullptr;
    if (m_NameList.m_SelectedIndex != -1)
    {
        selected = &m_Entries[m_NameList.m_SelectedIndex];
        m_OverwriteID = selected->info->id;
    }

    if (m_DescripEdit != nullptr)
        m_DescripEdit->GetText(m_SaveName, 0x1f);
    else
        m_SaveName[0] = 0;

    // A different name than the selected row's makes a new save.
    if (selected != nullptr)
    {
        if (wcscmp(selected->name.c_str(), m_SaveName) != 0)
            m_OverwriteID.m_Buffer[0] = 0;
    }

    // No name: the prefix and the next number.
    if (m_SaveName[0] == 0)
    {
        wcscpy(m_SaveName, m_SaveNamePrefix.c_str());
        _ltow(m_NextSaveNumber, m_SaveName + m_SaveNamePrefixLength, 10);
    }

    if (m_OverwriteID.m_Buffer[0] != 0)
    {
        // "Overwrite?"; retail inlines FUN_004889e0 here.
        wchar_t text[0x400];
        GetIDsStringWWithRawFallback(IDS_CONFIRM_OVERWRITE_SAVE, text, 0x400);
        m_ConfirmMode = LOAD_SAVE_CONFIRM_OVERWRITE;
        if (m_DescripEdit != nullptr)
            m_DescripEdit->Deactivate(false);
        m_NameList.m_Selectable = 0;
        m_TimeList.m_Selectable = 0;
        NNConfirmOpen(this, text, "ConfirmText");
        return;
    }

    // IServer::SaveGame is slot +0xe8.
    CharacterID id;
    memcpy(&id, &m_OverwriteID, sizeof(CharacterID));
    m_Entries.clear();
    ClearListsAndSelection();
    m_SaveAllowed = 0;
    m_ListRefreshed = 0;
    if (g_Server != nullptr)
    {
        g_Server->SaveGame(id, m_SaveName, GetPlayerConnectionID());
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_NNLoadSaveCpp, 0x366,
              "No server, cannot save\n");
    }
    RefreshSaveList();
    m_ListRefreshed = 1;
}

void CNNLoadSave::RefreshSaveList()
{
    // FUN_004877f0.
    m_Entries.clear();

    if (g_LoginMgr.RequestCharacterInfo() == 1)
    {
        int count = 0;
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        while (g_LoginMgr.m_Characters.Traverse(node, true))
            count = count + 1;
        if (m_Entries.capacity() < (size_t)count)
            m_Entries.reserve((size_t)count);

        // One row per record that is not the restart save (+0x200).
        for (int index = 0; index < count; ++index)
        {
            CharacterSet::CharacterInfo* const info = g_LoginMgr.CharacterAt(index);
            if (info->isRestart != 0)
                continue;
            NNLoadSaveEntry entry;
            entry.info = info;
            wchar_t const* const entryText = NNLoadSaveEntryText(info);
            entry.name.assign(entryText, wcslen(entryText));
            wchar_t const* const timeText =
                FiletimeToWstring(*reinterpret_cast<_FILETIME const*>(&info->timestampLow));
            entry.time.assign(timeText, wcslen(timeText));
            m_Entries.push_back(entry);
        }

        // Saves failed while away (DAT_0067e984).
        if (g_LoginMgr.m_SaveFailureCount != 0)
        {
            m_ConfirmMode = LOAD_SAVE_CONFIRM_SAVE_FAILED;
            if (m_DescripEdit != nullptr)
                m_DescripEdit->Deactivate(false);
            NNErrorOpen(IDS_ERR_SAVE_FAILED, this);
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_NNLoadSaveCpp, 0x446,
              "Failed to retrieve available save games\n");
    }

    // The next generated number: the largest N among rows named <prefix>N (N <= 1000000000),
    // plus 1.
    int largest = 0;
    for (size_t index = 0; index < m_Entries.size(); ++index)
    {
        wchar_t const* const name = m_Entries[index].name.c_str();
        if (wcsncmp(name, m_SaveNamePrefix.c_str(), (size_t)m_SaveNamePrefixLength) != 0)
            continue;
        wchar_t* end = nullptr;
        long const value = wcstol(name + m_SaveNamePrefixLength, &end, 10);
        if (end == nullptr || *end != 0)
            continue;
        if (value > 1000000000)
            continue;
        if (value <= largest)
            continue;
        largest = (int)value;
    }
    m_NextSaveNumber = largest + 1;

    int count = (int)m_Entries.size();
    if (count > 0x100)
        count = 0x100;
    m_NameList.m_ItemCount = count;
    m_TimeList.m_ItemCount = count;
    for (int index = 0; index < count; ++index)
    {
        m_NameList.SetItemText(index, m_Entries[index].name.c_str());
        m_TimeList.SetItemText(index, m_Entries[index].time.c_str());
    }

    if (count - m_VisibleRows + 1 <= 1)
    {
        m_Scroll->SetRange(0.0f, 1.0f);
        HideControl(m_Scroll);
    }
    else
    {
        m_Scroll->SetRange(0.0f, (float)count);
        ShowControl(m_Scroll);
    }
}

void CNNLoadSave::SelectSave(int index)
{
    // FUN_00487cb0 (RET 4).
    if (index == -1)
    {
        for (int value = 0; value < 4; ++value)
            m_InfoValues[value]->SetProperty(TEXT_PROP_SET_IDS, 0x595, 0);
        if (m_DescripEdit != nullptr)
            m_DescripEdit->ClearText();
        m_ButtonTexts[0]->Enable();
        m_ButtonEnabled[0] = 1;
        m_ButtonTexts[1]->Disable();
        m_ButtonEnabled[1] = 0;
        m_ButtonTexts[2]->Disable();
        m_ButtonEnabled[2] = 0;
        m_ButtonTexts[3]->Enable();
        m_ButtonEnabled[3] = 1;
        m_ButtonTexts[4]->Enable();
        m_ButtonEnabled[4] = 1;
        return;
    }

    int const count = (int)m_Entries.size();
    if (index < 0 || index >= count)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid index %d for savegame\n", g_NNLoadSaveCpp,
              0x4ea, index);
        return;
    }

    CharacterSet::CharacterInfo const* const info = m_Entries[index].info;

    Universe::ISystem const* const system = Universe::GetSystem(info->systemID);
    if (system != nullptr)
        m_InfoValues[0]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)system->GetStridName(), 0);
    else
        m_InfoValues[0]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_EmptyText), 0);

    // L"%d" is 005d0ec4.
    wchar_t number[0x400];
    swprintf(number, 0x400, L"%d", info->money);
    m_InfoValues[1]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(number), 0);
    swprintf(number, 0x400, L"%d", info->rank);
    m_InfoValues[2]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(number), 0);

    // GetShip is not null-tested.
    if (info->shipArchetype != 0)
    {
        Archetype::CShipArchetype const* const ship = Archetype::GetShip(info->shipArchetype);
        m_InfoValues[3]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)ship->m_IDsName, 0);
    }
    else
    {
        m_InfoValues[3]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_EmptyText), 0);
    }

    // NNLoadSaveEntryText's body, inlined in retail.
    if (m_DescripEdit != nullptr)
    {
        wchar_t const* description = nullptr;
        if (info->descripStrID != 0)
        {
            if (GetIDsStringWWithRawFallback(info->descripStrID, g_NNLoadSaveText, 0x100) == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find string resource %d\n",
                      g_NNLoadSaveCpp, 0x64d, info->descripStrID);
            }
            description = g_NNLoadSaveText;
        }
        else
        {
            description = info->description.c_str();
        }
        m_DescripEdit->ClearText();
        m_DescripEdit->SetText(description, nullptr);
    }

    // The restart / autosave records (+0x200 / +0x201) cannot be saved over or deleted.
    if (info->isRestart == 0 && info->isAutoSave == 0)
    {
        for (int button = 0; button < 5; ++button)
        {
            m_ButtonTexts[button]->Enable();
            m_ButtonEnabled[button] = 1;
        }
        return;
    }
    m_ButtonTexts[0]->Disable();
    m_ButtonEnabled[0] = 0;
    m_ButtonTexts[1]->Enable();
    m_ButtonEnabled[1] = 1;
    m_ButtonTexts[2]->Disable();
    m_ButtonEnabled[2] = 0;
    m_ButtonTexts[3]->Enable();
    m_ButtonEnabled[3] = 1;
    m_ButtonTexts[4]->Enable();
    m_ButtonEnabled[4] = 1;
}

void CNNLoadSave::LoadSave(int index)
{
    // FUN_004880f0 (RET 4).
    int const count = (int)m_Entries.size();
    if (index < 0 || index >= count)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid index %d for savegame\n", g_NNLoadSaveCpp,
              0x502, index);
        return;
    }
    CharacterSet::CharacterInfo const* const info = m_Entries[index].info;
    QueueLoadGameCharacter(&info->id, info->isAutoSave != 0);
    ResumeAndDelete();
    FadeIn(true);
}

void CNNLoadSave::Update()
{
    // FUN_004881f0.
    CWinControl::Update();

    // Outside the main-menu question, the row under the pointer in either list is highlighted
    // in both (ListBox +0x80).
    if (m_ConfirmMode != LOAD_SAVE_CONFIRM_MAIN_MENU)
    {
        int row = -1;
        if (m_NameList.m_HoverIndex != -1)
            row = m_NameList.m_HoverIndex;
        if (m_TimeList.m_HoverIndex != -1)
            row = m_TimeList.m_HoverIndex;
        if (row >= -1)
        {
            if (row < m_NameList.m_ItemCount)
                m_NameList.m_HighlightIndex = row;
            if (row >= -1 && row < m_TimeList.m_ItemCount)
                m_TimeList.m_HighlightIndex = row;
        }
    }

    // Main menu confirmed: USER_EXIT_GAME (0xc5), then close.
    if (m_ExitToMainMenu == 0)
        return;
    m_ExitToMainMenu = 0;
    HUDPostCommand(USER_EXIT_GAME, 0);
    ResumeAndDelete();
}

void OpenNNLoadSave(int mode)
{
    // FUN_00488970.
    if (Win3DFindByClassName("NN_LoadSave") != nullptr)
        return;
    CWin3D* const created = WinFactoryCreate("NN_LoadSave", "NN_LoadSave", nullptr, &mode);
    if (created == nullptr)
        return;
    CNNLoadSave* const loadSave = static_cast<CNNLoadSave*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    loadSave->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    loadSave->CaptureMouse();
}

wchar_t const* NNLoadSaveEntryText(CharacterSet::CharacterInfo const* info)
{
    // FUN_00488b70 (cdecl).
    if (info->descripStrID != 0)
    {
        if (GetIDsStringWWithRawFallback(info->descripStrID, g_NNLoadSaveText, 0x100) == 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find string resource %d\n",
                  g_NNLoadSaveCpp, 0x64d, info->descripStrID);
        }
        return g_NNLoadSaveText;
    }
    return info->description.c_str();
}
