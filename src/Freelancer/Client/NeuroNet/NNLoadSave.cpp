// The load / save window: building the save list, the buttons, the confirmation flows and the
// loading and saving of a character. See NNLoadSave.h.
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_LoadSave.

#include "NNLoadSave.h"
#include "Common/EqObjArchetype.h"

#include "Core/ClientState.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NeuroNet/Dialogs/NNConfirm.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "NNModal.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"

#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNLoadSave> g_NNLoadSaveFactory("NN_LoadSave");

wchar_t g_NNLoadSaveText[0x100];

// Constants local to this file.
namespace
{
    char const g_NNLoadSaveCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_LoadSave.cpp";
    char const g_BlackPlaneMesh[] = "Interface\\NeuroNet\\MISC_bigblackplane.3db";
    char const g_FrameMesh[] = "Interface\\LoadSave\\LS_background.cmp";
    char const g_ButtonMesh[] = "Interface\\LoadSave\\FRONT_button.cmp";
    char const g_InfoFrameMesh[] = "Interface\\LoadSave\\FRONT_infowindow.cmp";
    char const g_DescripButtonMesh[] = "Interface\\LoadSave\\LS_bottomframe.3db";
    char const g_CloseMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";
    wchar_t const g_EmptyText[] = L"";
} // namespace

// Retail: 0x00485960
CNNLoadSave::CNNLoadSave()
    : m_CursorDrawFlag(0)
    , m_Mode(0)
    , m_ConfirmMode(LOAD_SAVE_CONFIRM_NONE)
    , m_ExitToMainMenu(0)
    , m_SaveAllowed(1)
    , m_ListRefreshed(1)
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
    // The original leaves the rest to Create, which writes it before it is read; here it starts
    // at zero.
    m_SaveName[0] = 0;
    for (int index = 0; index < 5; ++index)
    {
        m_Buttons[index] = nullptr;
        m_ButtonTexts[index] = nullptr;
        m_ButtonEnabled[index] = 0;
    }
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

// Retail: 0x00485a60
CNNLoadSave::~CNNLoadSave()
{
    // The member and base destructors do the work.
}

// Retail: 0x00485be0
bool CNNLoadSave::Create(CWin3D* newParent, void* data)
{
    // No null test on data.
    m_Mode = *static_cast<int const*>(data);

    Vector const zero = {0.0f, 0.0f, 0.0f};
    float const zFar = -1.05f;

    Vector const planePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl("LoadSave_BlackPlane", g_BlackPlaneMesh, &planePosition, nullptr, &zero, 0, 0,
                        0, 1, 1, 0, 1, 0, 0, 0, &zero);

    // {0.14, 0, -1.05}
    Vector const framePosition = {0.14f, 0.0f, zFar};
    CreateStaticControl("LoadSave_Frame", g_FrameMesh, &framePosition, nullptr, &zero, 0, 0, 0, 1, 1,
                        0, 1, 0, 0, 0, &zero);

    // {0.145, 0.25, -1.05}, 0.27 x 0.03.
    Vector const titlePosition = {0.145f, 0.25f, zFar};
    m_Title = CreateTextControl("LoadSave_Title", "PageHeader", &titlePosition, nullptr,
                              0.27f, 0.03f, 1.0f, 0, FONT_ALIGN_CENTER, 0, 0);
    m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x586, 0);

    // The five buttons. Save and Load share {-0.33, 0.27, -1.05}; Delete, Main
    // Menu and Resume step down by 0.0916 / 0.1832 / 0.2748 (one float subtraction each). Half
    // extents {0.089, 0.021, 0}.
    float const buttonX = -0.32999998f;
    float const buttonY = 0.27f;
    Vector const buttonHalf = {0.089f, 0.021f, 0.0f};
    Vector const savePosition = {buttonX, buttonY, zFar};
    m_Buttons[0] = CreateButtonControl("LoadSave_SaveGame", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &savePosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_SAVE_GAME_TYPED_DESCRIPTION, 0, 0);
    m_Buttons[1] = CreateButtonControl("LoadSave_LoadGame", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &savePosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_LOAD_THE_SELECTED_SAVEGAME, 0, 0);
    Vector const deletePosition = {buttonX, buttonY - 0.0916f, zFar};
    m_Buttons[2] = CreateButtonControl("LoadSave_Delete", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &deletePosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_DELETE_THE_SELECTED_SAVEGAME, 0, 0);
    Vector const mainMenuPosition = {buttonX, buttonY - 0.1832f, zFar};
    m_Buttons[3] = CreateButtonControl("LoadSave_MainMenu", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &mainMenuPosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_RETURN_MAIN_MENU, 0,
                                     0);
    Vector const resumePosition = {buttonX, buttonY - 0.2748f, zFar};
    m_Buttons[4] = CreateButtonControl("LoadSave_ResumeGame", g_ButtonMesh, nullptr, nullptr, nullptr,
                                     &resumePosition, nullptr, &buttonHalf, 0, 0, 1, 0, IDS_TIP_RETURN_TO_GAME, 0, 0);

    // No null test.
    for (int index = 0; index < 5; ++index)
        m_Buttons[index]->SetMontageMode(1);

    // The captions: Y = the button row's Y + 0.0018 (Save, Load), - 0.0898,
    // - 0.1814, - 0.273.
    Vector const saveTextPosition = {buttonX, buttonY + 0.0018f, zFar};
    m_ButtonTexts[0] = CreateTextControl("LoadSave_SaveGameText", "ButtonText", &saveTextPosition,
                                       nullptr, 0.27f, 0.03f,
                                       1.0f, 0, FONT_ALIGN_CENTER, 0, 0);
    m_ButtonTexts[1] = CreateTextControl("LoadSave_LoadGameText", "ButtonText", &saveTextPosition,
                                       nullptr, 0.27f, 0.03f,
                                       1.0f, 0, FONT_ALIGN_CENTER, 0, 0);
    Vector const deleteTextPosition = {buttonX, buttonY - 0.0898f, zFar};
    m_ButtonTexts[2] = CreateTextControl("LoadSave_DeleteText", "ButtonText", &deleteTextPosition,
                                       nullptr, 0.27f, 0.03f,
                                       1.0f, 0, FONT_ALIGN_CENTER, 0, 0);
    Vector const mainMenuTextPosition = {buttonX, buttonY - 0.1814f, zFar};
    m_ButtonTexts[3] = CreateTextControl("LoadSave_MainMenuText", "ButtonText",
                                       &mainMenuTextPosition, nullptr, 0.27f,
                                       0.03f, 1.0f, 0, FONT_ALIGN_CENTER, 0, 0);
    Vector const resumeTextPosition = {buttonX, buttonY - 0.273f, zFar};
    m_ButtonTexts[4] = CreateTextControl("LoadSave_ResumeGameText", "ButtonText",
                                       &resumeTextPosition, nullptr, 0.27f,
                                       0.03f, 1.0f, 0, FONT_ALIGN_CENTER, 0, 0);

    for (int index = 0; index < 5; ++index)
        m_ButtonTexts[index]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)(0x587 + index), 0);

    // No button enabled yet; each caption blinks between the HUD chrome colour and amber.
    for (int index = 0; index < 5; ++index)
        m_ButtonEnabled[index] = 0;
    for (int index = 0; index < 5; ++index)
    {
        CNNTextControl* const text = m_ButtonTexts[index];
        text->SetBlinkColourOn(g_HUDChromeColorRGBA);
        text->SetBlinkColourOff(&g_NNPaletteAmber);
    }

    // {-0.33, -0.2, -1.05}
    Vector const infoFramePosition = {buttonX, -0.2f, zFar};
    CreateStaticControl("LoadSave_InfoFrame", g_InfoFrameMesh, &infoFramePosition, nullptr, &zero, 0,
                        0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);

    // The info texts, from {-0.32, -0.125, -1.05} down by 0, 0.02, 0.0425, 0.0625, 0.085, 0.105,
    // 0.1275, 0.1475; created title, data, title, data...
    float const infoX = -0.32f;
    float const infoY = -0.125f;
    float const infoWidth = 0.25f;
    float const infoHeight = 0.02f;
    char const* const infoTitleNames[4] = {"LoadSave_InfoLocationTitle",
                                           "LoadSave_InfoCreditsTitle", "LoadSave_InfoRankTitle",
                                           "LoadSave_InfoShipTitle"};
    char const* const infoDataNames[4] = {"LoadSave_InfoLocationData", "LoadSave_InfoCreditsData",
                                          "LoadSave_InfoRankData", "LoadSave_InfoShipData"};
    {
        // Spelled out per text so every subtraction is a single float subtraction.
        Vector const locationTitlePosition = {infoX, infoY, zFar};
        m_InfoTitles[0] = CreateTextControl(infoTitleNames[0], "Normal", &locationTitlePosition,
                                          nullptr, infoWidth, infoHeight, 1.0f, 0, FONT_ALIGN_START, 0, 0);
        Vector const locationDataPosition = {infoX, infoY - 0.02f, zFar};
        m_InfoValues[0] = CreateTextControl(infoDataNames[0], "Normal", &locationDataPosition,
                                          nullptr, infoWidth, infoHeight, 1.0f, 0, FONT_ALIGN_START, 0, 0);
        Vector const creditsTitlePosition = {infoX, infoY - 0.0425f, zFar};
        m_InfoTitles[1] = CreateTextControl(infoTitleNames[1], "Normal", &creditsTitlePosition,
                                          nullptr, infoWidth, infoHeight, 1.0f, 0, FONT_ALIGN_START, 0, 0);
        Vector const creditsDataPosition = {infoX, infoY - 0.0625f, zFar};
        m_InfoValues[1] = CreateTextControl(infoDataNames[1], "Normal", &creditsDataPosition,
                                          nullptr, infoWidth, infoHeight, 1.0f, 0, FONT_ALIGN_START, 0, 0);
        Vector const rankTitlePosition = {infoX, infoY - 0.085f, zFar};
        m_InfoTitles[2] = CreateTextControl(infoTitleNames[2], "Normal", &rankTitlePosition, nullptr,
                                          infoWidth, infoHeight, 1.0f, 0, FONT_ALIGN_START, 0, 0);
        Vector const rankDataPosition = {infoX, infoY - 0.105000004f, zFar};
        m_InfoValues[2] = CreateTextControl(infoDataNames[2], "Normal", &rankDataPosition, nullptr,
                                          infoWidth, infoHeight, 1.0f, 0, FONT_ALIGN_START, 0, 0);
        Vector const shipTitlePosition = {infoX, infoY - 0.1275f, zFar};
        m_InfoTitles[3] = CreateTextControl(infoTitleNames[3], "Normal", &shipTitlePosition, nullptr,
                                          infoWidth, infoHeight, 1.0f, 0, FONT_ALIGN_START, 0, 0);
        Vector const shipDataPosition = {infoX, infoY - 0.14750001f, zFar};
        m_InfoValues[3] = CreateTextControl(infoDataNames[3], "Normal", &shipDataPosition, nullptr,
                                          infoWidth, infoHeight, 1.0f, 0, FONT_ALIGN_START, 0, 0);
    }

    m_InfoTitles[0]->SetProperty(TEXT_PROP_SET_IDS, 0x593, 0);
    m_InfoTitles[1]->SetProperty(TEXT_PROP_SET_IDS, 0x594, 0);
    m_InfoTitles[2]->SetProperty(TEXT_PROP_SET_IDS, 0x5ec, 0);
    m_InfoTitles[3]->SetProperty(TEXT_PROP_SET_IDS, 0x591, 0);
    for (int index = 0; index < 4; ++index)
        m_InfoValues[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_EmptyText), 0);

    // Height and text scale are computed in double and stored as float.
    m_VisibleRows = m_Mode == NN_LOAD_SAVE_MODE_SAVE ? 0x10 : 0x14;
    float const listHeight = (float)(0.032538 * (double)m_VisibleRows);
    float const listTextScale = (float)(0.01773 / (double)m_VisibleRows);
    float listY = 0.11f;
    if (m_Mode != NN_LOAD_SAVE_MODE_SAVE)
        listY = 0.21f;

    // Width 0.4, offset {-0.142, Y, -1.05}.
    m_NameList.Create(this, nullptr);
    m_NameList.Height = listHeight;
    m_NameList.VisibleRows = m_VisibleRows;
    m_NameList.DrawFrame = 0;
    m_NameList.DrawRowRules = 1;
    m_NameList.Width = 0.4f;
    m_NameList.TextScale = listTextScale;
    m_NameListOffset[0] = -0.142f;
    m_NameListOffset[1] = listY;
    m_NameListOffset[2] = zFar;

    // Width 0.14, offset {0.258, Y, -1.05}.
    m_TimeList.Create(this, nullptr);
    m_TimeList.Height = listHeight;
    m_TimeList.DrawFrame = 0;
    m_TimeList.DrawRowRules = 1;
    m_TimeList.Width = 0.14000002f;
    m_TimeList.VisibleRows = m_VisibleRows;
    m_TimeList.TextScale = listTextScale;
    m_TimeListOffset[0] = 0.25800002f;
    m_TimeListOffset[1] = listY;
    m_TimeListOffset[2] = zFar;

    if (m_Mode == NN_LOAD_SAVE_MODE_SAVE)
    {
        // The edit is not null-tested.
        float const descripX = 0.125f;
        float const descripY = 0.158f;
        Vector const editPosition = {descripX - 0.26f,
                                     descripY + 0.015f, zFar};
        m_DescripEdit = CreateUITextEdit("LoadSave_Edit2", &editPosition, 0.52f,
                                       0.03f, const_cast<wchar_t*>(g_EmptyText));
        m_DescripEdit->SetMaxLength(0x1e);
        m_DescripEdit->Activate();

        Vector const descripPosition = {descripX, descripY, zFar};
        Vector const descripHalf = {0.27f, 0.029f, 0.0f};
        m_DescripButton = CreateButtonControl("LoadSave_DescripButton", g_DescripButtonMesh, nullptr,
                                            nullptr, nullptr, &descripPosition, nullptr,
                                            &descripHalf, 0, 0, 1, 0, IDS_TIP_SPECIFIES_DESCRIPTION_SAVEGAME, 0, 0);
        m_DescripButton->SetMontageMode(1);
        m_DescripButton->SetProperty(BUTTON_PROP_NO_MESH_RENDER, 1, 0);

        Vector const descripTextPosition = {-0.009f, 0.204f,
                                            zFar};
        m_DescripText = CreateTextControl("LoadSave_DescripText", "ListText", &descripTextPosition,
                                        nullptr, 0.27f, 0.03f,
                                        1.0f, 0, FONT_ALIGN_START, 0, 0);
        m_DescripText->SetProperty(TEXT_PROP_SET_IDS, 0x592, 0);
    }
    else
    {
        m_DescripEdit = nullptr;
        m_DescripButton = nullptr;
        m_DescripText = nullptr;
    }

    // The scroll bar: Y / H 0.107 / 0.37 in save mode, else 0.21 / 0.465.
    float scrollY = 0.21f;
    float scrollHeight = 0.465f;
    if (m_Mode == NN_LOAD_SAVE_MODE_SAVE)
    {
        scrollY = 0.107f;
        scrollHeight = 0.37f;
    }
    Vector const scrollPosition = {0.40600002f, scrollY, zFar};
    m_Scroll = CreateUIScroll("LoadSave_Scroll", &scrollPosition, 0.02f,
                            scrollHeight, 0, 100, m_VisibleRows, 0);

    // {0.415, 0.26, -1.05}
    Vector const closePosition = {0.41500002f, 0.26f, zFar};
    Vector const closeHalf = {0.02f, 0.02f, 0.0f};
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
        m_Buttons[0]->HideAndDeactivate();
        m_Buttons[1]->ShowAndActivate();
        m_ButtonTexts[0]->HideAndDeactivate();
        m_ButtonTexts[1]->ShowAndActivate();
    }
    else if (m_Mode == NN_LOAD_SAVE_MODE_SAVE)
    {
        m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x587, 0);
        m_Buttons[0]->ShowAndActivate();
        m_Buttons[1]->HideAndDeactivate();
        m_ButtonTexts[0]->ShowAndActivate();
        m_ButtonTexts[1]->HideAndDeactivate();
    }
    else if (m_Mode == NN_LOAD_SAVE_MODE_STORY_STAR)
    {
        m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x588, 0);
        m_Buttons[0]->HideAndDeactivate();
        m_Buttons[1]->ShowAndActivate();
        m_ButtonTexts[0]->HideAndDeactivate();
        m_ButtonTexts[1]->ShowAndActivate();
        m_Buttons[2]->HideAndDeactivate();
        m_Buttons[4]->HideAndDeactivate();
        m_ButtonTexts[2]->HideAndDeactivate();
        m_ButtonTexts[4]->HideAndDeactivate();
        m_CloseButton->HideAndDeactivate();
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid load/save mode %d\n", g_NNLoadSaveCpp, 0x1bc,
              m_Mode);
    }

    DrawLayer = 0x6e;
    DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    RegisterEvent(USER_CANCEL);
    RefreshSaveList();
    SelectSave(-1);
    return CWin3D::Create(newParent, data);
}

void CNNLoadSave::ResumeAndDelete()
{
    NNModalResumeGame(m_CursorDrawFlag);
    m_NameList.Destroy();
    m_TimeList.Destroy();
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

void CNNLoadSave::ClearListsAndSelection()
{
    m_NameList.ItemCount = 0;
    m_NameList.SelectedIndex = -1;
    m_TimeList.ItemCount = 0;
    m_TimeList.SelectedIndex = -1;
    SelectSave(-1);
}

CWinControl* CNNLoadSave::ButtonTextFor(uintptr_t button) const
{
    for (int index = 0; index < 5; ++index)
    {
        if (button == reinterpret_cast<uintptr_t>(m_Buttons[index]))
            return m_ButtonTexts[index];
    }
    return nullptr;
}

// Retail: 0x00486b80
bool CNNLoadSave::OnEvent(unsigned msgID)
{
    // Only USER_CANCEL, which is consumed either way; NN_LOAD_SAVE_MODE_STORY_STAR keeps the
    // window.
    if (msgID != USER_CANCEL)
        return false;
    if (m_Mode != NN_LOAD_SAVE_MODE_STORY_STAR)
        ResumeAndDelete();
    return true;
}

// Retail: 0x00486c10
void CNNLoadSave::Draw()
{
    // The software cursor is forced on.
    if (GetClientMouseCursorDrawFlag() == 0)
        SetClientMouseCursorDrawFlag(1);
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
    if (m_ListRefreshed != 0)
        m_SaveAllowed = 1;
}

// Retail: 0x00486c50
bool CNNLoadSave::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // The list clicks, the confirm dialog's answer and the USER_CANCEL / USER_ENTER relays go on
    // to SetProperty; always false.
    if (msg == WIN_MSG_PRESS || msg == WIN_MSG_DOUBLE_CLICK || msg == WIN_MSG_CONFIRM_ANSWER || msg == WIN_MSG_ESCAPE || msg == WIN_MSG_ENTER)
        SetProperty((int)msg, a, b);
    return false;
}

// Retail: 0x00486ca0
intptr_t CNNLoadSave::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // Every path returns 0; nothing reaches CWinControl's SetProperty.
    wchar_t format[0x400];
    wchar_t text[0x400];

    if ((unsigned)msg > 0x3006)
    {
        // The list clicks and the USER_CANCEL / USER_ENTER relays.
        int const row = (int)b;
        switch ((unsigned)msg)
        {
        case WIN_MSG_PRESS:
        {
            // A list click; the date list follows the name list.
            if (row >= -1)
            {
                if (row < m_NameList.ItemCount)
                    m_NameList.SelectedIndex = row;
                if (row >= -1 && row < m_TimeList.ItemCount)
                    m_TimeList.SelectedIndex = row;
            }
            int const selected = m_NameList.SelectedIndex;
            if (selected >= -1 && selected < m_TimeList.ItemCount)
                m_TimeList.SelectedIndex = selected;
            SelectSave(selected);
            return 0;
        }
        case WIN_MSG_DOUBLE_CLICK:
        {
            // A double click loads, in NN_LOAD_SAVE_MODE_LOAD and NN_LOAD_SAVE_MODE_STORY_STAR.
            if (m_Mode != NN_LOAD_SAVE_MODE_LOAD && m_Mode != NN_LOAD_SAVE_MODE_STORY_STAR)
                return 0;
            if (row >= -1)
            {
                if (row < m_NameList.ItemCount)
                    m_NameList.SelectedIndex = row;
                if (row >= -1 && row < m_TimeList.ItemCount)
                    m_TimeList.SelectedIndex = row;
            }
            int const selected = m_NameList.SelectedIndex;
            if (selected >= -1 && selected < m_TimeList.ItemCount)
                m_TimeList.SelectedIndex = selected;
            SelectSave(selected);
            if (selected == -1)
                return 0;
            LoadSave(selected);
            return 0;
        }
        case WIN_MSG_ESCAPE:
            // USER_CANCEL through OnEvent.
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
        // The confirm dialog answered (a == 1 yes) the question m_ConfirmMode names.
        switch (m_ConfirmMode)
        {
        case LOAD_SAVE_CONFIRM_DELETE:
            // Delete the selected save.
            if (a == 1 && m_NameList.SelectedIndex != -1)
            {
                CharacterID id;
                memcpy(&id, &m_Entries[m_NameList.SelectedIndex].Info->ID, sizeof(CharacterID));
                m_Entries.clear();
                ClearListsAndSelection();
                if (g_LoginMgr.DestroyCharacter(id) != SERVER_WAIT_ANSWERED)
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
            // Overwrite: the save SaveGame would have made, with m_OverwriteID as the character.
            if (a == 1)
            {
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
            break;
        default:
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid confirmation mode %d\n", g_NNLoadSaveCpp,
                  0x2dc, m_ConfirmMode);
            break;
        }
        m_ConfirmMode = LOAD_SAVE_CONFIRM_NONE;
        if (m_DescripEdit != nullptr)
            m_DescripEdit->Activate();
        m_NameList.Selectable = 1;
        m_TimeList.Selectable = 1;
        return 0;
    }

    switch (msg)
    {
    case WIN_PROP_PLACE_AT_OFFSET:
    {
        // Each list goes to the window position plus its offset (float adds).
        float const* const offset3 = reinterpret_cast<float const*>(a);
        SetOffset(offset3[0], offset3[1], offset3[2]);
        SetPosition(&Placement.translation);
        Vector const namePosition = {Placement.translation.x + m_NameListOffset[0],
                                     Placement.translation.y + m_NameListOffset[1],
                                     Placement.translation.z + m_NameListOffset[2]};
        m_NameList.SetPosition(&namePosition);
        Vector const timePosition = {Placement.translation.x + m_TimeListOffset[0],
                                     Placement.translation.y + m_TimeListOffset[1],
                                     Placement.translation.z + m_TimeListOffset[2]};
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
            if (m_ButtonEnabled[1] == 0 || m_NameList.SelectedIndex == -1)
                return 0;
            LoadSave(m_NameList.SelectedIndex);
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_Buttons[2]))
        {
            // "Delete <name>?"
            if (m_ButtonEnabled[2] == 0 || m_NameList.SelectedIndex == -1)
                return 0;
            wchar_t const* const name = m_Entries[m_NameList.SelectedIndex].Name.c_str();
            m_ConfirmMode = LOAD_SAVE_CONFIRM_DELETE;
            if (m_DescripEdit != nullptr)
                m_DescripEdit->Deactivate(false);
            GetIDsStringWWithRawFallback(IDS_CONFIRM_DELETE_FORMAT, format, 0x400);
            // The original's swprintf has no count; here it is bounded by the buffer.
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
            m_NameList.Selectable = 0;
            m_TimeList.Selectable = 0;
            NNConfirmOpen(this, text, nullptr);
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_Buttons[4]))
        {
            // Resume: ResumeAndDelete's steps.
            if (m_ButtonEnabled[4] == 0)
                return 0;
            NNModalResumeGame(m_CursorDrawFlag);
            m_NameList.Destroy();
            m_TimeList.Destroy();
            ReleaseMouse();
            CWin3D::DeleteTree(this);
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
        if (caption == nullptr || !caption->HasFlag(WIN3D_ACTIVE))
            return 0;
        caption->SetProperty(WIN_PROP_BLINK, 1, 0);
        return 0;
    }
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        // It left: the colour goes back to the HUD chrome colour.
        CWinControl* const caption = ButtonTextFor(a);
        if (caption == nullptr || !caption->HasFlag(WIN3D_ACTIVE))
            return 0;
        caption->SetProperty(WIN_PROP_BLINK, 0, 0);
        caption->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(g_HUDChromeColorRGBA), 0);
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
        // The scroll bar moved: B is the first visible row of both lists.
        m_NameList.FirstVisible = (int)b;
        m_TimeList.FirstVisible = (int)b;
        return 0;
    default:
        return 0;
    }
}

// Retail: 0x00487550
void CNNLoadSave::SaveGame()
{
    NNLoadSaveEntry const* selected = nullptr;
    if (m_NameList.SelectedIndex != -1)
    {
        selected = &m_Entries[m_NameList.SelectedIndex];
        m_OverwriteID = selected->Info->ID;
    }

    if (m_DescripEdit != nullptr)
        m_DescripEdit->GetText(m_SaveName, 0x1f);
    else
        m_SaveName[0] = 0;

    // A different name than the selected row's makes a new save.
    if (selected != nullptr)
    {
        if (wcscmp(selected->Name.c_str(), m_SaveName) != 0)
            m_OverwriteID.Buffer[0] = 0;
    }

    // No name: the prefix and the next number.
    if (m_SaveName[0] == 0)
    {
        wcscpy(m_SaveName, m_SaveNamePrefix.c_str());
        _ltow(m_NextSaveNumber, m_SaveName + m_SaveNamePrefixLength, 10);
    }

    if (m_OverwriteID.Buffer[0] != 0)
    {
        // "Overwrite?"
        wchar_t text[0x400];
        GetIDsStringWWithRawFallback(IDS_CONFIRM_OVERWRITE_SAVE, text, 0x400);
        m_ConfirmMode = LOAD_SAVE_CONFIRM_OVERWRITE;
        if (m_DescripEdit != nullptr)
            m_DescripEdit->Deactivate(false);
        m_NameList.Selectable = 0;
        m_TimeList.Selectable = 0;
        NNConfirmOpen(this, text, "ConfirmText");
        return;
    }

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

// Retail: 0x004877f0
void CNNLoadSave::RefreshSaveList()
{
    m_Entries.clear();

    if (g_LoginMgr.RequestCharacterInfo() == SERVER_WAIT_ANSWERED)
    {
        int count = 0;
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        while (g_LoginMgr.Characters.Traverse(node, true))
            count = count + 1;
        if (m_Entries.capacity() < (size_t)count)
            m_Entries.reserve((size_t)count);

        // One row per record that is not the restart save.
        for (int index = 0; index < count; ++index)
        {
            CharacterSet::CharacterInfo* const info = g_LoginMgr.CharacterAt(index);
            if (info->IsRestart != 0)
                continue;
            NNLoadSaveEntry entry;
            entry.Info = info;
            wchar_t const* const entryText = NNLoadSaveEntryText(info);
            entry.Name.assign(entryText, wcslen(entryText));
            _FILETIME const stamp = {info->TimestampLow, info->TimestampHigh};
            wchar_t const* const timeText = FiletimeToWstring(stamp);
            entry.Time.assign(timeText, wcslen(timeText));
            m_Entries.push_back(entry);
        }

        // Saves failed while away.
        if (g_LoginMgr.SaveFailureCount != 0)
        {
            m_ConfirmMode = LOAD_SAVE_CONFIRM_SAVE_FAILED;
            if (m_DescripEdit != nullptr)
                m_DescripEdit->Deactivate(false);
            CNNError::Open(IDS_ERR_SAVE_FAILED, this);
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
        wchar_t const* const name = m_Entries[index].Name.c_str();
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
    m_NameList.ItemCount = count;
    m_TimeList.ItemCount = count;
    for (int index = 0; index < count; ++index)
    {
        m_NameList.SetItemText(index, m_Entries[index].Name.c_str());
        m_TimeList.SetItemText(index, m_Entries[index].Time.c_str());
    }

    if (count - m_VisibleRows + 1 <= 1)
    {
        m_Scroll->SetRange(0.0f, 1.0f);
        m_Scroll->HideAndDeactivate();
    }
    else
    {
        m_Scroll->SetRange(0.0f, (float)count);
        m_Scroll->ShowAndActivate();
    }
}

// Retail: 0x00487cb0
void CNNLoadSave::SelectSave(int index)
{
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

    CharacterSet::CharacterInfo const* const info = m_Entries[index].Info;

    Universe::ISystem const* const system = Universe::GetSystem(info->SystemID);
    if (system != nullptr)
        m_InfoValues[0]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)system->GetStridName(), 0);
    else
        m_InfoValues[0]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_EmptyText), 0);

    wchar_t number[0x400];
    swprintf(number, 0x400, L"%d", info->Money);
    m_InfoValues[1]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(number), 0);
    swprintf(number, 0x400, L"%d", info->Rank);
    m_InfoValues[2]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(number), 0);

    // GetShip is not null-tested.
    if (info->ShipArchetype != 0)
    {
        Archetype::CShipArchetype const* const ship = Archetype::GetShip(info->ShipArchetype);
        m_InfoValues[3]->SetProperty(TEXT_PROP_SET_IDS, (uintptr_t)ship->IDsName, 0);
    }
    else
    {
        m_InfoValues[3]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_EmptyText), 0);
    }

    // NNLoadSaveEntryText's body.
    if (m_DescripEdit != nullptr)
    {
        wchar_t const* description = nullptr;
        if (info->DescripStrID != 0)
        {
            if (GetIDsStringWWithRawFallback(info->DescripStrID, g_NNLoadSaveText, 0x100) == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find string resource %d\n",
                      g_NNLoadSaveCpp, 0x64d, info->DescripStrID);
            }
            description = g_NNLoadSaveText;
        }
        else
        {
            description = info->Description.c_str();
        }
        m_DescripEdit->ClearText();
        m_DescripEdit->SetText(description, nullptr);
    }

    // The restart / autosave records cannot be saved over or deleted.
    if (info->IsRestart == 0 && info->IsAutoSave == 0)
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

// Retail: 0x004880f0
void CNNLoadSave::LoadSave(int index)
{
    int const count = (int)m_Entries.size();
    if (index < 0 || index >= count)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid index %d for savegame\n", g_NNLoadSaveCpp,
              0x502, index);
        return;
    }
    CharacterSet::CharacterInfo const* const info = m_Entries[index].Info;
    QueueLoadGameCharacter(&info->ID, info->IsAutoSave != 0);
    ResumeAndDelete();
    FadeIn(true);
}

// Retail: 0x004881f0
void CNNLoadSave::Update()
{
    CWinControl::Update();

    // Outside the main-menu question, the row under the pointer in either list is highlighted
    // in both.
    if (m_ConfirmMode != LOAD_SAVE_CONFIRM_MAIN_MENU)
    {
        int row = -1;
        if (m_NameList.HoverIndex != -1)
            row = m_NameList.HoverIndex;
        if (m_TimeList.HoverIndex != -1)
            row = m_TimeList.HoverIndex;
        if (row >= -1)
        {
            if (row < m_NameList.ItemCount)
                m_NameList.HighlightIndex = row;
            if (row >= -1 && row < m_TimeList.ItemCount)
                m_TimeList.HighlightIndex = row;
        }
    }

    // Main menu confirmed: USER_EXIT_GAME, then close.
    if (m_ExitToMainMenu == 0)
        return;
    m_ExitToMainMenu = 0;
    HUDPostCommand(USER_EXIT_GAME, 0);
    ResumeAndDelete();
}

// Retail: 0x00488970
void OpenNNLoadSave(int mode)
{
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

// Retail: 0x00488b70
wchar_t const* NNLoadSaveEntryText(CharacterSet::CharacterInfo const* info)
{
    if (info->DescripStrID != 0)
    {
        if (GetIDsStringWWithRawFallback(info->DescripStrID, g_NNLoadSaveText, 0x100) == 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find string resource %d\n",
                  g_NNLoadSaveCpp, 0x64d, info->DescripStrID);
        }
        return g_NNLoadSaveText;
    }
    return info->Description.c_str();
}
