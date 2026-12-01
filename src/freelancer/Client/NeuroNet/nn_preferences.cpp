// The options window: Create, the option pages and key map, drawing, mouse and key input and
// the saving of the key map and the performance options. See nn_preferences.h.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#include "NeuroNet/nn_preferences.h"
#include "msvcrt_compat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "GameFlow/gameflow.h"              // ResetGameflowRoomLetterbox (FUN_00558d60)
#include "Core/globals.h"               // GetClientFrameTimeCapped, g_display, g_client, SetRenderModeWithFallback
#include "Common/Fonts/ids_rdl.h"               // LoadIdsIntoRdl (FUN_0057da40)
#include "Common/Fonts/ids_strings.h"           // GetIdsStringWWithRawFallback (FUN_004347e0)
#include "Network/login_mgr.h"             // G_Server (DAT_0067ecd0)
#include "Interface/keymap.h"
#include "Common/Audio/sound_arch.h"       // BindClientBackgroundMusic (FUN_00428ba0)
#include "Interface/ui_sounds.h"          // PlayUiSoundSlot / PlayUiSoundSlotFlag1 / StopUiSoundSlot
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/nn_modal.h"              // G_bNnScreenUp (DAT_0067dcc8), NnModalResumeGame, NnFloatBits
#include "Interface/cargo_bar_control.h"
#include "Common/Fonts/font_string.h"           // FFontString::Construct (FUN_004144b0)
#include "NeuroNet/Controls/nn_rollover.h"           // NnRolloverShowIdsAtGlobal / NnRolloverShowHoverAtGlobal
#include "NeuroNet/Controls/nn_static_control.h"
#include "Interface/tooltip_hover.h"         // FToolTipHoverInfo, FToolTipHoverInfo::Reset (FUN_004963a0)
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"           // G_NnPaletteCyan / 679ba4 / 679b94
#include "Core/perf_options.h"          // SavePerfOptions (FUN_005b3ec0), FindPerfOption*, ProbeMachineGraphicsLevel
#include "Common/Graphics/pixel_format.h"          // PixelFormatFromD3D / PixelFormatGetDesc (FUN_005b7010 / 005b7030)
#include "Space/player_spawn.h"          // GetPlayerConnectionId (DAT_00673344)
#include "Interface/rich_text_win.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Core/widescreen.h"            // port-only (widescreen)
#include "Interface/win3d.h"
#include "Interface/win3d_renderables.h"     // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"

#include "common_csys.h"           // RotateMatrix
#include "common_ini.h"            // INI_Reader
#include "server_pub.h"         // IServer::ReqDifficultyScale (slot 87)
#include "common_misc.h"           // SinglePlayer
#include "dacom.h"                 // FDUMP
#include "DALib.h"
#include "engine/engbase.h"
#include "soundmanager.h"          // ISoundSource
#include "string_ids.h"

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
WINFACTORY<NnPreferences> G_NnPreferencesFactory("NN_Preferences");

namespace
{
    // Retail DAT_006721c0 -- the empty key-row vector category 3 answers with (static init
    // FUN_004addb0, atexit LAB_004adde0).
    std::vector<FKeyRow> const G_NnPreferencesEmptyRows;

    // DAT_00611e28 -- keys TryBindKey refuses (Shift, Ctrl, Alt, Esc, F1, -1, LWin, RWin).
    int const kForbiddenKeys[8] = {0x10, 0x11, 0x12, 0x1b, 0x70, -1, 0x5b, 0x5c};

    char const kKeyListPath[] = "../Data/interface/keylist.ini"; // 0x005d4cbc
    char const kPerfOptionsFile[] = "PerfOptions.ini";           // 0x005d5088

    void ShowControl(Win3D* Control)
    {
        Control->Flags = static_cast<unsigned char>(Control->Flags | kWin3DActive | kWin3DVisible);
    }

    void HideControl(Win3D* Control)
    {
        Control->Flags = static_cast<unsigned char>(Control->Flags & ~(kWin3DActive | kWin3DVisible));
    }

    // The ids text (FUN_004347e0, 0x40 chars) into the control.
    void SetTextIds(WinControl* Text, unsigned Ids)
    {
        wchar_t Buffer[0x40];
        GetIdsStringWWithRawFallback(Ids, Buffer, 0x40);
        Text->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Buffer), 0);
    }

    void SetPosition3(Win3D* Control, float X, float Y, float Z)
    {
        Vector Position = {X, Y, Z};
        Control->SetPosition(&Position);
    }

    // Inlined at 0x004ac3d0 / 0x004ac4c7: the eight dialog widgets hidden, rows back, every
    // option caption re-enabled.
    void HideVideoConfirmDialog(NnPreferences* Self);
}

NnPreferences::NnPreferences()
{
    // Inlined into FUN_004b2950. Retail leaves every member but the nine vectors to Create, which
    // writes them before they are read; the port zeroes the block here.
    bClosed = 0; bInGame = 0; bSeedMode = 0; Pad32f = 0; SelWidth = 0; SelHeight = 0; bSel32 = 0;
    BigBox = nullptr; Pad33c[0] = nullptr; Pad33c[1] = nullptr; Title = nullptr; CloseButton = nullptr;
    for (int Index = 0; Index < 6; ++Index) { PageButtons[Index] = nullptr; PageTexts[Index] = nullptr; }
    for (int Index = 0; Index < 13; ++Index)
    {
        CommandRows[Index] = nullptr; KeyRows[Index] = nullptr; KeyAltRows[Index] = nullptr;
        KeyBtnRows[Index] = nullptr; KeyAltBtnRows[Index] = nullptr;
    }
    for (int Index = 0; Index < 14; ++Index)
    {
        StaticRows[Index] = nullptr; OptTitleText[Index] = nullptr; OptText[Index] = nullptr;
        OptToggle[Index] = nullptr; OptToggleText[Index] = nullptr; OptScroll[Index] = nullptr;
        ScrollTextLeft[Index] = nullptr; ScrollTextRight[Index] = nullptr; SmallText[Index] = nullptr;
        SmallButton[Index] = nullptr; SmallButtonText[Index] = nullptr; Snapshot[Index] = 0.0f;
    }
    KeyScroll = nullptr; KeyColumn1 = nullptr; KeyColumn2 = nullptr;
    for (int Index = 0; Index < 3; ++Index) { GroupButtons[Index] = nullptr; GroupTexts[Index] = nullptr; GroupNameIds[Index] = 0; }
    Pad4d0 = 0; Pad4e0 = 0; SetKeyFrame = nullptr;
    DialogText[0] = DialogText[1] = DialogText[2] = nullptr;
    OverwriteButton = nullptr; DialogCancelButton = nullptr;
    DialogButtonText[0] = DialogButtonText[1] = nullptr;
    VideoModeCycle = nullptr; VideoBox = nullptr; VideoBox2 = nullptr; VideoModeText = nullptr;
    StaticBar = nullptr; CancelButton = nullptr; CancelText = nullptr; DefaultsButton = nullptr; DefaultsText = nullptr;
    CreditsText = nullptr; CurPage = kPrefPageKeyMap; ReqPage = kPrefPageKeyMap; CurGroup = 0; Anim = 0.0;
    bDirty = 0; bCreating = 0; bConfirmMode = 0; bPausedGame = 0; bKeyCapture = 0; bVideoConfirm = 0;
    CaptureRow = FKeyRow();
    bCaptureAlt = 0; bConflictAlt = 0; bConflict = 0; ConflictRow = 0; ConflictCategory = 0; ConflictCommand = 0;
    FlipAngle = 0.0; FlipSpeed = 0.0; bFlipping = 0; bFlipHalf = 0; bClosingAnim = 0;
    CreditsScroll = 0.0; CreditsSpeed = 0.0; CurWidth = 0; CurHeight = 0; bCur32 = 0; ConfirmCountdown = 0.0; bApplyingPreset = 0;
    for (int Index = 0; Index < kPrefVideoModeCount; ++Index)
    {
        Modes[Index].Width = 0; Modes[Index].Height = 0; Modes[Index].Bpp = 0;
        bModeAvail[Index] = 0; CycleIndex[Index] = 0;
    }
    ModeCount = 0; bBigVram = 0;
}

NnPreferences::~NnPreferences()
{
    // FUN_004a9600; the std::vector members free themselves.
}

bool NnPreferences::ProcessMessage(unsigned, unsigned, unsigned)
{
    // FUN_004ada30
    OutputDebugStringA("OnMessage\n");
    return false;
}

void NnPreferences::Draw()
{
    // FUN_004abdb0: flush, then every visible child (Flags bit 1) draws; the set-key frame
    // flushes the overlay batch again before it draws.
    Win3DFlushBeforeOverlayDraw();
    Win3D* Child = ChildHead;
    for (; Child != nullptr; Child = Child->NextSibling)
    {
        if ((Child->Flags & kWin3DVisible) == 0)
            continue;
        if (Child->AsWinControl() == SetKeyFrame)
            Win3DFlushBeforeOverlayDraw();
        Child->Draw();
    }
}

void NnPreferences::Update()
{
    // FUN_004ab6e0
    WinControl::Update();
    double Dt = GetClientFrameTimeCapped();

    // The column buttons and their texts in retail's local order: interface, keymap, video,
    // audio, credits (main menu only -- in game the slot stays unwritten and is never read),
    // main menu.
    Win3D* Buttons[6] = {PageButtons[1], PageButtons[0], PageButtons[2], PageButtons[3], nullptr, PageButtons[5]};
    Win3D* Texts[6] = {PageTexts[1], PageTexts[0], PageTexts[2], PageTexts[3], nullptr, PageTexts[5]};
    if (bInGame == 0)
    {
        Buttons[4] = PageButtons[4];
        Texts[4] = PageTexts[4];
    }

    if (Dt > 0.2)
        Dt = 0.2;

    bool bDoClosing = false;
    if (Anim < 1.0 && bInGame == 0)
    {
        if (bClosingAnim == 0)
        {
            // The opening slide.
            Anim += Dt * 1.5;
            for (int Step = 6, Index = 0; Step > 0; --Step, ++Index)
            {
                double const Offset = Step * 0.1;
                double const X = Offset + Anim;
                if (X > 0.0)
                {
                    SetPosition3(Buttons[Index], 0.0f, 0.0f, 0.0f);
                    SetPosition3(Texts[Index], 0.0f, 0.0f, 0.0f);
                }
                else
                {
                    SetPosition3(Buttons[Index], static_cast<float>(X), 0.0f, 0.0f);
                    SetPosition3(Texts[Index], static_cast<float>(Offset + Anim), 0.0f, 0.0f);
                }
            }
            if (Anim > 0.0)
            {
                EnterInterfacePage();
                EnterInterfacePage();
                SetPosition3(BigBox, 0.0f, 0.0f, 0.0f);
                bFlipping = 0;
                Anim = 1.0;
            }
            else
            {
                SetPosition3(BigBox, static_cast<float>(Anim * -1.2), 0.0f, 0.0f);
            }
            if (Anim > -0.8 && Anim < -0.1)
                PlayUiSoundSlot(kUiSoundMotionSwish);
        }
        else
        {
            bDoClosing = true;
        }
    }
    else if (bClosingAnim != 0 && bInGame == 0)
    {
        bDoClosing = true;
    }

    if (bDoClosing)
    {
        // The closing slide.
        if (Dt > 0.03)
            Dt = 0.03;
        Anim -= Dt * 1.5;
        for (int Step = 6, Index = 0; Step > 0; --Step, ++Index)
        {
            double const Offset = Step * 0.1;
            double const X = Offset + Anim;
            if (X > 0.0)
            {
                SetPosition3(Buttons[Index], 0.0f, 0.0f, 0.0f);
                SetPosition3(Texts[Index], 0.0f, 0.0f, 0.0f);
            }
            else
            {
                SetPosition3(Buttons[Index], static_cast<float>(X), 0.0f, 0.0f);
                SetPosition3(Texts[Index], static_cast<float>(Offset + Anim), 0.0f, 0.0f);
            }
        }
        if (Anim + 0.6 > 0.0)
            PlayUiSoundSlot(kUiSoundMotionSwish);
        if (Anim < -1.0)
        {
            for (int Index = 0; Index < 6; ++Index)
            {
                HideControl(Buttons[Index]);
                HideControl(Texts[Index]);
            }
            bClosed = 1;
            G_bNnScreenUp = false;
            return;
        }
        SetPosition3(BigBox, static_cast<float>(Anim * -1.2), 0.0f, 0.0f);
    }

    if (bInGame == 0)
    {
        if (bFlipping != 0)
        {
            if (Dt > 0.03)
                Dt = 0.03;
            FlipAngle = Dt * FlipSpeed + FlipAngle;
            if (FlipAngle >= 180.0)
            {
                int const Page = CurPage;
                FlipAngle = 0.0;
                switch (Page)
                {
                case kPrefPageKeyMap: EnterKeyMapPage(); break;
                case kPrefPageInterface: EnterInterfacePage(); break;
                case kPrefPageVideo: EnterVideoPage(); break;
                case kPrefPageAudio: EnterAudioPage(); break;
                case kPrefPageCredits: EnterCreditsPage(); break;
                default: break;
                }
                bFlipHalf = static_cast<unsigned char>(bFlipHalf == 0);
                bFlipping = 0;
            }
            double Angle = FlipAngle;
            if (bFlipHalf != 0)
                Angle += 180.0;
            Vector Angles;
            Angles.x = static_cast<float>(Angle);
            Angles.y = 0.0f;
            Angles.z = 0.0f;
            Matrix Rotation = RotateMatrix(Angles);
            DALib::g_Engine->SetInstanceOrientation(BigBox->MeshHolder.EngineInstance,
                                                  &Rotation);
            DALib::g_Engine->UpdateInstance(BigBox->MeshHolder.EngineInstance, 0, nullptr);
        }
    }
    else
    {
        switch (CurPage)
        {
        case kPrefPageKeyMap: EnterKeyMapPage(); break;
        case kPrefPageInterface: EnterInterfacePage(); break;
        case kPrefPageVideo: EnterVideoPage(); break;
        case kPrefPageAudio: EnterAudioPage(); break;
        case kPrefPageCredits: EnterCreditsPage(); break;
        default: break;
        }
        bFlipping = 0;
    }

    // The credits roll.
    if (CurPage == kPrefPageCredits && bFlipping == 0)
    {
        CreditsScroll = Dt * CreditsSpeed + CreditsScroll;
        CreditsText->SetScrollOrigin(0, static_cast<int>(CreditsScroll));
    }

    // The video-mode confirm countdown.
    if (bVideoConfirm == 0)
        return;

    ConfirmCountdown -= Dt;
    Dt = ConfirmCountdown;
    // Less or equal cancels; greater (and unordered) formats.
    if (ConfirmCountdown <= 0.0)
    {
        CancelChanges();
        return;
    }
    wchar_t Buffer[0x40];
    swprintf(Buffer, 0x40, L"%1.0f", Dt); // 0x005d5048
    DialogText[2]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Buffer), 0);
}

void NnPreferences::SetRowsHidden(bool bHide)
{
    // FUN_004abdf0
    if (CurPage == kPrefPageKeyMap)
    {
        for (int Index = 0; Index < 13; ++Index)
        {
            if (bHide)
            {
                HideControl(KeyBtnRows[Index]);
                HideControl(KeyAltBtnRows[Index]);
                KeyRows[Index]->SetProperty(kTextPropClickable, 0, 0);
                KeyAltRows[Index]->SetProperty(kTextPropClickable, 0, 0);
                HideControl(CommandRows[Index]);
                HideControl(KeyRows[Index]);
                HideControl(KeyAltRows[Index]);
                HideControl(StaticRows[Index]);
            }
            else
            {
                ShowControl(KeyBtnRows[Index]);
                ShowControl(KeyAltBtnRows[Index]);
                ShowControl(CommandRows[Index]);
                ShowControl(KeyRows[Index]);
                ShowControl(KeyAltRows[Index]);
                ShowControl(StaticRows[Index]);
                KeyRows[Index]->SetProperty(kTextPropClickable, 1, 0);
                KeyAltRows[Index]->SetProperty(kTextPropClickable, 1, 0);
            }
        }
        if (!bHide)
        {
            ShowControl(KeyScroll);
            ShowControl(StaticRows[13]);
            return;
        }
        HideControl(KeyScroll);
        HideControl(StaticRows[13]);
    }
    else if (CurPage == kPrefPageInterface || CurPage == kPrefPageVideo || CurPage == kPrefPageAudio)
    {
        for (int Index = 0; Index < 14; ++Index)
        {
            if (bHide)
            {
                HideControl(OptToggle[Index]);
                HideControl(OptScroll[Index]);
                HideControl(SmallButton[Index]);
                HideControl(SmallButtonText[Index]);
                OptText[Index]->SetProperty(kTextPropClickable, 0, 0);
            }
            else
            {
                OptText[Index]->SetProperty(kTextPropClickable, 1, 0);
            }
        }
        if (!bHide)
        {
            RefreshRows(-1);
            return;
        }
    }
    if (bHide)
        HideControl(CreditsText);
}

void NnPreferences::ShowKeyDialog()
{
    // FUN_004abfb0
    SetTextIds(DialogButtonText[0], IDS_CONTINUE);
    SetTextIds(DialogButtonText[1], IDS_DIALOG_CANCEL);
    ShowControl(SetKeyFrame);
    SetRowsHidden(true);
    ShowControl(OverwriteButton);
    ShowControl(DialogCancelButton);
    ShowControl(DialogButtonText[0]);
    ShowControl(DialogButtonText[1]);
    ShowControl(DialogText[0]);
    if (bVideoConfirm != 0 || bKeyCapture != 0)
    {
        ShowControl(DialogText[1]);
        ShowControl(DialogText[2]);
    }
}

void NnPreferences::CloseKeyDialogRestoreRows()
{
    // Port-only helper, inlined in retail at 0x004ac3d0 / 0x004ac649 / 0x004ac85e / 0x004ac90b /
    // 0x004ad834 / 0x004adb40 (the callers clear bKeyCapture and release the capture first
    // where retail does).
    HideControl(DialogText[0]);
    HideControl(DialogText[1]);
    HideControl(DialogText[2]);
    HideControl(DialogButtonText[0]);
    HideControl(DialogButtonText[1]);
    HideControl(OverwriteButton);
    HideControl(DialogCancelButton);
    HideControl(SetKeyFrame);
    SetRowsHidden(false);
    for (int Index = 0; Index < 13; ++Index)
    {
        ShowControl(KeyBtnRows[Index]);
        ShowControl(KeyAltBtnRows[Index]);
        ShowControl(StaticRows[Index]);
    }
    ShowControl(KeyBtnRows[0]);
}

void NnPreferences::MarkKeyMapDirtyAndReload()
{
    // Port-only helper, inlined in retail at 0x004ac6e7 / 0x004ac801 / 0x004acc1d / 0x004ad7ac.
    bDirty = 1;
    CancelText->TextColour = G_NnPaletteCyan;
    CancelButton->bUseColour = 0;
    CancelButton->ButtonState = static_cast<unsigned char>(CancelButton->ButtonState | kWireButtonEnabled);
    LoadKeyList(kKeyListPath);
    FillKeyRows(static_cast<int>(KeyScroll->SetProperty(kScrollPropGetValue, 0, 0)));
}

intptr_t NnPreferences::SetProperty(int Msg, uintptr_t A, uintptr_t B)
{
    // FUN_004ac0a0
    Win3D* const Source = reinterpret_cast<Win3D*>(A);

    if (Msg == kWinNotifyTextHover || Msg == kWinNotifyHover)
    {
        // Row tooltips.
        if (CurPage == kPrefPageKeyMap)
        {
            for (int Index = 0; Index < 13; ++Index)
            {
                if (Source == KeyRows[Index] || Source == KeyAltRows[Index])
                    NnRolloverShowIdsAtGlobal(IDS_KEYMAP_HELP, 0.0f, 0.2f); // FUN_004b6440
                else if (Source == CommandRows[Index])
                    ShowRowTip(Index);
            }
        }
        else if (CurPage == kPrefPageInterface && (Source == VideoModeCycle || Source == VideoModeText))
        {
            // LoadOptList pads every section to at least 15 rows, so 14 rows are always there.
            for (int Index = 0; Index < 14; ++Index)
            {
                if (OptionsA[Index].Id == 0x536)
                    ShowRowTip(Index);
            }
        }
        else
        {
            for (int Index = 0; Index < 14; ++Index)
            {
                if (Source == OptText[Index] || Source == OptToggle[Index] ||
                    Source == OptToggleText[Index] || Source == OptScroll[Index] ||
                    Source == SmallText[Index] || Source == SmallButton[Index] ||
                    Source == SmallButtonText[Index])
                {
                    ShowRowTip(Index);
                }
            }
        }
    }

    if (Msg == kWinNotifyToolTip && Anim < 0.0)
        return 1;
    if (bFlipping != 0)
        return 0;

    if (bConfirmMode != 0)
    {
        // The "apply changes?" dialog.
        if (Msg != kWinNotifyClick)
            return 0;
        if (Source == OverwriteButton)
        {
            if (CurPage == kPrefPageKeyMap)
            {
                char const* const UserPath = EnsureUserKeyMapPath();
                GetKeyMapIniRelPath();
                SaveUserKeyMapIni(UserPath);
            }
            else
            {
                if (bVideoConfirm != 0)
                {
                    bCur32 = bSel32;
                    bVideoConfirm = 0;
                    CurWidth = SelWidth;
                    CurHeight = SelHeight;
                    RefreshRows(0x536);
                }
                TakeSnapshot();
            }
            bDirty = 0;
            CancelText->TextColour = G_NnPaletteGrey;
            CancelButton->bUseColour = 1;
            CancelButton->ButtonState = static_cast<unsigned char>(CancelButton->ButtonState & ~kWireButtonEnabled);
            ShowConfirmDialog(false);
            LeaveCurrentPage();
            if (bDirty == 0)
                GotoRequestedPage();
            SavePerfOptions(kPerfOptionsFile);
            return 1;
        }
        if (Source == DialogCancelButton)
        {
            CancelChanges();
            return 1;
        }
        return 0;
    }

    if (bVideoConfirm != 0)
    {
        // "Keep this video mode?"
        if (Msg != kWinNotifyClick)
            return 0;
        if (Source == OverwriteButton)
        {
            bVideoConfirm = 0;
            HideVideoConfirmDialog(this);
            CurWidth = SelWidth;
            CurHeight = SelHeight;
            bCur32 = bSel32;
        }
        else if (Source == DialogCancelButton)
        {
            TryApplyVideoMode(CurWidth, CurHeight, bCur32);
            bVideoConfirm = 0;
            HideVideoConfirmDialog(this);
            SelWidth = CurWidth;
            SelHeight = CurHeight;
            bSel32 = bCur32;
        }
        else
        {
            return 0;
        }
        RefreshRows(0x536);
        UpdateDirty(-1, -1.0f);
        return 1;
    }

    if (bKeyCapture != 0)
    {
        // The key conflict / capture dialog.
        if (Msg != kWinNotifyClick)
            return 0;
        if (Source == OverwriteButton)
        {
            FKeyRowKey const& CapKey = bCaptureAlt != 0 ? CaptureRow.Alt : CaptureRow.Primary;
            if (bConflict != 0)
            {
                std::vector<FKeyRow> const Group = GetCurGroupRows();
                std::vector<FKeyRow> const Category = GetCategoryRows(ConflictCategory);
                FKeyRow const& Row = Category[ConflictRow];
                FKeyRowKey const& RowKey = bConflictAlt != 0 ? Row.Alt : Row.Primary;
                UpdateKeyCmdBinding(CaptureRow.CommandId, RowKey.VirtualKey, RowKey.Modifiers,
                                    CapKey.VirtualKey, CapKey.Modifiers);
                UpdateKeyCmdBinding(ConflictCommand, 0, 0, RowKey.VirtualKey, RowKey.Modifiers);
                bKeyCapture = 0;
                Win3DRemoveCapture(this);
                CloseKeyDialogRestoreRows();
                MarkKeyMapDirtyAndReload();
                bConflict = 0;
                return 1;
            }
            UpdateKeyCmdBinding(CaptureRow.CommandId, 0, 0, CapKey.VirtualKey, CapKey.Modifiers);
            MarkKeyMapDirtyAndReload();
            bKeyCapture = 0;
            Win3DRemoveCapture(this);
            CloseKeyDialogRestoreRows();
            return 1;
        }
        if (Source == DialogCancelButton)
        {
            bKeyCapture = 0;
            Win3DRemoveCapture(this);
            CloseKeyDialogRestoreRows();
            return 1;
        }
        return 0;
    }

    if (Msg == kWinNotifyScrollValue)
    {
        std::vector<FPrefOption>* Options = nullptr;
        switch (CurPage)
        {
        case kPrefPageKeyMap:
            if (Source == KeyScroll)
                FillKeyRows(static_cast<int>(B));
            return 0;
        case kPrefPageInterface: Options = &OptionsA; break;
        case kPrefPageVideo: Options = &OptionsC; break;
        case kPrefPageAudio: Options = &OptionsB; break;
        default: return 0;
        }
        // Every section holds at least 15 rows (LoadOptList pads).
        for (int Index = 0; Index < 14; ++Index)
        {
            if (Source == OptScroll[Index])
                SetSliderOption((*Options)[Index].Id, static_cast<int>(B), Index);
        }
        if (CurPage == kPrefPageInterface && Source == VideoModeCycle)
        {
            int Row = -1;
            for (int Index = 0; Index < 14; ++Index)
            {
                if (Row == -1 && OptionsA[Index].Id == 0x536)
                    Row = Index;
            }
            SetSliderOption(0x536, static_cast<int>(B), Row);
        }
        return 0;
    }

    if (Msg == kWinNotifyRelease)
    {
        // A slider released on the audio page stops its preview sound.
        if (CurPage != kPrefPageAudio)
            return 0;
        for (int Index = 0; Index < 14; ++Index)
        {
            if (Source != OptScroll[Index])
                continue;
            if (OptionsB[Index].Id == 0x581)
                StopUiSoundSlot(kUiSoundVoiceTest);
            if (OptionsB[Index].Id == 0x538)
                StopUiSoundSlot(kUiSoundEffectsTest);
            if (OptionsB[Index].Id == 0x539)
                StopUiSoundSlot(kUiSoundMusicTest);
        }
        return 0;
    }

    if (Msg != kWinNotifyClick)
        return 0;

    // Clicks, per page.
    switch (CurPage)
    {
    case kPrefPageKeyMap:
    {
        for (int Index = 0; Index < 3; ++Index)
        {
            if (Source == GroupButtons[Index])
                SelectGroup(Index);
        }
        char const* const UserPath = EnsureUserKeyMapPath();
        char const* const DefaultPath = GetKeyMapIniRelPath();
        if (Source == DefaultsButton)
        {
            LoadUserKeyMapIni(DefaultPath);
            MarkKeyMapDirtyAndReload();
        }
        else if (Source == CancelButton)
        {
            if (LoadUserKeyMapIni(UserPath) < 1)
                LoadUserKeyMapIni(DefaultPath);
            bDirty = 0;
            CancelText->TextColour = G_NnPaletteGrey;
            CancelButton->bUseColour = 1;
            CancelButton->ButtonState = static_cast<unsigned char>(CancelButton->ButtonState & ~kWireButtonEnabled);
            LoadKeyList(kKeyListPath);
            FillKeyRows(static_cast<int>(KeyScroll->SetProperty(kScrollPropGetValue, 0, 0)));
        }
        else
        {
            for (int Index = 0; Index < 13; ++Index)
            {
                if (Source == KeyBtnRows[Index])
                    BeginKeyCapture(static_cast<int>(KeyScroll->SetProperty(kScrollPropGetValue, 0, 0)) + Index, false);
                else if (Source == KeyAltBtnRows[Index])
                    BeginKeyCapture(static_cast<int>(KeyScroll->SetProperty(kScrollPropGetValue, 0, 0)) + Index, true);
            }
        }
        break;
    }
    case kPrefPageInterface:
    case kPrefPageVideo:
    case kPrefPageAudio:
    {
        std::vector<FPrefOption>& Options = CurPage == kPrefPageInterface ? OptionsA : (CurPage == kPrefPageVideo ? OptionsC : OptionsB);
        if (Source == CancelButton)
        {
            Revert(true);
            bDirty = 0;
            CancelText->TextColour = G_NnPaletteGrey;
            CancelButton->bUseColour = 1;
            CancelButton->ButtonState = static_cast<unsigned char>(CancelButton->ButtonState & ~kWireButtonEnabled);
        }
        else if (Source == DefaultsButton)
        {
            for (unsigned Index = 0; Index < Options.size(); ++Index)
            {
                FPrefOption const Entry = Options[Index];
                if (Entry.bHeader != 0 || Entry.Default == -1)
                    continue;
                if (Entry.bSlider != 0)
                    SetSliderOption(Entry.Id, Entry.Default, -1);
                else
                    SetToggleOption(Entry.Id, Entry.Default, -1);
            }
            // The x87 product is exact (24 x 7 bits), so double, not a rounded float, reaches ftol.
            FPerfOption* const Graphics = FindPerfOption("default_graphics");
            SetSliderOption(0x767, static_cast<int>(static_cast<double>(Graphics->Applied) * 100.0), -1);
            if (CurPage == kPrefPageInterface)
            {
                // The default video mode from the device caps.
                unsigned long Ability4 = 0;
                DALib::g_Pipeline->QueryDeviceAbility(4, &Ability4);
                unsigned long VideoMemory = 0;
                DALib::g_Pipeline->QueryDeviceAbility(3, &VideoMemory);
                VideoMemory >>= 20;
                RefreshRows(-1);
                // The original looks the default mode up by width and colour depth; its list has
                // one height per width. The port's list can hold two heights of one width, so it
                // looks up the original's 4:3 height as well.
                int Width = 0x320;
                int Height = 0x258;
                int Bpp = 16;
                if (Ability4 != 0)
                {
                    Width = 0x400;
                    Height = 0x300;
                    Bpp = 32;
                }
                else if (VideoMemory > 0x10)
                {
                    Bpp = 32;
                }
                SelWidth = Width;
                SelHeight = Height;
                // When the default mode is not listed the original takes slider position 0
                // (0x004acf02), which in its table is 800x600 at 16 bit when the device has that
                // mode, else at 32 bit. The port's list starts with the smallest resolution of
                // the desktop's shape, so it takes the first listed 800x600 entry in table order
                // (the 16-bit entries come first), and position 0 only when there is none.
                int CycleValue = -1;
                for (int Pass = 0; Pass < 2 && CycleValue == -1; ++Pass)
                {
                    int const LookWidth = Pass == 0 ? Width : 0x320;
                    int const LookHeight = Pass == 0 ? Height : 0x258;
                    for (int Mode = 0; Mode < kPrefVideoModeCount; ++Mode)
                    {
                        if (bModeAvail[Mode] != 0 && Modes[Mode].Width == LookWidth &&
                            Modes[Mode].Height == LookHeight && (Pass != 0 || Modes[Mode].Bpp == Bpp))
                        {
                            CycleValue = CycleIndex[Mode] == -1 ? 0 : CycleIndex[Mode];
                            break;
                        }
                    }
                }
                if (CycleValue == -1)
                    CycleValue = 0;
                int Row = -1;
                for (int Index = 0; Index < 14; ++Index)
                {
                    if (Row == -1 && OptionsA[Index].Id == 0x536)
                        Row = Index;
                }
                if (Row >= 0)
                {
                    VideoModeCycle->SetProperty(kScrollPropSetRange, 0, static_cast<uintptr_t>(ModeCount - 1));
                    VideoModeCycle->SetProperty(kScrollPropSetValue, static_cast<uintptr_t>(CycleValue), 0);
                    SetSliderOption(0x536, CycleValue, Row);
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
            for (int Index = 0; Index < 14; ++Index)
            {
                if (Source == OptToggle[Index])
                {
                    int Value = 0;
                    OptToggle[Index]->SetProperty(kTogglePropGetState, reinterpret_cast<uintptr_t>(&Value), 0);
                    SetToggleOption(Options[Index].Id, Value, Index);
                }
                else if (CurPage == kPrefPageInterface && Source == SmallButton[Index])
                {
                    SetToggleOption(Options[Index].Id, 0, Index);
                }
            }
        }
        break;
    }
    case kPrefPageCredits:
        if (Source == DefaultsButton)
            CreditsScroll = 0.0;
        break;
    default:
        break;
    }

    // The column buttons.
    int const PageOfButton[5] = {kPrefPageKeyMap, kPrefPageInterface, kPrefPageVideo, kPrefPageAudio, kPrefPageCredits};
    for (int Button = 0; Button < 5; ++Button)
    {
        if (Source != PageButtons[Button])
            continue;
        int const Page = PageOfButton[Button];
        if (CurPage != Page)
        {
            ReqPage = Page;
            LeaveCurrentPage();
            if (bDirty == 0)
                GotoRequestedPage();
        }
        break;
    }

    // Close / main menu.
    if (Source == CloseButton || Source == PageButtons[5])
    {
        if (CurPage == kPrefPageClose)
            return 0;
        ReqPage = kPrefPageClose;
        LeaveCurrentPage();
        if (bDirty == 0)
            GotoRequestedPage();
    }
    return 0;
}

bool NnPreferences::TryBindKey(int Vk, unsigned Mods)
{
    // FUN_004ad600
    for (int Index = 0; Index < 8; ++Index)
    {
        if (Vk == kForbiddenKeys[Index])
            return false;
    }
    ConflictRow = -1;
    bConflictAlt = 0;
    for (int Category = 0; Category < 4; ++Category)
    {
        std::vector<FKeyRow> const Rows = GetCategoryRows(Category);
        for (unsigned Index = 0; Index < Rows.size(); ++Index)
        {
            if (ConflictRow != -1)
                continue;
            FKeyRow const& Row = Rows[Index];
            if (Vk == Row.Primary.VirtualKey && Row.Primary.Modifiers == Mods)
            {
                ConflictRow = static_cast<int>(Index);
                ConflictCategory = Category;
                ConflictCommand = Row.CommandId;
                bConflictAlt = 0;
                bConflict = 1;
            }
            else if (Vk == Row.Alt.VirtualKey && Row.Alt.Modifiers == Mods)
            {
                ConflictRow = static_cast<int>(Index);
                ConflictCategory = Category;
                ConflictCommand = Row.CommandId;
                bConflictAlt = 1;
                bConflict = 1;
            }
        }
    }

    if (ConflictRow < 0)
    {
        FKeyRowKey const& CapKey = bCaptureAlt != 0 ? CaptureRow.Alt : CaptureRow.Primary;
        UpdateKeyCmdBinding(CaptureRow.CommandId, Vk, Mods, CapKey.VirtualKey, CapKey.Modifiers);
        MarkKeyMapDirtyAndReload();
        bKeyCapture = 0;
        Win3DRemoveCapture(this);
        CloseKeyDialogRestoreRows();
        return true;
    }

    // Conflict: hide the rows and ask.
    for (int Index = 0; Index < 13; ++Index)
    {
        HideControl(KeyBtnRows[Index]);
        HideControl(KeyAltBtnRows[Index]);
        HideControl(StaticRows[Index]);
    }
    HideControl(KeyBtnRows[0]);
    FKeyRow Row;
    {
        std::vector<FKeyRow> const Rows = GetCategoryRows(ConflictCategory);
        Row = Rows[ConflictRow];
    }
    wchar_t Name[0x100];
    Name[0] = 0;
    FKeyBindingLookup Lookup;
    FKeyRowKey const& Key = bConflictAlt != 0 ? Row.Alt : Row.Primary;
    Lookup.NicknameId = Key.NicknameId;
    Lookup.VirtualKey = Key.VirtualKey;
    Lookup.Modifiers = Key.Modifiers;
    KeyMapFormatBindingName(&Lookup, Name, 0x100);
    DialogText[0]->SetText(Name);
    SetTextIds(DialogText[1], IDS_IS_ALREADY_MAPPED_TO);
    SetTextIds(DialogText[2], static_cast<unsigned>(Row.NameIds));
    SetTextIds(DialogButtonText[0], IDS_CONTINUE);
    ShowKeyDialog();
    return true;
}

bool NnPreferences::MouseEvent(FWin3DMouseEvent const* Event)
{
    // FUN_004ada40
    char Text[0x100];
    sprintf(Text, "OnButton = %d\n", Event->Button); // 0x005d50a4
    OutputDebugStringA(Text);
    if (bKeyCapture == 0)
        return false;
    if (Event->Button == kWin3DMouseLeft)
        return true;
    if (Event->Action != kWin3DMousePress)
        return true;
    return TryBindKey(Event->Button, 0);
}

bool NnPreferences::KeyEvent(unsigned Key, unsigned char* Modifiers)
{
    // FUN_004adac0
    char Text[0x100];
    sprintf(Text, "OnKey = %d\n", Key); // 0x005d50b4
    OutputDebugStringA(Text);

    if (bKeyCapture != 0)
    {
        if ((Modifiers[0] & kWin3DKeyPressed) == 0)
            return false;
        unsigned const State = KeyMapGetModifierState();
        if (Key == VK_F4)
        {
            if (State == kKeyModAlt)
                return false; // Alt+F4 passes through
        }
        else
        {
            if (Key == VK_PRINT)
                return false;
            if (Key == VK_ESCAPE)
            {
                bKeyCapture = 0;
                Win3DRemoveCapture(this);
                CloseKeyDialogRestoreRows();
                return true;
            }
        }
        unsigned Mods = kKeyModNone;
        if (GetKeyState(VK_SHIFT) < 0)
            Mods = kKeyModShift;
        else if (GetKeyState(VK_CONTROL) < 0)
            Mods = kKeyModControl;
        else if (GetKeyState(VK_MENU) < 0)
            Mods = kKeyModAlt;
        TryBindKey(static_cast<int>(Key), Mods);
        return true;
    }

    if ((Modifiers[0] & kWin3DKeyPressed) == 0 || Key != VK_ESCAPE)
        return false;
    if (bConfirmMode != 0)
    {
        CancelChanges();
        return true;
    }
    if (CurPage != kPrefPageEscape)
    {
        ReqPage = kPrefPageEscape;
        LeaveCurrentPage();
        if (bDirty == 0)
            GotoRequestedPage();
    }
    StopUiSoundSlot(kUiSoundVoiceTest);
    StopUiSoundSlot(kUiSoundEffectsTest);
    StopUiSoundSlot(kUiSoundMusicTest);
    return true;
}

std::vector<FKeyRow> NnPreferences::GetCategoryRows(int Category) const
{
    // FUN_004ade00: a copy of the category's rows; anything but 0..2 -> DAT_006721c0 (empty).
    switch (Category)
    {
    case 0: return KeyGroups[0];
    case 1: return KeyGroups[1];
    case 2: return KeyGroups[2];
    default: return G_NnPreferencesEmptyRows;
    }
}

std::vector<FKeyRow> NnPreferences::GetCurGroupRows() const
{
    // FUN_004ae030: the same switch on +0x838.
    return GetCategoryRows(CurGroup);
}

void NnPreferences::SelectGroup(int Group)
{
    // FUN_004ae260
    CurGroup = Group;
    KeyScroll->SetProperty(kScrollPropSetValue, 0, 0);
    int Count = static_cast<int>(GetCurGroupRows().size());
    KeyScroll->SetProperty(kScrollPropSetRange, 0, static_cast<uintptr_t>(Count - 1));
    for (int Index = 0; Index < 13; ++Index)
    {
        Count = static_cast<int>(GetCurGroupRows().size());
        if (Index < Count)
        {
            KeyBtnRows[Index]->ButtonState = static_cast<unsigned char>(KeyBtnRows[Index]->ButtonState | kWireButtonEnabled);
            KeyAltBtnRows[Index]->ButtonState = static_cast<unsigned char>(KeyAltBtnRows[Index]->ButtonState | kWireButtonEnabled);
            ShowControl(CommandRows[Index]);
            ShowControl(KeyRows[Index]);
            ShowControl(KeyAltRows[Index]);
        }
        else
        {
            KeyBtnRows[Index]->ButtonState = static_cast<unsigned char>(KeyBtnRows[Index]->ButtonState & ~kWireButtonEnabled);
            KeyAltBtnRows[Index]->ButtonState = static_cast<unsigned char>(KeyAltBtnRows[Index]->ButtonState & ~kWireButtonEnabled);
            HideControl(CommandRows[Index]);
            HideControl(KeyRows[Index]);
            HideControl(KeyAltRows[Index]);
        }
    }
    FillKeyRows(0);
    unsigned const Rows = static_cast<unsigned>(GetCurGroupRows().size());
    if (Rows > 13)
        ShowControl(KeyScroll);
    else
        HideControl(KeyScroll);
    for (int Index = 0; Index < 3; ++Index)
    {
        if (Index != Group)
            GroupTexts[Index]->TextColour = G_NnPaletteCyan;
    }
    GroupTexts[Group]->TextColour = G_NnPaletteAmber;
}

void NnPreferences::EnterKeyMapPage()
{
    // FUN_004ae4b0
    if (CurPage == kPrefPageKeyMap && bFlipping == 0)
        return;
    if (bFlipping == 0)
    {
        CurPage = kPrefPageKeyMap;
        bFlipping = 1;
        wchar_t Unused[0x40];
        GetIdsStringWWithRawFallback(IDS_CONTROLS, Unused, 0x40);
        PageTexts[0]->TextColour = G_NnPaletteAmber;
        return;
    }
    SelectGroup(0);
    for (int Index = 0; Index < 13; ++Index)
    {
        ShowControl(CommandRows[Index]);
        ShowControl(KeyRows[Index]);
        ShowControl(KeyBtnRows[Index]);
        ShowControl(KeyAltRows[Index]);
        ShowControl(KeyAltBtnRows[Index]);
    }
    for (int Index = 0; Index < 14; ++Index)
        ShowControl(StaticRows[Index]);
    for (int Index = 0; Index < 3; ++Index)
    {
        ShowControl(GroupTexts[Index]);
        ShowControl(GroupButtons[Index]);
    }
    ShowControl(KeyColumn1);
    ShowControl(KeyColumn2);
    ShowControl(CancelButton);
    ShowControl(CancelText);
    ShowControl(DefaultsButton);
    ShowControl(DefaultsText);
    ShowControl(Title);
    SetTextIds(Title, IDS_CONTROL_OPTIONS);
    SetRowsHidden(false);
    HideControl(CreditsText);
}

namespace
{
    // The "enter an option page" tail shared by FUN_004ae650 / 4ae770 / 4ae890.
    void ResetCancelGrey(NnTextControl* CancelText, WireButtonControl* CancelButton)
    {
        CancelText->TextColour = G_NnPaletteGrey;
        CancelButton->bUseColour = 1;
        CancelButton->ButtonState = static_cast<unsigned char>(CancelButton->ButtonState & ~kWireButtonEnabled);
    }
}

void NnPreferences::EnterInterfacePage()
{
    // FUN_004ae650
    if (CurPage == kPrefPageInterface && bFlipping == 0)
        return;
    if (bFlipping == 0)
    {
        CurPage = kPrefPageInterface;
        bFlipping = 1;
        PageTexts[1]->TextColour = G_NnPaletteAmber;
        return;
    }
    RefreshRows(-1);
    TakeSnapshot();
    bDirty = 0;
    ResetCancelGrey(CancelText, CancelButton);
    ShowControl(CancelButton);
    ShowControl(CancelText);
    ShowControl(DefaultsButton);
    ShowControl(DefaultsText);
    ShowControl(Title);
    SetTextIds(Title, IDS_GENERAL_OPTIONS);
    SetRowsHidden(false);
    ProbeModes(-1);
}

void NnPreferences::EnterVideoPage()
{
    // FUN_004ae770
    if (CurPage == kPrefPageVideo && bFlipping == 0)
        return;
    if (bFlipping == 0)
    {
        CurPage = kPrefPageVideo;
        bFlipping = 1;
        PageTexts[2]->TextColour = G_NnPaletteAmber;
        return;
    }
    RefreshRows(-1);
    TakeSnapshot();
    bDirty = 0;
    ResetCancelGrey(CancelText, CancelButton);
    ShowControl(CancelButton);
    ShowControl(CancelText);
    ShowControl(DefaultsButton);
    ShowControl(DefaultsText);
    ShowControl(Title);
    ShowControl(StaticBar);
    SetTextIds(Title, IDS_PERFORMANCE_OPTIONS);
    SetRowsHidden(false);
}

void NnPreferences::EnterAudioPage()
{
    // FUN_004ae890
    if (CurPage == kPrefPageAudio && bFlipping == 0)
        return;
    if (bFlipping == 0)
    {
        CurPage = kPrefPageAudio;
        bFlipping = 1;
        PageTexts[3]->TextColour = G_NnPaletteAmber;
        return;
    }
    RefreshRows(-1);
    TakeSnapshot();
    bDirty = 0;
    ResetCancelGrey(CancelText, CancelButton);
    ShowControl(CancelButton);
    ShowControl(CancelText);
    ShowControl(DefaultsButton);
    ShowControl(DefaultsText);
    ShowControl(Title);
    SetTextIds(Title, IDS_AUDIO_OPTIONS);
    SetRowsHidden(false);
}

void NnPreferences::EnterCreditsPage()
{
    // FUN_004ae9a0
    if (CurPage == kPrefPageCredits && bFlipping == 0)
        return;
    if (bFlipping == 0)
    {
        CurPage = kPrefPageCredits;
        bFlipping = 1;
        PageTexts[4]->TextColour = G_NnPaletteAmber;
        return;
    }
    SetTextIds(DefaultsText, IDS_REPLAY);
    CreditsScroll = 0.0;
    ShowControl(CreditsText);
    ShowControl(DefaultsButton);
    ShowControl(DefaultsText);
    ShowControl(Title);
    SetTextIds(Title, IDS_CREDITS);
    SetRowsHidden(false);
}

void NnPreferences::LeaveKeyMapPage()
{
    // FUN_004aeab0
    if (bDirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int Index = 0; Index < 13; ++Index)
    {
        HideControl(CommandRows[Index]);
        HideControl(KeyRows[Index]);
        HideControl(KeyAltRows[Index]);
        HideControl(KeyBtnRows[Index]);
        HideControl(KeyAltBtnRows[Index]);
    }
    for (int Index = 0; Index < 14; ++Index)
        HideControl(StaticRows[Index]);
    for (int Index = 0; Index < 3; ++Index)
    {
        HideControl(GroupTexts[Index]);
        HideControl(GroupButtons[Index]);
    }
    HideControl(KeyColumn1);
    HideControl(KeyColumn2);
    HideControl(KeyScroll);
    HideControl(CancelButton);
    HideControl(CancelText);
    HideControl(DefaultsButton);
    HideControl(DefaultsText);
    HideControl(Title);
    PageTexts[0]->TextColour = G_NnPaletteCyan;
}

namespace
{
    // The row hides shared by FUN_004aebb0 / 4aeca0 / 4aed70.
    void HideOptionRow(NnPreferences* Self, int Index)
    {
        HideControl(Self->OptTitleText[Index]);
        HideControl(Self->OptText[Index]);
        HideControl(Self->OptToggle[Index]);
        HideControl(Self->OptScroll[Index]);
        HideControl(Self->SmallText[Index]);
        HideControl(Self->ScrollTextLeft[Index]);
        HideControl(Self->ScrollTextRight[Index]);
        HideControl(Self->SmallButton[Index]);
        HideControl(Self->SmallButtonText[Index]);
        HideControl(Self->OptToggleText[Index]);
    }
}

void NnPreferences::LeaveInterfacePage()
{
    // FUN_004aebb0
    if (bDirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int Index = 0; Index < 14; ++Index)
    {
        HideOptionRow(this, Index);
        OptToggle[Index]->ButtonBits2 = static_cast<unsigned char>(OptToggle[Index]->ButtonBits2 | kButtonEnabled);
    }
    HideControl(VideoModeCycle);
    HideControl(VideoBox);
    HideControl(VideoBox2);
    HideControl(VideoModeText);
    HideControl(Title);
    HideControl(CancelButton);
    HideControl(CancelText);
    HideControl(DefaultsButton);
    HideControl(DefaultsText);
    PageTexts[1]->TextColour = G_NnPaletteCyan;
}

void NnPreferences::LeaveVideoPage()
{
    // FUN_004aeca0
    if (bDirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int Index = 0; Index < 14; ++Index)
        HideOptionRow(this, Index);
    HideControl(Title);
    HideControl(CancelButton);
    HideControl(CancelText);
    HideControl(DefaultsButton);
    HideControl(DefaultsText);
    HideControl(StaticBar);
    PageTexts[2]->TextColour = G_NnPaletteCyan;
}

void NnPreferences::LeaveAudioPage()
{
    // FUN_004aed70
    if (bDirty != 0)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (int Index = 0; Index < 14; ++Index)
        HideOptionRow(this, Index);
    HideControl(Title);
    HideControl(CancelButton);
    HideControl(CancelText);
    HideControl(DefaultsButton);
    HideControl(DefaultsText);
    PageTexts[3]->TextColour = G_NnPaletteCyan;
}

void NnPreferences::LeaveCreditsPage()
{
    // Port-only helper, inlined in retail at 0x004ac2f9 / 0x004ad3bf / 0x004ad4a6 / 0x004adcf1 /
    // 0x004aefb9.
    HideControl(CreditsText);
    PageTexts[4]->TextColour = G_NnPaletteCyan;
    SetTextIds(DefaultsText, IDS_DEFAULT);
    HideControl(DefaultsButton);
    HideControl(DefaultsText);
    HideControl(Title);
}

void NnPreferences::LeaveCurrentPage()
{
    // Port-only helper for the five-entry jump tables retail repeats (0x004ad544 .. 0x004ad5e0,
    // 0x004add98, 0x004af108); pages 5 and 6 leave nothing.
    switch (CurPage)
    {
    case kPrefPageKeyMap: LeaveKeyMapPage(); break;
    case kPrefPageInterface: LeaveInterfacePage(); break;
    case kPrefPageVideo: LeaveVideoPage(); break;
    case kPrefPageAudio: LeaveAudioPage(); break;
    case kPrefPageCredits: LeaveCreditsPage(); break;
    default: break;
    }
}

void NnPreferences::GotoRequestedPage()
{
    // FUN_004aee30
    if (ReqPage != kPrefPageClose && ReqPage != kPrefPageEscape)
    {
        PlayOrRewindUiSoundSlot(kUiSoundWindowOpen);
        PlayOrRewindUiSoundSlot(kUiSoundNavMapExpand);
    }
    switch (ReqPage)
    {
    case kPrefPageKeyMap: EnterKeyMapPage(); return;
    case kPrefPageInterface: EnterInterfacePage(); return;
    case kPrefPageVideo: EnterVideoPage(); return;
    case kPrefPageAudio: EnterAudioPage(); return;
    case kPrefPageCredits: EnterCreditsPage(); return;
    case kPrefPageClose:
        if (bInGame == 0)
        {
            // The main-menu closing slide.
            bClosingAnim = 1;
            Anim = 0.0;
            int const Slide[5] = {0, 1, 2, 3, 5};
            for (int Index = 0; Index < 5; ++Index)
            {
                NnButtonControl* const Button = PageButtons[Slide[Index]];
                Button->ButtonBits2 = static_cast<unsigned char>(Button->ButtonBits2 & ~kButtonEnabled);
            }
            LeaveCurrentPage();
            SavePerfOptions(kPerfOptionsFile);
            return;
        }
        bClosed = 1;
        NnModalResumeGame(bPausedGame);
        G_bNnScreenUp = false;
        SavePerfOptions(kPerfOptionsFile);
        break;
    case kPrefPageEscape:
        bClosed = 1;
        G_bNnScreenUp = false;
        if (bInGame == 0)
            return;
        NnModalResumeGame(bPausedGame);
        SavePerfOptions(kPerfOptionsFile);
        break;
    default:
        return;
    }
    Win3DDeleteTree(this); // FUN_0043d2a0, inlined in retail
}

namespace
{
    void HideVideoConfirmDialog(NnPreferences* Self)
    {
        HideControl(Self->DialogText[0]);
        HideControl(Self->DialogText[1]);
        HideControl(Self->DialogText[2]);
        HideControl(Self->DialogButtonText[0]);
        HideControl(Self->DialogButtonText[1]);
        HideControl(Self->OverwriteButton);
        HideControl(Self->DialogCancelButton);
        HideControl(Self->SetKeyFrame);
        Self->SetRowsHiddenPublic(false);
        for (int Index = 0; Index < 14; ++Index)
            Self->OptText[Index]->SetProperty(kTextPropClickable, 1, 0);
    }

    // The 0x18-byte record IRenderPipeline slot 10 fills (rp8 FUN_06d084f2 writes +0x00..+0x10).
    struct FPipelineDisplayMode
    {
        int Index;       // +0x00
        int Width;       // +0x04
        int Height;      // +0x08
        int RefreshRate; // +0x0c
        int Format;      // +0x10 FUN_005b7010(0) before the call
        int Field14;     // +0x14 seeded with FUN_005b7010(0) before the call; rp8 FUN_06d084f2 writes only
                         // +0x00..+0x10; never read
    };

    // Port-only: how far a resolution's aspect ratio may be from the desktop's and still count as
    // the desktop's shape. 1366x768 and 1360x768 are within 0.4 % of 16:9; 1280x800 is 10 % away.
    constexpr double kPrefDesktopAspectTolerance = 0.01;

    // The original's five resolutions, as Create writes them (0x004a982f..0x004a9889).
    int const kPrefClassicResolutions[5][2] = {
        {0x320, 0x258}, {0x400, 0x300}, {0x480, 0x360}, {0x500, 0x3c0}, {0x640, 0x4b0}};

    bool HasResolution(std::vector<FPrefVideoMode> const& List, int Width, int Height)
    {
        for (size_t Index = 0; Index < List.size(); ++Index)
        {
            if (List[Index].Width == Width && List[Index].Height == Height)
                return true;
        }
        return false;
    }

    void AddResolution(std::vector<FPrefVideoMode>& List, int Width, int Height)
    {
        FPrefVideoMode Entry;
        Entry.Width = Width;
        Entry.Height = Height;
        Entry.Bpp = 0;
        List.push_back(Entry);
    }

    // In a window the resolution is the client area; true when the window with the frame of
    // the windowed style ApplyGameWindowLayout sets (0x2ca0000) fits the desktop's work area.
    bool FitsWorkArea(int Width, int Height)
    {
        RECT WorkArea;
        if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &WorkArea, 0))
            return true;
        RECT Frame = {0, 0, Width, Height};
        AdjustWindowRectEx(&Frame, 0x2ca0000, FALSE, 0);
        return Frame.right - Frame.left <= WorkArea.right - WorkArea.left &&
               Frame.bottom - Frame.top <= WorkArea.bottom - WorkArea.top;
    }

    // Port-only replacement for the five fixed resolutions Create writes (0x004a982f..0x004a98bc:
    // 800x600, 1024x768, 1152x864, 1280x960 and 1600x1200 at 16 bpp, copied to entries 5..9 at
    // 32 bpp). The port lists, in this order:
    //   1. every device resolution of at least 800x600 whose aspect ratio is within
    //      kPrefDesktopAspectTolerance of the desktop's, ascending, including those above the
    //      desktop size; none when the desktop size is unknown or the desktop is narrower than 4:3;
    //   2. those of the original's five that are not in group 1;
    //   3. the resolution the game runs in, when it is in neither group, so that the page can show
    //      it and switch back to it.
    // At most kPrefVideoResolutionCount resolutions; group 1 loses its smallest ones first, and
    // groups 2 and 3 are formed against what group 1 keeps, so a resolution cut from group 1 that
    // belongs to group 2 or 3 is listed there; the running mode is always listed.
    // Entries 0..kPrefVideoResolutionCount-1 hold the list at 16 bpp, the next
    // kPrefVideoResolutionCount entries the same list at 32 bpp, as in the original's table. The
    // original keeps both halves when 32-bit modes are possible; the port then removes the 16-bit
    // entries except the running mode's own. ProbeModes drops what the device does not report.
    // Unused entries get width -1, which FindVideoMode never matches.
    void BuildWidescreenModeTable(FPrefVideoMode* Modes)
    {
        bool const bWindowed = g_display.fullscreen == 0;

        std::vector<FPrefVideoMode> DesktopShape;
        int DesktopWidth = 0;
        int DesktopHeight = 0;
        if (WidescreenGetDesktopSize(&DesktopWidth, &DesktopHeight) &&
            DesktopWidth * 3 >= DesktopHeight * 4)
        {
            double const DesktopAspect =
                static_cast<double>(DesktopWidth) / static_cast<double>(DesktopHeight);
            unsigned int Count = 0;
            DALib::g_Pipeline->GetDisplayModeCount(&Count);
            for (unsigned int Index = 0; Index < Count; ++Index)
            {
                FPipelineDisplayMode Mode;
                Mode.Field14 = PixelFormatFromD3D(0);
                Mode.Format = PixelFormatFromD3D(0);
                if (DALib::g_Pipeline->GetDisplayModeEnum(Index, &Mode) != 0)
                    continue;
                if (Mode.Format == 1)
                    continue;
                if (Mode.Width < 0x320 || Mode.Height < 0x258)
                    continue;
                double const Aspect =
                    static_cast<double>(Mode.Width) / static_cast<double>(Mode.Height);
                if (fabs(Aspect / DesktopAspect - 1.0) > kPrefDesktopAspectTolerance)
                    continue;
                if (bWindowed && !FitsWorkArea(Mode.Width, Mode.Height))
                    continue;
                if (!HasResolution(DesktopShape, Mode.Width, Mode.Height))
                    AddResolution(DesktopShape, Mode.Width, Mode.Height);
            }
            std::sort(DesktopShape.begin(), DesktopShape.end(),
                      [](FPrefVideoMode const& A, FPrefVideoMode const& B)
                      { return A.Width != B.Width ? A.Width < B.Width : A.Height < B.Height; });
        }

        // The candidates of groups 2 and 3: the original's five (those that fit), then the
        // running mode when it is not one of them.
        std::vector<FPrefVideoMode> Extra;
        for (int Index = 0; Index < 5; ++Index)
        {
            int const Width = kPrefClassicResolutions[Index][0];
            int const Height = kPrefClassicResolutions[Index][1];
            if (bWindowed && !FitsWorkArea(Width, Height))
                continue;
            AddResolution(Extra, Width, Height);
        }
        if (g_display.width > 0 && g_display.height > 0 &&
            !HasResolution(Extra, g_display.width, g_display.height))
            AddResolution(Extra, g_display.width, g_display.height);

        // Group 1 keeps its Keep largest resolutions; each candidate the kept part lacks follows
        // it. Keep starts at the cap and goes down until the whole list fits; at Keep 0 the list
        // holds at most the six candidates.
        size_t const Cap = static_cast<size_t>(kPrefVideoResolutionCount);
        size_t Keep = DesktopShape.size() < Cap ? DesktopShape.size() : Cap;
        std::vector<FPrefVideoMode> List;
        for (;;)
        {
            List.assign(DesktopShape.end() - static_cast<ptrdiff_t>(Keep), DesktopShape.end());
            for (size_t Index = 0; Index < Extra.size(); ++Index)
            {
                if (!HasResolution(List, Extra[Index].Width, Extra[Index].Height))
                    List.push_back(Extra[Index]);
            }
            if (List.size() <= Cap || Keep == 0)
                break;
            --Keep;
        }

        // The test ProbeModes uses for bBigVram: 32-bit modes need more than 16 MB.
        unsigned long VideoMemory = 0;
        DALib::g_Pipeline->QueryDeviceAbility(3, &VideoMemory);
        bool const bHas32 = (VideoMemory >> 20) >= 0x11;

        for (int Index = 0; Index < kPrefVideoResolutionCount; ++Index)
        {
            FPrefVideoMode& Low = Modes[Index];
            FPrefVideoMode& High = Modes[Index + kPrefVideoResolutionCount];
            if (static_cast<size_t>(Index) < List.size())
            {
                High.Width = List[Index].Width;
                High.Height = List[Index].Height;
            }
            else
            {
                High.Width = -1;
                High.Height = -1;
            }
            High.Bpp = 32;
            Low.Width = High.Width;
            Low.Height = High.Height;
            Low.Bpp = 16;
            bool const bRunning16 = g_display.color_bpp == 16 && Low.Width == g_display.width &&
                                    Low.Height == g_display.height;
            if (bHas32 && !bRunning16)
            {
                Low.Width = -1;
                Low.Height = -1;
            }
        }
    }
}

bool NnPreferences::FindVideoMode(DisplaySettings* Out, int Width, int Height, int Bpp) const
{
    // FUN_004af120 (RET 0x10; this unused): the first device mode matching the non-zero
    // Width / Height and Bpp (Bpp <= 0: Out->color_bpp) lands in Out->width / height.
    Out->width = 0;
    Out->height = 0;
    unsigned int Count = 0;
    DALib::g_Pipeline->GetDisplayModeCount(&Count);
    for (unsigned int Index = 0; Index < Count; ++Index)
    {
        // +0x14 then +0x10 seeded with FUN_005b7010(0).
        FPipelineDisplayMode Mode;
        Mode.Field14 = PixelFormatFromD3D(0);
        Mode.Format = PixelFormatFromD3D(0);
        if (DALib::g_Pipeline->GetDisplayModeEnum(Index, &Mode) != 0)
            continue;
        if (Mode.Format == 1)
            continue;
        if (Width != 0 && Width != Mode.Width)
            continue;
        if (Height != 0 && Height != Mode.Height)
            continue;
        // FUN_005b7030(format)+4; Bpp > 0 is a signed test.
        int const ModeBpp = static_cast<int>(PixelFormatGetDesc(Mode.Format)->Bpp);
        if (Bpp > 0 ? Bpp != ModeBpp : Out->color_bpp != ModeBpp)
            continue;
        // The original accepts only 4:3 modes here (Mode.Width * 3 == Mode.Height * 4). The port
        // accepts every shape: BuildWidescreenModeTable decides which resolutions are listed, and
        // both callers pass an exact width and height from that list.
        Out->width = Mode.Width;
        Out->height = Mode.Height;
        break;
    }
    return Out->width != 0 && Out->height != 0;
}

void NnPreferences::LoadKeyList(char const* Path)
{
    // FUN_004af230
    KeyGroups[0].clear();
    KeyGroups[1].clear();
    KeyGroups[2].clear();
    INI_Reader Reader;
    if (!Reader.open(Path, false))
    {
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: Could not open %s",
              "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_Preferences.cpp", 0x910, Path);
        return;
    }
    int Group = 0; // retail: uninitialised until the first [Group]
    while (Reader.read_header())
    {
        if (Reader.is_header("Group"))
        {
            Group = -1;
            while (Reader.read_value())
            {
                if (Reader.is_value("group_num"))
                    Group = Reader.get_value_int(0);
                else if (Reader.is_value("name"))
                {
                    // Retail stores without a bound: Group is -1 until group_num was read (the
                    // store hits the dword at +0x828 before the array) and a group number above 2
                    // writes past it. The port skips the store when Group is outside the array.
                    int const NameIds = Reader.get_value_int(0);
                    if (Group >= 0 && Group < static_cast<int>(sizeof(GroupNameIds) / sizeof(GroupNameIds[0])))
                        GroupNameIds[Group] = NameIds;
                }
            }
            if (Group == 1)
            {
                // Group 1 opens with a caption row.
                FKeyRow Caption = FKeyRow();
                Caption.Primary.NicknameId = 0;
                Caption.Primary.VirtualKey = -1;
                Caption.Primary.Modifiers = 0;
                Caption.NameIds = 0xc2e;
                Caption.InfoIds = 0xcf7;
                Caption.CommandId = 0;
                Caption.BindingKind = Group;
                Caption.bEditable = 0;
                KeyGroups[1].push_back(Caption);
            }
        }
        if (!Reader.is_header("Key"))
            continue;

        int CommandId = -1;
        while (Reader.read_value())
        {
            if (Reader.is_value("id"))
            {
                char const* const Nickname = Reader.get_value_string();
                if (MsvcrtAtoi(Nickname) == -1)
                {
                    CommandId = -1;
                }
                else
                {
                    FKeyCmd* const Cmd = FindKeyCmdByNickname(Nickname);
                    if (Cmd != nullptr)
                        CommandId = static_cast<int>(Cmd->NicknameId);
                }
            }
            else if (Reader.is_value("name"))
            {
                Reader.get_value_int(0);
            }
        }
        AddKeyRow(CommandId, Group);
    }
    Reader.close();
}

void NnPreferences::AddKeyRow(int CommandId, int Category)
{
    // FUN_004af5c0 (RET 8)
    if (Category < 0 || Category > 3)
        return;
    FKeyRow Row = FKeyRow();
    Row.bEditable = 1;
    int NameIds = -1;
    int InfoIds = -1;
    if (CommandId >= 0)
    {
        unsigned const Id = static_cast<unsigned>(CommandId);
        FKeyBindingLookup Lookup;
        Lookup.NicknameId = 0;
        Lookup.VirtualKey = 0;
        Lookup.Modifiers = 0;
        if (KeyMapFindPrimaryBinding(Id, &Lookup))
        {
            Row.Primary.NicknameId = Lookup.NicknameId;
            Row.Primary.VirtualKey = Lookup.VirtualKey;
            Row.Primary.Modifiers = Lookup.Modifiers;
            FKeyBindingLookup AltLookup;
            AltLookup.NicknameId = 0;
            AltLookup.VirtualKey = 0;
            AltLookup.Modifiers = 0;
            bool const bAlt = KeyMapFindAltBinding(Id, &AltLookup);
            Row.Alt.NicknameId = AltLookup.NicknameId;
            Row.Alt.VirtualKey = AltLookup.VirtualKey;
            Row.Alt.Modifiers = AltLookup.Modifiers;
            Row.BindingKind = bAlt ? kKeyBindingPrimaryAndAlt : kKeyBindingPrimaryOnly;
        }
        else
        {
            Row.Primary.NicknameId = Lookup.NicknameId;
            Row.BindingKind = kKeyBindingNoPrimary;
        }
        if (FindKeyCmdById(Id) != nullptr)
        {
            if (FindKeyCmdById(Id)->IdsName != 0)
            {
                NameIds = static_cast<int>(FindKeyCmdById(Id)->IdsName);
                if (Id == 0x14)
                    Row.bEditable = 0;
            }
            else
            {
                NameIds = -1;
            }
            if (FindKeyCmdById(Id)->IdsInfo != 0)
                InfoIds = static_cast<int>(FindKeyCmdById(Id)->IdsInfo);
            else
                InfoIds = -1;
        }
        Row.CommandId = Id;
    }
    else
    {
        Row.BindingKind = kKeyBindingNone;
        Row.CommandId = 0;
    }
    Row.NameIds = NameIds;
    Row.InfoIds = InfoIds;
    if (Category < 3)
        KeyGroups[Category].push_back(Row);
}

void NnPreferences::FillKeyRows(int First)
{
    // FUN_004af900 (RET 4)
    std::vector<FKeyRow> const Rows = GetCurGroupRows();
    if (static_cast<unsigned>(First) > static_cast<unsigned>(static_cast<int>(Rows.size()) - 13))
        return;
    wchar_t Name[0x100];
    Name[0] = 0;
    for (int Index = 0; Index < 13; ++Index)
    {
        bool const bInRange =
            static_cast<unsigned>(First + Index) < static_cast<unsigned>(GetCurGroupRows().size());
        if (!bInRange)
            continue;
        FKeyRow const& Row = Rows[First + Index];
        NnTextControl* const KeyText = KeyRows[Index];
        NnTextControl* const AltText = KeyAltRows[Index];
        CommandRows[Index]->TextColour = G_NnPaletteCyan;
        KeyBtnRows[Index]->EdgeMask = kWireEdgeRight | kWireEdgeLeft;
        if (Row.bEditable != 0)
        {
            KeyText->TextColour = G_NnPaletteCyan;
            AltText->TextColour = G_NnPaletteCyan;
        }
        else
        {
            KeyText->TextColour = G_NnPaletteGrey;
            AltText->TextColour = G_NnPaletteGrey;
        }
        FKeyBindingLookup Lookup;
        if (Row.BindingKind == kKeyBindingPrimaryOnly)
        {
            Lookup.NicknameId = Row.Primary.NicknameId;
            Lookup.VirtualKey = Row.Primary.VirtualKey;
            Lookup.Modifiers = Row.Primary.Modifiers;
            KeyMapFormatBindingName(&Lookup, Name, 0x100);
            KeyText->SetText(Name);
            AltText->SetText(Row.bEditable != 0 ? L"" : Name); // 0x005c8ce0 is L""
        }
        else if (Row.BindingKind == kKeyBindingPrimaryAndAlt)
        {
            Lookup.NicknameId = Row.Primary.NicknameId;
            Lookup.VirtualKey = Row.Primary.VirtualKey;
            Lookup.Modifiers = Row.Primary.Modifiers;
            KeyMapFormatBindingName(&Lookup, Name, 0x100);
            KeyText->SetText(Name);
            Lookup.NicknameId = Row.Alt.NicknameId;
            Lookup.VirtualKey = Row.Alt.VirtualKey;
            Lookup.Modifiers = Row.Alt.Modifiers;
            KeyMapFormatBindingName(&Lookup, Name, 0x100);
            AltText->SetText(Name);
        }
        else
        {
            KeyText->SetText(L"");
            AltText->SetText(L"");
        }
        if (Row.NameIds > 0)
            SetTextIds(CommandRows[Index], static_cast<unsigned>(Row.NameIds));
        else
            CommandRows[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(L""), 0);
    }
}

void NnPreferences::BeginKeyCapture(int Row, bool bAlt)
{
    // FUN_004afb80 (RET 8)
    std::vector<FKeyRow> const Rows = GetCurGroupRows();
    FKeyRow const& Entry = Rows[Row];
    if (Entry.BindingKind == kKeyBindingNone || Entry.bEditable == 0)
        return;
    bKeyCapture = 1;
    Win3DPushCapture(this);
    CaptureRow = Entry;
    SetTextIds(DialogText[0], IDS_PRESS_NEW_KEY_FOR);
    SetTextIds(DialogText[1], static_cast<unsigned>(Entry.NameIds));
    SetTextIds(DialogButtonText[0], IDS_CLEAR);
    SetTextIds(DialogButtonText[1], IDS_DIALOG_CANCEL);
    SetRowsHidden(true);
    ShowControl(SetKeyFrame);
    ShowControl(DialogText[0]);
    ShowControl(DialogText[1]);
    ShowControl(DialogCancelButton);
    ShowControl(DialogButtonText[1]);
    bool bOverwrite = false;
    if (bAlt)
    {
        bCaptureAlt = 1;
        bOverwrite = Entry.BindingKind == kKeyBindingPrimaryAndAlt;
    }
    else
    {
        bCaptureAlt = 0;
        bOverwrite = Entry.BindingKind != kKeyBindingNoPrimary;
    }
    if (bOverwrite)
    {
        ShowControl(OverwriteButton);
        ShowControl(DialogButtonText[0]);
    }
}

namespace
{
    // FUN_004afd80 (thiscall on the row, RET 8) -- one "option = id[, info, default, slider,
    // byte15[, min, max]]" line; a lone id is a header. With bSeed the matching perf option
    // (FUN_005b3770 by ids) takes float(Default * 0.01) as its value (its vt[0], a no-op in
    // every retail FPerfOption, is not modelled). The value is a percentage only for sliders:
    // for a toggle or the difficulty row (0x57f) it is meaningless, and ApplyPercent (the
    // FUN_004b0370 cascade, same call as the seed) overwrites it through the row's own setter
    // before anything reads it or the file is written. Only rows 0x534 and 0x657 on a device
    // lacking the matching ability keep the seed (their setters return early).
    void ParseOptLine(FPrefOption* Option, INI_Reader& Reader, bool bSeed)
    {
        unsigned const Count = Reader.get_num_parameters();
        Option->Id = Reader.get_value_int(0);
        if (Count > 1)
        {
            Option->InfoIds = Reader.get_value_int(1);
            Option->Default = Reader.get_value_int(2);
            Option->bSlider = static_cast<unsigned char>(Reader.get_value_bool(3));
            Option->bDisabledInGame = static_cast<unsigned char>(Reader.get_value_bool(4));
            if (Count > 5)
            {
                Option->Min = Reader.get_value_int(5);
                Option->Max = Reader.get_value_int(6);
            }
        }
        else
        {
            Option->bHeader = 1;
        }
        if (!bSeed)
            return;
        FPerfOption* const Perf = FindPerfOptionByIds(Option->Id);
        if (Perf == nullptr)
            return;
        Perf->Value = static_cast<float>(Option->Default * 0.01);
    }

    FPrefOption BlankOption()
    {
        FPrefOption Option;
        Option.Id = -1;
        Option.InfoIds = -1;
        Option.Default = -1;
        Option.Min = -1;
        Option.Max = -1;
        Option.bSlider = 0;
        Option.bDisabledInGame = 0;
        Option.bHeader = 0;
        Option.Pad17 = 0;
        return Option;
    }

    // One [Interface] / [Audio] / [Video] section: its options, then blank rows up to 15 when
    // it had 14 or fewer.
    void ReadOptSection(INI_Reader& Reader, std::vector<FPrefOption>& Options, bool bSeed)
    {
        int Count = 0;
        while (Reader.read_value())
        {
            if (!Reader.is_value("option"))
                continue;
            FPrefOption Option = BlankOption();
            ParseOptLine(&Option, Reader, bSeed);
            ++Count;
            Options.push_back(Option);
        }
        if (Count > 14)
            return;
        for (int Pad = 15 - Count; Pad != 0; --Pad)
            Options.push_back(BlankOption());
    }
}

bool NnPreferences::LoadOptList(char const* Path)
{
    // FUN_004afe30 (RET 4). The vectors are appended to, never cleared.
    INI_Reader Reader;
    bool const bOpened = Reader.open(Path, false);
    if (!bOpened)
    {
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: Could not open %s",
              "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_Preferences.cpp", 0x9f5, Path);
        return bOpened;
    }
    while (Reader.read_header())
    {
        if (Reader.is_header("Interface"))
            ReadOptSection(Reader, OptionsA, bSeedMode != 0);
        if (Reader.is_header("Audio"))
            ReadOptSection(Reader, OptionsB, bSeedMode != 0);
        if (Reader.is_header("Video"))
            ReadOptSection(Reader, OptionsC, bSeedMode != 0);
    }
    Reader.close();
    if (bSeedMode != 0)
        ApplyChangedPerfOptions();
    return bOpened;
}

void NnPreferences::TakeSnapshot()
{
    // FUN_004b0530: the current value of each of the 14 rows (headers -1, sliders their scroll
    // value, toggles 0/1), then the three preview sounds stop. The row copy is a local that is
    // only overwritten on pages 1..3 -- retail seeds it once (Id -1, bytes 0).
    if (bSeedMode != 0)
        return;
    FPrefOption Row = BlankOption();
    for (int Index = 0; Index < 14; ++Index)
    {
        if (CurPage == kPrefPageInterface)
            Row = OptionsA[Index];
        else if (CurPage == kPrefPageVideo)
            Row = OptionsC[Index];
        else if (CurPage == kPrefPageAudio)
            Row = OptionsB[Index];
        if (Row.bHeader != 0)
        {
            Snapshot[Index] = -1.0f;
        }
        else if (Row.bSlider != 0)
        {
            UiScroll* const Scroll = Row.Id == 0x536 ? VideoModeCycle : OptScroll[Index];
            unsigned const Value = static_cast<unsigned>(Scroll->SetProperty(kScrollPropGetValue, 0, 0));
            Snapshot[Index] = static_cast<float>(static_cast<long long>(Value));
        }
        else
        {
            unsigned Value = 0;
            OptToggle[Index]->SetProperty(kTogglePropGetState, reinterpret_cast<uintptr_t>(&Value), 0);
            int bOn = 1;
            if (static_cast<double>(static_cast<long long>(Value)) < 0.999)
                bOn = 0;
            Snapshot[Index] = static_cast<float>(bOn);
        }
    }
    StopUiSoundSlot(kUiSoundVoiceTest);
    StopUiSoundSlot(kUiSoundEffectsTest);
    StopUiSoundSlot(kUiSoundMusicTest);
}

void NnPreferences::ShowConfirmDialog(bool bShow)
{
    // FUN_004b2540 (RET 4)
    if (bCreating != 0)
        return;
    bConfirmMode = static_cast<unsigned char>(bShow);
    if (!bShow)
    {
        HideControl(DialogText[0]);
        HideControl(DialogText[1]);
        HideControl(DialogText[2]);
        HideControl(DialogButtonText[0]);
        HideControl(DialogButtonText[1]);
        HideControl(OverwriteButton);
        HideControl(DialogCancelButton);
        HideControl(SetKeyFrame);
        SetRowsHidden(false);
        return;
    }
    // The original compares the width and the 32-bit flag; the port compares the height too.
    if (CurWidth != SelWidth || CurHeight != SelHeight || bCur32 != bSel32)
    {
        if (TryApplyVideoMode(SelWidth, SelHeight, bSel32))
        {
            bVideoConfirm = 1;
            wchar_t Text[0x40];
            GetIdsStringWWithRawFallback(IDS_REVERTING_IN, Text, 0x40);
            DialogText[1]->SetText(Text);
            HideControl(CreditsText);
        }
        else
        {
            RefreshRows(0x536);
        }
    }
    wchar_t Question[0x40];
    GetIdsStringWWithRawFallback(IDS_CONFIRM_KEEP_SETTINGS, Question, 0x40);
    DialogText[0]->SetText(Question);
    ShowKeyDialog();
    SetTextIds(DialogButtonText[0], IDS_YES);
    SetTextIds(DialogButtonText[1], IDS_NO);
}

void NnPreferences::CancelChanges()
{
    // FUN_004b2700
    if (CurPage == kPrefPageKeyMap)
    {
        char const* const UserPath = EnsureUserKeyMapPath();
        char const* const DefaultPath = GetKeyMapIniRelPath();
        if (LoadUserKeyMapIni(UserPath) < 1)
            LoadUserKeyMapIni(DefaultPath);
        LoadKeyList(kKeyListPath);
        FillKeyRows(static_cast<int>(KeyScroll->SetProperty(kScrollPropGetValue, 0, 0)));
    }
    else
    {
        if (bVideoConfirm != 0)
        {
            TryApplyVideoMode(CurWidth, CurHeight, bCur32);
            bSel32 = bCur32;
            bVideoConfirm = 0;
            SelWidth = CurWidth;
            SelHeight = CurHeight;
            RefreshRows(0x536);
        }
        Revert(true);
    }
    bDirty = 0;
    CancelText->TextColour = G_NnPaletteGrey;
    CancelButton->bUseColour = 1;
    CancelButton->ButtonState = static_cast<unsigned char>(CancelButton->ButtonState & ~kWireButtonEnabled);
    ShowConfirmDialog(false);
    LeaveCurrentPage(); // table 0x004b28c8
    if (bDirty == 0)
        GotoRequestedPage();
}

namespace
{
    // The perf-option write every setter here inlines: +0x10 = Value, vt[0](Value) (a no-op for
    // every retail option, not modelled -- see FPerfOption), then when +0x14 differs from +0x10
    // (equal skips, unordered applies) +0x14 = +0x10 and vt[1].
    void SetPerfOptionValue(FPerfOption* Option, float Value)
    {
        Option->Value = Value;
        if (Option->Applied == Option->Value)
            return;
        Option->Applied = Option->Value;
        if (Option->Apply != nullptr)
            Option->Apply(Option->Value);
    }

    char const kOptListPath[] = "../Data/interface/optlist.ini"; // 0x005d4a28

    // The widget the "OptToggleText[Row]" slot resolves to: retail indexes +0x61c + Row * 4
    // without a range check, so the Row -1 its seed / defaults / preset callers pass lands on
    // +0x618, the last toggle button (0x004b1df5).
    WinControl* ToggleTextSlot(NnPreferences* Self, int Row)
    {
        if (Row >= 0)
            return Self->OptToggleText[Row];
        return Self->OptToggle[14 + Row];
    }
}

void NnPreferences::ApplyPercent(int Percent)
{
    // FUN_004b0370 (RET 4): every row with a default (+0x08 != -1) of the three sections, in
    // the order +0x504, +0x524, +0x544, gets it -- sliders through FUN_004b1450, toggles through
    // FUN_004b1d20, both with row -1. The size is re-read every pass.
    for (unsigned Index = 0; Index < OptionsA.size(); ++Index)
    {
        FPrefOption const Entry = OptionsA[Index];
        if (Entry.Default == -1)
            continue;
        if (Entry.bSlider != 0)
            SetSliderOption(Entry.Id, Entry.Default, -1);
        else
            SetToggleOption(Entry.Id, Entry.Default, -1);
    }
    for (unsigned Index = 0; Index < OptionsB.size(); ++Index)
    {
        FPrefOption const Entry = OptionsB[Index];
        if (Entry.Default == -1)
            continue;
        if (Entry.bSlider != 0)
            SetSliderOption(Entry.Id, Entry.Default, -1);
        else
            SetToggleOption(Entry.Id, Entry.Default, -1);
    }
    for (unsigned Index = 0; Index < OptionsC.size(); ++Index)
    {
        FPrefOption const Entry = OptionsC[Index];
        if (Entry.Default == -1)
            continue;
        if (Entry.bSlider != 0)
            SetSliderOption(Entry.Id, Entry.Default, -1);
        else
            SetToggleOption(Entry.Id, Entry.Default, -1);
    }

    // No null tests on the two perf options below.
    if (Percent == -1)
        Percent = static_cast<int>(static_cast<double>(FindPerfOption("default_graphics")->Applied) * 100.0);
    SetSliderOption(0x767, Percent, -1);

    SetPerfOptionValue(FindPerfOption("advanced_graphics"), 0.0f);
}

bool NnPreferences::SeedGraphicsDefaults()
{
    // FUN_004a9380 (cdecl): a bare NN_Preferences (no Create) in seed mode (+0x32e) reads
    // optlist.ini, which stores every option's default; then the machine score (FUN_004a92a0).
    NnPreferences* const Dialog = new NnPreferences();
    Dialog->bSeedMode = 1;
    Dialog->LoadOptList(kOptListPath);
    float const Score = ProbeMachineGraphicsLevel();

    // Only "less" returns (unordered goes on). Retail leaks the dialog on this path.
    if (Score < 0.0f)
        return false;

    FPerfOption* const Default = FindPerfOption("default_graphics");
    if (Default != nullptr)
        SetPerfOptionValue(Default, Score);
    FPerfOption* const General = FindPerfOption("general_graphics");
    if (General != nullptr)
        SetPerfOptionValue(General, Score);
    FPerfOption* const Advanced = FindPerfOption("advanced_graphics");
    if (Advanced != nullptr)
        SetPerfOptionValue(Advanced, 0.0f);

    Dialog->ApplyPercent(static_cast<int>(static_cast<double>(Score) * 100.0));
    delete Dialog;
    return true;
}

void NnPreferences::SetSliderOption(int Id, int Value, int Row)
{
    // FUN_004b1450 (RET 0xc)
    if (Id == 0x534 || Id == 0x657)
    {
        // Gamma (ability 1) and environment maps (ability 8) need the device; without it the call
        // ends here, with no dirty update.
        unsigned long Ability = 0;
        DALib::g_Pipeline->QueryDeviceAbility(Id == 0x534 ? 1u : 8u, &Ability);
        if (Ability == 0)
            return;
    }

    FPerfOption* const Option = FindPerfOptionByIds(Id);
    if (Option != nullptr && Id != 0x57f)
    {
        float const Scaled = static_cast<float>(static_cast<double>(Value) * 0.01);
        SetPerfOptionValue(Option, Scaled);
        // The paired options follow (no null tests): sfx -> 0x583, music -> 0x584, asteroids ->
        // 0x57d and 0x5ca.
        if (Id == 0x538)
        {
            SetPerfOptionValue(FindPerfOptionByIds(IDS_INTERFACE_VOLUME), Scaled);
        }
        else if (Id == 0x539)
        {
            SetPerfOptionValue(FindPerfOptionByIds(IDS_AMBIANCE_VOLUME), Scaled);
        }
        else if (Id == 0x57c)
        {
            SetPerfOptionValue(FindPerfOptionByIds(IDS_NEBULA_DETAIL), Scaled);
            SetPerfOptionValue(FindPerfOptionByIds(IDS_SUN_EFFECTS), Scaled);
        }
    }

    wchar_t Text[0x40];
    if (Id == 0x581)
    {
        if (Row >= 0)
            PlayUiSoundSlotFlag1(0x1e);
    }
    else if (Id > 0x581)
    {
        if (Id == 0x687)
        {
            // max_submitted_sounds shows its count.
            swprintf(Text, 0x40, L"%d", Value); // 0x005d0ec4
            if (Row >= 0)
                SmallText[Row]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
        }
        else if (Id == 0x767)
        {
            // The graphics preset drives every video row that has a range.
            for (unsigned Index = 0; Index < OptionsC.size(); ++Index)
            {
                FPrefOption const Entry = OptionsC[Index];
                if (Entry.Min == -1 || Entry.Id == 0x767)
                    continue;
                if (Entry.bSlider != 0)
                {
                    if (Value <= Entry.Min)
                    {
                        SetSliderOption(Entry.Id, 0, -1);
                    }
                    else if (Value >= Entry.Max)
                    {
                        SetSliderOption(Entry.Id, 100, -1);
                    }
                    else
                    {
                        double const Scale = 100.0 / static_cast<double>(Entry.Max - Entry.Min);
                        SetSliderOption(Entry.Id,
                                        static_cast<int>(Scale * static_cast<double>(Value - Entry.Min)),
                                        -1);
                    }
                }
                else
                {
                    SetToggleOption(Entry.Id, (Value >= Entry.Min && Value <= Entry.Max) ? 1 : 0, -1);
                }
            }
            // general_graphics follows the preset (no null test).
            SetPerfOptionValue(FindPerfOption("general_graphics"),
                               static_cast<float>(static_cast<double>(Value) * 0.01));
            if (bSeedMode != 0)
            {
                RefreshRows(0x767);
            }
            else
            {
                bApplyingPreset = 1;
                RefreshRows(-1);
                bApplyingPreset = 0;
            }
        }
        else if (Id == 0x583)
        {
            if (Row >= 0)
                PlayUiSoundSlotFlag1(0x21);
        }
        else if (Id == 0x584)
        {
            if (Row >= 0)
                PlayUiSoundSlotFlag1(0x22);
        }
    }
    else
    {
        // Jump table 0x004b1b80 / 0x004b1b98 over 0x534..0x57f.
        switch (Id)
        {
        case 0x534:
        {
            // Gamma.
            swprintf(Text, 0x40, L"%3.2f", static_cast<double>(Value) * static_cast<double>(0.01f));
            if (Row >= 0)
                SmallText[Row]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
            break;
        }
        case 0x536:
        {
            // The video mode cycle; a negative value ends the call (no dirty update).
            if (Value < 0)
                return;
            int Match = 0;
            for (int Mode = 0; Mode < kPrefVideoModeCount; ++Mode)
            {
                if (CycleIndex[Mode] == Value)
                    Match = Mode;
            }
            FPrefVideoMode const Found = Modes[Match];
            SelWidth = Found.Width;
            SelHeight = Found.Height;
            swprintf(Text, 0x40, L"%d x %d", Found.Width, Found.Height); // 0x005d5190
            if (bBigVram != 0)
            {
                bSel32 = static_cast<unsigned char>(Found.Bpp == 32);
                // Retail formats the buffer into itself (0x004b1851); the port copies it first.
                wchar_t Size[0x40];
                wcscpy(Size, Text);
                swprintf(Text, 0x40, bSel32 != 0 ? L"%ls x 32" : L"%ls x 16", Size); // 0x005d5180 / 5170
            }
            if (Row >= 0)
            {
                VideoModeText->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
                RefreshRows(0x57e);
            }
            break;
        }
        case 0x538:
            if (Row >= 0)
                PlayUiSoundSlotFlag1(0x1f);
            break;
        case 0x539:
        {
            // The music preview plays only when no background music is bound.
            if (Row >= 0)
            {
                ISoundSource* Source = nullptr;
                if (!BindClientBackgroundMusic(&Source)) // FUN_00428ba0
                    PlayUiSoundSlotFlag1(0x20);
                else
                    Source->Release(); // vt+8
            }
            break;
        }
        case 0x57f:
        {
            // DIFFICULTY_SCALE = Value * 0.5, only when it differs from the shared slot 6
            // (FUN_005b3510); then the server hears of it. The option is not null-tested.
            float const Scale = static_cast<float>(static_cast<double>(Value) * 0.5);
            if (GetPerfOptionSlot(kPerfSlotDifficultyScale) != Scale)
            {
                SetPerfOptionValue(Option, Scale);
                unsigned const Connection = GetPlayerConnectionId();
                if (G_Server != nullptr && Connection != 0)
                    G_Server->ReqDifficultyScale(Scale, Connection); // slot 87 (+0x15c)
            }
            if (Row >= 0)
            {
                // Deviation: retail leaves the buffer as it was for a value outside 0..3; the
                // port blanks it.
                Text[0] = 0;
                if (static_cast<unsigned>(Value) <= 3)
                    GetIdsStringWWithRawFallback(0x702u + static_cast<unsigned>(Value), Text, 0x40);
                SmallText[Row]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
            }
            break;
        }
        default:
            break;
        }
    }

    UpdateDirty(-1, -1.0f);
}

bool NnPreferences::TryApplyVideoMode(int Width, int Height, unsigned char b32)
{
    // FUN_004b1c00 (RET 8): the first 0x28 bytes of DAT_00679bc0 on the stack. The original takes
    // the width and the 32-bit flag and switches to the listed mode of that width; the port also
    // takes the height, since its list can hold two modes of one width.
    DisplaySettings Mode;
    memcpy(&Mode, &g_display, 0x28);
    CurWidth = Mode.width;
    CurHeight = Mode.height;
    bCur32 = static_cast<unsigned char>(Mode.color_bpp == 32);
    int const Bpp = b32 != 0 ? 32 : 16;
    Mode.width = 0;
    Mode.height = 0;
    Mode.color_bpp = Bpp;
    for (int Index = 0; Index < kPrefVideoModeCount; ++Index)
    {
        if (bModeAvail[Index] == 0)
            continue;
        if (Modes[Index].Width != Width || Modes[Index].Height != Height || Modes[Index].Bpp != Bpp)
            continue;
        FindVideoMode(&Mode, Modes[Index].Width, Modes[Index].Height, -1);
        if (bInGame == 0)
            ResetGameflowRoomLetterbox(); // FUN_00558d60(Width, Height) reads neither
    }
    if (Mode.width == 0 || Mode.height == 0)
        return false;
    SetRenderModeWithFallback(g_client.window, &Mode); // FUN_00424ce0(DAT_0067eca0, &Mode)
    ConfirmCountdown = 10.0;
    return true;
}

void NnPreferences::SetToggleOption(int Id, int Value, int Row)
{
    // FUN_004b1d20 (RET 0xc)
    if (Id == 0x534 || Id == 0x657)
    {
        unsigned long Ability = 0;
        DALib::g_Pipeline->QueryDeviceAbility(Id == 0x534 ? 1u : 8u, &Ability);
        if (Ability == 0)
            return;
    }

    // Only "greater than 0.999" is on.
    int const bOn = static_cast<double>(Value) > 0.999 ? 1 : 0;
    FPerfOption* const Option = FindPerfOptionByIds(Id);
    if (Option != nullptr)
    {
        SetPerfOptionValue(Option, static_cast<float>(bOn));
        if (bSeedMode == 0)
        {
            wchar_t Text[0x40];
            GetIdsStringWWithRawFallback(bOn != 0 ? 0x65fu : 0x67au, Text, 0x40);
            ToggleTextSlot(this, Row)->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
        }
    }

    if (Id == 0x57e)
    {
        // 0x004b1e53: "apply video mode" -- ask to keep it, or redraw the rows.
        if (TryApplyVideoMode(SelWidth, SelHeight, bSel32))
        {
            bVideoConfirm = 1;
            wchar_t Text[0x40];
            GetIdsStringWWithRawFallback(IDS_CONFIRM_KEEP_SETTINGS, Text, 0x40);
            DialogText[0]->SetText(Text);
            GetIdsStringWWithRawFallback(IDS_REVERTING_IN, Text, 0x40);
            DialogText[1]->SetText(Text);
            ShowKeyDialog();
            for (int Index = 0; Index < 14; ++Index)
                OptText[Index]->SetProperty(kTextPropClickable, 0, 0);
        }
        else
        {
            RefreshRows(-1);
        }
    }

    UpdateDirty(Id, static_cast<float>(bOn));
}

void NnPreferences::UpdateDirty(int Id, float Value)
{
    // FUN_004b1f30 (RET 8): a pending video mode, or any row that no longer matches its
    // snapshot, makes the page dirty.
    if (bSeedMode != 0)
        return;
    // The original compares the width and the 32-bit flag; the port compares the height too.
    bool bFound = CurWidth != SelWidth || CurHeight != SelHeight || bCur32 != bSel32;
    // The row copy: Id -1 and the three bytes 0 before the loop, overwritten only on pages 1..3.
    FPrefOption Row = BlankOption();
    for (int Index = 0; Index < 14 && !bFound; ++Index)
    {
        if (CurPage == kPrefPageInterface)
            Row = OptionsA[Index];
        else if (CurPage == kPrefPageVideo)
            Row = OptionsC[Index];
        else if (CurPage == kPrefPageAudio)
            Row = OptionsB[Index];
        if (Row.bHeader != 0)
            continue;
        if (Row.bSlider != 0)
        {
            if (Row.Id == 0x536)
                continue;
            // The scroll value is widened as an unsigned qword before ftol.
            unsigned const ScrollValue = static_cast<unsigned>(OptScroll[Index]->SetProperty(kScrollPropGetValue, 0, 0));
            if (static_cast<int>(Snapshot[Index]) != static_cast<int>(static_cast<long long>(ScrollValue)))
                bFound = true;
            continue;
        }
        // Toggles count only while visible.
        if ((OptToggle[Index]->Flags & kWin3DVisible) == 0)
            continue;
        if (Row.Id == Id)
        {
            // Retail: equal marks it, the reverse of the other toggles (0x004b204d: TEST AH,0x44;
            // JP skips on unequal or unordered).
            if (Snapshot[Index] == Value)
                bFound = true;
            continue;
        }
        unsigned State = 0;
        OptToggle[Index]->SetProperty(kTogglePropGetState, reinterpret_cast<uintptr_t>(&State), 0);
        int const bOn = static_cast<double>(static_cast<long long>(State)) > 0.999 ? 1 : 0;
        if (static_cast<float>(bOn) != Snapshot[Index])
            bFound = true;
    }

    bDirty = static_cast<unsigned char>(bFound);
    CancelText->TextColour = bFound ? G_NnPaletteCyan : G_NnPaletteGrey;
    CancelButton->bUseColour = static_cast<unsigned char>(!bFound);
    CancelButton->ButtonState =
        static_cast<unsigned char>((CancelButton->ButtonState & ~kWireButtonEnabled) | (bFound ? kWireButtonEnabled : 0));
}

namespace
{
    // FUN_004b2130's two inlined record blocks (0x004b21d7, 0x004b2338).
    void ShowRowTipRecord(int InfoIds)
    {
        FToolTipHoverInfo Record; // dtor FUN_00444ee0
        Record.Reset();
        Record.Ids = InfoIds;
        Record.IdsAlt = InfoIds;
        NnRolloverShowHoverAtGlobal(&Record, 0.0f, 0.2f); // 0x3e4ccccd
    }
}

void NnPreferences::ShowRowTip(int Row)
{
    // FUN_004b2130 (RET 4): the row's info ids in the rollover.
    if (CurPage == kPrefPageKeyMap)
    {
        int const First = static_cast<int>(KeyScroll->SetProperty(kScrollPropGetValue, 0, 0));
        // Deviation: retail reads an uninitialised local for a group outside 0..2 (0x004b21cb);
        // SelectGroup only ever stores 0..2.
        int InfoIds = 0;
        switch (CurGroup)
        {
        case 0: InfoIds = KeyGroups[0][First + Row].InfoIds; break;
        case 1: InfoIds = KeyGroups[1][First + Row].InfoIds; break;
        case 2: InfoIds = KeyGroups[2][First + Row].InfoIds; break;
        default: break;
        }
        if (InfoIds > 0)
            ShowRowTipRecord(InfoIds);
        return;
    }
    FPrefOption Entry;
    if (CurPage == kPrefPageInterface)
        Entry = OptionsA[Row];
    else if (CurPage == kPrefPageVideo)
        Entry = OptionsC[Row];
    else if (CurPage == kPrefPageAudio)
        Entry = OptionsB[Row];
    else
        return;
    if (Entry.InfoIds <= 0 || bKeyCapture != 0 || bVideoConfirm != 0)
        return;
    ShowRowTipRecord(Entry.InfoIds);
}

void NnPreferences::ProbeModes(int)
{
    // FUN_004b2440 (RET 4; the argument is not read).
    DisplaySettings Mode;
    memcpy(&Mode, &g_display, 0x28);
    Mode.width = 0;
    Mode.height = 0;
    unsigned long VideoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(3, &VideoMemory);
    VideoMemory >>= 20;
    bBigVram = static_cast<unsigned char>(VideoMemory >= 0x11);
    ModeCount = 0;
    for (int Index = 0; Index < kPrefVideoModeCount; ++Index)
    {
        CycleIndex[Index] = -1;
        bModeAvail[Index] = static_cast<unsigned char>(
            FindVideoMode(&Mode, Modes[Index].Width, Modes[Index].Height, Modes[Index].Bpp));
        if (bModeAvail[Index] == 0)
            continue;
        // 32-bit modes need more than 16 MB of video memory.
        if (bBigVram == 0 && Modes[Index].Bpp != 16)
        {
            bModeAvail[Index] = 0;
            continue;
        }
        CycleIndex[Index] = ModeCount;
        ++ModeCount;
    }
}

void NnPreferences::Revert(bool bApply)
{
    // FUN_004b06a0 (RET 4): every row that moved away from its snapshot goes back; with bApply
    // the widgets follow and the row index is passed on.
    if (bSeedMode != 0)
        return;
    FPrefOption Row = BlankOption();
    for (int Index = 0; Index < 14; ++Index)
    {
        if (CurPage == kPrefPageInterface)
            Row = OptionsA[Index];
        else if (CurPage == kPrefPageVideo)
            Row = OptionsC[Index];
        else if (CurPage == kPrefPageAudio)
            Row = OptionsB[Index];
        if (Row.bHeader != 0)
            continue;
        if (Row.bSlider != 0)
        {
            if (Row.Id == 0x536)
            {
                // Back to the current video mode, every matching entry. The original matches the
                // width and the 32-bit flag; the port matches the height too.
                if (CurWidth == SelWidth && CurHeight == SelHeight && bCur32 == bSel32)
                    continue;
                for (int Mode = 0; Mode < kPrefVideoModeCount; ++Mode)
                {
                    if (bModeAvail[Mode] == 0 || Modes[Mode].Width != CurWidth ||
                        Modes[Mode].Height != CurHeight)
                        continue;
                    if (static_cast<int>(bCur32) != (Modes[Mode].Bpp == 32 ? 1 : 0))
                        continue;
                    if (bApply)
                    {
                        VideoModeCycle->SetProperty(kScrollPropSetValue, static_cast<uintptr_t>(CycleIndex[Mode]), 0);
                        SetSliderOption(0x536, CycleIndex[Mode], Index);
                    }
                    else
                    {
                        SetSliderOption(0x536, CycleIndex[Mode], -1);
                    }
                }
                continue;
            }
            // The scroll value is widened as a qword; equal skips.
            unsigned const ScrollValue = static_cast<unsigned>(OptScroll[Index]->SetProperty(kScrollPropGetValue, 0, 0));
            if (static_cast<double>(static_cast<long long>(ScrollValue)) == static_cast<double>(Snapshot[Index]))
                continue;
            int const Restored = static_cast<int>(Snapshot[Index]);
            if (bApply)
            {
                OptScroll[Index]->SetProperty(kScrollPropSetValue, static_cast<uintptr_t>(Restored), 0);
                SetSliderOption(Row.Id, Restored, Index);
            }
            else
            {
                SetSliderOption(Row.Id, Restored, -1);
            }
            continue;
        }
        // Toggles only while their text is visible.
        if ((OptToggleText[Index]->Flags & kWin3DVisible) == 0)
            continue;
        // "Less than 0.999" (and unordered) is off; the button and the option get the opposite.
        int const bOn = static_cast<double>(Snapshot[Index]) >= 0.999 ? 1 : 0;
        int const State = bOn == 0 ? 1 : 0;
        OptToggle[Index]->SetProperty(kTogglePropSetState, static_cast<uintptr_t>(State), 0);
        SetToggleOption(Row.Id, State, bApply ? Index : -1);
    }
    StopUiSoundSlot(kUiSoundVoiceTest);
    StopUiSoundSlot(kUiSoundEffectsTest);
    StopUiSoundSlot(kUiSoundMusicTest);
}

namespace
{
    // The colour / state block RefreshRows writes per row (0x004b0bae greyed, 0x004b0c58 live).
    void SetOptionRowGreyed(NnPreferences* Self, int Index, bool bGreyed)
    {
        unsigned long const Colour = bGreyed ? G_NnPaletteGrey : G_NnPaletteCyan;
        Self->OptText[Index]->TextColour = Colour;
        Self->SmallButtonText[Index]->TextColour = Colour;
        WireButtonControl* const Small = Self->SmallButton[Index];
        if (bGreyed)
        {
            Small->bUseColour = 1;
            Small->ButtonState = static_cast<unsigned char>(Small->ButtonState & ~kWireButtonEnabled);
        }
        else
        {
            Small->bUseColour = 0;
            Small->ButtonState = static_cast<unsigned char>(Small->ButtonState | kWireButtonEnabled);
        }
        Self->OptToggleText[Index]->TextColour = Colour;
        NnButtonControl* const Toggle = Self->OptToggle[Index];
        if (bGreyed)
        {
            Toggle->bUseColour = 1;
            Toggle->ButtonBits2 = static_cast<unsigned char>(Toggle->ButtonBits2 & ~kButtonEnabled);
        }
        else
        {
            Toggle->bUseColour = 0;
            Toggle->ButtonBits2 = static_cast<unsigned char>(Toggle->ButtonBits2 | kButtonEnabled);
        }
        Self->ScrollTextLeft[Index]->TextColour = Colour;
        Self->ScrollTextRight[Index]->TextColour = Colour;
        Self->SmallText[Index]->TextColour = Colour;
        Self->OptScroll[Index]->SetCustomColorField(bGreyed); // +0x32d
        Self->OptScroll[Index]->SetActiveField(!bGreyed);     // +0x32c
    }
}

void NnPreferences::RefreshRows(int Id)
{
    // FUN_004b0920 (RET 4): lay the 14 rows of the current page out from its section; Id -1 does
    // every row, anything else only the row(s) with that option id.
    if (bSeedMode == 0)
    {
        // Row 0's slider and caption back to their defaults (the preset row changes them below).
        OptScroll[0]->SetSize(NnFloatBits(0x3e75c28f), NnFloatBits(0x3c656042));
        SetPosition3(OptScroll[0], 0.0f, 0.0f, 0.0f);
        OptText[0]->SetFontByName("SubHeader");
        OptText[0]->SetWidth(NnFloatBits(0x3e5c28f6));
    }

    FPrefOption Row = BlankOption();
    for (int Index = 0; Index < 14; ++Index)
    {
        bool bDisabled = false;
        if (bSeedMode == 0)
            OptToggle[Index]->ButtonBits2 = static_cast<unsigned char>(OptToggle[Index]->ButtonBits2 | kButtonEnabled);
        // Only the id and the three bytes are reset; pages 1..3 copy the row.
        Row.Id = -1;
        Row.bSlider = 0;
        Row.bDisabledInGame = 0;
        Row.bHeader = 0;
        if (CurPage == kPrefPageInterface || CurPage == kPrefPageVideo || CurPage == kPrefPageAudio)
        {
            if (CurPage == kPrefPageInterface)
                Row = OptionsA[Index];
            else if (CurPage == kPrefPageVideo)
                Row = OptionsC[Index];
            else
                Row = OptionsB[Index];
            if (Row.Id == 0x534 || Row.Id == 0x657)
            {
                unsigned long Ability = 0;
                DALib::g_Pipeline->QueryDeviceAbility(Row.Id == 0x534 ? 1u : 8u, &Ability);
                bDisabled = Ability == 0;
            }
            else if (Row.Id == 0x67f)
            {
                // Dithering is pointless in 32-bit colour (DAT_00679bc0 +0x10).
                bDisabled = g_display.color_bpp == 32;
            }
            else if (Row.Id == 0x57f)
            {
                bDisabled = !SinglePlayer();
            }
        }
        int const RowId = Row.Id;
        if (Id != -1 && Id != RowId)
            continue;

        OptScroll[Index]->SetProperty(kScrollPropSetRange, 0, 100);
        HideControl(OptToggle[Index]);
        HideControl(OptTitleText[Index]);
        HideControl(OptScroll[Index]);
        HideControl(SmallText[Index]);
        HideControl(ScrollTextLeft[Index]);
        HideControl(ScrollTextRight[Index]);
        HideControl(SmallButton[Index]);
        HideControl(SmallButtonText[Index]);
        HideControl(OptToggleText[Index]);
        if (RowId == -1)
        {
            HideControl(OptText[Index]);
            continue;
        }

        wchar_t Text[0x40];
        if (Row.bHeader != 0)
        {
            // A header row is its title only.
            HideControl(OptText[Index]);
            GetIdsStringWWithRawFallback(static_cast<unsigned>(RowId), Text, 0x40);
            OptTitleText[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
            ShowControl(OptTitleText[Index]);
            continue;
        }
        if (bDisabled)
            continue;

        // "Not in game" rows (bDisabledInGame) are greyed while the window is open in game.
        SetOptionRowGreyed(this, Index, Row.bDisabledInGame != 0 && bInGame != 0);
        ShowControl(OptText[Index]);
        GetIdsStringWWithRawFallback(static_cast<unsigned>(RowId), Text, 0x40);
        OptText[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);

        FPerfOption* const Option = FindPerfOptionByIds(RowId);
        if (Option != nullptr)
        {
            if (Row.bSlider != 0)
            {
                OptScroll[Index]->SetProperty(
                    0x38, static_cast<uintptr_t>(static_cast<int>(static_cast<double>(Option->Applied) * 100.0)), 0);
                ShowControl(OptScroll[Index]);
            }
            else
            {
                // Only "greater than 0.999" is on.
                int const bOn = static_cast<double>(Option->Applied) > 0.999 ? 1 : 0;
                OptToggle[Index]->SetProperty(kTogglePropSetState, static_cast<uintptr_t>(bOn), 0);
                ShowControl(OptToggle[Index]);
                GetIdsStringWWithRawFallback(bOn != 0 ? 0x65fu : 0x67au, Text, 0x40);
                OptToggleText[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
                ShowControl(OptToggleText[Index]);
            }
        }

        switch (RowId)
        {
        case 0x534:
        {
            // Gamma.
            if (Option == nullptr)
                break;
            wchar_t Value[0x40];
            swprintf(Value, 0x40, L"%3.2f", static_cast<double>(Option->Applied)); // 0x005d5164
            SmallText[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Value), 0);
            ShowControl(SmallText[Index]);
            break;
        }
        case 0x536:
        {
            // The video mode cycle moves to this row.
            float const Y = static_cast<float>(static_cast<double>(-Index) * static_cast<double>(NnFloatBits(0x3d0f5c29)));
            SetPosition3(VideoModeCycle, 0.0f, Y, 0.0f);
            float const Y2 = Y + Y;
            SetPosition3(VideoBox, 0.0f, Y2, 0.0f);
            SetPosition3(VideoBox2, 0.0f, Y2, 0.0f);
            SetPosition3(VideoModeText, 0.0f, Y, 0.0f);
            VideoModeCycle->SetProperty(kScrollPropSetRange, 0, static_cast<uintptr_t>(ModeCount - 1));

            // The current display mode's entry (the last match wins). The original matches the
            // width and the colour depth; the port matches the height too.
            wchar_t ModeText[0x40];
            bool bFound = false;
            for (int Mode = 0; Mode < kPrefVideoModeCount; ++Mode)
            {
                if (bModeAvail[Mode] == 0)
                    continue;
                if (g_display.width != Modes[Mode].Width || g_display.height != Modes[Mode].Height ||
                    g_display.color_bpp != Modes[Mode].Bpp)
                    continue;
                CurWidth = Modes[Mode].Width;
                CurHeight = Modes[Mode].Height;
                SelWidth = Modes[Mode].Width;
                SelHeight = Modes[Mode].Height;
                bSel32 = static_cast<unsigned char>(Modes[Mode].Bpp == 32);
                swprintf(ModeText, 0x40, L"%d x %d", Modes[Mode].Width, Modes[Mode].Height); // 0x005d5190
                VideoModeCycle->SetProperty(kScrollPropSetValue, static_cast<uintptr_t>(CycleIndex[Mode]), 0);
                bFound = true;
            }
            if (!bFound)
            {
                // None: the display's own size, cycle at 0.
                CurWidth = g_display.width;
                CurHeight = g_display.height;
                SelWidth = g_display.width;
                SelHeight = g_display.height;
                bSel32 = static_cast<unsigned char>(g_display.color_bpp == 32);
                swprintf(ModeText, 0x40, L"%d x %d", g_display.width, g_display.height);
                VideoModeCycle->SetProperty(kScrollPropSetValue, 0, 0);
            }
            if (bBigVram != 0)
            {
                // Retail formats the buffer into itself (0x004b1113); the port copies it first.
                wchar_t Size[0x40];
                wcscpy(Size, ModeText);
                swprintf(ModeText, 0x40, bSel32 != 0 ? L"%ls x 32" : L"%ls x 16", Size);
            }
            VideoModeText->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(ModeText), 0);
            ShowControl(VideoModeCycle);
            ShowControl(VideoBox);
            ShowControl(VideoBox2);
            ShowControl(VideoModeText);
            break;
        }
        case 0x57e:
        {
            // The "apply" button, live while a different mode is selected.
            ShowControl(SmallButton[Index]);
            ShowControl(SmallButtonText[Index]);
            GetIdsStringWWithRawFallback(IDS_APPLY, Text, 0x40);
            SmallButtonText[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
            if (SelWidth == CurWidth && SelHeight == CurHeight && bSel32 == bCur32)
            {
                SmallButtonText[Index]->TextColour = G_NnPaletteGrey;
                SmallButton[Index]->bUseColour = 1;
                SmallButton[Index]->ButtonState = static_cast<unsigned char>(SmallButton[Index]->ButtonState & ~kWireButtonEnabled);
            }
            else
            {
                SmallButtonText[Index]->TextColour = G_NnPaletteCyan;
                SmallButton[Index]->bUseColour = 0;
                SmallButton[Index]->ButtonState = static_cast<unsigned char>(SmallButton[Index]->ButtonState | kWireButtonEnabled);
            }
            break;
        }
        case 0x57f:
        {
            // Difficulty 0..3 from DIFFICULTY_SCALE * 2 (the option is not null-tested here).
            float const Applied = Option->Applied;
            OptScroll[Index]->SetProperty(kScrollPropSetRange, 0, 3);
            int const Level = static_cast<int>(static_cast<double>(Applied) + static_cast<double>(Applied));
            OptScroll[Index]->SetProperty(kScrollPropSetValue, static_cast<uintptr_t>(Level), 0);
            ShowControl(OptScroll[Index]);
            // Jump table 0x004b143c: ids 0x702..0x705. Deviation: retail leaves the buffer as it
            // was for any other level; the port blanks it.
            wchar_t LevelText[0x40];
            LevelText[0] = 0;
            if (static_cast<unsigned>(Level) <= 3)
                GetIdsStringWWithRawFallback(0x702u + static_cast<unsigned>(Level), LevelText, 0x40);
            SmallText[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(LevelText), 0);
            ShowControl(SmallText[Index]);
            break;
        }
        case 0x687:
        {
            // max_submitted_sounds, 8..32.
            if (Option == nullptr)
                break;
            OptScroll[Index]->SetProperty(kScrollPropSetRange, 8, 0x20);
            float const Count = static_cast<float>(GetMaxSubmittedSounds()); // FUN_005b3860
            OptScroll[Index]->SetProperty(kScrollPropSetValue, static_cast<uintptr_t>(static_cast<int>(Count)), 0);
            ShowControl(OptScroll[Index]);
            wchar_t CountText[0x40];
            swprintf(CountText, 0x40, L"%1.0f", static_cast<double>(Count)); // 0x005d5048
            SmallText[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(CountText), 0);
            ShowControl(SmallText[Index]);
            break;
        }
        case 0x767:
        {
            // The graphics preset row gets a longer slider and a larger caption.
            OptScroll[Index]->SetSize(NnFloatBits(0x3eb4bc6a), NnFloatBits(0x3c9374bc));
            SetPosition3(OptScroll[Index], NnFloatBits(0xbde147ae), 0.0f, 0.0f);
            if (bApplyingPreset == 0)
            {
                FPerfOption* const General = FindPerfOption("general_graphics");
                OptScroll[Index]->SetProperty(
                    0x38, static_cast<uintptr_t>(static_cast<int>(static_cast<double>(General->Applied) * 100.0)), 0);
            }
            ShowControl(OptScroll[Index]);
            OptText[Index]->SetWidth(NnFloatBits(0x3e3d70a4));
            OptText[Index]->SetFontByName("PageHeader");
            break;
        }
        default:
        {
            // A row without a perf option shows its caption only.
            if (Option != nullptr)
                break;
            HideControl(OptText[Index]);
            GetIdsStringWWithRawFallback(static_cast<unsigned>(RowId), Text, 0x40);
            OptText[Index]->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(Text), 0);
            ShowControl(OptText[Index]);
            break;
        }
        }
    }
}

bool NnPreferences::Create(Win3D* NewParent, void* Data)
{
    // FUN_004a9790 (RET 8).
    bCreating = 1;
    bSeedMode = 0;
    FlipAngle = 0.0;
    FlipSpeed = 360.0;
    bFlipping = 0;
    bFlipHalf = 0;
    bClosingAnim = 0;
    Anim = -2.0;
    bBigVram = 0;
    bKeyCapture = 0;
    bVideoConfirm = 0;
    bClosed = 0;
    bApplyingPreset = 0;
    bDirty = 0;
    bConflict = 0;
    bConfirmMode = 0;

    BuildWidescreenModeTable(Modes);
    for (int Index = 0; Index < kPrefVideoModeCount; ++Index)
    {
        bModeAvail[Index] = 0;
        CycleIndex[Index] = -1;
    }
    ModeCount = 0;
    ProbeModes(-1);

    // A null payload means opened in game (the game is paused).
    bInGame = static_cast<unsigned char>(Data == nullptr);
    CurGroup = 0;
    G_bNnScreenUp = true;
    if (bInGame != 0)
        bPausedGame = NnModalPauseGame();
    CurPage = kPrefPageKeyMap;

    Vector const Zero = {0.0f, 0.0f, 0.0f};
    if (bInGame != 0)
    {
        // NoMeshRender 0, NoWireRender 1, NoColoring 1, RenderToWindow 0, NoClearRender 1;
        // neither result is kept.
        Vector const PlanePosition = {0.0f, 0.0f, -1.0f};
        CreateStaticControl("Options_BlackPlane", "Interface\\NeuroNet\\MISC_bigblackplane.3db",
                            &PlanePosition, nullptr, &Zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &Zero);
        Vector const BoxPosition = {0.0f, NnFloatBits(0xbd99999a), -1.0f};
        CreateStaticControl("OptionsBox", "Interface\\NeuroNet\\Inventory\\FRONT_options_box2.cmp",
                            &BoxPosition, nullptr, &Zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &Zero);
    }
    else
    {
        Vector const BoxPosition = {NnFloatBits(0x3e19999a), NnFloatBits(0xbd50e560), -1.0f};
        BigBox = CreateStaticControl("big box",
                                     "Interface\\NeuroNet\\Inventory\\FRONT_shortoptions_box2.cmp",
                                     &BoxPosition, nullptr, &Zero, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, &Zero);
    }

    // The display mode is DAT_00679bc0; 32 bpp without the big-VRAM flag counts as 16.
    SelWidth = 0;
    SelHeight = 0;
    CurWidth = 0;
    CurHeight = 0;
    bCur32 = static_cast<unsigned char>(g_display.color_bpp == 32 ? 1 : 0);
    bSel32 = bCur32;
    if (bBigVram == 0 && bCur32 == 1)
    {
        bCur32 = 0;
        bSel32 = 0;
    }

    // The in-game close box and the title height.
    Vector TitlePosition = {NnFloatBits(0xbdb851ec), 0.0f, 0.0f};
    if (bInGame != 0)
    {
        Vector const ClosePosition = {NnFloatBits(0x3edc28f6), NnFloatBits(0x3e6c8b44), 0.0f};
        Vector const CloseExtents = {NnFloatBits(0x3ca3d70a), NnFloatBits(0x3ca3d70a), 0.0f};
        CloseButton = CreateButtonControl("PreferencesCloseButton",
                                          "Interface\\NeuroNet\\Inventory\\X.3db", nullptr,
                                          "ui_select_item", nullptr, &ClosePosition, nullptr,
                                          &CloseExtents, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
        TitlePosition.y = NnFloatBits(0x3e7ced91);
    }
    else
    {
        TitlePosition.y = NnFloatBits(0x3e8ed917);
    }

    // 0.481 x 0.06, scale 1.75.
    Title = CreateTextControl("Screen Title", "PageHeader", &TitlePosition, nullptr,
                              NnFloatBits(0x3ef645a2), NnFloatBits(0x3d75c28f), NnFloatBits(0x3fe00000),
                              IDS_OPTIONS, 1, 0, 1);
    Title->TextColour = G_NnPaletteCyan;

    // The page column's origin and step.
    float ColumnX = NnFloatBits(0xbe99999a);
    float ColumnY = NnFloatBits(0x3e51eb85);
    float Step = NnFloatBits(0x3d9db22d);
    if (bInGame == 0)
    {
        ColumnX = NnFloatBits(0xbea8f5c3);
        ColumnY = NnFloatBits(0x3e570a3d);
        Step = NnFloatBits(0x3dae147b);
    }

    // The page buttons, half extents {0.13, 0.026, 0}. The step multiples are stored floats;
    // the credits row keeps Step * 4.0f in the x87 register.
    char const kButtonMesh[] = "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";
    Vector const ButtonExtents = {NnFloatBits(0x3e051eb8), NnFloatBits(0x3cd4fdf4), 0.0f};
    Vector const KeymapExtents = {NnFloatBits(0x3e051eb8), NnFloatBits(0x3ccccccd), 0.0f};
    float const Step2 = static_cast<float>(static_cast<double>(Step) + static_cast<double>(Step));
    float const Step3 = static_cast<float>(static_cast<double>(Step) * 3.0);
    float const Step6 = static_cast<float>(static_cast<double>(Step) * 6.0);
    {
        Vector Position = {ColumnX, ColumnY, 0.0f};
        PageButtons[1] = CreateButtonControl("interfaceButton", kButtonMesh, nullptr, "ui_select_item", nullptr,
                                             &Position, nullptr, &ButtonExtents, 0, 0, 0, 0, 0, 0, 0);
        PageButtons[1]->SetMontageMode(1);

        Position.y = static_cast<float>(static_cast<double>(ColumnY) - static_cast<double>(Step));
        PageButtons[0] = CreateButtonControl("keymapButton", kButtonMesh, nullptr, "ui_select_item", nullptr,
                                             &Position, nullptr, &KeymapExtents, 0, 0, 0, 0, 0, 0, 0);
        PageButtons[0]->SetMontageMode(1);

        Position.y = static_cast<float>(static_cast<double>(ColumnY) - static_cast<double>(Step2));
        PageButtons[2] = CreateButtonControl("VideoButton", kButtonMesh, nullptr, "ui_select_item", nullptr,
                                             &Position, nullptr, &ButtonExtents, 0, 0, 0, 0, 0, 0, 0);
        PageButtons[2]->SetMontageMode(1);

        Position.y = static_cast<float>(static_cast<double>(ColumnY) - static_cast<double>(Step3));
        PageButtons[3] = CreateButtonControl("AudioButton", kButtonMesh, nullptr, "ui_select_item", nullptr,
                                             &Position, nullptr, &ButtonExtents, 0, 0, 0, 0, 0, 0, 0);
        PageButtons[3]->SetMontageMode(1);

        if (bInGame == 0)
        {
            // No SetMontageMode (FUN_0055bfc0) for this one.
            Position.y = static_cast<float>(static_cast<double>(ColumnY) -
                                             static_cast<double>(Step) * 4.0);
            PageButtons[4] = CreateButtonControl("CreditsButton", kButtonMesh, nullptr, "ui_select_item",
                                                 nullptr, &Position, nullptr, &ButtonExtents, 0, 0, 0, 0, 0, 0, 0);
        }

        Position.y = static_cast<float>(static_cast<double>(ColumnY) - static_cast<double>(Step6));
        PageButtons[5] = CreateButtonControl("MainMenuButton", kButtonMesh, nullptr, "ui_select_item", nullptr,
                                             &Position, nullptr, &ButtonExtents, 0, 0, 0, 0, 0, 0, 0);
        PageButtons[5]->SetMontageMode(1);
    }

    // The captions, 0.258 x 0.03, scale 1.25, at the double Y + 0.015 minus the same step
    // multiples.
    {
        double const TextBase = static_cast<double>(ColumnY) + 0.015;
        Vector Position = {static_cast<float>(static_cast<double>(ColumnX) - 0.13),
                           static_cast<float>(TextBase), 0.0f};
        float const TextWidth = NnFloatBits(0x3e841893);
        float const TextHeight = NnFloatBits(0x3cf5c28f);
        float const TextScale = NnFloatBits(0x3fa00000);

        PageTexts[1] = CreateTextControl("InterfaceText", "ButtonText", &Position, nullptr, TextWidth,
                                         TextHeight, TextScale, IDS_GENERAL, 1, 0, 1);
        PageTexts[1]->SetProperty(kTextPropClickable, 1, 0);

        Position.y = static_cast<float>(TextBase - static_cast<double>(Step));
        PageTexts[0] = CreateTextControl("keymapText", "ButtonText", &Position, nullptr, TextWidth, TextHeight,
                                         TextScale, IDS_CONTROLS, 1, 0, 1);
        PageTexts[0]->SetProperty(kTextPropClickable, 1, 0);

        Position.y = static_cast<float>(TextBase - static_cast<double>(Step2));
        PageTexts[2] = CreateTextControl("VideoText", "ButtonText", &Position, nullptr, TextWidth, TextHeight,
                                         TextScale, IDS_PERFORMANCE, 1, 0, 1);
        PageTexts[2]->SetProperty(kTextPropClickable, 1, 0);

        Position.y = static_cast<float>(TextBase - static_cast<double>(Step3));
        PageTexts[3] = CreateTextControl("AudioText", "ButtonText", &Position, nullptr, TextWidth, TextHeight,
                                         TextScale, IDS_AUDIO, 1, 0, 1);
        PageTexts[3]->SetProperty(kTextPropClickable, 1, 0);

        unsigned MainMenuIds = 0x58b;
        if (bInGame == 0)
        {
            Position.y = static_cast<float>(TextBase - static_cast<double>(Step) * 4.0);
            PageTexts[4] = CreateTextControl("CreditsText", "ButtonText", &Position, nullptr, TextWidth,
                                             TextHeight, TextScale, IDS_CREDITS, 1, 0, 1);
            PageTexts[4]->SetProperty(kTextPropClickable, 1, 0);
            MainMenuIds = 0x533;
        }

        Position.y = static_cast<float>(TextBase - static_cast<double>(Step6));
        PageTexts[5] = CreateTextControl("mainMenuText", "ButtonText", &Position, nullptr, TextWidth,
                                         TextHeight, TextScale, MainMenuIds, 1, 0, 1);
        PageTexts[5]->SetProperty(kTextPropClickable, 1, 0);
        PageTexts[5]->TextColour = G_NnPaletteCyan;
    }

    // The option rows' origin, optlist.ini, and the scroll origin (RowY + 0.007f).
    float RowY = NnFloatBits(0x3e47ae14);
    if (bInGame == 0)
        RowY = NnFloatBits(0x3e51eb85);
    LoadOptList(kOptListPath);
    float const ScrollRowY = static_cast<float>(static_cast<double>(RowY) +
                                                static_cast<double>(NnFloatBits(0x3be56042)));

    // Fourteen option rows. F = float(i * 0.035f), TY = float(RowY - F).
    char Name[0x100];
    for (int Index = 0; Index < 14; ++Index)
    {
        float const Offset = static_cast<float>(static_cast<double>(Index) *
                                                static_cast<double>(NnFloatBits(0x3d0f5c29)));
        float const RowTextY = static_cast<float>(static_cast<double>(RowY) -
                                                  static_cast<double>(Offset));

        // {-0.03, TY, 0}, 0.215 x 0.03, scale 1.43.
        sprintf(Name, "opt_titleText %d", Index);
        Vector const TitleRow = {NnFloatBits(0xbcf5c28f), RowTextY, 0.0f};
        OptTitleText[Index] = CreateTextControl(Name, "PageHeader", &TitleRow, nullptr, NnFloatBits(0x3e5c28f6),
                                                NnFloatBits(0x3cf5c28f), NnFloatBits(0x3fb70a3d), 0, 0, 0, 0);

        // {0, TY, 0}, scale 1.0.
        sprintf(Name, "opt_text %d", Index);
        Vector const TextRow = {0.0f, RowTextY, 0.0f};
        OptText[Index] = CreateTextControl(Name, "SubHeader", &TextRow, nullptr, NnFloatBits(0x3e5c28f6),
                                           NnFloatBits(0x3cf5c28f), 1.0f, 0, 0, 0, 0);
        OptText[Index]->SetProperty(kTextPropClickable, 1, 0);
        OptText[Index]->bHoverPulse = 0;

        // {0.415, TY, 0}, half extents {0.015, 0.015, 0}; +0x370 = DAT_00679b94.
        sprintf(Name, "opt_toggle %d", Index);
        Vector const TogglePosition = {NnFloatBits(0x3ed47ae1), RowTextY, 0.0f};
        Vector const ToggleExtents = {NnFloatBits(0x3c75c28f), NnFloatBits(0x3c75c28f), 0.0f};
        OptToggle[Index] = CreateToggleButtonControl(
            Name, "Interface\\NeuroNet\\Inventory\\check.3db",
            "Interface\\NeuroNet\\Inventory\\repairblackbox.3db", "ui_shipview_select", nullptr,
            &TogglePosition, nullptr, &ToggleExtents, 0, 0, 0, 0, IDS_TIP_ENABLED, IDS_TIP_DISABLED);
        OptToggle[Index]->SetProperty(kButtonPropGlow, 1, 0);
        memcpy(OptToggle[Index]->Colour, &G_NnPaletteGrey, 4);

        // {0.28, TY - 0.003f, 0}, 0.22 x 0.03, scale 0.9.
        sprintf(Name, "opt_toggleText %d", Index);
        float const ToggleTextY = static_cast<float>(static_cast<double>(RowTextY) -
                                                     static_cast<double>(NnFloatBits(0x3b449ba6)));
        Vector const ToggleTextRow = {NnFloatBits(0x3e8f5c29), ToggleTextY, 0.0f};
        OptToggleText[Index] = CreateTextControl(Name, "SubHeader", &ToggleTextRow, nullptr, NnFloatBits(0x3e6147ae),
                                                 NnFloatBits(0x3cf5c28f), NnFloatBits(0x3f666666), 0, 2, 0, 0);

        // {0.19, float(ScrollRowY - F), -1}, 0.24 x 0.014.
        sprintf(Name, "opt_scroll %d", Index);
        Vector const ScrollPosition = {
            NnFloatBits(0x3e428f5c),
            static_cast<float>(static_cast<double>(ScrollRowY) - static_cast<double>(Offset)),
            -1.0f};
        OptScroll[Index] = CreateUIScroll(Name, &ScrollPosition, NnFloatBits(0x3e75c28f),
                                          NnFloatBits(0x3c656042), 0, 100, 1, 1);
        OptScroll[Index]->SetProperty(kScrollPropSetRange, 0, 100);
        OptScroll[Index]->SetStepMode(true);
        OptScroll[Index]->SetPageField(1.0f);

        // {0.133, TY, 0}, 0.11 x 0.02, scale 0.8.
        sprintf(Name, "opt_smallText %d", Index);
        Vector const SmallRow = {NnFloatBits(0x3e083127), RowTextY, 0.0f};
        SmallText[Index] = CreateTextControl(Name, "HudSmall", &SmallRow, nullptr, NnFloatBits(0x3de147ae),
                                             NnFloatBits(0x3ca3d70a), NnFloatBits(0x3f4ccccd), 0, 2, 0, 0);

        // {0.26, TY + 0.017f, 0} (left) and {0.359, same, 0} (right).
        sprintf(Name, "opt_scrollTextLeft %d", Index);
        float const ScrollTextY = static_cast<float>(static_cast<double>(RowTextY) +
                                                     static_cast<double>(NnFloatBits(0x3c8b4396)));
        Vector const LeftRow = {NnFloatBits(0x3e851eb8), ScrollTextY, 0.0f};
        ScrollTextLeft[Index] = CreateTextControl(Name, "ToolTip", &LeftRow, nullptr, NnFloatBits(0x3de147ae),
                                                  NnFloatBits(0x3ca3d70a), NnFloatBits(0x3f4ccccd), 0, 0, 0, 0);

        sprintf(Name, "opt_scrollTextRight %d", Index);
        Vector const RightRow = {NnFloatBits(0x3eb7ced9), ScrollTextY, 0.0f};
        ScrollTextRight[Index] = CreateTextControl(Name, "ToolTip", &RightRow, nullptr, NnFloatBits(0x3de147ae),
                                                   NnFloatBits(0x3ca3d70a), NnFloatBits(0x3f4ccccd), 0, 2, 0, 0);

        // {0.32, TY, 0}, half extents {0.09, 0.011, 0}; +0x378 = DAT_00679b94, +0x35d |= 1.
        sprintf(Name, "opt_smallBtn %d", Index);
        Vector const SmallButtonRow = {NnFloatBits(0x3ea3d70a), RowTextY, 0.0f};
        Vector const SmallButtonExtents = {NnFloatBits(0x3db851ec), NnFloatBits(0x3c343958), 0.0f};
        SmallButton[Index] = CreateWireButtonControl(
            Name, "ui_select_item", &SmallButtonRow, &SmallButtonExtents, 0, 0, 0, 0, 0);
        memcpy(SmallButton[Index]->Colour, &G_NnPaletteGrey, 4);
        SmallButton[Index]->WireState2 = static_cast<unsigned char>(SmallButton[Index]->WireState2 | kWire2FlushBatchers);

        // {0.32, TY - 0.003f, 0}, 0.18 x 0.03, scale 0.9.
        sprintf(Name, "opt_smallBtnText %d", Index);
        Vector const SmallButtonTextRow = {NnFloatBits(0x3ea3d70a), ToggleTextY, 0.0f};
        SmallButtonText[Index] = CreateTextControl(Name, "ItemName", &SmallButtonTextRow, nullptr,
                                                   NnFloatBits(0x3e3851ec), NnFloatBits(0x3cf5c28f),
                                                   NnFloatBits(0x3f666666), 0, 1, 0, 0);
    }

    // {0.31, 0.31, -1}, half extents {0.53, 0.0295, 0}.
    {
        Vector const BarPosition = {NnFloatBits(0x3e9eb852), NnFloatBits(0x3e9eb852), -1.0f};
        Vector const BarExtents = {NnFloatBits(0x3f07ae14), NnFloatBits(0x3cf1a9fc), 0.0f};
        StaticBar = CreateWireStaticControl("opt_static_bar", &BarPosition, &BarExtents, 0, 0, 0, 1);
    }

    // Cancel / set defaults boxes and captions.
    {
        Vector const WireExtents = {NnFloatBits(0x3d8f5c29), NnFloatBits(0x3c75c28f), 0.0f};
        Vector const CancelPosition = {NnFloatBits(0x3e9a1cac), NnFloatBits(0xbe970a3d), 0.0f};
        CancelButton = CreateWireButtonControl(
            "opt_cancel_btn", "ui_select_item", &CancelPosition, &WireExtents, 0, 0, 0, 0, 0);
        Vector const DefaultsPosition = {NnFloatBits(0xbc75c28f), NnFloatBits(0xbe970a3d), 0.0f};
        DefaultsButton = CreateWireButtonControl(
            "opt_set_defaults_btn", "ui_select_item", &DefaultsPosition, &WireExtents, 0, 0, 0, 0, 0);
        memcpy(CancelButton->Colour, &G_NnPaletteGrey, 4);
        memcpy(DefaultsButton->Colour, &G_NnPaletteGrey, 4);

        Vector const CancelTextPosition = {NnFloatBits(0x3e9a1cac), NnFloatBits(0xbe981062), 0.0f};
        CancelText = CreateTextControl("opt_cancel_txt", "ItemName", &CancelTextPosition, nullptr,
                                       NnFloatBits(0x3e8a3d71), NnFloatBits(0x3cf5c28f), 1.0f, IDS_DIALOG_CANCEL, 1, 0,
                                       0);
        Vector const DefaultsTextPosition = {NnFloatBits(0xbc75c28f), NnFloatBits(0xbe981062),
                                             0.0f};
        DefaultsText = CreateTextControl("opt_set_defaults_txt", "ItemName", &DefaultsTextPosition, nullptr,
                                         NnFloatBits(0x3e8a3d71), NnFloatBits(0x3cf5c28f), 1.0f, IDS_DEFAULT, 1, 0,
                                         0);
    }

    // The video mode cycle, its two frames and caption.
    {
        Vector const CyclePosition = {NnFloatBits(0x3ed47ae1), NnFloatBits(0x3e604189), -1.0f};
        VideoModeCycle = CreateUICycle("video_mode_cycle", &CyclePosition, NnFloatBits(0x3c449ba6),
                                       NnFloatBits(0x3ccccccd), 0, 0, 0, 0);
        Vector const BoxPosition = {NnFloatBits(0x3f1a9fbe), NnFloatBits(0x3ed2f1aa), -1.0f};
        Vector const BoxExtents = {NnFloatBits(0x3e6147ae), NnFloatBits(0x3ccccccd), 0.0f};
        VideoBox = CreateWireStaticControl("video_mode_box", &BoxPosition, &BoxExtents, 0, 0, 0, 0xf);
        Vector const Box2Position = {NnFloatBits(0x3f578d50), NnFloatBits(0x3ed2f1aa), -1.0f};
        Vector const Box2Extents = {NnFloatBits(0x3c54fdf4), NnFloatBits(0x3ccccccd), 0.0f};
        VideoBox2 = CreateWireStaticControl("video_mode_box2", &Box2Position, &Box2Extents, 0, 0, 0, 0xf);
        Vector const TextPosition = {NnFloatBits(0x3e9a1cac), NnFloatBits(0x3e4ed917), 0.0f};
        VideoModeText = CreateTextControl("video_mode_text", "ItemName", &TextPosition, nullptr,
                                          NnFloatBits(0x3e604189), NnFloatBits(0x3cf5c28f),
                                          NnFloatBits(0x3f666666), 0, 1, 0, 0);
        VideoModeCycle->SetStepMode(true);
        VideoModeCycle->SetPageField(1.0f);
        VideoModeText->SetProperty(kTextPropClickable, 1, 0);
    }

    bDirty = 0;
    CancelText->TextColour = G_NnPaletteGrey;
    CancelButton->bUseColour = 1;
    CancelButton->ButtonState = static_cast<unsigned char>(CancelButton->ButtonState & ~kWireButtonEnabled);

    LeaveAudioPage();
    LeaveVideoPage();
    LoadKeyList(kKeyListPath);

    // {0.415, 0.135, -1}, 0.015 x 0.39.
    {
        Vector const ScrollPosition = {NnFloatBits(0x3ed47ae1), NnFloatBits(0x3e0a3d71), -1.0f};
        KeyScroll = CreateUIScroll("keymap_scroll", &ScrollPosition, NnFloatBits(0x3c75c28f),
                                   NnFloatBits(0x3ec7ae14), 0,
                                   static_cast<int>(KeyGroups[0].size()), 0xd, 0);
    }

    // The three group tabs, x = float(j * 0.175 - 0.03) in doubles.
    for (int Group = 0; Group < 3; ++Group)
    {
        sprintf(Name, "IGroup_Btn_Row%d", Group);
        Vector const TabPosition = {
            static_cast<float>(static_cast<double>(Group) * 0.175 - 0.03), NnFloatBits(0x3e428f5c),
            0.0f};
        Vector const TabExtents = {NnFloatBits(0x3d8f5c29), NnFloatBits(0x3c75c28f), 0.0f};
        GroupButtons[Group] = CreateWireButtonControl(
            Name, "ui_select_item", &TabPosition, &TabExtents, 0, 0, 0, 0, 0xf);
        GroupButtons[Group]->WireState =
            static_cast<unsigned char>(GroupButtons[Group]->WireState & ~kWirePulseWhileHovered);
    }

    // The tab captions, 0.125 x 0.0295, scale 0.9.
    {
        float const TabTextWidth = NnFloatBits(0x3e000000);
        float const TabTextHeight = NnFloatBits(0x3cf1a9fc);
        float const TabTextScale = NnFloatBits(0x3f666666);
        Vector Position = {NnFloatBits(0xbce56042), NnFloatBits(0x3e400000), 0.0f};
        GroupTexts[0] = CreateTextControl("IGroup_Txt_Row1", "ItemName", &Position, nullptr, TabTextWidth,
                                          TabTextHeight, TabTextScale, IDS_SHIP_CONTROLS, 1, 0, 0);
        Position.x = NnFloatBits(0x3e178d50);
        GroupTexts[1] = CreateTextControl("IGroup_Txt_Row2", "ItemName", &Position, nullptr, TabTextWidth,
                                          TabTextHeight, TabTextScale, IDS_USER_INTERFACE, 1, 0, 0);
        Position.x = NnFloatBits(0x3ea5e354);
        GroupTexts[2] = CreateTextControl("IGroup_Txt_Row3", "ItemName", &Position, nullptr, TabTextWidth,
                                          TabTextHeight, TabTextScale, IDS_MULTIPLAYER, 1, 0, 0);
        for (int Group = 0; Group < 3; ++Group)
            GroupTexts[Group]->SetProperty(kTextPropClickable, 1, 0);
    }

    // Thirteen key rows. BY = float(0.1745 - (k - 1) * 0.059); the captions sit at
    // (k + 0.5) * double(0.0295f) below double(0.128f) / double(0.133f).
    for (int Row = 0; Row < 13; ++Row)
    {
        float const ButtonY = static_cast<float>(0.1745 - static_cast<double>(Row - 1) * 0.059);
        Vector const RowExtents = {NnFloatBits(0x3e19999a), NnFloatBits(0x3cf1a9fc), 0.0f};

        // {0.34, BY, -1}, half extents {0.15, 0.0295, 0}.
        sprintf(Name, "IBtn_Row%d", Row);
        Vector const ButtonPosition = {NnFloatBits(0x3eae147b), ButtonY, -1.0f};
        KeyBtnRows[Row] = CreateWireButtonControl(
            Name, "ui_select_item", &ButtonPosition, &RowExtents, 0, 0, 0, 0, 0xa);
        KeyBtnRows[Row]->WireState = static_cast<unsigned char>(KeyBtnRows[Row]->WireState & ~kWirePulseWhileHovered);

        // {0.64, BY, -1}.
        sprintf(Name, "IBtn_alt_Row%d", Row);
        Vector const AltPosition = {NnFloatBits(0x3f23d70a), ButtonY, -1.0f};
        KeyAltBtnRows[Row] = CreateWireButtonControl(
            Name, "ui_select_item", &AltPosition, &RowExtents, 0, 0, 0, 0, 0);
        KeyAltBtnRows[Row]->EdgeMask = 0;

        double const CaptionOffset = (static_cast<double>(Row) + 0.5) *
                                     static_cast<double>(NnFloatBits(0x3cf1a9fc));

        // {-0.014, float(double(0.128f) - offset), 0}, 0.196 x 0.03, scale 1.1.
        sprintf(Name, "ICommand_Row%d", Row);
        Vector const CommandPosition = {
            NnFloatBits(0xbc656042),
            static_cast<float>(static_cast<double>(NnFloatBits(0x3e03126f)) - CaptionOffset),
            0.0f};
        CommandRows[Row] = CreateTextControl(Name, "ItemName", &CommandPosition, nullptr, NnFloatBits(0x3e48b439),
                                             NnFloatBits(0x3cf5c28f), NnFloatBits(0x3f8ccccd), 0, 0, 0, 0);
        CommandRows[Row]->SetProperty(kTextPropClickable, 1, 0);
        CommandRows[Row]->bHoverPulse = 0;

        // {0.17 / 0.316, float(double(0.133f) - offset), 0}, 0.145 x 0.017, scale 1.1.
        float const KeyY = static_cast<float>(static_cast<double>(NnFloatBits(0x3e083127)) -
                                              CaptionOffset);
        sprintf(Name, "IKey_Row%d", Row);
        Vector const KeyPosition = {NnFloatBits(0x3e2e147b), KeyY, 0.0f};
        KeyRows[Row] = CreateTextControl(Name, "ItemName", &KeyPosition, nullptr, NnFloatBits(0x3e147ae1),
                                         NnFloatBits(0x3c8b4396), NnFloatBits(0x3f8ccccd), 0, 1, 0, 0);
        sprintf(Name, "IKey_alt_Row%d", Row);
        Vector const KeyAltPosition = {NnFloatBits(0x3ea1cac1), KeyY, 0.0f};
        KeyAltRows[Row] = CreateTextControl(Name, "ItemName", &KeyAltPosition, nullptr, NnFloatBits(0x3e147ae1),
                                            NnFloatBits(0x3c8b4396), NnFloatBits(0x3f8ccccd), 0, 1, 0, 0);
        KeyRows[Row]->SetProperty(kTextPropClickable, 1, 0);
        KeyAltRows[Row]->SetProperty(kTextPropClickable, 1, 0);
    }

    // The two column headers.
    {
        Vector Position = {NnFloatBits(0x3e2e147b), NnFloatBits(0x3e1cac08), 0.0f};
        KeyColumn1 = CreateTextControl("keymap_col1", "ItemName", &Position, nullptr, NnFloatBits(0x3e147ae1),
                                       NnFloatBits(0x3c8b4396), NnFloatBits(0x3f8ccccd), IDS_PRIMARY, 1, 0, 0);
        Position.x = NnFloatBits(0x3ea1cac1);
        KeyColumn2 = CreateTextControl("keymap_col2", "ItemName", &Position, nullptr, NnFloatBits(0x3e147ae1),
                                       NnFloatBits(0x3c8b4396), NnFloatBits(0x3f8ccccd), IDS_SECONDARY, 1, 0, 0);
    }

    // Fourteen row separators at {0.287, BY, -1}, half extents {0.53, 0.0295, 0}.
    for (int Row = 0; Row < 14; ++Row)
    {
        sprintf(Name, "Istatics_Row%d", Row);
        Vector const StaticPosition = {
            NnFloatBits(0x3e92f1aa),
            static_cast<float>(0.1745 - static_cast<double>(Row - 1) * 0.059), -1.0f};
        Vector const StaticExtents = {NnFloatBits(0x3f07ae14), NnFloatBits(0x3cf1a9fc), 0.0f};
        StaticRows[Row] = CreateWireStaticControl(Name, &StaticPosition, &StaticExtents, 0, 0, 0, 1);
    }

    StaticRows[13]->WireState2 = static_cast<unsigned char>(StaticRows[13]->WireState2 | kWire2FlushBatchers);
    FillKeyRows(0);
    LeaveKeyMapPage();

    // The credits: 0.5 x 0.44 at {-0.113, 0.208, -1} (no null test), twenty blank paragraphs,
    // then ids 0x6003f..0x60048 loaded into one local list.
    RenderDisplayList Credits;
    {
        Vector const CreditsOffset = {NnFloatBits(0xbde76c8b), NnFloatBits(0x3e54fdf4), -1.0f};
        CreditsText = CreateRichTextWin("CreditsMessageText", 0.5f, NnFloatBits(0x3ee147ae),
                                        &CreditsOffset, false);
        CreditsText->ClearContent();
        CreditsSpeed = 20.0;
        for (int Index = 0; Index < 0x14; ++Index)
        {
            ParagraphNode Para;
            CreditsText->AppendNode(Para);
        }
        for (unsigned Ids = 0x6003f; Ids <= 0x60048; ++Ids)
            LoadIdsIntoRdl(Ids, Credits);
        CreditsText->AppendContent(Credits);
    }

    // LeaveCreditsPage's body, inlined in retail.
    if (bInGame == 0)
    {
        HideControl(CreditsText);
        PageTexts[4]->TextColour = G_NnPaletteCyan;
        SetTextIds(DefaultsText, IDS_DEFAULT);
        HideControl(DefaultsButton);
        HideControl(DefaultsText);
        HideControl(Title);
    }

    {
        Vector const FramePosition = {0.0f, 0.0f, -1.0f};
        SetKeyFrame = CreateStaticControl("SetKeyFrame",
                                          "Interface\\NeuroNet\\Options\\alt-f4window.cmp",
                                          &FramePosition, nullptr, &Zero, 0, 0, 0, 1, 1, 0, 1, 0, 0,
                                          0, &Zero);
    }

    // The dialog's three lines, 0.27 x 0.03, scale 1.5.
    {
        float const DialogWidth = NnFloatBits(0x3e8a3d71);
        float const DialogHeight = NnFloatBits(0x3cf5c28f);
        float const DialogScale = NnFloatBits(0x3fc00000);
        Vector Position = {NnFloatBits(0xbc343958), NnFloatBits(0x3da3d70a), 0.0f};
        DialogText[0] = CreateTextControl("SetKeyFrameText1", "ConfirmText", &Position, nullptr, DialogWidth,
                                          DialogHeight, DialogScale, IDS_PRESS_NEW_KEY_FOR, 1, 0, 0);
        Position.y = NnFloatBits(0x3d23d70a);
        DialogText[1] = CreateTextControl("SetKeyFrameText2", "ConfirmText", &Position, nullptr, DialogWidth,
                                          DialogHeight, DialogScale, 0, 1, 0, 0);
        Position.y = NnFloatBits(0xbbc49ba6);
        DialogText[2] = CreateTextControl("SetKeyFrameText3", "ConfirmText", &Position, nullptr, DialogWidth,
                                          DialogHeight, DialogScale, 0, 1, 0, 0);
    }

    // Overwrite / cancel boxes and captions.
    {
        Vector const DialogExtents = {NnFloatBits(0x3dcccccd), NnFloatBits(0x3cac0831), 0.0f};
        Vector const LeftPosition = {NnFloatBits(0xbde56042), NnFloatBits(0xbd8f5c29), 0.0f};
        Vector const RightPosition = {NnFloatBits(0x3de56042), NnFloatBits(0xbd8f5c29), 0.0f};
        OverwriteButton = CreateWireButtonControl(
            "SetKeyOverwriteBtn", "ui_select_item", &LeftPosition, &DialogExtents, 0, 0, 0, 0, 0);
        DialogCancelButton = CreateWireButtonControl(
            "SetKeyCancelBtn", "ui_select_item", &RightPosition, &DialogExtents, 0, 0, 0, 0, 0);
        DialogCancelButton->WireState2 =
            static_cast<unsigned char>(DialogCancelButton->WireState2 | kWire2FlushBatchers);
        DialogButtonText[0] = CreateTextControl("keymap_keyBtnText1", "ButtonText", &LeftPosition, nullptr,
                                                NnFloatBits(0x3e8a3d71), NnFloatBits(0x3cf5c28f),
                                                NnFloatBits(0x3fc00000), IDS_CONTINUE, 1, 0, 0);
        DialogButtonText[1] = CreateTextControl("keymap_keyBtnText2", "ButtonText", &RightPosition, nullptr,
                                                NnFloatBits(0x3e8a3d71), NnFloatBits(0x3cf5c28f),
                                                NnFloatBits(0x3fc00000), IDS_DIALOG_CANCEL, 1, 0, 0);
    }

    HideControl(DialogText[0]);
    HideControl(DialogText[1]);
    HideControl(DialogText[2]);
    HideControl(DialogButtonText[0]);
    HideControl(DialogButtonText[1]);
    HideControl(OverwriteButton);
    HideControl(DialogCancelButton);
    HideControl(SetKeyFrame);

    SetRowsHidden(false);
    SetRowsHidden(true);
    LeaveInterfacePage();
    if (bInGame != 0)
        EnterInterfacePage();

    // On failure +0x32c (bClosed) = 1.
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Position);
    DrawLayer = 0x64;
    DrawSubLayer = 6;
    bCreating = 0;
    bool const bOk = Win3D::Create(NewParent, Data);
    if (!bOk)
        bClosed = 1;
    return bOk;
}
