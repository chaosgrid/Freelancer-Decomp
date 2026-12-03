// The options window: Create, the option pages and key map, drawing, mouse and key input and
// the saving of the key map and the performance options. See NNPreferences.h.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#include "NNPreferences.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "GameFlow/GF.h"              // ResetGameflowRoomLetterbox (FUN_00558d60)
#include "Core/Globals.h"               // g_Display, g_Client
#include "Core/RenderMgr.h"             // SetRenderModeWithFallback
#include "Core/FrameTimer.h"            // GetClientFrameTimeCapped
#include "Common/Fonts/IDsRdl.h"               // LoadIDsIntoRdl (FUN_0057da40)
#include "Common/Fonts/IDsStrings.h"           // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Network/LoginMgr.h"             // g_Server (DAT_0067ecd0)
#include "Interface/KeyMap.h"
#include "Common/Audio/ClientSoundArch.h"       // BindClientBackgroundMusic (FUN_00428ba0)
#include "Interface/UISounds.h"          // PlayUISoundSlot / PlayUISoundSlotFlag1 / StopUISoundSlot
#include "Interface/Controls/NNButtonControl.h"
#include "NNModal.h"              // g_NNScreenUp (DAT_0067dcc8), NNModalResumeGame, NNFloatBits
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Fonts/FontString.h"           // FontString::Construct (FUN_004144b0)
#include "Interface/Controls/NNRolloverControl.h"           // NNRolloverShowIDsAtGlobal / NNRolloverShowHoverAtGlobal
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"         // ToolTipHoverInfo, ToolTipHoverInfo::Reset (FUN_004963a0)
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"           // g_NNPaletteCyan / 679ba4 / 679b94
#include "Core/PerfOptions.h"          // SavePerfOptions (FUN_005b3ec0), FindPerfOption*, ProbeMachineGraphicsLevel
#include "Common/Graphics/PixelFormat.h"          // PixelFormatFromD3D / PixelFormatGetDesc (FUN_005b7010 / 005b7030)
#include "Space/PlayerSpawn.h"          // GetPlayerConnectionID (DAT_00673344)
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Core/Widescreen.h"            // port-only (widescreen)
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"     // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"

#include "Common/Csys.h"           // RotateMatrix
#include "Common/INIReader.h"            // INI_Reader
#include "Server/Pub.h"
#include "Server/IServer.h"     // IServer::ReqDifficultyScale (slot 87)
#include "Common/CmnMisc.h"           // SinglePlayer
#include "DACOM/DACOM.h"                 // FDUMP
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"          // ISoundSource
#include "Resources/StringIDs.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// The FDUMP at 0x004af4b5 names the file (Client\nn\NN_Preferences.cpp).

// Retail DAT_006721d0 -- WINFACTORY<NN_Preferences> (LAB_004a9270 -> FUN_004b28e0; Create
// FUN_004b2950; atexit LAB_004a9290 -> FUN_00579380).
CWinfactory<CNNPreferences> g_NNPreferencesFactory("NN_Preferences");

namespace
{
    // Retail DAT_006721c0 -- the empty key-row vector category 3 answers with (static init
    // FUN_004addb0, atexit LAB_004adde0).
    std::vector<KeyRow> const g_NNPreferencesEmptyRows;

    // DAT_00611e28 -- keys TryBindKey refuses (Shift, Ctrl, Alt, Esc, F1, -1, LWin, RWin).
    int const g_ForbiddenKeys[8] = {0x10, 0x11, 0x12, 0x1b, 0x70, -1, 0x5b, 0x5c};

    char const g_KeyListPath[] = "../Data/interface/keylist.ini"; // 0x005d4cbc
    char const g_PerfOptionsFile[] = "PerfOptions.ini";           // 0x005d5088

    // The ids text (FUN_004347e0, 0x40 chars) into the control.
    void SetTextIDs(CWinControl* text, unsigned ids)
    {
        wchar_t buffer[0x40];
        GetIDsStringWWithRawFallback(ids, buffer, 0x40);
        text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(buffer), 0);
    }

    void SetPosition3(CWin3D* control, float x, float y, float z)
    {
        Vector position = {x, y, z};
        control->SetPosition(&position);
    }

    // Inlined at 0x004ac3d0 / 0x004ac4c7: the eight dialog widgets hidden, rows back, every
    // option caption re-enabled.
    void HideVideoConfirmDialog(CNNPreferences* self);
}

CNNPreferences::CNNPreferences()
{
    // Inlined into FUN_004b2950. Retail leaves every member but the nine vectors to Create, which
    // writes them before they are read; the port zeroes the block here.
    m_Closed = 0; m_InGame = 0; m_SeedMode = 0; m_SelWidth = 0; m_SelHeight = 0; m_Sel32 = 0;
    m_BigBox = nullptr; m_Title = nullptr; m_CloseButton = nullptr;
    for (int index = 0; index < 6; ++index) { m_PageButtons[index] = nullptr; m_PageTexts[index] = nullptr; }
    for (int index = 0; index < 13; ++index)
    {
        m_CommandRows[index] = nullptr; m_KeyRows[index] = nullptr; m_KeyAltRows[index] = nullptr;
        m_KeyBtnRows[index] = nullptr; m_KeyAltBtnRows[index] = nullptr;
    }
    for (int index = 0; index < 14; ++index)
    {
        m_StaticRows[index] = nullptr; m_OptTitleText[index] = nullptr; m_OptText[index] = nullptr;
        m_OptToggle[index] = nullptr; m_OptToggleText[index] = nullptr; m_OptScroll[index] = nullptr;
        m_ScrollTextLeft[index] = nullptr; m_ScrollTextRight[index] = nullptr; m_SmallText[index] = nullptr;
        m_SmallButton[index] = nullptr; m_SmallButtonText[index] = nullptr; m_Snapshot[index] = 0.0f;
    }
    m_KeyScroll = nullptr; m_KeyColumn1 = nullptr; m_KeyColumn2 = nullptr;
    for (int index = 0; index < 3; ++index) { m_GroupButtons[index] = nullptr; m_GroupTexts[index] = nullptr; m_GroupNameIDs[index] = 0; }
    m_GroupButtons[3] = nullptr; m_GroupTexts[3] = nullptr; m_SetKeyFrame = nullptr;
    m_DialogText[0] = m_DialogText[1] = m_DialogText[2] = nullptr;
    m_OverwriteButton = nullptr; m_DialogCancelButton = nullptr;
    m_DialogButtonText[0] = m_DialogButtonText[1] = nullptr;
    m_VideoModeCycle = nullptr; m_VideoBox = nullptr; m_VideoBox2 = nullptr; m_VideoModeText = nullptr;
    m_StaticBar = nullptr; m_CancelButton = nullptr; m_CancelText = nullptr; m_DefaultsButton = nullptr; m_DefaultsText = nullptr;
    m_CreditsText = nullptr; m_CurPage = PREF_PAGE_KEY_MAP; m_ReqPage = PREF_PAGE_KEY_MAP; m_CurGroup = 0; m_Anim = 0.0;
    m_Dirty = 0; m_Creating = 0; m_ConfirmMode = 0; m_PausedGame = 0; m_KeyCapture = 0; m_VideoConfirm = 0;
    m_CaptureRow = KeyRow();
    m_CaptureAlt = 0; m_ConflictAlt = 0; m_Conflict = 0; m_ConflictRow = 0; m_ConflictCategory = 0; m_ConflictCommand = 0;
    m_FlipAngle = 0.0; m_FlipSpeed = 0.0; m_Flipping = 0; m_FlipHalf = 0; m_ClosingAnim = 0;
    m_CreditsScroll = 0.0; m_CreditsSpeed = 0.0; m_CurWidth = 0; m_CurHeight = 0; m_Cur32 = 0; m_ConfirmCountdown = 0.0; m_ApplyingPreset = 0;
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        m_Modes[index].width = 0; m_Modes[index].height = 0; m_Modes[index].bpp = 0;
        m_ModeAvail[index] = 0; m_CycleIndex[index] = 0;
    }
    m_ModeCount = 0; m_BigVram = 0;
}

CNNPreferences::~CNNPreferences()
{
    // FUN_004a9600; the std::vector members free themselves.
}

bool CNNPreferences::ProcessMessage(unsigned, unsigned, unsigned)
{
    // FUN_004ada30
    OutputDebugStringA("OnMessage\n");
    return false;
}

void CNNPreferences::Draw()
{
    // FUN_004abdb0: flush, then every visible child (Flags bit 1) draws; the set-key frame
    // flushes the overlay batch again before it draws.
    Win3DFlushBeforeOverlayDraw();
    CWin3D* child = m_ChildHead;
    for (; child != nullptr; child = child->GetNextSibling())
    {
        if (!child->HasFlag(WIN3D_VISIBLE))
            continue;
        if (child->AsWinControl() == m_SetKeyFrame)
            Win3DFlushBeforeOverlayDraw();
        child->Draw();
    }
}

void CNNPreferences::Update()
{
    // FUN_004ab6e0
    CWinControl::Update();
    double dt = GetClientFrameTimeCapped();

    // The column buttons and their texts in retail's local order: interface, keymap, video,
    // audio, credits (main menu only -- in game the slot stays unwritten and is never read),
    // main menu.
    CWin3D* buttons[6] = {m_PageButtons[1], m_PageButtons[0], m_PageButtons[2], m_PageButtons[3], nullptr, m_PageButtons[5]};
    CWin3D* texts[6] = {m_PageTexts[1], m_PageTexts[0], m_PageTexts[2], m_PageTexts[3], nullptr, m_PageTexts[5]};
    if (m_InGame == 0)
    {
        buttons[4] = m_PageButtons[4];
        texts[4] = m_PageTexts[4];
    }

    if (dt > 0.2)
        dt = 0.2;

    bool doClosing = false;
    if (m_Anim < 1.0 && m_InGame == 0)
    {
        if (m_ClosingAnim == 0)
        {
            // The opening slide.
            m_Anim += dt * 1.5;
            for (int step = 6, index = 0; step > 0; --step, ++index)
            {
                double const offset = step * 0.1;
                double const x = offset + m_Anim;
                if (x > 0.0)
                {
                    SetPosition3(buttons[index], 0.0f, 0.0f, 0.0f);
                    SetPosition3(texts[index], 0.0f, 0.0f, 0.0f);
                }
                else
                {
                    SetPosition3(buttons[index], (float)x, 0.0f, 0.0f);
                    SetPosition3(texts[index], (float)(offset + m_Anim), 0.0f, 0.0f);
                }
            }
            if (m_Anim > 0.0)
            {
                EnterInterfacePage();
                EnterInterfacePage();
                SetPosition3(m_BigBox, 0.0f, 0.0f, 0.0f);
                m_Flipping = 0;
                m_Anim = 1.0;
            }
            else
            {
                SetPosition3(m_BigBox, (float)(m_Anim * -1.2), 0.0f, 0.0f);
            }
            if (m_Anim > -0.8 && m_Anim < -0.1)
                PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        }
        else
        {
            doClosing = true;
        }
    }
    else if (m_ClosingAnim != 0 && m_InGame == 0)
    {
        doClosing = true;
    }

    if (doClosing)
    {
        // The closing slide.
        if (dt > 0.03)
            dt = 0.03;
        m_Anim -= dt * 1.5;
        for (int step = 6, index = 0; step > 0; --step, ++index)
        {
            double const offset = step * 0.1;
            double const x = offset + m_Anim;
            if (x > 0.0)
            {
                SetPosition3(buttons[index], 0.0f, 0.0f, 0.0f);
                SetPosition3(texts[index], 0.0f, 0.0f, 0.0f);
            }
            else
            {
                SetPosition3(buttons[index], (float)x, 0.0f, 0.0f);
                SetPosition3(texts[index], (float)(offset + m_Anim), 0.0f, 0.0f);
            }
        }
        if (m_Anim + 0.6 > 0.0)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        if (m_Anim < -1.0)
        {
            for (int index = 0; index < 6; ++index)
            {
                buttons[index]->HideAndDeactivate();
                texts[index]->HideAndDeactivate();
            }
            m_Closed = 1;
            g_NNScreenUp = false;
            return;
        }
        SetPosition3(m_BigBox, (float)(m_Anim * -1.2), 0.0f, 0.0f);
    }

    if (m_InGame == 0)
    {
        if (m_Flipping != 0)
        {
            if (dt > 0.03)
                dt = 0.03;
            m_FlipAngle = dt * m_FlipSpeed + m_FlipAngle;
            if (m_FlipAngle >= 180.0)
            {
                int const page = m_CurPage;
                m_FlipAngle = 0.0;
                switch (page)
                {
                case PREF_PAGE_KEY_MAP: EnterKeyMapPage(); break;
                case PREF_PAGE_INTERFACE: EnterInterfacePage(); break;
                case PREF_PAGE_VIDEO: EnterVideoPage(); break;
                case PREF_PAGE_AUDIO: EnterAudioPage(); break;
                case PREF_PAGE_CREDITS: EnterCreditsPage(); break;
                default: break;
                }
                m_FlipHalf = (unsigned char)(m_FlipHalf == 0);
                m_Flipping = 0;
            }
            double angle = m_FlipAngle;
            if (m_FlipHalf != 0)
                angle += 180.0;
            Vector angles;
            angles = {(float)angle, 0.0f, 0.0f};
            Matrix rotation = RotateMatrix(angles);
            DALib::g_Engine->SetInstanceOrientation(m_BigBox->m_MeshHolder.m_EngineInstance,
                                                  &rotation);
            DALib::g_Engine->UpdateInstance(m_BigBox->m_MeshHolder.m_EngineInstance, 0, nullptr);
        }
    }
    else
    {
        switch (m_CurPage)
        {
        case PREF_PAGE_KEY_MAP: EnterKeyMapPage(); break;
        case PREF_PAGE_INTERFACE: EnterInterfacePage(); break;
        case PREF_PAGE_VIDEO: EnterVideoPage(); break;
        case PREF_PAGE_AUDIO: EnterAudioPage(); break;
        case PREF_PAGE_CREDITS: EnterCreditsPage(); break;
        default: break;
        }
        m_Flipping = 0;
    }

    // The credits roll.
    if (m_CurPage == PREF_PAGE_CREDITS && m_Flipping == 0)
    {
        m_CreditsScroll = dt * m_CreditsSpeed + m_CreditsScroll;
        m_CreditsText->SetScrollOrigin(0, (int)m_CreditsScroll);
    }

    // The video-mode confirm countdown.
    if (m_VideoConfirm == 0)
        return;

    m_ConfirmCountdown -= dt;
    dt = m_ConfirmCountdown;
    // Less or equal cancels; greater (and unordered) formats.
    if (m_ConfirmCountdown <= 0.0)
    {
        CancelChanges();
        return;
    }
    wchar_t buffer[0x40];
    swprintf(buffer, 0x40, L"%1.0f", dt); // 0x005d5048
    m_DialogText[2]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(buffer), 0);
}

void CNNPreferences::SetRowsHidden(bool hide)
{
    // FUN_004abdf0
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        for (int index = 0; index < 13; ++index)
        {
            if (hide)
            {
                m_KeyBtnRows[index]->HideAndDeactivate();
                m_KeyAltBtnRows[index]->HideAndDeactivate();
                m_KeyRows[index]->SetProperty(TEXT_PROP_CLICKABLE, 0, 0);
                m_KeyAltRows[index]->SetProperty(TEXT_PROP_CLICKABLE, 0, 0);
                m_CommandRows[index]->HideAndDeactivate();
                m_KeyRows[index]->HideAndDeactivate();
                m_KeyAltRows[index]->HideAndDeactivate();
                m_StaticRows[index]->HideAndDeactivate();
            }
            else
            {
                m_KeyBtnRows[index]->ShowAndActivate();
                m_KeyAltBtnRows[index]->ShowAndActivate();
                m_CommandRows[index]->ShowAndActivate();
                m_KeyRows[index]->ShowAndActivate();
                m_KeyAltRows[index]->ShowAndActivate();
                m_StaticRows[index]->ShowAndActivate();
                m_KeyRows[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
                m_KeyAltRows[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
            }
        }
        if (!hide)
        {
            m_KeyScroll->ShowAndActivate();
            m_StaticRows[13]->ShowAndActivate();
            return;
        }
        m_KeyScroll->HideAndDeactivate();
        m_StaticRows[13]->HideAndDeactivate();
    }
    else if (m_CurPage == PREF_PAGE_INTERFACE || m_CurPage == PREF_PAGE_VIDEO || m_CurPage == PREF_PAGE_AUDIO)
    {
        for (int index = 0; index < 14; ++index)
        {
            if (hide)
            {
                m_OptToggle[index]->HideAndDeactivate();
                m_OptScroll[index]->HideAndDeactivate();
                m_SmallButton[index]->HideAndDeactivate();
                m_SmallButtonText[index]->HideAndDeactivate();
                m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 0, 0);
            }
            else
            {
                m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
            }
        }
        if (!hide)
        {
            RefreshRows(-1);
            return;
        }
    }
    if (hide)
        m_CreditsText->HideAndDeactivate();
}

void CNNPreferences::ShowKeyDialog()
{
    // FUN_004abfb0
    SetTextIDs(m_DialogButtonText[0], IDS_CONTINUE);
    SetTextIDs(m_DialogButtonText[1], IDS_DIALOG_CANCEL);
    m_SetKeyFrame->ShowAndActivate();
    SetRowsHidden(true);
    m_OverwriteButton->ShowAndActivate();
    m_DialogCancelButton->ShowAndActivate();
    m_DialogButtonText[0]->ShowAndActivate();
    m_DialogButtonText[1]->ShowAndActivate();
    m_DialogText[0]->ShowAndActivate();
    if (m_VideoConfirm != 0 || m_KeyCapture != 0)
    {
        m_DialogText[1]->ShowAndActivate();
        m_DialogText[2]->ShowAndActivate();
    }
}

void CNNPreferences::CloseKeyDialogRestoreRows()
{
    // Port-only helper, inlined in retail at 0x004ac3d0 / 0x004ac649 / 0x004ac85e / 0x004ac90b /
    // 0x004ad834 / 0x004adb40 (the callers clear m_KeyCapture and release the capture first
    // where retail does).
    m_DialogText[0]->HideAndDeactivate();
    m_DialogText[1]->HideAndDeactivate();
    m_DialogText[2]->HideAndDeactivate();
    m_DialogButtonText[0]->HideAndDeactivate();
    m_DialogButtonText[1]->HideAndDeactivate();
    m_OverwriteButton->HideAndDeactivate();
    m_DialogCancelButton->HideAndDeactivate();
    m_SetKeyFrame->HideAndDeactivate();
    SetRowsHidden(false);
    for (int index = 0; index < 13; ++index)
    {
        m_KeyBtnRows[index]->ShowAndActivate();
        m_KeyAltBtnRows[index]->ShowAndActivate();
        m_StaticRows[index]->ShowAndActivate();
    }
    m_KeyBtnRows[0]->ShowAndActivate();
}

void CNNPreferences::MarkKeyMapDirtyAndReload()
{
    // Port-only helper, inlined in retail at 0x004ac6e7 / 0x004ac801 / 0x004acc1d / 0x004ad7ac.
    m_Dirty = 1;
    m_CancelText->m_TextColour = g_NNPaletteCyan;
    m_CancelButton->m_UseColour = 0;
    m_CancelButton->m_ButtonState = (unsigned char)(m_CancelButton->m_ButtonState | WIRE_BUTTON_ENABLED);
    LoadKeyList(g_KeyListPath);
    FillKeyRows((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0));
}

intptr_t CNNPreferences::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_004ac0a0
    CWin3D* const source = reinterpret_cast<CWin3D*>(a);

    if (msg == WIN_NOTIFY_TEXT_HOVER || msg == WIN_NOTIFY_HOVER)
    {
        // Row tooltips.
        if (m_CurPage == PREF_PAGE_KEY_MAP)
        {
            for (int index = 0; index < 13; ++index)
            {
                if (source == m_KeyRows[index] || source == m_KeyAltRows[index])
                    NNRolloverShowIDsAtGlobal(IDS_KEYMAP_HELP, 0.0f, 0.2f); // FUN_004b6440
                else if (source == m_CommandRows[index])
                    ShowRowTip(index);
            }
        }
        else if (m_CurPage == PREF_PAGE_INTERFACE && (source == m_VideoModeCycle || source == m_VideoModeText))
        {
            // LoadOptList pads every section to at least 15 rows, so 14 rows are always there.
            for (int index = 0; index < 14; ++index)
            {
                if (m_OptionsA[index].m_ID == 0x536)
                    ShowRowTip(index);
            }
        }
        else
        {
            for (int index = 0; index < 14; ++index)
            {
                if (source == m_OptText[index] || source == m_OptToggle[index] ||
                    source == m_OptToggleText[index] || source == m_OptScroll[index] ||
                    source == m_SmallText[index] || source == m_SmallButton[index] ||
                    source == m_SmallButtonText[index])
                {
                    ShowRowTip(index);
                }
            }
        }
    }

    if (msg == WIN_NOTIFY_TOOL_TIP && m_Anim < 0.0)
        return 1;
    if (m_Flipping != 0)
        return 0;

    if (m_ConfirmMode != 0)
    {
        // The "apply changes?" dialog.
        if (msg != WIN_NOTIFY_CLICK)
            return 0;
        if (source == m_OverwriteButton)
        {
            if (m_CurPage == PREF_PAGE_KEY_MAP)
            {
                char const* const userPath = EnsureUserKeyMapPath();
                GetKeyMapINIRelPath();
                SaveUserKeyMapINI(userPath);
            }
            else
            {
                if (m_VideoConfirm != 0)
                {
                    m_Cur32 = m_Sel32;
                    m_VideoConfirm = 0;
                    m_CurWidth = m_SelWidth;
                    m_CurHeight = m_SelHeight;
                    RefreshRows(0x536);
                }
                TakeSnapshot();
            }
            m_Dirty = 0;
            m_CancelText->m_TextColour = g_NNPaletteGrey;
            m_CancelButton->m_UseColour = 1;
            m_CancelButton->m_ButtonState = (unsigned char)(m_CancelButton->m_ButtonState & ~WIRE_BUTTON_ENABLED);
            ShowConfirmDialog(false);
            LeaveCurrentPage();
            if (m_Dirty == 0)
                GotoRequestedPage();
            SavePerfOptions(g_PerfOptionsFile);
            return 1;
        }
        if (source == m_DialogCancelButton)
        {
            CancelChanges();
            return 1;
        }
        return 0;
    }

    if (m_VideoConfirm != 0)
    {
        // "Keep this video mode?"
        if (msg != WIN_NOTIFY_CLICK)
            return 0;
        if (source == m_OverwriteButton)
        {
            m_VideoConfirm = 0;
            HideVideoConfirmDialog(this);
            m_CurWidth = m_SelWidth;
            m_CurHeight = m_SelHeight;
            m_Cur32 = m_Sel32;
        }
        else if (source == m_DialogCancelButton)
        {
            TryApplyVideoMode(m_CurWidth, m_CurHeight, m_Cur32);
            m_VideoConfirm = 0;
            HideVideoConfirmDialog(this);
            m_SelWidth = m_CurWidth;
            m_SelHeight = m_CurHeight;
            m_Sel32 = m_Cur32;
        }
        else
        {
            return 0;
        }
        RefreshRows(0x536);
        UpdateDirty(-1, -1.0f);
        return 1;
    }

    if (m_KeyCapture != 0)
    {
        // The key conflict / capture dialog.
        if (msg != WIN_NOTIFY_CLICK)
            return 0;
        if (source == m_OverwriteButton)
        {
            KeyRowKey const& capKey = m_CaptureAlt != 0 ? m_CaptureRow.alt : m_CaptureRow.primary;
            if (m_Conflict != 0)
            {
                std::vector<KeyRow> const group = GetCurGroupRows();
                std::vector<KeyRow> const category = GetCategoryRows(m_ConflictCategory);
                KeyRow const& row = category[m_ConflictRow];
                KeyRowKey const& rowKey = m_ConflictAlt != 0 ? row.alt : row.primary;
                UpdateKeyCmdBinding(m_CaptureRow.commandID, rowKey.virtualKey, rowKey.modifiers,
                                    capKey.virtualKey, capKey.modifiers);
                UpdateKeyCmdBinding(m_ConflictCommand, 0, 0, rowKey.virtualKey, rowKey.modifiers);
                m_KeyCapture = 0;
                CWin3D::RemoveCapture(this);
                CloseKeyDialogRestoreRows();
                MarkKeyMapDirtyAndReload();
                m_Conflict = 0;
                return 1;
            }
            UpdateKeyCmdBinding(m_CaptureRow.commandID, 0, 0, capKey.virtualKey, capKey.modifiers);
            MarkKeyMapDirtyAndReload();
            m_KeyCapture = 0;
            CWin3D::RemoveCapture(this);
            CloseKeyDialogRestoreRows();
            return 1;
        }
        if (source != m_DialogCancelButton)
            return 0;

        m_KeyCapture = 0;
        CWin3D::RemoveCapture(this);
        CloseKeyDialogRestoreRows();
        return 1;
    }

    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        std::vector<PrefOption>* options = nullptr;
        switch (m_CurPage)
        {
        case PREF_PAGE_KEY_MAP:
            if (source == m_KeyScroll)
                FillKeyRows((int)b);
            return 0;
        case PREF_PAGE_INTERFACE: options = &m_OptionsA; break;
        case PREF_PAGE_VIDEO: options = &m_OptionsC; break;
        case PREF_PAGE_AUDIO: options = &m_OptionsB; break;
        default: return 0;
        }
        // Every section holds at least 15 rows (LoadOptList pads).
        for (int index = 0; index < 14; ++index)
        {
            if (source == m_OptScroll[index])
                SetSliderOption((*options)[index].m_ID, (int)b, index);
        }
        if (m_CurPage != PREF_PAGE_INTERFACE || source != m_VideoModeCycle)
            return 0;

        int row = -1;
        for (int index = 0; index < 14; ++index)
        {
            if (row == -1 && m_OptionsA[index].m_ID == 0x536)
                row = index;
        }
        SetSliderOption(0x536, (int)b, row);
        return 0;
    }

    if (msg == WIN_NOTIFY_RELEASE)
    {
        // A slider released on the audio page stops its preview sound.
        if (m_CurPage != PREF_PAGE_AUDIO)
            return 0;
        for (int index = 0; index < 14; ++index)
        {
            if (source != m_OptScroll[index])
                continue;
            if (m_OptionsB[index].m_ID == 0x581)
                StopUISoundSlot(UI_SOUND_VOICE_TEST);
            if (m_OptionsB[index].m_ID == 0x538)
                StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
            if (m_OptionsB[index].m_ID == 0x539)
                StopUISoundSlot(UI_SOUND_MUSIC_TEST);
        }
        return 0;
    }

    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    // Clicks, per page.
    switch (m_CurPage)
    {
    case PREF_PAGE_KEY_MAP:
    {
        for (int index = 0; index < 3; ++index)
        {
            if (source == m_GroupButtons[index])
                SelectGroup(index);
        }
        char const* const userPath = EnsureUserKeyMapPath();
        char const* const defaultPath = GetKeyMapINIRelPath();
        if (source == m_DefaultsButton)
        {
            LoadUserKeyMapINI(defaultPath);
            MarkKeyMapDirtyAndReload();
        }
        else if (source == m_CancelButton)
        {
            if (LoadUserKeyMapINI(userPath) < 1)
                LoadUserKeyMapINI(defaultPath);
            m_Dirty = 0;
            m_CancelText->m_TextColour = g_NNPaletteGrey;
            m_CancelButton->m_UseColour = 1;
            m_CancelButton->m_ButtonState = (unsigned char)(m_CancelButton->m_ButtonState & ~WIRE_BUTTON_ENABLED);
            LoadKeyList(g_KeyListPath);
            FillKeyRows((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0));
        }
        else
        {
            for (int index = 0; index < 13; ++index)
            {
                if (source == m_KeyBtnRows[index])
                    BeginKeyCapture((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0) + index, false);
                else if (source == m_KeyAltBtnRows[index])
                    BeginKeyCapture((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0) + index, true);
            }
        }
        break;
    }
    case PREF_PAGE_INTERFACE:
    case PREF_PAGE_VIDEO:
    case PREF_PAGE_AUDIO:
    {
        std::vector<PrefOption>& options = m_CurPage == PREF_PAGE_INTERFACE ? m_OptionsA : (m_CurPage == PREF_PAGE_VIDEO ? m_OptionsC : m_OptionsB);
        if (source == m_CancelButton)
        {
            Revert(true);
            m_Dirty = 0;
            m_CancelText->m_TextColour = g_NNPaletteGrey;
            m_CancelButton->m_UseColour = 1;
            m_CancelButton->m_ButtonState = (unsigned char)(m_CancelButton->m_ButtonState & ~WIRE_BUTTON_ENABLED);
        }
        else if (source == m_DefaultsButton)
        {
            for (unsigned index = 0; index < options.size(); ++index)
            {
                PrefOption const entry = options[index];
                if (entry.m_Header != 0 || entry.m_DefaultValue == -1)
                    continue;
                if (entry.m_Slider != 0)
                    SetSliderOption(entry.m_ID, entry.m_DefaultValue, -1);
                else
                    SetToggleOption(entry.m_ID, entry.m_DefaultValue, -1);
            }
            // The x87 product is exact (24 x 7 bits), so double, not a rounded float, reaches ftol.
            PerfOption* const graphics = FindPerfOption("default_graphics");
            SetSliderOption(0x767, (int)((double)graphics->applied * 100.0), -1);
            if (m_CurPage == PREF_PAGE_INTERFACE)
            {
                // The default video mode from the device caps.
                unsigned long ability4 = 0;
                DALib::g_Pipeline->QueryDeviceAbility(4, &ability4);
                unsigned long videoMemory = 0;
                DALib::g_Pipeline->QueryDeviceAbility(3, &videoMemory);
                videoMemory >>= 20;
                RefreshRows(-1);
                // The original looks the default mode up by width and colour depth; its list has
                // one height per width. The port's list can hold two heights of one width, so it
                // looks up the original's 4:3 height as well.
                int width = 0x320;
                int height = 0x258;
                int bpp = 16;
                if (ability4 != 0)
                {
                    width = 0x400;
                    height = 0x300;
                    bpp = 32;
                }
                else if (videoMemory > 0x10)
                {
                    bpp = 32;
                }
                m_SelWidth = width;
                m_SelHeight = height;
                // When the default mode is not listed the original takes slider position 0
                // (0x004acf02), which in its table is 800x600 at 16 bit when the device has that
                // mode, else at 32 bit. The port's list starts with the smallest resolution of
                // the desktop's shape, so it takes the first listed 800x600 entry in table order
                // (the 16-bit entries come first), and position 0 only when there is none.
                int cycleValue = -1;
                for (int pass = 0; pass < 2 && cycleValue == -1; ++pass)
                {
                    int const lookWidth = pass == 0 ? width : 0x320;
                    int const lookHeight = pass == 0 ? height : 0x258;
                    for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
                    {
                        if (m_ModeAvail[mode] != 0 && m_Modes[mode].width == lookWidth &&
                            m_Modes[mode].height == lookHeight && (pass != 0 || m_Modes[mode].bpp == bpp))
                        {
                            cycleValue = m_CycleIndex[mode] == -1 ? 0 : m_CycleIndex[mode];
                            break;
                        }
                    }
                }
                if (cycleValue == -1)
                    cycleValue = 0;
                int row = -1;
                for (int index = 0; index < 14; ++index)
                {
                    if (row == -1 && m_OptionsA[index].m_ID == 0x536)
                        row = index;
                }
                if (row >= 0)
                {
                    m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_ModeCount - 1));
                    m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)cycleValue, 0);
                    SetSliderOption(0x536, cycleValue, row);
                }
            }
            else
            {
                RefreshRows(-1);
            }
            UpdateDirty(-1, -1.0f);
        }
        else
        {
            for (int index = 0; index < 14; ++index)
            {
                if (source == m_OptToggle[index])
                {
                    int value = 0;
                    m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&value), 0);
                    SetToggleOption(options[index].m_ID, value, index);
                }
                else if (m_CurPage == PREF_PAGE_INTERFACE && source == m_SmallButton[index])
                {
                    SetToggleOption(options[index].m_ID, 0, index);
                }
            }
        }
        break;
    }
    case PREF_PAGE_CREDITS:
        if (source == m_DefaultsButton)
            m_CreditsScroll = 0.0;
        break;
    default:
        break;
    }

    // The column buttons.
    int const pageOfButton[5] = {PREF_PAGE_KEY_MAP, PREF_PAGE_INTERFACE, PREF_PAGE_VIDEO, PREF_PAGE_AUDIO, PREF_PAGE_CREDITS};
    for (int button = 0; button < 5; ++button)
    {
        if (source != m_PageButtons[button])
            continue;
        int const page = pageOfButton[button];
        if (m_CurPage == page)
            break;

        m_ReqPage = page;
        LeaveCurrentPage();
        if (m_Dirty == 0)
            GotoRequestedPage();
        break;
    }

    // Close / main menu.
    if (source != m_CloseButton && source != m_PageButtons[5])
        return 0;

    if (m_CurPage == PREF_PAGE_CLOSE)
        return 0;
    m_ReqPage = PREF_PAGE_CLOSE;
    LeaveCurrentPage();
    if (m_Dirty == 0)
        GotoRequestedPage();
    return 0;
}

bool CNNPreferences::TryBindKey(int vk, unsigned mods)
{
    // FUN_004ad600
    for (int index = 0; index < 8; ++index)
    {
        if (vk == g_ForbiddenKeys[index])
            return false;
    }
    m_ConflictRow = -1;
    m_ConflictAlt = 0;
    for (int category = 0; category < 4; ++category)
    {
        std::vector<KeyRow> const rows = GetCategoryRows(category);
        for (unsigned index = 0; index < rows.size(); ++index)
        {
            if (m_ConflictRow != -1)
                continue;
            KeyRow const& row = rows[index];
            if (vk == row.primary.virtualKey && row.primary.modifiers == mods)
            {
                m_ConflictRow = (int)index;
                m_ConflictCategory = category;
                m_ConflictCommand = row.commandID;
                m_ConflictAlt = 0;
                m_Conflict = 1;
            }
            else if (vk == row.alt.virtualKey && row.alt.modifiers == mods)
            {
                m_ConflictRow = (int)index;
                m_ConflictCategory = category;
                m_ConflictCommand = row.commandID;
                m_ConflictAlt = 1;
                m_Conflict = 1;
            }
        }
    }

    if (m_ConflictRow < 0)
    {
        KeyRowKey const& capKey = m_CaptureAlt != 0 ? m_CaptureRow.alt : m_CaptureRow.primary;
        UpdateKeyCmdBinding(m_CaptureRow.commandID, vk, mods, capKey.virtualKey, capKey.modifiers);
        MarkKeyMapDirtyAndReload();
        m_KeyCapture = 0;
        CWin3D::RemoveCapture(this);
        CloseKeyDialogRestoreRows();
        return true;
    }

    // Conflict: hide the rows and ask.
    for (int index = 0; index < 13; ++index)
    {
        m_KeyBtnRows[index]->HideAndDeactivate();
        m_KeyAltBtnRows[index]->HideAndDeactivate();
        m_StaticRows[index]->HideAndDeactivate();
    }
    m_KeyBtnRows[0]->HideAndDeactivate();
    KeyRow row;
    {
        std::vector<KeyRow> const rows = GetCategoryRows(m_ConflictCategory);
        row = rows[m_ConflictRow];
    }
    wchar_t name[0x100];
    name[0] = 0;
    KeyBindingLookup lookup;
    KeyRowKey const& key = m_ConflictAlt != 0 ? row.alt : row.primary;
    lookup.nicknameID = key.nicknameID;
    lookup.virtualKey = key.virtualKey;
    lookup.modifiers = key.modifiers;
    KeyMapFormatBindingName(&lookup, name, 0x100);
    m_DialogText[0]->SetText(name);
    SetTextIDs(m_DialogText[1], IDS_IS_ALREADY_MAPPED_TO);
    SetTextIDs(m_DialogText[2], (unsigned)row.nameIDs);
    SetTextIDs(m_DialogButtonText[0], IDS_CONTINUE);
    ShowKeyDialog();
    return true;
}

bool CNNPreferences::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_004ada40
    char text[0x100];
    sprintf(text, "OnButton = %d\n", event->button); // 0x005d50a4
    OutputDebugStringA(text);
    if (m_KeyCapture == 0)
        return false;
    if (event->button == WIN3D_MOUSE_LEFT)
        return true;
    if (event->action != WIN3D_MOUSE_PRESS)
        return true;
    return TryBindKey(event->button, 0);
}

bool CNNPreferences::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // FUN_004adac0
    char text[0x100];
    sprintf(text, "OnKey = %d\n", key); // 0x005d50b4
    OutputDebugStringA(text);

    if (m_KeyCapture != 0)
    {
        if ((modifiers[0] & WIN3D_KEY_PRESSED) == 0)
            return false;
        unsigned const state = KeyMapGetModifierState();
        if (key == VK_F4)
        {
            if (state == KEY_MOD_ALT)
                return false; // Alt+F4 passes through
        }
        else
        {
            if (key == VK_PRINT)
                return false;
            if (key == VK_ESCAPE)
            {
                m_KeyCapture = 0;
                CWin3D::RemoveCapture(this);
                CloseKeyDialogRestoreRows();
                return true;
            }
        }
        unsigned mods = KEY_MOD_NONE;
        if (GetKeyState(VK_SHIFT) < 0)
            mods = KEY_MOD_SHIFT;
        else if (GetKeyState(VK_CONTROL) < 0)
            mods = KEY_MOD_CONTROL;
        else if (GetKeyState(VK_MENU) < 0)
            mods = KEY_MOD_ALT;
        TryBindKey((int)key, mods);
        return true;
    }

    if ((modifiers[0] & WIN3D_KEY_PRESSED) == 0 || key != VK_ESCAPE)
        return false;
    if (m_ConfirmMode != 0)
    {
        CancelChanges();
        return true;
    }
    if (m_CurPage != PREF_PAGE_ESCAPE)
    {
        m_ReqPage = PREF_PAGE_ESCAPE;
        LeaveCurrentPage();
        if (m_Dirty == 0)
            GotoRequestedPage();
    }
    StopUISoundSlot(UI_SOUND_VOICE_TEST);
    StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
    StopUISoundSlot(UI_SOUND_MUSIC_TEST);
    return true;
}

std::vector<KeyRow> CNNPreferences::GetCategoryRows(int category) const
{
    // FUN_004ade00: a copy of the category's rows; anything but 0..2 -> DAT_006721c0 (empty).
    switch (category)
    {
    case 0: return m_KeyGroups[0];
    case 1: return m_KeyGroups[1];
    case 2: return m_KeyGroups[2];
    default: return g_NNPreferencesEmptyRows;
    }
}

std::vector<KeyRow> CNNPreferences::GetCurGroupRows() const
{
    // FUN_004ae030: the same switch on retail +0x838.
    return GetCategoryRows(m_CurGroup);
}

void CNNPreferences::SelectGroup(int group)
{
    // FUN_004ae260
    m_CurGroup = group;
    m_KeyScroll->SetProperty(SCROLL_PROP_SET_VALUE, 0, 0);
    int count = (int)GetCurGroupRows().size();
    m_KeyScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(count - 1));
    for (int index = 0; index < 13; ++index)
    {
        count = (int)GetCurGroupRows().size();
        if (index < count)
        {
            m_KeyBtnRows[index]->m_ButtonState = (unsigned char)(m_KeyBtnRows[index]->m_ButtonState | WIRE_BUTTON_ENABLED);
            m_KeyAltBtnRows[index]->m_ButtonState = (unsigned char)(m_KeyAltBtnRows[index]->m_ButtonState | WIRE_BUTTON_ENABLED);
            m_CommandRows[index]->ShowAndActivate();
            m_KeyRows[index]->ShowAndActivate();
            m_KeyAltRows[index]->ShowAndActivate();
        }
        else
        {
            m_KeyBtnRows[index]->m_ButtonState = (unsigned char)(m_KeyBtnRows[index]->m_ButtonState & ~WIRE_BUTTON_ENABLED);
            m_KeyAltBtnRows[index]->m_ButtonState = (unsigned char)(m_KeyAltBtnRows[index]->m_ButtonState & ~WIRE_BUTTON_ENABLED);
            m_CommandRows[index]->HideAndDeactivate();
            m_KeyRows[index]->HideAndDeactivate();
            m_KeyAltRows[index]->HideAndDeactivate();
        }
    }
    FillKeyRows(0);
    unsigned const rows = (unsigned)GetCurGroupRows().size();
    if (rows > 13)
        m_KeyScroll->ShowAndActivate();
    else
        m_KeyScroll->HideAndDeactivate();
    for (int index = 0; index < 3; ++index)
    {
        if (index != group)
            m_GroupTexts[index]->m_TextColour = g_NNPaletteCyan;
    }
    m_GroupTexts[group]->m_TextColour = g_NNPaletteAmber;
}

void CNNPreferences::EnterKeyMapPage()
{
    // FUN_004ae4b0
    if (m_CurPage == PREF_PAGE_KEY_MAP && m_Flipping == 0)
        return;
    if (m_Flipping == 0)
    {
        m_CurPage = PREF_PAGE_KEY_MAP;
        m_Flipping = 1;
        wchar_t unused[0x40];
        GetIDsStringWWithRawFallback(IDS_CONTROLS, unused, 0x40);
        m_PageTexts[0]->m_TextColour = g_NNPaletteAmber;
        return;
    }
    SelectGroup(0);
    for (int index = 0; index < 13; ++index)
    {
        m_CommandRows[index]->ShowAndActivate();
        m_KeyRows[index]->ShowAndActivate();
        m_KeyBtnRows[index]->ShowAndActivate();
        m_KeyAltRows[index]->ShowAndActivate();
        m_KeyAltBtnRows[index]->ShowAndActivate();
    }
    for (int index = 0; index < 14; ++index)
        m_StaticRows[index]->ShowAndActivate();
    for (int index = 0; index < 3; ++index)
    {
        m_GroupTexts[index]->ShowAndActivate();
        m_GroupButtons[index]->ShowAndActivate();
    }
    m_KeyColumn1->ShowAndActivate();
    m_KeyColumn2->ShowAndActivate();
    m_CancelButton->ShowAndActivate();
    m_CancelText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    SetTextIDs(m_Title, IDS_CONTROL_OPTIONS);
    SetRowsHidden(false);
    m_CreditsText->HideAndDeactivate();
}

namespace
{
    // The "enter an option page" tail shared by FUN_004ae650 / 4ae770 / 4ae890.
    void ResetCancelGrey(CNNTextControl* cancelText, CWireButtonControl* cancelButton)
    {
        cancelText->m_TextColour = g_NNPaletteGrey;
        cancelButton->m_UseColour = 1;
        cancelButton->m_ButtonState = (unsigned char)(cancelButton->m_ButtonState & ~WIRE_BUTTON_ENABLED);
    }
}

void CNNPreferences::EnterInterfacePage()
{
    // FUN_004ae650
    if (m_CurPage == PREF_PAGE_INTERFACE && m_Flipping == 0)
        return;
    if (m_Flipping == 0)
    {
        m_CurPage = PREF_PAGE_INTERFACE;
        m_Flipping = 1;
        m_PageTexts[1]->m_TextColour = g_NNPaletteAmber;
        return;
    }
    RefreshRows(-1);
    TakeSnapshot();
    m_Dirty = 0;
    ResetCancelGrey(m_CancelText, m_CancelButton);
    m_CancelButton->ShowAndActivate();
    m_CancelText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    SetTextIDs(m_Title, IDS_GENERAL_OPTIONS);
    SetRowsHidden(false);
    ProbeModes(-1);
}

void CNNPreferences::EnterVideoPage()
{
    // FUN_004ae770
    if (m_CurPage == PREF_PAGE_VIDEO && m_Flipping == 0)
        return;
    if (m_Flipping == 0)
    {
        m_CurPage = PREF_PAGE_VIDEO;
        m_Flipping = 1;
        m_PageTexts[2]->m_TextColour = g_NNPaletteAmber;
        return;
    }
    RefreshRows(-1);
    TakeSnapshot();
    m_Dirty = 0;
    ResetCancelGrey(m_CancelText, m_CancelButton);
    m_CancelButton->ShowAndActivate();
    m_CancelText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    m_StaticBar->ShowAndActivate();
    SetTextIDs(m_Title, IDS_PERFORMANCE_OPTIONS);
    SetRowsHidden(false);
}

void CNNPreferences::EnterAudioPage()
{
    // FUN_004ae890
    if (m_CurPage == PREF_PAGE_AUDIO && m_Flipping == 0)
        return;
    if (m_Flipping == 0)
    {
        m_CurPage = PREF_PAGE_AUDIO;
        m_Flipping = 1;
        m_PageTexts[3]->m_TextColour = g_NNPaletteAmber;
        return;
    }
    RefreshRows(-1);
    TakeSnapshot();
    m_Dirty = 0;
    ResetCancelGrey(m_CancelText, m_CancelButton);
    m_CancelButton->ShowAndActivate();
    m_CancelText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    SetTextIDs(m_Title, IDS_AUDIO_OPTIONS);
    SetRowsHidden(false);
}

void CNNPreferences::EnterCreditsPage()
{
    // FUN_004ae9a0
    if (m_CurPage == PREF_PAGE_CREDITS && m_Flipping == 0)
        return;
    if (m_Flipping == 0)
    {
        m_CurPage = PREF_PAGE_CREDITS;
        m_Flipping = 1;
        m_PageTexts[4]->m_TextColour = g_NNPaletteAmber;
        return;
    }
    SetTextIDs(m_DefaultsText, IDS_REPLAY);
    m_CreditsScroll = 0.0;
    m_CreditsText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    SetTextIDs(m_Title, IDS_CREDITS);
    SetRowsHidden(false);
}

void CNNPreferences::LeaveKeyMapPage()
{
    // FUN_004aeab0
    if (m_Dirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int index = 0; index < 13; ++index)
    {
        m_CommandRows[index]->HideAndDeactivate();
        m_KeyRows[index]->HideAndDeactivate();
        m_KeyAltRows[index]->HideAndDeactivate();
        m_KeyBtnRows[index]->HideAndDeactivate();
        m_KeyAltBtnRows[index]->HideAndDeactivate();
    }
    for (int index = 0; index < 14; ++index)
        m_StaticRows[index]->HideAndDeactivate();
    for (int index = 0; index < 3; ++index)
    {
        m_GroupTexts[index]->HideAndDeactivate();
        m_GroupButtons[index]->HideAndDeactivate();
    }
    m_KeyColumn1->HideAndDeactivate();
    m_KeyColumn2->HideAndDeactivate();
    m_KeyScroll->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_PageTexts[0]->m_TextColour = g_NNPaletteCyan;
}

namespace
{
    // The row hides shared by FUN_004aebb0 / 4aeca0 / 4aed70.
    void HideOptionRow(CNNPreferences* self, int index)
    {
        self->m_OptTitleText[index]->HideAndDeactivate();
        self->m_OptText[index]->HideAndDeactivate();
        self->m_OptToggle[index]->HideAndDeactivate();
        self->m_OptScroll[index]->HideAndDeactivate();
        self->m_SmallText[index]->HideAndDeactivate();
        self->m_ScrollTextLeft[index]->HideAndDeactivate();
        self->m_ScrollTextRight[index]->HideAndDeactivate();
        self->m_SmallButton[index]->HideAndDeactivate();
        self->m_SmallButtonText[index]->HideAndDeactivate();
        self->m_OptToggleText[index]->HideAndDeactivate();
    }
}

void CNNPreferences::LeaveInterfacePage()
{
    // FUN_004aebb0
    if (m_Dirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int index = 0; index < 14; ++index)
    {
        HideOptionRow(this, index);
        m_OptToggle[index]->m_ButtonBits2 = (unsigned char)(m_OptToggle[index]->m_ButtonBits2 | BUTTON_ENABLED);
    }
    m_VideoModeCycle->HideAndDeactivate();
    m_VideoBox->HideAndDeactivate();
    m_VideoBox2->HideAndDeactivate();
    m_VideoModeText->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_PageTexts[1]->m_TextColour = g_NNPaletteCyan;
}

void CNNPreferences::LeaveVideoPage()
{
    // FUN_004aeca0
    if (m_Dirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int index = 0; index < 14; ++index)
        HideOptionRow(this, index);
    m_Title->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_StaticBar->HideAndDeactivate();
    m_PageTexts[2]->m_TextColour = g_NNPaletteCyan;
}

void CNNPreferences::LeaveAudioPage()
{
    // FUN_004aed70
    if (m_Dirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int index = 0; index < 14; ++index)
        HideOptionRow(this, index);
    m_Title->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_PageTexts[3]->m_TextColour = g_NNPaletteCyan;
}

void CNNPreferences::LeaveCreditsPage()
{
    // Port-only helper, inlined in retail at 0x004ac2f9 / 0x004ad3bf / 0x004ad4a6 / 0x004adcf1 /
    // 0x004aefb9.
    m_CreditsText->HideAndDeactivate();
    m_PageTexts[4]->m_TextColour = g_NNPaletteCyan;
    SetTextIDs(m_DefaultsText, IDS_DEFAULT);
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_Title->HideAndDeactivate();
}

void CNNPreferences::LeaveCurrentPage()
{
    // Port-only helper for the five-entry jump tables retail repeats (0x004ad544 .. 0x004ad5e0,
    // 0x004add98, 0x004af108); pages 5 and 6 leave nothing.
    switch (m_CurPage)
    {
    case PREF_PAGE_KEY_MAP: LeaveKeyMapPage(); break;
    case PREF_PAGE_INTERFACE: LeaveInterfacePage(); break;
    case PREF_PAGE_VIDEO: LeaveVideoPage(); break;
    case PREF_PAGE_AUDIO: LeaveAudioPage(); break;
    case PREF_PAGE_CREDITS: LeaveCreditsPage(); break;
    default: break;
    }
}

void CNNPreferences::GotoRequestedPage()
{
    // FUN_004aee30
    if (m_ReqPage != PREF_PAGE_CLOSE && m_ReqPage != PREF_PAGE_ESCAPE)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_WINDOW_OPEN);
        PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_EXPAND);
    }
    switch (m_ReqPage)
    {
    case PREF_PAGE_KEY_MAP: EnterKeyMapPage(); return;
    case PREF_PAGE_INTERFACE: EnterInterfacePage(); return;
    case PREF_PAGE_VIDEO: EnterVideoPage(); return;
    case PREF_PAGE_AUDIO: EnterAudioPage(); return;
    case PREF_PAGE_CREDITS: EnterCreditsPage(); return;
    case PREF_PAGE_CLOSE:
        if (m_InGame == 0)
        {
            // The main-menu closing slide.
            m_ClosingAnim = 1;
            m_Anim = 0.0;
            int const slide[5] = {0, 1, 2, 3, 5};
            for (int index = 0; index < 5; ++index)
            {
                CNNButtonControl* const button = m_PageButtons[slide[index]];
                button->m_ButtonBits2 = (unsigned char)(button->m_ButtonBits2 & ~BUTTON_ENABLED);
            }
            LeaveCurrentPage();
            SavePerfOptions(g_PerfOptionsFile);
            return;
        }
        m_Closed = 1;
        NNModalResumeGame(m_PausedGame);
        g_NNScreenUp = false;
        SavePerfOptions(g_PerfOptionsFile);
        break;
    case PREF_PAGE_ESCAPE:
        m_Closed = 1;
        g_NNScreenUp = false;
        if (m_InGame == 0)
            return;
        NNModalResumeGame(m_PausedGame);
        SavePerfOptions(g_PerfOptionsFile);
        break;
    default:
        return;
    }
    CWin3D::DeleteTree(this); // FUN_0043d2a0, inlined in retail
}

namespace
{
    void HideVideoConfirmDialog(CNNPreferences* self)
    {
        self->m_DialogText[0]->HideAndDeactivate();
        self->m_DialogText[1]->HideAndDeactivate();
        self->m_DialogText[2]->HideAndDeactivate();
        self->m_DialogButtonText[0]->HideAndDeactivate();
        self->m_DialogButtonText[1]->HideAndDeactivate();
        self->m_OverwriteButton->HideAndDeactivate();
        self->m_DialogCancelButton->HideAndDeactivate();
        self->m_SetKeyFrame->HideAndDeactivate();
        self->SetRowsHiddenPublic(false);
        for (int index = 0; index < 14; ++index)
            self->m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    // The 0x18-byte record IRenderPipeline slot 10 fills (rp8 FUN_06d084f2 writes +0x00..+0x10).
    struct PipelineDisplayMode
    {
        int index;       // +0x00
        int width;       // +0x04
        int height;      // +0x08
        int refreshRate; // +0x0c
        int format;      // +0x10 FUN_005b7010(0) before the call
        int field14;     // +0x14 seeded with FUN_005b7010(0) before the call; rp8 FUN_06d084f2 writes only
                         // +0x00..+0x10; never read
    };

    // Port-only: how far a resolution's aspect ratio may be from the desktop's and still count as
    // the desktop's shape. 1366x768 and 1360x768 are within 0.4 % of 16:9; 1280x800 is 10 % away.
    constexpr double PREF_DESKTOP_ASPECT_TOLERANCE = 0.01;

    // The original's five resolutions, as Create writes them (0x004a982f..0x004a9889).
    int const g_PrefClassicResolutions[5][2] = {
        {0x320, 0x258}, {0x400, 0x300}, {0x480, 0x360}, {0x500, 0x3c0}, {0x640, 0x4b0}};

    bool HasResolution(std::vector<PrefVideoMode> const& list, int width, int height)
    {
        for (size_t index = 0; index < list.size(); ++index)
        {
            if (list[index].width == width && list[index].height == height)
                return true;
        }
        return false;
    }

    void AddResolution(std::vector<PrefVideoMode>& list, int width, int height)
    {
        PrefVideoMode entry;
        entry.width = width;
        entry.height = height;
        entry.bpp = 0;
        list.push_back(entry);
    }

    // In a window the resolution is the client area; true when the window with the frame of
    // the windowed style ApplyGameWindowLayout sets (0x2ca0000) fits the desktop's work area.
    bool FitsWorkArea(int width, int height)
    {
        RECT workArea;
        if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &workArea, 0))
            return true;
        RECT frame = {0, 0, width, height};
        AdjustWindowRectEx(&frame, 0x2ca0000, FALSE, 0);
        return frame.right - frame.left <= workArea.right - workArea.left &&
               frame.bottom - frame.top <= workArea.bottom - workArea.top;
    }

    // Port-only replacement for the five fixed resolutions Create writes (0x004a982f..0x004a98bc:
    // 800x600, 1024x768, 1152x864, 1280x960 and 1600x1200 at 16 bpp, copied to entries 5..9 at
    // 32 bpp). The port lists, in this order:
    //   1. every device resolution of at least 800x600 whose aspect ratio is within
    //      PREF_DESKTOP_ASPECT_TOLERANCE of the desktop's, ascending, including those above the
    //      desktop size; none when the desktop size is unknown or the desktop is narrower than 4:3;
    //   2. those of the original's five that are not in group 1;
    //   3. the resolution the game runs in, when it is in neither group, so that the page can show
    //      it and switch back to it.
    // At most PREF_VIDEO_RESOLUTION_COUNT resolutions; group 1 loses its smallest ones first, and
    // groups 2 and 3 are formed against what group 1 keeps, so a resolution cut from group 1 that
    // belongs to group 2 or 3 is listed there; the running mode is always listed.
    // Entries 0..PREF_VIDEO_RESOLUTION_COUNT-1 hold the list at 16 bpp, the next
    // PREF_VIDEO_RESOLUTION_COUNT entries the same list at 32 bpp, as in the original's table. The
    // original keeps both halves when 32-bit modes are possible; the port then removes the 16-bit
    // entries except the running mode's own. ProbeModes drops what the device does not report.
    // Unused entries get width -1, which FindVideoMode never matches.
    void BuildWidescreenModeTable(PrefVideoMode* modes)
    {
        bool const windowed = g_Display.m_Fullscreen == 0;

        std::vector<PrefVideoMode> desktopShape;
        int desktopWidth = 0;
        int desktopHeight = 0;
        if (WidescreenGetDesktopSize(&desktopWidth, &desktopHeight) &&
            desktopWidth * 3 >= desktopHeight * 4)
        {
            double const desktopAspect =
                (double)desktopWidth / (double)desktopHeight;
            unsigned int count = 0;
            DALib::g_Pipeline->GetDisplayModeCount(&count);
            for (unsigned int index = 0; index < count; ++index)
            {
                PipelineDisplayMode mode;
                mode.field14 = PixelFormatFromD3D(0);
                mode.format = PixelFormatFromD3D(0);
                if (DALib::g_Pipeline->GetDisplayModeEnum(index, &mode) != 0)
                    continue;
                if (mode.format == 1)
                    continue;
                if (mode.width < 0x320 || mode.height < 0x258)
                    continue;
                double const aspect =
                    (double)mode.width / (double)mode.height;
                if (fabs(aspect / desktopAspect - 1.0) > PREF_DESKTOP_ASPECT_TOLERANCE)
                    continue;
                if (windowed && !FitsWorkArea(mode.width, mode.height))
                    continue;
                if (!HasResolution(desktopShape, mode.width, mode.height))
                    AddResolution(desktopShape, mode.width, mode.height);
            }
            std::sort(desktopShape.begin(), desktopShape.end(),
                      [](PrefVideoMode const& a, PrefVideoMode const& b)
                      { return a.width != b.width ? a.width < b.width : a.height < b.height; });
        }

        // The candidates of groups 2 and 3: the original's five (those that fit), then the
        // running mode when it is not one of them.
        std::vector<PrefVideoMode> extra;
        for (int index = 0; index < 5; ++index)
        {
            int const width = g_PrefClassicResolutions[index][0];
            int const height = g_PrefClassicResolutions[index][1];
            if (windowed && !FitsWorkArea(width, height))
                continue;
            AddResolution(extra, width, height);
        }
        if (g_Display.m_Width > 0 && g_Display.m_Height > 0 &&
            !HasResolution(extra, g_Display.m_Width, g_Display.m_Height))
            AddResolution(extra, g_Display.m_Width, g_Display.m_Height);

        // Group 1 keeps its Keep largest resolutions; each candidate the kept part lacks follows
        // it. Keep starts at the cap and goes down until the whole list fits; at Keep 0 the list
        // holds at most the six candidates.
        size_t const cap = (size_t)PREF_VIDEO_RESOLUTION_COUNT;
        size_t keep = desktopShape.size() < cap ? desktopShape.size() : cap;
        std::vector<PrefVideoMode> list;
        for (;;)
        {
            list.assign(desktopShape.end() - (ptrdiff_t)keep, desktopShape.end());
            for (size_t index = 0; index < extra.size(); ++index)
            {
                if (!HasResolution(list, extra[index].width, extra[index].height))
                    list.push_back(extra[index]);
            }
            if (list.size() <= cap || keep == 0)
                break;
            --keep;
        }

        // The test ProbeModes uses for m_BigVram: 32-bit modes need more than 16 MB.
        unsigned long videoMemory = 0;
        DALib::g_Pipeline->QueryDeviceAbility(3, &videoMemory);
        bool const has32 = (videoMemory >> 20) >= 0x11;

        for (int index = 0; index < PREF_VIDEO_RESOLUTION_COUNT; ++index)
        {
            PrefVideoMode& low = modes[index];
            PrefVideoMode& high = modes[index + PREF_VIDEO_RESOLUTION_COUNT];
            if ((size_t)index < list.size())
            {
                high.width = list[index].width;
                high.height = list[index].height;
            }
            else
            {
                high.width = -1;
                high.height = -1;
            }
            high.bpp = 32;
            low.width = high.width;
            low.height = high.height;
            low.bpp = 16;
            bool const running16 = g_Display.m_ColorBpp == 16 && low.width == g_Display.m_Width &&
                                    low.height == g_Display.m_Height;
            if (has32 && !running16)
            {
                low.width = -1;
                low.height = -1;
            }
        }
    }
}

bool CNNPreferences::FindVideoMode(DisplaySettings* out, int width, int height, int bpp) const
{
    // FUN_004af120 (RET 0x10; this unused): the first device mode matching the non-zero
    // Width / Height and Bpp (Bpp <= 0: Out->m_ColorBpp) lands in Out->width / height.
    out->m_Width = 0;
    out->m_Height = 0;
    unsigned int count = 0;
    DALib::g_Pipeline->GetDisplayModeCount(&count);
    for (unsigned int index = 0; index < count; ++index)
    {
        // +0x14 then +0x10 seeded with FUN_005b7010(0).
        PipelineDisplayMode mode;
        mode.field14 = PixelFormatFromD3D(0);
        mode.format = PixelFormatFromD3D(0);
        if (DALib::g_Pipeline->GetDisplayModeEnum(index, &mode) != 0)
            continue;
        if (mode.format == 1)
            continue;
        if (width != 0 && width != mode.width)
            continue;
        if (height != 0 && height != mode.height)
            continue;
        // FUN_005b7030(format)+4; Bpp > 0 is a signed test.
        int const modeBpp = (int)PixelFormatGetDesc(mode.format)->bpp;
        if (bpp > 0 ? bpp != modeBpp : out->m_ColorBpp != modeBpp)
            continue;
        // The original accepts only 4:3 modes here (Mode.Width * 3 == Mode.Height * 4). The port
        // accepts every shape: BuildWidescreenModeTable decides which resolutions are listed, and
        // both callers pass an exact width and height from that list.
        out->m_Width = mode.width;
        out->m_Height = mode.height;
        break;
    }
    return out->m_Width != 0 && out->m_Height != 0;
}

void CNNPreferences::LoadKeyList(char const* path)
{
    // FUN_004af230
    m_KeyGroups[0].clear();
    m_KeyGroups[1].clear();
    m_KeyGroups[2].clear();
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not open %s",
              "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_Preferences.cpp", 0x910, path);
        return;
    }
    int group = 0; // retail: uninitialised until the first [Group]
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Group"))
        {
            group = -1;
            while (reader.ReadValue())
            {
                if (reader.IsValue("group_num"))
                    group = reader.GetValueInt(0);
                else if (reader.IsValue("name"))
                {
                    // Retail stores without a bound: Group is -1 until group_num was read (the
                    // store hits the dword at retail +0x828 before the array) and a group number above 2
                    // writes past it. The port skips the store when Group is outside the array.
                    int const nameIDs = reader.GetValueInt(0);
                    if (group >= 0 && group < (int)(sizeof(m_GroupNameIDs) / sizeof(m_GroupNameIDs[0])))
                        m_GroupNameIDs[group] = nameIDs;
                }
            }
            if (group == 1)
            {
                // Group 1 opens with a caption row.
                KeyRow caption = KeyRow();
                caption.primary.nicknameID = 0;
                caption.primary.virtualKey = -1;
                caption.primary.modifiers = 0;
                caption.nameIDs = 0xc2e;
                caption.infoIDs = 0xcf7;
                caption.commandID = 0;
                caption.bindingKind = group;
                caption.editable = 0;
                m_KeyGroups[1].push_back(caption);
            }
        }
        if (!reader.IsHeader("Key"))
            continue;

        int commandID = -1;
        while (reader.ReadValue())
        {
            if (reader.IsValue("id"))
            {
                char const* const nickname = reader.GetValueString();
                if (MsvcrtAtoi(nickname) == -1)
                {
                    commandID = -1;
                }
                else
                {
                    KeyCmd* const cmd = FindKeyCmdByNickname(nickname);
                    if (cmd != nullptr)
                        commandID = (int)cmd->m_NicknameID;
                }
            }
            else if (reader.IsValue("name"))
            {
                reader.GetValueInt(0);
            }
        }
        AddKeyRow(commandID, group);
    }
    reader.Close();
}

void CNNPreferences::AddKeyRow(int commandID, int category)
{
    // FUN_004af5c0 (RET 8)
    if (category < 0 || category > 3)
        return;
    KeyRow row = KeyRow();
    row.editable = 1;
    int nameIDs = -1;
    int infoIDs = -1;
    if (commandID >= 0)
    {
        unsigned const id = (unsigned)commandID;
        KeyBindingLookup lookup;
        lookup.nicknameID = 0;
        lookup.virtualKey = 0;
        lookup.modifiers = 0;
        if (KeyMapFindPrimaryBinding(id, &lookup))
        {
            row.primary.nicknameID = lookup.nicknameID;
            row.primary.virtualKey = lookup.virtualKey;
            row.primary.modifiers = lookup.modifiers;
            KeyBindingLookup altLookup;
            altLookup.nicknameID = 0;
            altLookup.virtualKey = 0;
            altLookup.modifiers = 0;
            bool const alt = KeyMapFindAltBinding(id, &altLookup);
            row.alt.nicknameID = altLookup.nicknameID;
            row.alt.virtualKey = altLookup.virtualKey;
            row.alt.modifiers = altLookup.modifiers;
            row.bindingKind = alt ? KEY_BINDING_PRIMARY_AND_ALT : KEY_BINDING_PRIMARY_ONLY;
        }
        else
        {
            row.primary.nicknameID = lookup.nicknameID;
            row.bindingKind = KEY_BINDING_NO_PRIMARY;
        }
        if (FindKeyCmdByID(id) != nullptr)
        {
            if (FindKeyCmdByID(id)->m_IDsName != 0)
            {
                nameIDs = (int)FindKeyCmdByID(id)->m_IDsName;
                if (id == 0x14)
                    row.editable = 0;
            }
            else
            {
                nameIDs = -1;
            }
            if (FindKeyCmdByID(id)->m_IDsInfo != 0)
                infoIDs = (int)FindKeyCmdByID(id)->m_IDsInfo;
            else
                infoIDs = -1;
        }
        row.commandID = id;
    }
    else
    {
        row.bindingKind = KEY_BINDING_NONE;
        row.commandID = 0;
    }
    row.nameIDs = nameIDs;
    row.infoIDs = infoIDs;
    if (category < 3)
        m_KeyGroups[category].push_back(row);
}

void CNNPreferences::FillKeyRows(int first)
{
    // FUN_004af900 (RET 4)
    std::vector<KeyRow> const rows = GetCurGroupRows();
    if ((unsigned)first > (unsigned)((int)rows.size() - 13))
        return;
    wchar_t name[0x100];
    name[0] = 0;
    for (int index = 0; index < 13; ++index)
    {
        bool const inRange =
            (unsigned)(first + index) < (unsigned)GetCurGroupRows().size();
        if (!inRange)
            continue;
        KeyRow const& row = rows[first + index];
        CNNTextControl* const keyText = m_KeyRows[index];
        CNNTextControl* const altText = m_KeyAltRows[index];
        m_CommandRows[index]->m_TextColour = g_NNPaletteCyan;
        m_KeyBtnRows[index]->m_EdgeMask = WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT;
        if (row.editable != 0)
        {
            keyText->m_TextColour = g_NNPaletteCyan;
            altText->m_TextColour = g_NNPaletteCyan;
        }
        else
        {
            keyText->m_TextColour = g_NNPaletteGrey;
            altText->m_TextColour = g_NNPaletteGrey;
        }
        KeyBindingLookup lookup;
        if (row.bindingKind == KEY_BINDING_PRIMARY_ONLY)
        {
            lookup.nicknameID = row.primary.nicknameID;
            lookup.virtualKey = row.primary.virtualKey;
            lookup.modifiers = row.primary.modifiers;
            KeyMapFormatBindingName(&lookup, name, 0x100);
            keyText->SetText(name);
            altText->SetText(row.editable != 0 ? L"" : name); // 0x005c8ce0 is L""
        }
        else if (row.bindingKind == KEY_BINDING_PRIMARY_AND_ALT)
        {
            lookup.nicknameID = row.primary.nicknameID;
            lookup.virtualKey = row.primary.virtualKey;
            lookup.modifiers = row.primary.modifiers;
            KeyMapFormatBindingName(&lookup, name, 0x100);
            keyText->SetText(name);
            lookup.nicknameID = row.alt.nicknameID;
            lookup.virtualKey = row.alt.virtualKey;
            lookup.modifiers = row.alt.modifiers;
            KeyMapFormatBindingName(&lookup, name, 0x100);
            altText->SetText(name);
        }
        else
        {
            keyText->SetText(L"");
            altText->SetText(L"");
        }
        if (row.nameIDs > 0)
            SetTextIDs(m_CommandRows[index], (unsigned)row.nameIDs);
        else
            m_CommandRows[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(L""), 0);
    }
}

void CNNPreferences::BeginKeyCapture(int row, bool alt)
{
    // FUN_004afb80 (RET 8)
    std::vector<KeyRow> const rows = GetCurGroupRows();
    KeyRow const& entry = rows[row];
    if (entry.bindingKind == KEY_BINDING_NONE || entry.editable == 0)
        return;
    m_KeyCapture = 1;
    CWin3D::PushCapture(this);
    m_CaptureRow = entry;
    SetTextIDs(m_DialogText[0], IDS_PRESS_NEW_KEY_FOR);
    SetTextIDs(m_DialogText[1], (unsigned)entry.nameIDs);
    SetTextIDs(m_DialogButtonText[0], IDS_CLEAR);
    SetTextIDs(m_DialogButtonText[1], IDS_DIALOG_CANCEL);
    SetRowsHidden(true);
    m_SetKeyFrame->ShowAndActivate();
    m_DialogText[0]->ShowAndActivate();
    m_DialogText[1]->ShowAndActivate();
    m_DialogCancelButton->ShowAndActivate();
    m_DialogButtonText[1]->ShowAndActivate();
    bool overwrite = false;
    if (alt)
    {
        m_CaptureAlt = 1;
        overwrite = entry.bindingKind == KEY_BINDING_PRIMARY_AND_ALT;
    }
    else
    {
        m_CaptureAlt = 0;
        overwrite = entry.bindingKind != KEY_BINDING_NO_PRIMARY;
    }
    if (overwrite)
    {
        m_OverwriteButton->ShowAndActivate();
        m_DialogButtonText[0]->ShowAndActivate();
    }
}

// FUN_004afd80 (RET 8) -- one "option = id[, info, default, slider, byte15[, min, max]]"
// line; a lone id is a header. With Seed the matching perf option (FUN_005b3770 by ids) takes
// float(Default * 0.01) as its value (its vt[0], a no-op in every retail PerfOption, is not
// modelled). The value is a percentage only for sliders: for a toggle or the difficulty row
// (0x57f) it is meaningless, and ApplyPercent (the FUN_004b0370 cascade, same call as the
// seed) overwrites it through the row's own setter before anything reads it or the file is
// written. Only rows 0x534 and 0x657 on a device lacking the matching ability keep the seed
// (their setters return early).
void PrefOption::ParseLine(INIReader& reader, bool seed)
{
    unsigned const count = reader.GetNumParameters();
    m_ID = reader.GetValueInt(0);
    if (count > 1)
    {
        m_InfoIDs = reader.GetValueInt(1);
        m_DefaultValue = reader.GetValueInt(2);
        m_Slider = (unsigned char)reader.GetValueBool(3);
        m_DisabledInGame = (unsigned char)reader.GetValueBool(4);
        if (count > 5)
        {
            m_Minimum = reader.GetValueInt(5);
            m_Maximum = reader.GetValueInt(6);
        }
    }
    else
    {
        m_Header = 1;
    }
    if (!seed)
        return;
    PerfOption* const perf = FindPerfOptionByIDs(m_ID);
    if (perf == nullptr)
        return;
    perf->value = (float)(m_DefaultValue * 0.01);
}

namespace
{
    PrefOption BlankOption()
    {
        PrefOption option;
        option.m_ID = -1;
        option.m_InfoIDs = -1;
        option.m_DefaultValue = -1;
        option.m_Minimum = -1;
        option.m_Maximum = -1;
        option.m_Slider = 0;
        option.m_DisabledInGame = 0;
        option.m_Header = 0;
        return option;
    }

    // One [Interface] / [Audio] / [Video] section: its options, then blank rows up to 15 when
    // it had 14 or fewer.
    void ReadOptSection(INIReader& reader, std::vector<PrefOption>& options, bool seed)
    {
        int count = 0;
        while (reader.ReadValue())
        {
            if (!reader.IsValue("option"))
                continue;
            PrefOption option = BlankOption();
            option.ParseLine(reader, seed);
            ++count;
            options.push_back(option);
        }
        if (count > 14)
            return;
        for (int pad = 15 - count; pad != 0; --pad)
            options.push_back(BlankOption());
    }
}

bool CNNPreferences::LoadOptList(char const* path)
{
    // FUN_004afe30 (RET 4). The vectors are appended to, never cleared.
    INIReader reader;
    bool const opened = reader.Open(path, false);
    if (!opened)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not open %s",
              "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_Preferences.cpp", 0x9f5, path);
        return opened;
    }
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Interface"))
            ReadOptSection(reader, m_OptionsA, m_SeedMode != 0);
        if (reader.IsHeader("Audio"))
            ReadOptSection(reader, m_OptionsB, m_SeedMode != 0);
        if (reader.IsHeader("Video"))
            ReadOptSection(reader, m_OptionsC, m_SeedMode != 0);
    }
    reader.Close();
    if (m_SeedMode != 0)
        ApplyChangedPerfOptions();
    return opened;
}

void CNNPreferences::TakeSnapshot()
{
    // FUN_004b0530: the current value of each of the 14 rows (headers -1, sliders their scroll
    // value, toggles 0/1), then the three preview sounds stop. The row copy is a local that is
    // only overwritten on pages 1..3 -- retail seeds it once (Id -1, bytes 0).
    if (m_SeedMode != 0)
        return;
    PrefOption row = BlankOption();
    for (int index = 0; index < 14; ++index)
    {
        if (m_CurPage == PREF_PAGE_INTERFACE)
            row = m_OptionsA[index];
        else if (m_CurPage == PREF_PAGE_VIDEO)
            row = m_OptionsC[index];
        else if (m_CurPage == PREF_PAGE_AUDIO)
            row = m_OptionsB[index];
        if (row.m_Header != 0)
        {
            m_Snapshot[index] = -1.0f;
        }
        else if (row.m_Slider != 0)
        {
            CUIScroll* const scroll = row.m_ID == 0x536 ? m_VideoModeCycle : m_OptScroll[index];
            unsigned const value = (unsigned)scroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0);
            m_Snapshot[index] = (float)(long long)value;
        }
        else
        {
            unsigned value = 0;
            m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&value), 0);
            int on = 1;
            if ((double)(long long)value < 0.999)
                on = 0;
            m_Snapshot[index] = (float)on;
        }
    }
    StopUISoundSlot(UI_SOUND_VOICE_TEST);
    StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
    StopUISoundSlot(UI_SOUND_MUSIC_TEST);
}

void CNNPreferences::ShowConfirmDialog(bool show)
{
    // FUN_004b2540 (RET 4)
    if (m_Creating != 0)
        return;
    m_ConfirmMode = (unsigned char)show;
    if (!show)
    {
        m_DialogText[0]->HideAndDeactivate();
        m_DialogText[1]->HideAndDeactivate();
        m_DialogText[2]->HideAndDeactivate();
        m_DialogButtonText[0]->HideAndDeactivate();
        m_DialogButtonText[1]->HideAndDeactivate();
        m_OverwriteButton->HideAndDeactivate();
        m_DialogCancelButton->HideAndDeactivate();
        m_SetKeyFrame->HideAndDeactivate();
        SetRowsHidden(false);
        return;
    }
    // The original compares the width and the 32-bit flag; the port compares the height too.
    if (m_CurWidth != m_SelWidth || m_CurHeight != m_SelHeight || m_Cur32 != m_Sel32)
    {
        if (TryApplyVideoMode(m_SelWidth, m_SelHeight, m_Sel32))
        {
            m_VideoConfirm = 1;
            wchar_t text[0x40];
            GetIDsStringWWithRawFallback(IDS_REVERTING_IN, text, 0x40);
            m_DialogText[1]->SetText(text);
            m_CreditsText->HideAndDeactivate();
        }
        else
        {
            RefreshRows(0x536);
        }
    }
    wchar_t question[0x40];
    GetIDsStringWWithRawFallback(IDS_CONFIRM_KEEP_SETTINGS, question, 0x40);
    m_DialogText[0]->SetText(question);
    ShowKeyDialog();
    SetTextIDs(m_DialogButtonText[0], IDS_YES);
    SetTextIDs(m_DialogButtonText[1], IDS_NO);
}

void CNNPreferences::CancelChanges()
{
    // FUN_004b2700
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        char const* const userPath = EnsureUserKeyMapPath();
        char const* const defaultPath = GetKeyMapINIRelPath();
        if (LoadUserKeyMapINI(userPath) < 1)
            LoadUserKeyMapINI(defaultPath);
        LoadKeyList(g_KeyListPath);
        FillKeyRows((int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0));
    }
    else
    {
        if (m_VideoConfirm != 0)
        {
            TryApplyVideoMode(m_CurWidth, m_CurHeight, m_Cur32);
            m_Sel32 = m_Cur32;
            m_VideoConfirm = 0;
            m_SelWidth = m_CurWidth;
            m_SelHeight = m_CurHeight;
            RefreshRows(0x536);
        }
        Revert(true);
    }
    m_Dirty = 0;
    m_CancelText->m_TextColour = g_NNPaletteGrey;
    m_CancelButton->m_UseColour = 1;
    m_CancelButton->m_ButtonState = (unsigned char)(m_CancelButton->m_ButtonState & ~WIRE_BUTTON_ENABLED);
    ShowConfirmDialog(false);
    LeaveCurrentPage(); // table 0x004b28c8
    if (m_Dirty == 0)
        GotoRequestedPage();
}

namespace
{
    // The perf-option write every setter here inlines: +0x10 = Value, vt[0](Value) (a no-op for
    // every retail option, not modelled -- see PerfOption), then when +0x14 differs from +0x10
    // (equal skips, unordered applies) +0x14 = +0x10 and vt[1].
    void SetPerfOptionValue(PerfOption* option, float value)
    {
        option->value = value;
        if (option->applied == option->value)
            return;
        option->applied = option->value;
        if (option->apply != nullptr)
            option->apply(option->value);
    }

    char const g_OptListPath[] = "../Data/interface/optlist.ini"; // 0x005d4a28

    // The widget the "m_OptToggleText[Row]" slot resolves to: retail indexes +0x61c + Row * 4
    // without a range check, so the Row -1 its seed / defaults / preset callers pass lands on
    // retail +0x618, the last toggle button (0x004b1df5).
    CWinControl* ToggleTextSlot(CNNPreferences* self, int row)
    {
        if (row >= 0)
            return self->m_OptToggleText[row];
        return self->m_OptToggle[14 + row];
    }
}

void CNNPreferences::ApplyPercent(int percent)
{
    // FUN_004b0370 (RET 4): every row with a default (+0x08 != -1) of the three sections, in
    // the order retail +0x504, +0x524, +0x544, gets it -- sliders through FUN_004b1450, toggles through
    // FUN_004b1d20, both with row -1. The size is re-read every pass.
    for (unsigned index = 0; index < m_OptionsA.size(); ++index)
    {
        PrefOption const entry = m_OptionsA[index];
        if (entry.m_DefaultValue == -1)
            continue;
        if (entry.m_Slider != 0)
            SetSliderOption(entry.m_ID, entry.m_DefaultValue, -1);
        else
            SetToggleOption(entry.m_ID, entry.m_DefaultValue, -1);
    }
    for (unsigned index = 0; index < m_OptionsB.size(); ++index)
    {
        PrefOption const entry = m_OptionsB[index];
        if (entry.m_DefaultValue == -1)
            continue;
        if (entry.m_Slider != 0)
            SetSliderOption(entry.m_ID, entry.m_DefaultValue, -1);
        else
            SetToggleOption(entry.m_ID, entry.m_DefaultValue, -1);
    }
    for (unsigned index = 0; index < m_OptionsC.size(); ++index)
    {
        PrefOption const entry = m_OptionsC[index];
        if (entry.m_DefaultValue == -1)
            continue;
        if (entry.m_Slider != 0)
            SetSliderOption(entry.m_ID, entry.m_DefaultValue, -1);
        else
            SetToggleOption(entry.m_ID, entry.m_DefaultValue, -1);
    }

    // No null tests on the two perf options below.
    if (percent == -1)
        percent = (int)((double)FindPerfOption("default_graphics")->applied * 100.0);
    SetSliderOption(0x767, percent, -1);

    SetPerfOptionValue(FindPerfOption("advanced_graphics"), 0.0f);
}

bool CNNPreferences::SeedGraphicsDefaults()
{
    // FUN_004a9380 (cdecl): a bare NN_Preferences (no Create) in seed mode (+0x32e) reads
    // optlist.ini, which stores every option's default; then the machine score (FUN_004a92a0).
    CNNPreferences* const dialog = new CNNPreferences();
    dialog->m_SeedMode = 1;
    dialog->LoadOptList(g_OptListPath);
    float const score = ProbeMachineGraphicsLevel();

    // Only "less" returns (unordered goes on). Retail leaks the dialog on this path.
    if (score < 0.0f)
        return false;

    PerfOption* const defaultObject = FindPerfOption("default_graphics");
    if (defaultObject != nullptr)
        SetPerfOptionValue(defaultObject, score);
    PerfOption* const general = FindPerfOption("general_graphics");
    if (general != nullptr)
        SetPerfOptionValue(general, score);
    PerfOption* const advanced = FindPerfOption("advanced_graphics");
    if (advanced != nullptr)
        SetPerfOptionValue(advanced, 0.0f);

    dialog->ApplyPercent((int)((double)score * 100.0));
    delete dialog;
    return true;
}

void CNNPreferences::SetSliderOption(int id, int value, int row)
{
    // FUN_004b1450 (RET 0xc)
    if (id == 0x534 || id == 0x657)
    {
        // Gamma (ability 1) and environment maps (ability 8) need the device; without it the call
        // ends here, with no dirty update.
        unsigned long ability = 0;
        DALib::g_Pipeline->QueryDeviceAbility(id == 0x534 ? 1u : 8u, &ability);
        if (ability == 0)
            return;
    }

    PerfOption* const option = FindPerfOptionByIDs(id);
    if (option != nullptr && id != 0x57f)
    {
        float const scaled = (float)((double)value * 0.01);
        SetPerfOptionValue(option, scaled);
        // The paired options follow (no null tests): sfx -> 0x583, music -> 0x584, asteroids ->
        // 0x57d and 0x5ca.
        if (id == 0x538)
        {
            SetPerfOptionValue(FindPerfOptionByIDs(IDS_INTERFACE_VOLUME), scaled);
        }
        else if (id == 0x539)
        {
            SetPerfOptionValue(FindPerfOptionByIDs(IDS_AMBIANCE_VOLUME), scaled);
        }
        else if (id == 0x57c)
        {
            SetPerfOptionValue(FindPerfOptionByIDs(IDS_NEBULA_DETAIL), scaled);
            SetPerfOptionValue(FindPerfOptionByIDs(IDS_SUN_EFFECTS), scaled);
        }
    }

    wchar_t text[0x40];
    if (id == 0x581)
    {
        if (row >= 0)
            PlayUISoundSlotFlag1(0x1e);
    }
    else if (id > 0x581)
    {
        if (id == 0x687)
        {
            // max_submitted_sounds shows its count.
            swprintf(text, 0x40, L"%d", value); // 0x005d0ec4
            if (row >= 0)
                m_SmallText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
        }
        else if (id == 0x767)
        {
            // The graphics preset drives every video row that has a range.
            for (unsigned index = 0; index < m_OptionsC.size(); ++index)
            {
                PrefOption const entry = m_OptionsC[index];
                if (entry.m_Minimum == -1 || entry.m_ID == 0x767)
                    continue;
                if (entry.m_Slider != 0)
                {
                    if (value <= entry.m_Minimum)
                    {
                        SetSliderOption(entry.m_ID, 0, -1);
                    }
                    else if (value >= entry.m_Maximum)
                    {
                        SetSliderOption(entry.m_ID, 100, -1);
                    }
                    else
                    {
                        double const scale = 100.0 / (double)(entry.m_Maximum - entry.m_Minimum);
                        SetSliderOption(entry.m_ID,
                                        (int)(scale * (double)(value - entry.m_Minimum)),
                                        -1);
                    }
                }
                else
                {
                    SetToggleOption(entry.m_ID, (value >= entry.m_Minimum && value <= entry.m_Maximum) ? 1 : 0, -1);
                }
            }
            // general_graphics follows the preset (no null test).
            SetPerfOptionValue(FindPerfOption("general_graphics"),
                               (float)((double)value * 0.01));
            if (m_SeedMode != 0)
            {
                RefreshRows(0x767);
            }
            else
            {
                m_ApplyingPreset = 1;
                RefreshRows(-1);
                m_ApplyingPreset = 0;
            }
        }
        else if (id == 0x583)
        {
            if (row >= 0)
                PlayUISoundSlotFlag1(0x21);
        }
        else if (id == 0x584)
        {
            if (row >= 0)
                PlayUISoundSlotFlag1(0x22);
        }
    }
    else
    {
        // Jump table 0x004b1b80 / 0x004b1b98 over 0x534..0x57f.
        switch (id)
        {
        case 0x534:
        {
            // Gamma.
            swprintf(text, 0x40, L"%3.2f", (double)value * (double)0.01f);
            if (row >= 0)
                m_SmallText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            break;
        }
        case 0x536:
        {
            // The video mode cycle; a negative value ends the call (no dirty update).
            if (value < 0)
                return;
            int match = 0;
            for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
            {
                if (m_CycleIndex[mode] == value)
                    match = mode;
            }
            PrefVideoMode const found = m_Modes[match];
            m_SelWidth = found.width;
            m_SelHeight = found.height;
            swprintf(text, 0x40, L"%d x %d", found.width, found.height); // 0x005d5190
            if (m_BigVram != 0)
            {
                m_Sel32 = (unsigned char)(found.bpp == 32);
                // Retail formats the buffer into itself (0x004b1851); the port copies it first.
                wchar_t size[0x40];
                wcscpy(size, text);
                swprintf(text, 0x40, m_Sel32 != 0 ? L"%ls x 32" : L"%ls x 16", size); // 0x005d5180 / 5170
            }
            if (row >= 0)
            {
                m_VideoModeText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
                RefreshRows(0x57e);
            }
            break;
        }
        case 0x538:
            if (row >= 0)
                PlayUISoundSlotFlag1(0x1f);
            break;
        case 0x539:
        {
            if (row < 0)
                break;

            // The music preview plays only when no background music is bound.
            ISoundSource* source = nullptr;
            if (!BindClientBackgroundMusic(&source)) // FUN_00428ba0
                PlayUISoundSlotFlag1(0x20);
            else
                source->Release(); // vt+8
            break;
        }
        case 0x57f:
        {
            // DIFFICULTY_SCALE = Value * 0.5, only when it differs from the shared slot 6
            // (FUN_005b3510); then the server hears of it. The option is not null-tested.
            float const scale = (float)((double)value * 0.5);
            if (GetPerfOptionSlot(PERF_SLOT_DIFFICULTY_SCALE) != scale)
            {
                SetPerfOptionValue(option, scale);
                unsigned const connection = GetPlayerConnectionID();
                if (g_Server != nullptr && connection != 0)
                    g_Server->ReqDifficultyScale(scale, connection); // slot 87 (+0x15c)
            }
            if (row < 0)
                break;

            // Deviation: retail leaves the buffer as it was for a value outside 0..3; the
            // port blanks it.
            text[0] = 0;
            if ((unsigned)value <= 3)
                GetIDsStringWWithRawFallback(0x702 + (unsigned)value, text, 0x40);
            m_SmallText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            break;
        }
        default:
            break;
        }
    }

    UpdateDirty(-1, -1.0f);
}

bool CNNPreferences::TryApplyVideoMode(int width, int height, unsigned char b32)
{
    // FUN_004b1c00 (RET 8): the first 0x28 bytes of DAT_00679bc0 on the stack. The original takes
    // the width and the 32-bit flag and switches to the listed mode of that width; the port also
    // takes the height, since its list can hold two modes of one width.
    DisplaySettings mode;
    memcpy(&mode, &g_Display, offsetof(DisplaySettings, m_Options));
    m_CurWidth = mode.m_Width;
    m_CurHeight = mode.m_Height;
    m_Cur32 = (unsigned char)(mode.m_ColorBpp == 32);
    int const bpp = b32 != 0 ? 32 : 16;
    mode.m_Width = 0;
    mode.m_Height = 0;
    mode.m_ColorBpp = bpp;
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        if (m_ModeAvail[index] == 0)
            continue;
        if (m_Modes[index].width != width || m_Modes[index].height != height || m_Modes[index].bpp != bpp)
            continue;
        FindVideoMode(&mode, m_Modes[index].width, m_Modes[index].height, -1);
        if (m_InGame == 0)
            ResetGameflowRoomLetterbox(); // FUN_00558d60(Width, Height) reads neither
    }
    if (mode.m_Width == 0 || mode.m_Height == 0)
        return false;
    SetRenderModeWithFallback(g_Client.window, &mode); // FUN_00424ce0(DAT_0067eca0, &Mode)
    m_ConfirmCountdown = 10.0;
    return true;
}

void CNNPreferences::SetToggleOption(int id, int value, int row)
{
    // FUN_004b1d20 (RET 0xc)
    if (id == 0x534 || id == 0x657)
    {
        unsigned long ability = 0;
        DALib::g_Pipeline->QueryDeviceAbility(id == 0x534 ? 1u : 8u, &ability);
        if (ability == 0)
            return;
    }

    // Only "greater than 0.999" is on.
    int const on = (double)value > 0.999 ? 1 : 0;
    PerfOption* const option = FindPerfOptionByIDs(id);
    if (option != nullptr)
    {
        SetPerfOptionValue(option, (float)on);
        if (m_SeedMode == 0)
        {
            wchar_t text[0x40];
            GetIDsStringWWithRawFallback(on != 0 ? 0x65fu : 0x67au, text, 0x40);
            ToggleTextSlot(this, row)->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
        }
    }

    if (id == 0x57e)
    {
        // 0x004b1e53: "apply video mode" -- ask to keep it, or redraw the rows.
        if (TryApplyVideoMode(m_SelWidth, m_SelHeight, m_Sel32))
        {
            m_VideoConfirm = 1;
            wchar_t text[0x40];
            GetIDsStringWWithRawFallback(IDS_CONFIRM_KEEP_SETTINGS, text, 0x40);
            m_DialogText[0]->SetText(text);
            GetIDsStringWWithRawFallback(IDS_REVERTING_IN, text, 0x40);
            m_DialogText[1]->SetText(text);
            ShowKeyDialog();
            for (int index = 0; index < 14; ++index)
                m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 0, 0);
        }
        else
        {
            RefreshRows(-1);
        }
    }

    UpdateDirty(id, (float)on);
}

void CNNPreferences::UpdateDirty(int id, float value)
{
    // FUN_004b1f30 (RET 8): a pending video mode, or any row that no longer matches its
    // snapshot, makes the page dirty.
    if (m_SeedMode != 0)
        return;
    // The original compares the width and the 32-bit flag; the port compares the height too.
    bool found = m_CurWidth != m_SelWidth || m_CurHeight != m_SelHeight || m_Cur32 != m_Sel32;
    // The row copy: Id -1 and the three bytes 0 before the loop, overwritten only on pages 1..3.
    PrefOption row = BlankOption();
    for (int index = 0; index < 14 && !found; ++index)
    {
        if (m_CurPage == PREF_PAGE_INTERFACE)
            row = m_OptionsA[index];
        else if (m_CurPage == PREF_PAGE_VIDEO)
            row = m_OptionsC[index];
        else if (m_CurPage == PREF_PAGE_AUDIO)
            row = m_OptionsB[index];
        if (row.m_Header != 0)
            continue;
        if (row.m_Slider != 0)
        {
            if (row.m_ID == 0x536)
                continue;
            // The scroll value is widened as an unsigned qword before ftol.
            unsigned const scrollValue = (unsigned)m_OptScroll[index]->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0);
            if ((int)m_Snapshot[index] != (int)(long long)scrollValue)
                found = true;
            continue;
        }
        // Toggles count only while visible.
        if (!m_OptToggle[index]->HasFlag(WIN3D_VISIBLE))
            continue;
        if (row.m_ID == id)
        {
            // Retail: equal marks it, the reverse of the other toggles (0x004b204d: TEST AH,0x44;
            // JP skips on unequal or unordered).
            if (m_Snapshot[index] == value)
                found = true;
            continue;
        }
        unsigned state = 0;
        m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_GET_STATE, reinterpret_cast<uintptr_t>(&state), 0);
        int const on = (double)(long long)state > 0.999 ? 1 : 0;
        if ((float)on != m_Snapshot[index])
            found = true;
    }

    m_Dirty = (unsigned char)found;
    m_CancelText->m_TextColour = found ? g_NNPaletteCyan : g_NNPaletteGrey;
    m_CancelButton->m_UseColour = (unsigned char)(!found);
    m_CancelButton->m_ButtonState =
        (unsigned char)((m_CancelButton->m_ButtonState & ~WIRE_BUTTON_ENABLED) | (found ? WIRE_BUTTON_ENABLED : 0));
}

namespace
{
    // FUN_004b2130's two inlined record blocks (0x004b21d7, 0x004b2338).
    void ShowRowTipRecord(int infoIDs)
    {
        ToolTipHoverInfo record; // dtor FUN_00444ee0
        record.Reset();
        record.m_IDs = infoIDs;
        record.m_IDsAlt = infoIDs;
        NNRolloverShowHoverAtGlobal(&record, 0.0f, 0.2f); // 0x3e4ccccd
    }
}

void CNNPreferences::ShowRowTip(int row)
{
    // FUN_004b2130 (RET 4): the row's info ids in the rollover.
    if (m_CurPage == PREF_PAGE_KEY_MAP)
    {
        int const first = (int)m_KeyScroll->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0);
        // Deviation: retail reads an uninitialised local for a group outside 0..2 (0x004b21cb);
        // SelectGroup only ever stores 0..2.
        int infoIDs = 0;
        switch (m_CurGroup)
        {
        case 0: infoIDs = m_KeyGroups[0][first + row].infoIDs; break;
        case 1: infoIDs = m_KeyGroups[1][first + row].infoIDs; break;
        case 2: infoIDs = m_KeyGroups[2][first + row].infoIDs; break;
        default: break;
        }
        if (infoIDs > 0)
            ShowRowTipRecord(infoIDs);
        return;
    }
    PrefOption entry;
    if (m_CurPage == PREF_PAGE_INTERFACE)
        entry = m_OptionsA[row];
    else if (m_CurPage == PREF_PAGE_VIDEO)
        entry = m_OptionsC[row];
    else if (m_CurPage == PREF_PAGE_AUDIO)
        entry = m_OptionsB[row];
    else
        return;
    if (entry.m_InfoIDs <= 0 || m_KeyCapture != 0 || m_VideoConfirm != 0)
        return;
    ShowRowTipRecord(entry.m_InfoIDs);
}

void CNNPreferences::ProbeModes(int)
{
    // FUN_004b2440 (RET 4; the argument is not read).
    DisplaySettings mode;
    memcpy(&mode, &g_Display, offsetof(DisplaySettings, m_Options));
    mode.m_Width = 0;
    mode.m_Height = 0;
    unsigned long videoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(3, &videoMemory);
    videoMemory >>= 20;
    m_BigVram = (unsigned char)(videoMemory >= 0x11);
    m_ModeCount = 0;
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        m_CycleIndex[index] = -1;
        m_ModeAvail[index] = (unsigned char)(
            FindVideoMode(&mode, m_Modes[index].width, m_Modes[index].height, m_Modes[index].bpp));
        if (m_ModeAvail[index] == 0)
            continue;
        // 32-bit modes need more than 16 MB of video memory.
        if (m_BigVram == 0 && m_Modes[index].bpp != 16)
        {
            m_ModeAvail[index] = 0;
            continue;
        }
        m_CycleIndex[index] = m_ModeCount;
        ++m_ModeCount;
    }
}

void CNNPreferences::Revert(bool apply)
{
    // FUN_004b06a0 (RET 4): every row that moved away from its snapshot goes back; with bApply
    // the widgets follow and the row index is passed on.
    if (m_SeedMode != 0)
        return;
    PrefOption row = BlankOption();
    for (int index = 0; index < 14; ++index)
    {
        if (m_CurPage == PREF_PAGE_INTERFACE)
            row = m_OptionsA[index];
        else if (m_CurPage == PREF_PAGE_VIDEO)
            row = m_OptionsC[index];
        else if (m_CurPage == PREF_PAGE_AUDIO)
            row = m_OptionsB[index];
        if (row.m_Header != 0)
            continue;
        if (row.m_Slider != 0)
        {
            if (row.m_ID == 0x536)
            {
                // Back to the current video mode, every matching entry. The original matches the
                // width and the 32-bit flag; the port matches the height too.
                if (m_CurWidth == m_SelWidth && m_CurHeight == m_SelHeight && m_Cur32 == m_Sel32)
                    continue;
                for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
                {
                    if (m_ModeAvail[mode] == 0 || m_Modes[mode].width != m_CurWidth ||
                        m_Modes[mode].height != m_CurHeight)
                        continue;
                    if ((int)m_Cur32 != (m_Modes[mode].bpp == 32 ? 1 : 0))
                        continue;
                    if (apply)
                    {
                        m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_CycleIndex[mode], 0);
                        SetSliderOption(0x536, m_CycleIndex[mode], index);
                    }
                    else
                    {
                        SetSliderOption(0x536, m_CycleIndex[mode], -1);
                    }
                }
                continue;
            }
            // The scroll value is widened as a qword; equal skips.
            unsigned const scrollValue = (unsigned)m_OptScroll[index]->SetProperty(SCROLL_PROP_GET_VALUE, 0, 0);
            if ((double)(long long)scrollValue == (double)m_Snapshot[index])
                continue;
            int const restored = (int)m_Snapshot[index];
            if (apply)
            {
                m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)restored, 0);
                SetSliderOption(row.m_ID, restored, index);
            }
            else
            {
                SetSliderOption(row.m_ID, restored, -1);
            }
            continue;
        }
        // Toggles only while their text is visible.
        if (!m_OptToggleText[index]->HasFlag(WIN3D_VISIBLE))
            continue;
        // "Less than 0.999" (and unordered) is off; the button and the option get the opposite.
        int const on = (double)m_Snapshot[index] >= 0.999 ? 1 : 0;
        int const state = on == 0 ? 1 : 0;
        m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, (uintptr_t)state, 0);
        SetToggleOption(row.m_ID, state, apply ? index : -1);
    }
    StopUISoundSlot(UI_SOUND_VOICE_TEST);
    StopUISoundSlot(UI_SOUND_EFFECTS_TEST);
    StopUISoundSlot(UI_SOUND_MUSIC_TEST);
}

namespace
{
    // The colour / state block RefreshRows writes per row (0x004b0bae greyed, 0x004b0c58 live).
    void SetOptionRowGreyed(CNNPreferences* self, int index, bool greyed)
    {
        unsigned long const colour = greyed ? g_NNPaletteGrey : g_NNPaletteCyan;
        self->m_OptText[index]->m_TextColour = colour;
        self->m_SmallButtonText[index]->m_TextColour = colour;
        CWireButtonControl* const smallObject = self->m_SmallButton[index];
        if (greyed)
        {
            smallObject->m_UseColour = 1;
            smallObject->m_ButtonState = (unsigned char)(smallObject->m_ButtonState & ~WIRE_BUTTON_ENABLED);
        }
        else
        {
            smallObject->m_UseColour = 0;
            smallObject->m_ButtonState = (unsigned char)(smallObject->m_ButtonState | WIRE_BUTTON_ENABLED);
        }
        self->m_OptToggleText[index]->m_TextColour = colour;
        CNNButtonControl* const toggle = self->m_OptToggle[index];
        if (greyed)
        {
            toggle->m_UseColour = 1;
            toggle->m_ButtonBits2 = (unsigned char)(toggle->m_ButtonBits2 & ~BUTTON_ENABLED);
        }
        else
        {
            toggle->m_UseColour = 0;
            toggle->m_ButtonBits2 = (unsigned char)(toggle->m_ButtonBits2 | BUTTON_ENABLED);
        }
        self->m_ScrollTextLeft[index]->m_TextColour = colour;
        self->m_ScrollTextRight[index]->m_TextColour = colour;
        self->m_SmallText[index]->m_TextColour = colour;
        self->m_OptScroll[index]->SetCustomColorField(greyed); // +0x32d
        self->m_OptScroll[index]->SetActiveField(!greyed);     // +0x32c
    }
}

void CNNPreferences::RefreshRows(int id)
{
    // FUN_004b0920 (RET 4): lay the 14 rows of the current page out from its section; Id -1 does
    // every row, anything else only the row(s) with that option id.
    if (m_SeedMode == 0)
    {
        // Row 0's slider and caption back to their defaults (the preset row changes them below).
        m_OptScroll[0]->SetSize(NNFloatBits(0x3e75c28f), NNFloatBits(0x3c656042));
        SetPosition3(m_OptScroll[0], 0.0f, 0.0f, 0.0f);
        m_OptText[0]->SetFontByName("SubHeader");
        m_OptText[0]->SetWidth(NNFloatBits(0x3e5c28f6));
    }

    PrefOption row = BlankOption();
    for (int index = 0; index < 14; ++index)
    {
        bool disabled = false;
        if (m_SeedMode == 0)
            m_OptToggle[index]->m_ButtonBits2 = (unsigned char)(m_OptToggle[index]->m_ButtonBits2 | BUTTON_ENABLED);
        // Only the id and the three bytes are reset; pages 1..3 copy the row.
        row.m_ID = -1;
        row.m_Slider = 0;
        row.m_DisabledInGame = 0;
        row.m_Header = 0;
        if (m_CurPage == PREF_PAGE_INTERFACE || m_CurPage == PREF_PAGE_VIDEO || m_CurPage == PREF_PAGE_AUDIO)
        {
            if (m_CurPage == PREF_PAGE_INTERFACE)
                row = m_OptionsA[index];
            else if (m_CurPage == PREF_PAGE_VIDEO)
                row = m_OptionsC[index];
            else
                row = m_OptionsB[index];
            if (row.m_ID == 0x534 || row.m_ID == 0x657)
            {
                unsigned long ability = 0;
                DALib::g_Pipeline->QueryDeviceAbility(row.m_ID == 0x534 ? 1u : 8u, &ability);
                disabled = ability == 0;
            }
            else if (row.m_ID == 0x67f)
            {
                // Dithering is pointless in 32-bit colour (DAT_00679bc0 +0x10).
                disabled = g_Display.m_ColorBpp == 32;
            }
            else if (row.m_ID == 0x57f)
            {
                disabled = !SinglePlayer();
            }
        }
        int const rowID = row.m_ID;
        if (id != -1 && id != rowID)
            continue;

        m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_RANGE, 0, 100);
        m_OptToggle[index]->HideAndDeactivate();
        m_OptTitleText[index]->HideAndDeactivate();
        m_OptScroll[index]->HideAndDeactivate();
        m_SmallText[index]->HideAndDeactivate();
        m_ScrollTextLeft[index]->HideAndDeactivate();
        m_ScrollTextRight[index]->HideAndDeactivate();
        m_SmallButton[index]->HideAndDeactivate();
        m_SmallButtonText[index]->HideAndDeactivate();
        m_OptToggleText[index]->HideAndDeactivate();
        if (rowID == -1)
        {
            m_OptText[index]->HideAndDeactivate();
            continue;
        }

        wchar_t text[0x40];
        if (row.m_Header != 0)
        {
            // A header row is its title only.
            m_OptText[index]->HideAndDeactivate();
            GetIDsStringWWithRawFallback((unsigned)rowID, text, 0x40);
            m_OptTitleText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            m_OptTitleText[index]->ShowAndActivate();
            continue;
        }
        if (disabled)
            continue;

        // "Not in game" rows (m_DisabledInGame) are greyed while the window is open in game.
        SetOptionRowGreyed(this, index, row.m_DisabledInGame != 0 && m_InGame != 0);
        m_OptText[index]->ShowAndActivate();
        GetIDsStringWWithRawFallback((unsigned)rowID, text, 0x40);
        m_OptText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);

        PerfOption* const option = FindPerfOptionByIDs(rowID);
        if (option != nullptr)
        {
            if (row.m_Slider != 0)
            {
                m_OptScroll[index]->SetProperty(
                    0x38, (uintptr_t)static_cast<int>(static_cast<double>(option->applied) * 100.0), 0);
                m_OptScroll[index]->ShowAndActivate();
            }
            else
            {
                // Only "greater than 0.999" is on.
                int const on = static_cast<double>(option->applied) > 0.999 ? 1 : 0;
                m_OptToggle[index]->SetProperty(BUTTON_TOGGLE_PROP_SET_STATE, (uintptr_t)on, 0);
                m_OptToggle[index]->ShowAndActivate();
                GetIDsStringWWithRawFallback(on != 0 ? 0x65fu : 0x67au, text, 0x40);
                m_OptToggleText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
                m_OptToggleText[index]->ShowAndActivate();
            }
        }

        switch (rowID)
        {
        case 0x534:
        {
            // Gamma.
            if (option == nullptr)
                break;
            wchar_t value[0x40];
            swprintf(value, 0x40, L"%3.2f", static_cast<double>(option->applied)); // 0x005d5164
            m_SmallText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(value), 0);
            m_SmallText[index]->ShowAndActivate();
            break;
        }
        case 0x536:
        {
            // The video mode cycle moves to this row.
            float const y = static_cast<float>(static_cast<double>(-index) * static_cast<double>(NNFloatBits(0x3d0f5c29)));
            SetPosition3(m_VideoModeCycle, 0.0f, y, 0.0f);
            float const y2 = y + y;
            SetPosition3(m_VideoBox, 0.0f, y2, 0.0f);
            SetPosition3(m_VideoBox2, 0.0f, y2, 0.0f);
            SetPosition3(m_VideoModeText, 0.0f, y, 0.0f);
            m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_ModeCount - 1));

            // The current display mode's entry (the last match wins). The original matches the
            // width and the colour depth; the port matches the height too.
            wchar_t modeText[0x40];
            bool found = false;
            for (int mode = 0; mode < PREF_VIDEO_MODE_COUNT; ++mode)
            {
                if (m_ModeAvail[mode] == 0)
                    continue;
                if (g_Display.m_Width != m_Modes[mode].width || g_Display.m_Height != m_Modes[mode].height ||
                    g_Display.m_ColorBpp != m_Modes[mode].bpp)
                    continue;
                m_CurWidth = m_Modes[mode].width;
                m_CurHeight = m_Modes[mode].height;
                m_SelWidth = m_Modes[mode].width;
                m_SelHeight = m_Modes[mode].height;
                m_Sel32 = (unsigned char)(m_Modes[mode].bpp == 32);
                swprintf(modeText, 0x40, L"%d x %d", m_Modes[mode].width, m_Modes[mode].height); // 0x005d5190
                m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)m_CycleIndex[mode], 0);
                found = true;
            }
            if (!found)
            {
                // None: the display's own size, cycle at 0.
                m_CurWidth = g_Display.m_Width;
                m_CurHeight = g_Display.m_Height;
                m_SelWidth = g_Display.m_Width;
                m_SelHeight = g_Display.m_Height;
                m_Sel32 = (unsigned char)(g_Display.m_ColorBpp == 32);
                swprintf(modeText, 0x40, L"%d x %d", g_Display.m_Width, g_Display.m_Height);
                m_VideoModeCycle->SetProperty(SCROLL_PROP_SET_VALUE, 0, 0);
            }
            if (m_BigVram != 0)
            {
                // Retail formats the buffer into itself (0x004b1113); the port copies it first.
                wchar_t size[0x40];
                wcscpy(size, modeText);
                swprintf(modeText, 0x40, m_Sel32 != 0 ? L"%ls x 32" : L"%ls x 16", size);
            }
            m_VideoModeText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(modeText), 0);
            m_VideoModeCycle->ShowAndActivate();
            m_VideoBox->ShowAndActivate();
            m_VideoBox2->ShowAndActivate();
            m_VideoModeText->ShowAndActivate();
            break;
        }
        case 0x57e:
        {
            // The "apply" button, live while a different mode is selected.
            m_SmallButton[index]->ShowAndActivate();
            m_SmallButtonText[index]->ShowAndActivate();
            GetIDsStringWWithRawFallback(IDS_APPLY, text, 0x40);
            m_SmallButtonText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            if (m_SelWidth == m_CurWidth && m_SelHeight == m_CurHeight && m_Sel32 == m_Cur32)
            {
                m_SmallButtonText[index]->m_TextColour = g_NNPaletteGrey;
                m_SmallButton[index]->m_UseColour = 1;
                m_SmallButton[index]->m_ButtonState = (unsigned char)(m_SmallButton[index]->m_ButtonState & ~WIRE_BUTTON_ENABLED);
            }
            else
            {
                m_SmallButtonText[index]->m_TextColour = g_NNPaletteCyan;
                m_SmallButton[index]->m_UseColour = 0;
                m_SmallButton[index]->m_ButtonState = (unsigned char)(m_SmallButton[index]->m_ButtonState | WIRE_BUTTON_ENABLED);
            }
            break;
        }
        case 0x57f:
        {
            // Difficulty 0..3 from DIFFICULTY_SCALE * 2 (the option is not null-tested here).
            float const applied = option->applied;
            m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_RANGE, 0, 3);
            int const level = static_cast<int>(static_cast<double>(applied) + static_cast<double>(applied));
            m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)level, 0);
            m_OptScroll[index]->ShowAndActivate();
            // Jump table 0x004b143c: ids 0x702..0x705. Deviation: retail leaves the buffer as it
            // was for any other level; the port blanks it.
            wchar_t levelText[0x40];
            levelText[0] = 0;
            if ((unsigned)level <= 3)
                GetIDsStringWWithRawFallback(0x702 + (unsigned)level, levelText, 0x40);
            m_SmallText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(levelText), 0);
            m_SmallText[index]->ShowAndActivate();
            break;
        }
        case 0x687:
        {
            // max_submitted_sounds, 8..32.
            if (option == nullptr)
                break;
            m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_RANGE, 8, 0x20);
            float const count = static_cast<float>(GetMaxSubmittedSounds()); // FUN_005b3860
            m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)static_cast<int>(count), 0);
            m_OptScroll[index]->ShowAndActivate();
            wchar_t countText[0x40];
            swprintf(countText, 0x40, L"%1.0f", static_cast<double>(count)); // 0x005d5048
            m_SmallText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(countText), 0);
            m_SmallText[index]->ShowAndActivate();
            break;
        }
        case 0x767:
        {
            // The graphics preset row gets a longer slider and a larger caption.
            m_OptScroll[index]->SetSize(NNFloatBits(0x3eb4bc6a), NNFloatBits(0x3c9374bc));
            SetPosition3(m_OptScroll[index], NNFloatBits(0xbde147ae), 0.0f, 0.0f);
            if (m_ApplyingPreset == 0)
            {
                PerfOption* const general = FindPerfOption("general_graphics");
                m_OptScroll[index]->SetProperty(
                    0x38, (uintptr_t)static_cast<int>(static_cast<double>(general->applied) * 100.0), 0);
            }
            m_OptScroll[index]->ShowAndActivate();
            m_OptText[index]->SetWidth(NNFloatBits(0x3e3d70a4));
            m_OptText[index]->SetFontByName("PageHeader");
            break;
        }
        default:
        {
            // A row without a perf option shows its caption only.
            if (option != nullptr)
                break;
            m_OptText[index]->HideAndDeactivate();
            GetIDsStringWWithRawFallback((unsigned)rowID, text, 0x40);
            m_OptText[index]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
            m_OptText[index]->ShowAndActivate();
            break;
        }
        }
    }
}

bool CNNPreferences::Create(CWin3D* newParent, void* data)
{
    // FUN_004a9790 (RET 8).
    m_Creating = 1;
    m_SeedMode = 0;
    m_FlipAngle = 0.0;
    m_FlipSpeed = 360.0;
    m_Flipping = 0;
    m_FlipHalf = 0;
    m_ClosingAnim = 0;
    m_Anim = -2.0;
    m_BigVram = 0;
    m_KeyCapture = 0;
    m_VideoConfirm = 0;
    m_Closed = 0;
    m_ApplyingPreset = 0;
    m_Dirty = 0;
    m_Conflict = 0;
    m_ConfirmMode = 0;

    BuildWidescreenModeTable(m_Modes);
    for (int index = 0; index < PREF_VIDEO_MODE_COUNT; ++index)
    {
        m_ModeAvail[index] = 0;
        m_CycleIndex[index] = -1;
    }
    m_ModeCount = 0;
    ProbeModes(-1);

    // A null payload means opened in game (the game is paused).
    m_InGame = (unsigned char)(data == nullptr);
    m_CurGroup = 0;
    g_NNScreenUp = true;
    if (m_InGame != 0)
        m_PausedGame = NNModalPauseGame();
    m_CurPage = PREF_PAGE_KEY_MAP;

    Vector const zero = {0.0f, 0.0f, 0.0f};
    if (m_InGame != 0)
    {
        // NoMeshRender 0, NoWireRender 1, NoColoring 1, RenderToWindow 0, NoClearRender 1;
        // neither result is kept.
        Vector const planePosition = {0.0f, 0.0f, -1.0f};
        CreateStaticControl("Options_BlackPlane", "Interface\\NeuroNet\\MISC_bigblackplane.3db",
                            &planePosition, nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
        Vector const boxPosition = {0.0f, NNFloatBits(0xbd99999a), -1.0f};
        CreateStaticControl("OptionsBox", "Interface\\NeuroNet\\Inventory\\FRONT_options_box2.cmp",
                            &boxPosition, nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
    else
    {
        Vector const boxPosition = {NNFloatBits(0x3e19999a), NNFloatBits(0xbd50e560), -1.0f};
        m_BigBox = CreateStaticControl("big box",
                                     "Interface\\NeuroNet\\Inventory\\FRONT_shortoptions_box2.cmp",
                                     &boxPosition, nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }

    // The display mode is DAT_00679bc0; 32 bpp without the big-VRAM flag counts as 16.
    m_SelWidth = 0;
    m_SelHeight = 0;
    m_CurWidth = 0;
    m_CurHeight = 0;
    m_Cur32 = (unsigned char)(g_Display.m_ColorBpp == 32 ? 1 : 0);
    m_Sel32 = m_Cur32;
    if (m_BigVram == 0 && m_Cur32 == 1)
    {
        m_Cur32 = 0;
        m_Sel32 = 0;
    }

    // The in-game close box and the title height.
    Vector titlePosition = {NNFloatBits(0xbdb851ec), 0.0f, 0.0f};
    if (m_InGame != 0)
    {
        Vector const closePosition = {NNFloatBits(0x3edc28f6), NNFloatBits(0x3e6c8b44), 0.0f};
        Vector const closeExtents = {NNFloatBits(0x3ca3d70a), NNFloatBits(0x3ca3d70a), 0.0f};
        m_CloseButton = CreateButtonControl("PreferencesCloseButton",
                                          "Interface\\NeuroNet\\Inventory\\X.3db", nullptr,
                                          "ui_select_item", nullptr, &closePosition, nullptr,
                                          &closeExtents, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
        titlePosition.y = NNFloatBits(0x3e7ced91);
    }
    else
    {
        titlePosition.y = NNFloatBits(0x3e8ed917);
    }

    // 0.481 x 0.06, scale 1.75.
    m_Title = CreateTextControl("Screen Title", "PageHeader", &titlePosition, nullptr,
                              NNFloatBits(0x3ef645a2), NNFloatBits(0x3d75c28f), NNFloatBits(0x3fe00000),
                              IDS_OPTIONS, 1, 0, 1);
    m_Title->m_TextColour = g_NNPaletteCyan;

    // The page column's origin and step.
    float columnX = NNFloatBits(0xbe99999a);
    float columnY = NNFloatBits(0x3e51eb85);
    float step = NNFloatBits(0x3d9db22d);
    if (m_InGame == 0)
    {
        columnX = NNFloatBits(0xbea8f5c3);
        columnY = NNFloatBits(0x3e570a3d);
        step = NNFloatBits(0x3dae147b);
    }

    // The page buttons, half extents {0.13, 0.026, 0}. The step multiples are stored floats;
    // the credits row keeps Step * 4.0f in the x87 register.
    char const BUTTON_MESH[] = "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";
    Vector const buttonExtents = {NNFloatBits(0x3e051eb8), NNFloatBits(0x3cd4fdf4), 0.0f};
    Vector const keymapExtents = {NNFloatBits(0x3e051eb8), NNFloatBits(0x3ccccccd), 0.0f};
    float const step2 = static_cast<float>(static_cast<double>(step) + static_cast<double>(step));
    float const step3 = static_cast<float>(static_cast<double>(step) * 3.0);
    float const step6 = static_cast<float>(static_cast<double>(step) * 6.0);
    {
        Vector position = {columnX, columnY, 0.0f};
        m_PageButtons[1] = CreateButtonControl("interfaceButton", BUTTON_MESH, nullptr, "ui_select_item", nullptr,
                                             &position, nullptr, &buttonExtents, 0, 0, 0, 0, 0, 0, 0);
        m_PageButtons[1]->SetMontageMode(1);

        position.y = static_cast<float>(static_cast<double>(columnY) - static_cast<double>(step));
        m_PageButtons[0] = CreateButtonControl("keymapButton", BUTTON_MESH, nullptr, "ui_select_item", nullptr,
                                             &position, nullptr, &keymapExtents, 0, 0, 0, 0, 0, 0, 0);
        m_PageButtons[0]->SetMontageMode(1);

        position.y = static_cast<float>(static_cast<double>(columnY) - static_cast<double>(step2));
        m_PageButtons[2] = CreateButtonControl("VideoButton", BUTTON_MESH, nullptr, "ui_select_item", nullptr,
                                             &position, nullptr, &buttonExtents, 0, 0, 0, 0, 0, 0, 0);
        m_PageButtons[2]->SetMontageMode(1);

        position.y = static_cast<float>(static_cast<double>(columnY) - static_cast<double>(step3));
        m_PageButtons[3] = CreateButtonControl("AudioButton", BUTTON_MESH, nullptr, "ui_select_item", nullptr,
                                             &position, nullptr, &buttonExtents, 0, 0, 0, 0, 0, 0, 0);
        m_PageButtons[3]->SetMontageMode(1);

        if (m_InGame == 0)
        {
            // No SetMontageMode (FUN_0055bfc0) for this one.
            position.y = static_cast<float>(static_cast<double>(columnY) -
                                             static_cast<double>(step) * 4.0);
            m_PageButtons[4] = CreateButtonControl("CreditsButton", BUTTON_MESH, nullptr, "ui_select_item",
                                                 nullptr, &position, nullptr, &buttonExtents, 0, 0, 0, 0, 0, 0, 0);
        }

        position.y = static_cast<float>(static_cast<double>(columnY) - static_cast<double>(step6));
        m_PageButtons[5] = CreateButtonControl("MainMenuButton", BUTTON_MESH, nullptr, "ui_select_item", nullptr,
                                             &position, nullptr, &buttonExtents, 0, 0, 0, 0, 0, 0, 0);
        m_PageButtons[5]->SetMontageMode(1);
    }

    // The captions, 0.258 x 0.03, scale 1.25, at the double Y + 0.015 minus the same step
    // multiples.
    {
        double const textBase = static_cast<double>(columnY) + 0.015;
        Vector position = {static_cast<float>(static_cast<double>(columnX) - 0.13),
                           static_cast<float>(textBase), 0.0f};
        float const textWidth = NNFloatBits(0x3e841893);
        float const textHeight = NNFloatBits(0x3cf5c28f);
        float const textScale = NNFloatBits(0x3fa00000);

        m_PageTexts[1] = CreateTextControl("InterfaceText", "ButtonText", &position, nullptr, textWidth,
                                         textHeight, textScale, IDS_GENERAL, 1, 0, 1);
        m_PageTexts[1]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        position.y = static_cast<float>(textBase - static_cast<double>(step));
        m_PageTexts[0] = CreateTextControl("keymapText", "ButtonText", &position, nullptr, textWidth, textHeight,
                                         textScale, IDS_CONTROLS, 1, 0, 1);
        m_PageTexts[0]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        position.y = static_cast<float>(textBase - static_cast<double>(step2));
        m_PageTexts[2] = CreateTextControl("VideoText", "ButtonText", &position, nullptr, textWidth, textHeight,
                                         textScale, IDS_PERFORMANCE, 1, 0, 1);
        m_PageTexts[2]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        position.y = static_cast<float>(textBase - static_cast<double>(step3));
        m_PageTexts[3] = CreateTextControl("AudioText", "ButtonText", &position, nullptr, textWidth, textHeight,
                                         textScale, IDS_AUDIO, 1, 0, 1);
        m_PageTexts[3]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        unsigned mainMenuIDs = 0x58b;
        if (m_InGame == 0)
        {
            position.y = static_cast<float>(textBase - static_cast<double>(step) * 4.0);
            m_PageTexts[4] = CreateTextControl("CreditsText", "ButtonText", &position, nullptr, textWidth,
                                             textHeight, textScale, IDS_CREDITS, 1, 0, 1);
            m_PageTexts[4]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
            mainMenuIDs = 0x533;
        }

        position.y = static_cast<float>(textBase - static_cast<double>(step6));
        m_PageTexts[5] = CreateTextControl("mainMenuText", "ButtonText", &position, nullptr, textWidth,
                                         textHeight, textScale, mainMenuIDs, 1, 0, 1);
        m_PageTexts[5]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_PageTexts[5]->m_TextColour = g_NNPaletteCyan;
    }

    // The option rows' origin, optlist.ini, and the scroll origin (RowY + 0.007f).
    float rowY = NNFloatBits(0x3e47ae14);
    if (m_InGame == 0)
        rowY = NNFloatBits(0x3e51eb85);
    LoadOptList(g_OptListPath);
    float const scrollRowY = static_cast<float>(static_cast<double>(rowY) +
                                                static_cast<double>(NNFloatBits(0x3be56042)));

    // Fourteen option rows. F = float(i * 0.035f), TY = float(RowY - F).
    char name[0x100];
    for (int index = 0; index < 14; ++index)
    {
        float const offset = static_cast<float>(static_cast<double>(index) *
                                                static_cast<double>(NNFloatBits(0x3d0f5c29)));
        float const rowTextY = static_cast<float>(static_cast<double>(rowY) -
                                                  static_cast<double>(offset));

        // {-0.03, TY, 0}, 0.215 x 0.03, scale 1.43.
        sprintf(name, "opt_titleText %d", index);
        Vector const titleRow = {NNFloatBits(0xbcf5c28f), rowTextY, 0.0f};
        m_OptTitleText[index] = CreateTextControl(name, "PageHeader", &titleRow, nullptr, NNFloatBits(0x3e5c28f6),
                                                NNFloatBits(0x3cf5c28f), NNFloatBits(0x3fb70a3d), 0, 0, 0, 0);

        // {0, TY, 0}, scale 1.0.
        sprintf(name, "opt_text %d", index);
        Vector const textRow = {0.0f, rowTextY, 0.0f};
        m_OptText[index] = CreateTextControl(name, "SubHeader", &textRow, nullptr, NNFloatBits(0x3e5c28f6),
                                           NNFloatBits(0x3cf5c28f), 1.0f, 0, 0, 0, 0);
        m_OptText[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_OptText[index]->m_HoverPulse = 0;

        // {0.415, TY, 0}, half extents {0.015, 0.015, 0}; +0x370 = DAT_00679b94.
        sprintf(name, "opt_toggle %d", index);
        Vector const togglePosition = {NNFloatBits(0x3ed47ae1), rowTextY, 0.0f};
        Vector const toggleExtents = {NNFloatBits(0x3c75c28f), NNFloatBits(0x3c75c28f), 0.0f};
        m_OptToggle[index] = CreateToggleButtonControl(
            name, "Interface\\NeuroNet\\Inventory\\check.3db",
            "Interface\\NeuroNet\\Inventory\\repairblackbox.3db", "ui_shipview_select", nullptr,
            &togglePosition, nullptr, &toggleExtents, 0, 0, 0, 0, IDS_TIP_ENABLED, IDS_TIP_DISABLED);
        m_OptToggle[index]->SetProperty(BUTTON_PROP_GLOW, 1, 0);
        memcpy(m_OptToggle[index]->m_Colour, &g_NNPaletteGrey, sizeof(g_NNPaletteGrey));

        // {0.28, TY - 0.003f, 0}, 0.22 x 0.03, scale 0.9.
        sprintf(name, "opt_toggleText %d", index);
        float const toggleTextY = static_cast<float>(static_cast<double>(rowTextY) -
                                                     static_cast<double>(NNFloatBits(0x3b449ba6)));
        Vector const toggleTextRow = {NNFloatBits(0x3e8f5c29), toggleTextY, 0.0f};
        m_OptToggleText[index] = CreateTextControl(name, "SubHeader", &toggleTextRow, nullptr, NNFloatBits(0x3e6147ae),
                                                 NNFloatBits(0x3cf5c28f), NNFloatBits(0x3f666666), 0, 2, 0, 0);

        // {0.19, float(ScrollRowY - F), -1}, 0.24 x 0.014.
        sprintf(name, "opt_scroll %d", index);
        Vector const scrollPosition = {
            NNFloatBits(0x3e428f5c),
            static_cast<float>(static_cast<double>(scrollRowY) - static_cast<double>(offset)),
            -1.0f};
        m_OptScroll[index] = CreateUIScroll(name, &scrollPosition, NNFloatBits(0x3e75c28f),
                                          NNFloatBits(0x3c656042), 0, 100, 1, 1);
        m_OptScroll[index]->SetProperty(SCROLL_PROP_SET_RANGE, 0, 100);
        m_OptScroll[index]->SetStepMode(true);
        m_OptScroll[index]->SetPageField(1.0f);

        // {0.133, TY, 0}, 0.11 x 0.02, scale 0.8.
        sprintf(name, "opt_smallText %d", index);
        Vector const smallRow = {NNFloatBits(0x3e083127), rowTextY, 0.0f};
        m_SmallText[index] = CreateTextControl(name, "HudSmall", &smallRow, nullptr, NNFloatBits(0x3de147ae),
                                             NNFloatBits(0x3ca3d70a), NNFloatBits(0x3f4ccccd), 0, 2, 0, 0);

        // {0.26, TY + 0.017f, 0} (left) and {0.359, same, 0} (right).
        sprintf(name, "opt_scrollTextLeft %d", index);
        float const scrollTextY = static_cast<float>(static_cast<double>(rowTextY) +
                                                     static_cast<double>(NNFloatBits(0x3c8b4396)));
        Vector const leftRow = {NNFloatBits(0x3e851eb8), scrollTextY, 0.0f};
        m_ScrollTextLeft[index] = CreateTextControl(name, "ToolTip", &leftRow, nullptr, NNFloatBits(0x3de147ae),
                                                  NNFloatBits(0x3ca3d70a), NNFloatBits(0x3f4ccccd), 0, 0, 0, 0);

        sprintf(name, "opt_scrollTextRight %d", index);
        Vector const rightRow = {NNFloatBits(0x3eb7ced9), scrollTextY, 0.0f};
        m_ScrollTextRight[index] = CreateTextControl(name, "ToolTip", &rightRow, nullptr, NNFloatBits(0x3de147ae),
                                                   NNFloatBits(0x3ca3d70a), NNFloatBits(0x3f4ccccd), 0, 2, 0, 0);

        // {0.32, TY, 0}, half extents {0.09, 0.011, 0}; +0x378 = DAT_00679b94, +0x35d |= 1.
        sprintf(name, "opt_smallBtn %d", index);
        Vector const smallButtonRow = {NNFloatBits(0x3ea3d70a), rowTextY, 0.0f};
        Vector const smallButtonExtents = {NNFloatBits(0x3db851ec), NNFloatBits(0x3c343958), 0.0f};
        m_SmallButton[index] = CreateWireButtonControl(
            name, "ui_select_item", &smallButtonRow, &smallButtonExtents, 0, 0, 0, 0, 0);
        memcpy(m_SmallButton[index]->m_Colour, &g_NNPaletteGrey, sizeof(g_NNPaletteGrey));
        m_SmallButton[index]->m_WireState2 = (unsigned char)(m_SmallButton[index]->m_WireState2 | WIRE2_FLUSH_BATCHERS);

        // {0.32, TY - 0.003f, 0}, 0.18 x 0.03, scale 0.9.
        sprintf(name, "opt_smallBtnText %d", index);
        Vector const smallButtonTextRow = {NNFloatBits(0x3ea3d70a), toggleTextY, 0.0f};
        m_SmallButtonText[index] = CreateTextControl(name, "ItemName", &smallButtonTextRow, nullptr,
                                                   NNFloatBits(0x3e3851ec), NNFloatBits(0x3cf5c28f),
                                                   NNFloatBits(0x3f666666), 0, 1, 0, 0);
    }

    // {0.31, 0.31, -1}, half extents {0.53, 0.0295, 0}.
    {
        Vector const barPosition = {NNFloatBits(0x3e9eb852), NNFloatBits(0x3e9eb852), -1.0f};
        Vector const barExtents = {NNFloatBits(0x3f07ae14), NNFloatBits(0x3cf1a9fc), 0.0f};
        m_StaticBar = CreateWireStaticControl("opt_static_bar", &barPosition, &barExtents, 0, 0, 0, 1);
    }

    // Cancel / set defaults boxes and captions.
    {
        Vector const wireExtents = {NNFloatBits(0x3d8f5c29), NNFloatBits(0x3c75c28f), 0.0f};
        Vector const cancelPosition = {NNFloatBits(0x3e9a1cac), NNFloatBits(0xbe970a3d), 0.0f};
        m_CancelButton = CreateWireButtonControl(
            "opt_cancel_btn", "ui_select_item", &cancelPosition, &wireExtents, 0, 0, 0, 0, 0);
        Vector const defaultsPosition = {NNFloatBits(0xbc75c28f), NNFloatBits(0xbe970a3d), 0.0f};
        m_DefaultsButton = CreateWireButtonControl(
            "opt_set_defaults_btn", "ui_select_item", &defaultsPosition, &wireExtents, 0, 0, 0, 0, 0);
        memcpy(m_CancelButton->m_Colour, &g_NNPaletteGrey, sizeof(g_NNPaletteGrey));
        memcpy(m_DefaultsButton->m_Colour, &g_NNPaletteGrey, sizeof(g_NNPaletteGrey));

        Vector const cancelTextPosition = {NNFloatBits(0x3e9a1cac), NNFloatBits(0xbe981062), 0.0f};
        m_CancelText = CreateTextControl("opt_cancel_txt", "ItemName", &cancelTextPosition, nullptr,
                                       NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f), 1.0f, IDS_DIALOG_CANCEL, 1, 0,
                                       0);
        Vector const defaultsTextPosition = {NNFloatBits(0xbc75c28f), NNFloatBits(0xbe981062),
                                             0.0f};
        m_DefaultsText = CreateTextControl("opt_set_defaults_txt", "ItemName", &defaultsTextPosition, nullptr,
                                         NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f), 1.0f, IDS_DEFAULT, 1, 0,
                                         0);
    }

    // The video mode cycle, its two frames and caption.
    {
        Vector const cyclePosition = {NNFloatBits(0x3ed47ae1), NNFloatBits(0x3e604189), -1.0f};
        m_VideoModeCycle = CreateUICycle("video_mode_cycle", &cyclePosition, NNFloatBits(0x3c449ba6),
                                       NNFloatBits(0x3ccccccd), 0, 0, 0, 0);
        Vector const boxPosition = {NNFloatBits(0x3f1a9fbe), NNFloatBits(0x3ed2f1aa), -1.0f};
        Vector const boxExtents = {NNFloatBits(0x3e6147ae), NNFloatBits(0x3ccccccd), 0.0f};
        m_VideoBox = CreateWireStaticControl("video_mode_box", &boxPosition, &boxExtents, 0, 0, 0, 0xf);
        Vector const box2Position = {NNFloatBits(0x3f578d50), NNFloatBits(0x3ed2f1aa), -1.0f};
        Vector const box2Extents = {NNFloatBits(0x3c54fdf4), NNFloatBits(0x3ccccccd), 0.0f};
        m_VideoBox2 = CreateWireStaticControl("video_mode_box2", &box2Position, &box2Extents, 0, 0, 0, 0xf);
        Vector const textPosition = {NNFloatBits(0x3e9a1cac), NNFloatBits(0x3e4ed917), 0.0f};
        m_VideoModeText = CreateTextControl("video_mode_text", "ItemName", &textPosition, nullptr,
                                          NNFloatBits(0x3e604189), NNFloatBits(0x3cf5c28f),
                                          NNFloatBits(0x3f666666), 0, 1, 0, 0);
        m_VideoModeCycle->SetStepMode(true);
        m_VideoModeCycle->SetPageField(1.0f);
        m_VideoModeText->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    m_Dirty = 0;
    m_CancelText->m_TextColour = g_NNPaletteGrey;
    m_CancelButton->m_UseColour = 1;
    m_CancelButton->m_ButtonState = (unsigned char)(m_CancelButton->m_ButtonState & ~WIRE_BUTTON_ENABLED);

    LeaveAudioPage();
    LeaveVideoPage();
    LoadKeyList(g_KeyListPath);

    // {0.415, 0.135, -1}, 0.015 x 0.39.
    {
        Vector const scrollPosition = {NNFloatBits(0x3ed47ae1), NNFloatBits(0x3e0a3d71), -1.0f};
        m_KeyScroll = CreateUIScroll("keymap_scroll", &scrollPosition, NNFloatBits(0x3c75c28f),
                                   NNFloatBits(0x3ec7ae14), 0,
                                   (int)m_KeyGroups[0].size(), 0xd, 0);
    }

    // The three group tabs, x = float(j * 0.175 - 0.03) in doubles.
    for (int group = 0; group < 3; ++group)
    {
        sprintf(name, "IGroup_Btn_Row%d", group);
        Vector const tabPosition = {
            static_cast<float>(static_cast<double>(group) * 0.175 - 0.03), NNFloatBits(0x3e428f5c),
            0.0f};
        Vector const tabExtents = {NNFloatBits(0x3d8f5c29), NNFloatBits(0x3c75c28f), 0.0f};
        m_GroupButtons[group] = CreateWireButtonControl(
            name, "ui_select_item", &tabPosition, &tabExtents, 0, 0, 0, 0, 0xf);
        m_GroupButtons[group]->m_WireState =
            (unsigned char)(m_GroupButtons[group]->m_WireState & ~WIRE_PULSE_WHILE_HOVERED);
    }

    // The tab captions, 0.125 x 0.0295, scale 0.9.
    {
        float const tabTextWidth = NNFloatBits(0x3e000000);
        float const tabTextHeight = NNFloatBits(0x3cf1a9fc);
        float const tabTextScale = NNFloatBits(0x3f666666);
        Vector position = {NNFloatBits(0xbce56042), NNFloatBits(0x3e400000), 0.0f};
        m_GroupTexts[0] = CreateTextControl("IGroup_Txt_Row1", "ItemName", &position, nullptr, tabTextWidth,
                                          tabTextHeight, tabTextScale, IDS_SHIP_CONTROLS, 1, 0, 0);
        position.x = NNFloatBits(0x3e178d50);
        m_GroupTexts[1] = CreateTextControl("IGroup_Txt_Row2", "ItemName", &position, nullptr, tabTextWidth,
                                          tabTextHeight, tabTextScale, IDS_USER_INTERFACE, 1, 0, 0);
        position.x = NNFloatBits(0x3ea5e354);
        m_GroupTexts[2] = CreateTextControl("IGroup_Txt_Row3", "ItemName", &position, nullptr, tabTextWidth,
                                          tabTextHeight, tabTextScale, IDS_MULTIPLAYER, 1, 0, 0);
        for (int group = 0; group < 3; ++group)
            m_GroupTexts[group]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    // Thirteen key rows. BY = float(0.1745 - (k - 1) * 0.059); the captions sit at
    // (k + 0.5) * double(0.0295f) below double(0.128f) / double(0.133f).
    for (int row = 0; row < 13; ++row)
    {
        float const buttonY = static_cast<float>(0.1745 - static_cast<double>(row - 1) * 0.059);
        Vector const rowExtents = {NNFloatBits(0x3e19999a), NNFloatBits(0x3cf1a9fc), 0.0f};

        // {0.34, BY, -1}, half extents {0.15, 0.0295, 0}.
        sprintf(name, "IBtn_Row%d", row);
        Vector const buttonPosition = {NNFloatBits(0x3eae147b), buttonY, -1.0f};
        m_KeyBtnRows[row] = CreateWireButtonControl(
            name, "ui_select_item", &buttonPosition, &rowExtents, 0, 0, 0, 0, 0xa);
        m_KeyBtnRows[row]->m_WireState = (unsigned char)(m_KeyBtnRows[row]->m_WireState & ~WIRE_PULSE_WHILE_HOVERED);

        // {0.64, BY, -1}.
        sprintf(name, "IBtn_alt_Row%d", row);
        Vector const altPosition = {NNFloatBits(0x3f23d70a), buttonY, -1.0f};
        m_KeyAltBtnRows[row] = CreateWireButtonControl(
            name, "ui_select_item", &altPosition, &rowExtents, 0, 0, 0, 0, 0);
        m_KeyAltBtnRows[row]->m_EdgeMask = 0;

        double const captionOffset = (static_cast<double>(row) + 0.5) *
                                     static_cast<double>(NNFloatBits(0x3cf1a9fc));

        // {-0.014, float(double(0.128f) - offset), 0}, 0.196 x 0.03, scale 1.1.
        sprintf(name, "ICommand_Row%d", row);
        Vector const commandPosition = {
            NNFloatBits(0xbc656042),
            static_cast<float>(static_cast<double>(NNFloatBits(0x3e03126f)) - captionOffset),
            0.0f};
        m_CommandRows[row] = CreateTextControl(name, "ItemName", &commandPosition, nullptr, NNFloatBits(0x3e48b439),
                                             NNFloatBits(0x3cf5c28f), NNFloatBits(0x3f8ccccd), 0, 0, 0, 0);
        m_CommandRows[row]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_CommandRows[row]->m_HoverPulse = 0;

        // {0.17 / 0.316, float(double(0.133f) - offset), 0}, 0.145 x 0.017, scale 1.1.
        float const keyY = static_cast<float>(static_cast<double>(NNFloatBits(0x3e083127)) -
                                              captionOffset);
        sprintf(name, "IKey_Row%d", row);
        Vector const keyPosition = {NNFloatBits(0x3e2e147b), keyY, 0.0f};
        m_KeyRows[row] = CreateTextControl(name, "ItemName", &keyPosition, nullptr, NNFloatBits(0x3e147ae1),
                                         NNFloatBits(0x3c8b4396), NNFloatBits(0x3f8ccccd), 0, 1, 0, 0);
        sprintf(name, "IKey_alt_Row%d", row);
        Vector const keyAltPosition = {NNFloatBits(0x3ea1cac1), keyY, 0.0f};
        m_KeyAltRows[row] = CreateTextControl(name, "ItemName", &keyAltPosition, nullptr, NNFloatBits(0x3e147ae1),
                                            NNFloatBits(0x3c8b4396), NNFloatBits(0x3f8ccccd), 0, 1, 0, 0);
        m_KeyRows[row]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_KeyAltRows[row]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    // The two column headers.
    {
        Vector position = {NNFloatBits(0x3e2e147b), NNFloatBits(0x3e1cac08), 0.0f};
        m_KeyColumn1 = CreateTextControl("keymap_col1", "ItemName", &position, nullptr, NNFloatBits(0x3e147ae1),
                                       NNFloatBits(0x3c8b4396), NNFloatBits(0x3f8ccccd), IDS_PRIMARY, 1, 0, 0);
        position.x = NNFloatBits(0x3ea1cac1);
        m_KeyColumn2 = CreateTextControl("keymap_col2", "ItemName", &position, nullptr, NNFloatBits(0x3e147ae1),
                                       NNFloatBits(0x3c8b4396), NNFloatBits(0x3f8ccccd), IDS_SECONDARY, 1, 0, 0);
    }

    // Fourteen row separators at {0.287, BY, -1}, half extents {0.53, 0.0295, 0}.
    for (int row = 0; row < 14; ++row)
    {
        sprintf(name, "Istatics_Row%d", row);
        Vector const staticPosition = {
            NNFloatBits(0x3e92f1aa),
            static_cast<float>(0.1745 - static_cast<double>(row - 1) * 0.059), -1.0f};
        Vector const staticExtents = {NNFloatBits(0x3f07ae14), NNFloatBits(0x3cf1a9fc), 0.0f};
        m_StaticRows[row] = CreateWireStaticControl(name, &staticPosition, &staticExtents, 0, 0, 0, 1);
    }

    m_StaticRows[13]->m_WireState2 = (unsigned char)(m_StaticRows[13]->m_WireState2 | WIRE2_FLUSH_BATCHERS);
    FillKeyRows(0);
    LeaveKeyMapPage();

    // The credits: 0.5 x 0.44 at {-0.113, 0.208, -1} (no null test), twenty blank paragraphs,
    // then ids 0x6003f..0x60048 loaded into one local list.
    RenderDisplayList credits;
    {
        Vector const creditsOffset = {NNFloatBits(0xbde76c8b), NNFloatBits(0x3e54fdf4), -1.0f};
        m_CreditsText = CreateRichTextWin("CreditsMessageText", 0.5f, NNFloatBits(0x3ee147ae),
                                        &creditsOffset, false);
        m_CreditsText->ClearContent();
        m_CreditsSpeed = 20.0;
        for (int index = 0; index < 0x14; ++index)
        {
            CParagraphNode para;
            m_CreditsText->AppendNode(para);
        }
        for (unsigned ids = 0x6003f; ids <= 0x60048; ++ids)
            LoadIDsIntoRdl(ids, credits);
        m_CreditsText->AppendContent(credits);
    }

    // LeaveCreditsPage's body, inlined in retail.
    if (m_InGame == 0)
    {
        m_CreditsText->HideAndDeactivate();
        m_PageTexts[4]->m_TextColour = g_NNPaletteCyan;
        SetTextIDs(m_DefaultsText, IDS_DEFAULT);
        m_DefaultsButton->HideAndDeactivate();
        m_DefaultsText->HideAndDeactivate();
        m_Title->HideAndDeactivate();
    }

    {
        Vector const framePosition = {0.0f, 0.0f, -1.0f};
        m_SetKeyFrame = CreateStaticControl("SetKeyFrame",
                                          "Interface\\NeuroNet\\Options\\alt-f4window.cmp",
                                          &framePosition, nullptr, &zero, 0, 0, 0, 1, 1, 0, 1, 0, 0,
                                          0, &zero);
    }

    // The dialog's three lines, 0.27 x 0.03, scale 1.5.
    {
        float const dialogWidth = NNFloatBits(0x3e8a3d71);
        float const dialogHeight = NNFloatBits(0x3cf5c28f);
        float const dialogScale = NNFloatBits(0x3fc00000);
        Vector position = {NNFloatBits(0xbc343958), NNFloatBits(0x3da3d70a), 0.0f};
        m_DialogText[0] = CreateTextControl("SetKeyFrameText1", "ConfirmText", &position, nullptr, dialogWidth,
                                          dialogHeight, dialogScale, IDS_PRESS_NEW_KEY_FOR, 1, 0, 0);
        position.y = NNFloatBits(0x3d23d70a);
        m_DialogText[1] = CreateTextControl("SetKeyFrameText2", "ConfirmText", &position, nullptr, dialogWidth,
                                          dialogHeight, dialogScale, 0, 1, 0, 0);
        position.y = NNFloatBits(0xbbc49ba6);
        m_DialogText[2] = CreateTextControl("SetKeyFrameText3", "ConfirmText", &position, nullptr, dialogWidth,
                                          dialogHeight, dialogScale, 0, 1, 0, 0);
    }

    // Overwrite / cancel boxes and captions.
    {
        Vector const dialogExtents = {NNFloatBits(0x3dcccccd), NNFloatBits(0x3cac0831), 0.0f};
        Vector const leftPosition = {NNFloatBits(0xbde56042), NNFloatBits(0xbd8f5c29), 0.0f};
        Vector const rightPosition = {NNFloatBits(0x3de56042), NNFloatBits(0xbd8f5c29), 0.0f};
        m_OverwriteButton = CreateWireButtonControl(
            "SetKeyOverwriteBtn", "ui_select_item", &leftPosition, &dialogExtents, 0, 0, 0, 0, 0);
        m_DialogCancelButton = CreateWireButtonControl(
            "SetKeyCancelBtn", "ui_select_item", &rightPosition, &dialogExtents, 0, 0, 0, 0, 0);
        m_DialogCancelButton->m_WireState2 =
            (unsigned char)(m_DialogCancelButton->m_WireState2 | WIRE2_FLUSH_BATCHERS);
        m_DialogButtonText[0] = CreateTextControl("keymap_keyBtnText1", "ButtonText", &leftPosition, nullptr,
                                                NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f),
                                                NNFloatBits(0x3fc00000), IDS_CONTINUE, 1, 0, 0);
        m_DialogButtonText[1] = CreateTextControl("keymap_keyBtnText2", "ButtonText", &rightPosition, nullptr,
                                                NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f),
                                                NNFloatBits(0x3fc00000), IDS_DIALOG_CANCEL, 1, 0, 0);
    }

    m_DialogText[0]->HideAndDeactivate();
    m_DialogText[1]->HideAndDeactivate();
    m_DialogText[2]->HideAndDeactivate();
    m_DialogButtonText[0]->HideAndDeactivate();
    m_DialogButtonText[1]->HideAndDeactivate();
    m_OverwriteButton->HideAndDeactivate();
    m_DialogCancelButton->HideAndDeactivate();
    m_SetKeyFrame->HideAndDeactivate();

    SetRowsHidden(false);
    SetRowsHidden(true);
    LeaveInterfacePage();
    if (m_InGame != 0)
        EnterInterfacePage();

    // On failure +0x32c (m_Closed) = 1.
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);
    m_DrawLayer = 0x64;
    m_DrawSubLayer = 6;
    m_Creating = 0;
    bool const ok = CWin3D::Create(newParent, data);
    if (!ok)
        m_Closed = 1;
    return ok;
}
