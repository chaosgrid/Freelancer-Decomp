// CIntroFocus, the main-menu client state: the state object and its Init and Destroy, starting
// a single-player session, the EnterState switch that builds each menu page, the Update that
// moves between states, and the intro mode request accessors. Declared in MenuNavState.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class IntroFocus.

#include "MenuNavState.h"

#include "Core/Player.h"
#include "Core/FrameTick.h"
#include "Core/RenderMgr.h"
#include "Core/ClientState.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "NeuroNet/Chat/MsgWin.h"
#include "Network/ConnectFlow.h"
#include "DACOM/DACOM.h"
#include "Core/DataConfigProgress.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Common/Fonts/FontImp.h"
#include "GameFlow/Thorn/Script.h"
#include "Core/Globals.h"
#include "Core/FrameTimer.h"
#include "GameFlow/LocationController.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/LoadingScreen.h"
#include "Network/LoginMgr.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNPreferences.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "PageAccountSelect.h"
#include "PageCharacterCreate.h"
#include "PageCharacterSelect.h"
#include "PageCharacterSelectSingle.h"
#include "PageServerSelect.h"
#include "PageOptions.h"
#include "Space/PlayerSpawn.h"
#include "GameFlow/RoomCamera.h"
#include "GameFlow/RoomControl.h"
#include "Network/ServerConnect.h"
#include "Common/Audio/SoundConfig.h"
#include "Space/Letterbox.h"
#include "Interface/Controls/TextWin.h"
#include "TypeSelect.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"
#include "Interface/WinControl.h"

#include "GameFlow/GF.h"
#include "GameFlow/NavBar.h"

#include "Common/PlayerAccount.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <process.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#include <list>

// Types and helpers local to this file.
namespace
{
    // The source file name the frame passes to Win3DSetViewport.
    char const g_IntroCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\Intro.cpp";

    // The main menu column: y = MAIN_COLUMN_POS_Y0 - i * MAIN_COLUMN_POS_Y_STEP.
    float const MAIN_COLUMN_POS_X = -0.330000013f;
    float const MAIN_COLUMN_POS_Z = -1.0f;
    float const MAIN_COLUMN_POS_Y0 = 0.155000001f;
    float const MAIN_COLUMN_POS_Y_STEP = 0.081500001f;
    float const MAIN_COLUMN_BOX_WIDTH = 0.25f;
    float const FONT_LINE_SCALE = 0.002f;

    // The "Version" TextControl position.
    float const VERSION_POS_X = 0.319999993f;
    float const VERSION_POS_Y = -0.349999994f;
    float const VERSION_POS_Z = -1.0f;

    char const g_FrontButtonMesh[] = "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";
    char const g_ShortOptionsBox[] = "Interface\\NeuroNet\\Inventory\\FRONT_shortoptions_box.cmp";
    char const g_InfoWindowMesh[] = "Interface\\LoadSave\\FRONT_infowindow.cmp";

    char const g_PageServerSelect[] = "Interface\\intro\\PAGE_ServerSelect.page";
    char const g_PageAccountSelect[] = "Interface\\intro\\PAGE_AccountSelect.page";
    char const g_PageCharacterSelect[] = "Interface\\intro\\PAGE_CharacterSelect.page";
    char const g_PageCharacterCreate[] = "Interface\\intro\\PAGE_CharacterCreate.page";
    char const g_PageCharSelectSingle[] = "Interface\\intro\\PAGE_CharSelectSingle.page";

    // The five CTextMsgButtons: caption IDS and ProcessMessage command.
    struct MainColumnSlot
    {
        unsigned LabelIDs;
        int Command;
    };

    MainColumnSlot const g_MainColumnSlots[5] = {
        {0x4f4u, MENU_STATE_NEW_GAME},
        {0x4f5u, MENU_STATE_LOAD_GAME},
        {0x4f6u, MENU_STATE_MULTIPLAYER},
        {0x4f8u, MENU_STATE_OPTIONS},
        {0x4f9u, MENU_STATE_EXIT},
    };

    IntroMode g_IntroModeRequest = INTRO_MODE_NONE;
    IntroMode g_IntroModeLatch = INTRO_MODE_NONE;

    // Set on entering MENU_STATE_SERVER_SELECT, cleared when that state is left.
    unsigned char g_ServerSelectActive = 0;
    // A Win3D the driver deletes when MENU_STATE_OPTIONS is left while it is inactive. Nothing
    // in the original writes a non-null value, so it stays null.
    CWin3D* g_OptionsChild_67c20c = nullptr;

    // The intro base teardown, used by Update's character-select polls and by EnterGame. The
    // last call clears the location controller's no-server-notify flag, which
    // LoadLocationBase reads.
    void LeaveIntroBase()
    {
        LeaveClientLocationBase();
        g_GFScriptManager.Shutdown();
        SetPlayerBaseID(0);
        SetPlayerLocationID(0);
        SetFadeImmediate(1.0f);
        SetFadeTarget(0.0f, static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
        SetClientLocationNoServerNotify(false);
    }

    // The single-player character page's five chrome statics: nickname, mesh and offset.
    // CPageCharacterSelectSingle::BuildStatics creates them.
    struct SingleSelectStatic
    {
        char const* Nickname;
        char const* Mesh;
        Vector Offset;
    };

    SingleSelectStatic const g_SingleSelectStatics[5] = {
        {"bImg", g_FrontButtonMesh, {-0.34799999f, 0.19499999f, -1.0f}},
        {"bImg", g_FrontButtonMesh, {-0.34900001f, 0.11050000f, -1.0f}},
        {"bImg", g_FrontButtonMesh, {-0.34900001f, 0.029999999f, -1.0f}},
        {"bigBox", g_ShortOptionsBox, {0.019999999f, -0.019999999f, -0.98000002f}},
        {"smallBox", g_InfoWindowMesh, {-0.34999999f, -0.19699999f, -1.0f}},
    };
} // namespace

CWin3D*& CPageCharacterSelectSingle::StaticSlot(int index)
{
    if (index < 3)
        return m_ButtonImages[index];
    if (index == 3)
        return m_BigBox;
    return m_SmallBox;
}

// Built before the page is loaded. Init's flags: NoWireRender, NoColoring and NoClearRender
// set, the rest clear. The three "bImg" skip the Init on a null create; "bigBox" and
// "smallBox" have no null test, as in the original. Every entry into
// MENU_STATE_SINGLE_CHARACTER_SELECT builds them again (no latch; the page's Destroy on the way
// out destroys the old ones as its children).
void CPageCharacterSelectSingle::BuildStatics()
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    for (int index = 0; index < 5; ++index)
    {
        SingleSelectStatic const& slot = g_SingleSelectStatics[index];
        CWin3D* const created = WinFactoryCreate(slot.Nickname, "StaticControl", this, nullptr);
        StaticSlot(index) = created;
        if (index < 3 && created == nullptr)
            continue;
        static_cast<CNNStaticControl*>(created)->Init(slot.Mesh, &slot.Offset, nullptr, &zero, 0, 0,
                                                     0, 1, 1, 0, 1, 0, 0, 0, &zero);
    }
}

void MenuNavState::ReleaseActivePage()
{
    if (ActivePage != nullptr)
    {
        ActivePage->Destroy();
        ActivePage = nullptr;
    }
}

// Retail: 0x005739c0
bool MenuNavState::StartSinglePlayer()
{
    SetMultiPlayer(false);
    FromMultiplayer = 0;
    ChatDestroyMsgWin();
    g_LoginMgr.SetLoginName(L"SinglePlayer");
    g_LoginMgr.SetLoginPassword(L"");
    g_LoginMgr.SetServerPassword(L"");
    if (!ConnectToServer(g_Display.INIPath.Text))
        return false;
    if (!LoginToServer())
        return false;
    g_LoginMgr.Reset();
    g_LoginMgr.ReloadFactions();
    return g_LoginMgr.RequestCharacterInfo() != 0;
}

// Retail: 0x005743a0
void MenuNavState::EnterState(int state)
{
    // The original also formats "EnterState %d\n" into a local nothing reads; that is left
    // out.
    RefreshLoadingProgress();

    switch (state)
    {
    case MENU_STATE_MAIN_MENU:
        EnterMainMenu();
        break;

    case MENU_STATE_LOGIN:
        EnterLogin();
        break;

    case MENU_STATE_LOAD_GAME:
        CurrentState = MENU_STATE_LOGIN;
        break;

    case MENU_STATE_MULTIPLAYER:
        // Multiplayer.
        ShutdownServerConnection();
        ResetMissionOfferAnswer();
        g_LoginMgr.Reset();
        SetMultiPlayer(true);
        FromMultiplayer = 1;
        ChatCreateMsgWin();
        CurrentState = MENU_STATE_SERVER_SELECT;
        {
            // No account or a failed check -> MENU_STATE_ACCOUNT_SELECT, the account page.
            CPlayerAccount account;
            if (!account.LoadAccount() || !account.VerifyAccount())
                CurrentState = MENU_STATE_ACCOUNT_SELECT;
        }
        LoadingScreenStart();
        break;

    case MENU_STATE_SERVER_SELECT:
    {
        GetPageCharacterSelect().SetCurrentCharacter(g_NoCharacterID);
        LoadingScreenStart();
        ShutdownServerConnection();
        // The chat window is hidden in multiplayer.
        ReleaseActivePage();
        SetClientMouseCursorDrawFlag(1);
        if (!SinglePlayer())
            ChatShowMsgWin(false);
        // Unless the server page is already active: lists reset, the Gun made, the page loaded.
        // A failed load goes back to MENU_STATE_MAIN_MENU.
        CPageServerSelect& serverPage = GetPageServerSelect();
        if (ActivePage == &serverPage)
            break;
        g_LoginMgr.ResetServerLists();
        g_LoginMgr.CreateGun();
        ReleaseActivePage();
        if (!serverPage.GetDesc().LoadFromFile(GetFullFilename(g_PageServerSelect)))
        {
            CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        serverPage.Create(nullptr, nullptr);
        ActivePage = &serverPage;
        g_ServerSelectActive = 1;
        break;
    }

    case MENU_STATE_ACCOUNT_SELECT:
    {
        // As MENU_STATE_SERVER_SELECT, for the account page.
        ReleaseActivePage();
        SetClientMouseCursorDrawFlag(1);
        if (!SinglePlayer())
            ChatShowMsgWin(false);
        CPageAccountSelect& accountPage = GetPageAccountSelect();
        if (ActivePage == &accountPage)
            break;
        ReleaseActivePage();
        if (!accountPage.GetDesc().LoadFromFile(GetFullFilename(g_PageAccountSelect)))
        {
            CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        accountPage.Create(nullptr, nullptr);
        ActivePage = &accountPage;
        break;
    }

    case MENU_STATE_UNKNOWN_7:
    case MENU_STATE_EXIT:
    case MENU_STATE_QUIT:
        break;

    case MENU_STATE_BACK_TO_CHARACTER_SELECT:
    case MENU_STATE_UNKNOWN_15:
        CurrentState = MENU_STATE_CHARACTER_SELECT;
        break;

    case MENU_STATE_CHARACTER_SELECT:
    {
        // A failed load goes back to MENU_STATE_MAIN_MENU.
        PreConnectReset();
        ReleaseActivePage();
        if (!SinglePlayer())
            ChatShowMsgWin(false);
        CPageCharacterSelect& characterPage = GetPageCharacterSelect();
        if (!characterPage.GetDesc().LoadFromFile(GetFullFilename(g_PageCharacterSelect)))
        {
            CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        characterPage.Create(nullptr, nullptr);
        ActivePage = &characterPage;
        break;
    }

    case MENU_STATE_OPTIONS:
        ReleaseActivePage();
        GetPageOptions().Create(nullptr, nullptr);
        ActivePage = &GetPageOptions();
        break;

    case MENU_STATE_ENTER_GAME:
        EnterGame();
        break;

    case MENU_STATE_CHARACTER_CREATE:
    {
        ReleaseActivePage();
        CPageCharacterCreate& createPage = GetPageCharacterCreate();
        if (!createPage.Load(GetFullFilename(g_PageCharacterCreate)))
        {
            CurrentState = MENU_STATE_CHARACTER_SELECT;
            break;
        }
        ActivePage = &createPage;
        break;
    }

    case MENU_STATE_NEW_GAME:
        // New Game: the Restart.fl record the single-player session listed.
        {
            CharacterSet::CharacterInfo const* const restart = g_LoginMgr.FindRestartCharacter();
            if (restart == nullptr)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                      "E:\\FL\\Scratch\\Source\\Client\\Interface\\Intro.cpp", 0x1d95,
                      "New game character file not found\n");
                CurrentState = MENU_STATE_MAIN_MENU;
            }
            else
            {
                PickedCharacter = restart->ID;
                PickedCharacterValid = 1;
                CurrentState = MENU_STATE_ENTER_GAME;
            }
        }
        break;

    case MENU_STATE_FLASHER:
        // Minimise, run Flasher.exe and wait for it, maximise again.
        ShowWindow(g_Client.Window, SW_MINIMIZE);
        _spawnl(_P_WAIT, "Flasher.exe", "Flasher.exe", nullptr);
        ShowWindow(g_Client.Window, SW_MAXIMIZE);
        break;

    case MENU_STATE_SINGLE_CHARACTER_SELECT:
        EnterSingleCharacterSelect();
        break;

    case MENU_STATE_RETURN_FROM_GAME:
        ReturnFromGame();
        break;

    default:
        break;
    }
    RefreshLoadingProgress();
}

void MenuNavState::EnterMainMenu()
{
    // MENU_STATE_MAIN_MENU: the main menu.
    g_LoginMgr.DestroyGun();

    if (FromMultiplayer != 0)
    {
        // Back from multiplayer: restart the single-player session.
        ShutdownServerConnection();
        ResetMissionOfferAnswer();
        g_LoginMgr.Reset();
        if (!StartSinglePlayer())
            CurrentState = MENU_STATE_QUIT;
    }

    SetClientMouseCursorDrawFlag(1);
    if (ActivePage != nullptr)
    {
        ActivePage->Destroy();
        ActivePage = nullptr;
    }

    CTypeSelect& column = GetTypeSelect();
    column.NextState = MENU_STATE_NONE;
    column.SetAnimating(0);
    column.SetPendingCommand(MENU_STATE_NONE);
    column.Create(nullptr, nullptr);

    // The caption box height is the "Normal" font's line height (unsigned) times 0.002.
    IFont* const normalFont = FindMenuFontImp("Normal");
    float const boxHeight =
        (float)(unsigned)normalFont->GetLineHeight() *
        FONT_LINE_SCALE;

    for (int index = 0; index < 5; ++index)
    {
        CWin3D* const created = WinFactoryCreate("bImg", "StaticControl", &column, nullptr);
        column.SetStatic(index, created);
        if (created == nullptr)
            continue;
        float const posY =
            MAIN_COLUMN_POS_Y0 - (float)index * MAIN_COLUMN_POS_Y_STEP;
        // The same Init flags as the single-player character page's statics.
        Vector const offset = {MAIN_COLUMN_POS_X, posY, MAIN_COLUMN_POS_Z};
        Vector const zeroVector = {0.0f, 0.0f, 0.0f};
        static_cast<CNNStaticControl*>(created)->Init(g_FrontButtonMesh, &offset, nullptr,
                                                     &zeroVector, 0, 0, 0, 1, 1, 0, 1, 0, 0,
                                                     0, &zeroVector);
    }

    for (int index = 0; index < 5; ++index)
    {
        wchar_t caption[0x40];
        GetIDsStringWWithRawFallback(g_MainColumnSlots[index].LabelIDs, caption, 0x40);
        column.GetButtons()[index].Init(&column, caption, MAIN_COLUMN_BOX_WIDTH, boxHeight,
                                   g_MainColumnSlots[index].Command);
    }
    for (int index = 0; index < 5; ++index)
    {
        column.GetButtons()[index].SetHorizontalAlign(FONT_ALIGN_CENTER);
    }
    column.SetAnimTime(-2.0);

    CWin3D* const versionWin = WinFactoryCreate("Version", "TextControl", &column, nullptr);
    column.SetVersion(versionWin);
    if (versionWin != nullptr)
    {
        // The text comes from TEXT_PROP_SET_TEXT below.
        CNNTextControl* const versionText = static_cast<CNNTextControl*>(versionWin);
        Vector const versionPos = {VERSION_POS_X, VERSION_POS_Y, VERSION_POS_Z};
        versionText->Init("Normal", &versionPos, nullptr, MAIN_COLUMN_BOX_WIDTH, boxHeight, 1.0f,
                          0, 1, 0, 0);

        wchar_t format[0x100];
        GetIDsStringWWithRawFallback(IDS_VERSION_FORMAT, format, 0x100);
        // The version word is the high half of g_Client.PackedVersion.
        unsigned const versionWord =
            ((unsigned)g_Client.PackedVersion >> 16) & 0xffff;
        wchar_t text[0x100];
        swprintf(text, 0x100, format, (versionWord >> 8) & 0xff, versionWord & 0xff);
        versionText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
    }

    column.RegisterEvent(USER_CANCEL); // USER_CANCEL
    ActivePage = &column;
    GetPageCharacterSelect().SetCurrentCharacter(g_NoCharacterID);
}

void MenuNavState::EnterLogin()
{
    // MENU_STATE_LOGIN: single player goes to the character page; multiplayer logs in with
    // the account's signature.
    if (SinglePlayer())
    {
        CurrentState = MENU_STATE_SINGLE_CHARACTER_SELECT;
        return;
    }
    LoadingScreenStart();
    // LoadAccount's result is not tested; only VerifyAccount decides.
    CPlayerAccount account;
    account.LoadAccount();
    if (!account.VerifyAccount())
    {
        CurrentState = MENU_STATE_SERVER_SELECT;
        return;
    }
    // LoginToServer sends it.
    g_LoginMgr.SetCreateAccount(1);
    // The login name is the account's signature of the current server's ServerSig.
    g_LoginMgr.SetLoginName(std::wstring(
        account.GetServerSignature(g_LoginMgr.GetCurrentServer().ServerSig.c_str())
            .c_str()));
    g_LoginMgr.SetLoginPassword(std::wstring(L""));
    if (LoginToServer())
    {
        g_LoginMgr.Reset();
        CurrentState = MENU_STATE_CHARACTER_SELECT;
    }
    else
    {
        CurrentState = MENU_STATE_MULTIPLAYER;
    }
}

void MenuNavState::EnterGame()
{
    // MENU_STATE_ENTER_GAME: load the chosen character into the game.
    CLoadingScreen::SetClear(1);
    LoadingScreenStart();
    // With DrawScripts and no reload of the character, the intro base CIntroFocus::Init
    // entered is left.
    if (GetIntroConfigState()->DrawScripts && g_IntroModeLatch != INTRO_MODE_RELOAD_CHARACTER)
        LeaveIntroBase();
    bool selected = false;
    if (PickedCharacterValid != 0)
    {
        selected = g_LoginMgr.SelectCharacterByID(PickedCharacter);
    }
    else
    {
        // The autosave, copied to a local first; none leaves the result false.
        CharacterSet::CharacterInfo const* const autoSave =
            g_LoginMgr.FindAutoSaveCharacter();
        if (autoSave != nullptr)
        {
            CharacterID const local = autoSave->ID;
            selected = g_LoginMgr.SelectCharacterByID(local);
        }
    }
    RefreshLoadingProgress();
    if (selected)
    {
        g_LoginMgr.DestroyGun();
        CurrentState = MENU_STATE_IN_GAME;
    }
    else
    {
        CurrentState = MENU_STATE_SERVER_SELECT;
    }
}

void MenuNavState::EnterSingleCharacterSelect()
{
    // MENU_STATE_SINGLE_CHARACTER_SELECT: the single-player character page.
    ReleaseActivePage();
    // The path is computed before the statics are built.
    char const* const pagePath = GetFullFilename(g_PageCharSelectSingle);
    CPageCharacterSelectSingle& singlePage = GetPageCharacterSelectSingle();
    singlePage.BuildStatics();
    if (singlePage.GetDesc().LoadFromFile(pagePath))
    {
        singlePage.Create(nullptr, nullptr);
        ActivePage = &singlePage;
    }
    else
    {
        singlePage.SetSlideT(-2.0);
        CurrentState = MENU_STATE_MAIN_MENU;
    }
}

void MenuNavState::ReturnFromGame()
{
    // MENU_STATE_RETURN_FROM_GAME: back from the game. To the character list ->
    // MENU_STATE_CHARACTER_SELECT; otherwise the character by the player's kept name, and on
    // success straight back into the game (MENU_STATE_IN_GAME).
    if (g_LoginMgr.RequestCharacterInfo() == 0)
    {
        return;
    }
    if (g_IntroModeLatch == INTRO_MODE_CHARACTER_SELECT)
    {
        CurrentState = MENU_STATE_CHARACTER_SELECT;
        return;
    }
    // The original faults inside FindCharacterByName when the character is no longer in the
    // list; here the character list is shown then, as the branch above does.
    CharacterSet::CharacterInfo* const character =
        g_LoginMgr.FindCharacterByName(GetPlayerCharacterName());
    if (character == nullptr)
    {
        CurrentState = MENU_STATE_CHARACTER_SELECT;
        return;
    }
    if (g_LoginMgr.SelectCharacter(character))
    {
        CurrentState = MENU_STATE_IN_GAME;
    }
}

// Retail: 0x00573eb0
int MenuNavState::Update(float deltaSeconds)
{
    int transitionCode = CLIENT_STATE_STAY;
    bool didEnter = false;

    // Leave the old state, enter the new one, until it settles.
    while (CurrentState != PrevState)
    {
        didEnter = true;
        RefreshLoadingProgress();
        int const leaving = PrevState;
        // The original also formats "ExitState %d\n" into a local nothing reads; that is left
        // out.

        if (leaving == MENU_STATE_SERVER_SELECT)
        {
            g_ServerSelectActive = 0;
        }
        else if (leaving == MENU_STATE_OPTIONS)
        {
            if (g_OptionsChild_67c20c == nullptr || !g_OptionsChild_67c20c->HasFlag(WIN3D_ACTIVE))
            {
                CurrentState = MENU_STATE_MAIN_MENU;
                if (g_OptionsChild_67c20c != nullptr)
                    delete g_OptionsChild_67c20c;
                g_OptionsChild_67c20c = nullptr;
            }
        }

        RefreshLoadingProgress();
        PrevState = CurrentState;
        EnterState(CurrentState);
        RefreshLoadingProgress();
    }

    // Per-state poll: a byte table over CurrentState - 1; index 10 polls nothing.
    static unsigned char const POLL_INDEX[20] = {0, 10, 10, 10, 1, 2, 10, 10, 3, 4,
                                                 10, 10, 5, 6, 10, 10, 7, 8, 10, 9};
    unsigned const pollSlot = (unsigned)(CurrentState - 1);
    unsigned char const poll = pollSlot < 20 ? POLL_INDEX[pollSlot] : 10;
    switch (poll)
    {
    case 0:
    {
        // MENU_STATE_MAIN_MENU: not cleared here -- EnterMainMenu clears it.
        int const next = GetTypeSelect().NextState;
        if (next != MENU_STATE_NONE)
        {
            CurrentState = next;
            if (next == MENU_STATE_ENTER_GAME)
                RefreshLoadingProgress();
        }
        break;
    }
    case 1:
    {
        // MENU_STATE_SERVER_SELECT: cleared once taken.
        CPageServerSelect& serverPage = GetPageServerSelect();
        if (serverPage.Result != MENU_STATE_NONE)
        {
            CurrentState = serverPage.Result;
            serverPage.Result = MENU_STATE_NONE;
        }
        break;
    }
    case 2:
    {
        // MENU_STATE_ACCOUNT_SELECT: cleared once taken.
        CPageAccountSelect& accountPage = GetPageAccountSelect();
        if (accountPage.Result != MENU_STATE_NONE)
        {
            CurrentState = accountPage.Result;
            accountPage.Result = MENU_STATE_NONE;
        }
        break;
    }
    case 3:
    {
        // MENU_STATE_CHARACTER_SELECT. When reloading the character, the no-server-notify flag
        // is cleared a second time.
        CPageCharacterSelect& characterPage = GetPageCharacterSelect();
        if (characterPage.GetLoadRequested() != 0)
        {
            if (GetIntroConfigState()->DrawScripts)
                LeaveIntroBase();
            if (g_IntroModeLatch == INTRO_MODE_RELOAD_CHARACTER)
                SetClientLocationNoServerNotify(false);
            characterPage.SetIntroBaseLeft(1);
        }
        // The Result field is not cleared.
        if (characterPage.GetResult() != MENU_STATE_NONE)
        {
            CurrentState = characterPage.GetResult();
            PickedCharacter = characterPage.GetSelectedCharacter();
            PickedCharacterValid = 1;
        }
        break;
    }
    case 4:
    {
        // MENU_STATE_OPTIONS.
        CPageOptions& options = GetPageOptions();
        CWinControl* const preferences = options.Preferences;
        if (preferences == nullptr)
        {
            CurrentState = MENU_STATE_MAIN_MENU;
            options.Result = MENU_STATE_NONE;
            break;
        }
        // CNNPreferences::m_Closed, set by its close paths and by a failed Create.
        bool const closed = static_cast<CNNPreferences*>(preferences)->IsClosed();
        if (closed)
        {
            CWin3D::DeleteTree(preferences);
            options.Preferences = nullptr;
            CurrentState = MENU_STATE_MAIN_MENU;
            options.Result = MENU_STATE_NONE;
            break;
        }
        if (options.Result != MENU_STATE_NONE)
        {
            CurrentState = options.Result;
            options.Result = MENU_STATE_NONE;
        }
        break;
    }
    case 5:
        // MENU_STATE_QUIT: the single-player start failed -- CLIENT_STATE_QUIT.
        transitionCode = CLIENT_STATE_QUIT;
        break;
    case 6:
    {
        // MENU_STATE_CHARACTER_CREATE. The field is not cleared.
        CPageCharacterCreate& createPage = GetPageCharacterCreate();
        if (createPage.HasResult())
            CurrentState = createPage.GetResult();
        break;
    }
    case 7:
        // MENU_STATE_FLASHER: no poll.
        break;
    case 8:
    {
        // MENU_STATE_SINGLE_CHARACTER_SELECT. Unlike MENU_STATE_CHARACTER_SELECT there is no
        // write for the character reload.
        CPageCharacterSelectSingle& singlePage = GetPageCharacterSelectSingle();
        if (singlePage.GetLoadRequested() != 0)
        {
            if (GetIntroConfigState()->DrawScripts)
                LeaveIntroBase();
            singlePage.SetIntroBaseLeft(1);
        }
        // The Result field is not cleared.
        if (singlePage.GetResult() != MENU_STATE_NONE)
        {
            CurrentState = singlePage.GetResult();
            PickedCharacter = singlePage.GetSelectedCharacter();
            PickedCharacterValid = 1;
        }
        break;
    }
    case 9:
        // MENU_STATE_IN_GAME: into the game -- CLIENT_STATE_BASE when the player has a base,
        // else CLIENT_STATE_SPACE.
        transitionCode =
            (GetPlayerBaseID() & 0x3fffffff) != 0 ? CLIENT_STATE_BASE : CLIENT_STATE_SPACE;
        break;
    default:
        break;
    }

    // No camera (the original passes null on every path): the mixer keeps its listener. dt is the uncapped argument.
    SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
    TickClientSoundMixer(nullptr, deltaSeconds);

    if (didEnter)
    {
        return transitionCode;
    }
    if (!GetIntroConfigState()->DrawScripts)
        return transitionCode;

    // Capped at 0.2; a NaN passes the cap unchanged.
    double dt = (double)deltaSeconds;
    if (dt > 0.2)
        dt = 0.2;
    // Whole milliseconds go to the script manager; the remainder is computed from the sum
    // rounded to float, while floor() takes the unrounded sum.
    double const sum = (double)ScriptTimeRemainder + dt;
    float const sumAsFloat = (float)sum;
    double const milliseconds = floor(sum * 1000.0);
    ScriptTimeRemainder =
        (float)((double)sumAsFloat - milliseconds * 0.001);
    g_GFScriptManager.Update((int)milliseconds);

    float const dtFloat = (float)dt;
    TickClientLocationController(dtFloat);

    // Room objects get the capped double.
    std::list<CRoomObject*>& objects = GetRoomObjectList();
    for (std::list<CRoomObject*>::iterator it = objects.begin(); it != objects.end(); ++it)
    {
        CRoomObject* const object = *it;
        if (object->NoUpdate == 0)
            object->Update(dt);
    }

    // The material animation tick takes the uncapped argument.
    CRoomCamera::UpdateLetterbox(static_cast<CRoomCamera*>(GetClientRoomCamera()), dtFloat);
    UpdateFade(dtFloat);
    TickMaterialAnimationPlayback(deltaSeconds);

    if (BeginClientRenderFrame())
    {
        CLoadingScreen::Reset();
        Win3DSetViewport(nullptr, g_IntroCpp, 0x1ac7);
        Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
        DrawClientLocation();
        // Widescreen, which the original does not have: the logo sits in the top left of its
        // 4:3 picture and goes with the main menu column to the left edge
        // (WidescreenHUDShiftScope.cpp).
        ImageSetWidescreenAlign(-1);
        LogoImage.Draw();
        ImageSetWidescreenAlign(0);
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);
        Win3DDrawAll();
        if (!IsClientServerTickPaused())
            DrawFade(GetClientRoomCamera());
        Sleep(0);
        EndClientRenderScene();
        PresentClientRenderFrame();
    }

    // Once: the loading screen gets its progress bar, drops the startup picture and stops
    // clearing.
    if (LoadingScreenSettled != 0)
        return transitionCode;

    LoadingScreenCreateProgressBar();
    CLoadingScreen::ReleaseImage();
    CLoadingScreen::SetClear(0);
    LoadingScreenSettled = 1;

    return transitionCode;
}

// Types and helpers local to this file.
namespace
{
    // The main-menu client state: an IEnvironment that runs MenuNavState. One static
    // instance; the constructor and destructor are the implicit ones.
    struct CIntroFocus : public IEnvironment  // retail: IntroFocus
    {
    private:
        MenuNavState m_Nav;

    public:
        // Retail: 0x0043d8f0
        bool OnKeyMessage(unsigned a, unsigned message, unsigned b, unsigned c) override
        {
            (void)a;
            (void)message;
            (void)b;
            (void)c;
            return false;
        }

        // Retail: 0x004b50e0
        bool Slot01(unsigned a, unsigned b, unsigned c) override
        {
            (void)a;
            (void)b;
            (void)c;
            return false;
        }

        // Retail: 0x004b50e0
        bool OnMouseMove(unsigned a, unsigned b, unsigned long packed) override
        {
            (void)a;
            (void)b;
            (void)packed;
            return false;
        }

        // Retail: 0x0043d8f0
        bool OnMouseButton(unsigned a, unsigned message, unsigned b, unsigned long packed) override
        {
            (void)a;
            (void)message;
            (void)b;
            (void)packed;
            return false;
        }

        // Retail: 0x004b50e0
        bool Slot04(unsigned a, unsigned b, unsigned c) override
        {
            (void)a;
            (void)b;
            (void)c;
            return false;
        }

        // Retail: 0x00401e90
        void Slot05() override
        {
        }

        // Retail: 0x0053e4a0
        void Slot06(unsigned a) override
        {
            (void)a;
        }

        // The environment type the client state code tests for.
        // Retail: 0x00517320
        int GetEnvironmentType() override
        {
            return ENVIRONMENT_INTRO;
        }

        // Retail: 0x00401e90
        void PreInit() override
        {
        }

        // Retail: 0x00401e90
        void Shutdown() override
        {
        }

        // Retail: 0x00401e90
        void Slot10() override
        {
        }

        // The same body as the gameflow state's: ResetGameflowRoomLetterbox, which needs
        // neither argument.
        // Retail: 0x00437400
        void Resize(int width, int height) override
        {
            (void)width;
            (void)height;
            ResetGameflowRoomLetterbox();
        }

        // Retail: 0x00573860
        bool Init(int param) override
        {
            // Param is not read.
            (void)param;
            ShutdownServerConnection();
            ResetMissionOfferAnswer();
            g_LoginMgr.Reset();
            m_Nav.PickedCharacterValid = 0;
            m_Nav.PrevState = MENU_STATE_NONE;

            // Latch = request, request = INTRO_MODE_NONE.
            MenuNavConsumeIntroModeRequest();
            IntroMode const latch = MenuNavGetIntroModeLatch();
            if (latch == INTRO_MODE_CHARACTER_SELECT || latch == INTRO_MODE_RELOAD_CHARACTER)
            {
                m_Nav.CurrentState = MENU_STATE_RETURN_FROM_GAME; // back from the game
            }
            else if (latch == INTRO_MODE_SERVER_SELECT)
            {
                m_Nav.CurrentState = MENU_STATE_SERVER_SELECT; // CPageServerSelect
            }
            else
            {
                // INTRO_MODE_NONE and INTRO_MODE_UNKNOWN_1 start at the column; any other latch
                // keeps CurrentState. Both start the single-player session; failure ->
                // MENU_STATE_QUIT.
                if (latch == INTRO_MODE_NONE || latch == INTRO_MODE_UNKNOWN_1)
                    m_Nav.CurrentState = MENU_STATE_MAIN_MENU;
                if (!m_Nav.StartSinglePlayer())
                    m_Nav.CurrentState = MENU_STATE_QUIT;
            }

            // The logo load's result is not read.
            m_Nav.ActivePage = nullptr;
            m_Nav.LogoImage.Load(GetIntroConfigState()->Logo.Text);

            // With DrawScripts and no reload of the character, the intro base is entered.
            // The location controller's no-server-notify flag is set before any base work, so
            // LoadLocationBase returns before server synchronization or looking up the
            // player's as-yet-unset system id.
            if (!GetIntroConfigState()->DrawScripts || latch == INTRO_MODE_RELOAD_CHARACTER)
                return true;

            // intro.ini's pick of the intro base.
            int const pick = GetIntroConfigState()->IntroBasePick;
            SetClientLocationNoServerNotify(true);
            char const* baseNickname = "Intro1_Base";
            if (pick == 1)
                baseNickname = "Intro2_Base";
            else if (pick == 2)
                baseNickname = "Intro3_Base";
            unsigned const baseID = Universe::GetBaseID(baseNickname);

            MouseSetCursor("Arrow", true);
            SetClientMouseCursorDrawFlag(1);
            m_Nav.LoadingScreenSettled = 0;
            m_Nav.ScriptTimeRemainder = 0.0f;
            SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
            SetFadeImmediate(1.0f);
            SetFadeTarget(0.0f,
                          static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
            // The gameflow script manager takes id 0xf.
            g_GFScriptManager.RegisterEvents();
            m_Nav.ScriptTimeRemainder = 0.0f;
            ResetClientLocationController();
            EnterClientLocationBase(baseID);
            CNavBar::DestroyBar();
            return true;
        }

        // Retail: 0x00573c00
        void Destroy() override
        {
            m_Nav.ReleaseActivePage();
            GetTypeSelect().Destroy();
            GetPageCharacterSelect().Destroy();
            GetPageCharacterSelectSingle().Destroy();
            GetPageCharacterCreate().Destroy();
            GetPageServerSelect().Destroy();
            GetPageAccountSelect().Destroy();
            GetPageOptions().Destroy();
            m_Nav.LogoImage.Release();
        }

        int Update(float deltaSeconds) override
        {
            // The whole CIntroFocus frame, the scene step and the draw included. The column's
            // mouse input arrives through the Win3D manager, not through this method.
            return m_Nav.Update(deltaSeconds);
        }
    };

    CIntroFocus g_IntroFocus;
} // namespace

// Retail: 0x00575430
IEnvironment* GetIntroFocusState()
{
    return &g_IntroFocus;
}

IntroMode MenuNavGetIntroModeLatch()
{
    return g_IntroModeLatch;
}

void MenuNavSetIntroModeRequest(IntroMode mode)
{
    // Consumed into the latch at menu Init.
    g_IntroModeRequest = mode;
}

IntroMode MenuNavGetIntroModeRequest()
{
    return g_IntroModeRequest;
}

// Retail: 0x00564b20
bool MenuNavIsServerSelectActive()
{
    // Read by WaitForServerResponse.
    return g_ServerSelectActive != 0;
}

void MenuNavConsumeIntroModeRequest()
{
    g_IntroModeLatch = g_IntroModeRequest;
    g_IntroModeRequest = INTRO_MODE_NONE;
}

// The column's CTextMsgButtons get the mouse as in the original: MouseDispatchEvents ->
// KeyMapRouteMouseEvent -> commands 4..13 -> CWin3DInputHandler::Handle -> Win3DPick ->
// MouseEvent; the hover from Win3DUpdateAll, the draw from Win3DDrawAll.
