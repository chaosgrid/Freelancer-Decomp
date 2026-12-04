// IntroFocus, the main-menu client state: the state object and its Init and Destroy, starting
// a single-player session, the EnterState switch that builds each menu page, the Update that
// moves between states, and the intro mode request accessors. Declared in MenuNavState.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class IntroFocus.

#include "MenuNavState.h"

#include "Core/Player.h"
#include "Core/FrameTick.h" // FUN_0041b2e0
#include "Core/RenderMgr.h" // FUN_00424f30 / FUN_00425080 / FUN_00425140
#include "Core/ClientState.h"
#include "NeuroNet/Chat/ChatInit.h"    // ChatShowMsgWin (FUN_0046a4a0)
#include "NeuroNet/Chat/MsgWin.h" // ChatCreateMsgWin (FUN_0046b580)
#include "Network/ConnectFlow.h" // PreConnectReset (FUN_004c4a80)
#include "DACOM/DACOM.h" // FDUMP
#include "Core/DataConfigProgress.h" // GetIntroConfigState (drawScripts, DAT_00614a9c)
#include "Common/Graphics/FadeToBlack.h" // SetFadeImmediate / SetFadeTarget (FUN_00412070 / FUN_00412050)
#include "Common/Fonts/FontImp.h"
#include "GameFlow/Thorn/Script.h" // g_GFScriptManager (DAT_0066d2d0)
#include "Core/Globals.h"
#include "Core/FrameTimer.h"
#include "GameFlow/LocationController.h" // LeaveClientLocationBase (FUN_0043b3e0)
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/LoadingScreen.h"
#include "Network/LoginMgr.h"
#include "Common/Audio/ClientSoundArch.h" // TickClientSoundMixer (FUN_00428040)
#include "NeuroNet/NNPreferences.h"  // CNNPreferences::bClosed (+0x32c)
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "PageAccountSelect.h" // PageAccountSelect (DAT_0067aa10)
#include "PageCharacterCreate.h" // CPageCharacterCreate (DAT_0067a890)
#include "PageCharacterSelect.h" // PageCharacterSelect (DAT_0067b180), g_NoCharacterID
#include "PageCharacterSelectSingle.h" // PageCharacterSelectSingle (DAT_0067ae10)
#include "PageServerSelect.h"  // PageServerSelect (DAT_0067ab20)
#include "PageOptions.h"
#include "Space/PlayerSpawn.h" // ResetMissionOfferAnswerRetail (FUN_004c55b0)
#include "GameFlow/RoomCamera.h"  // CRoomCamera (FUN_0041a140's receiver)
#include "GameFlow/RoomControl.h" // GetRoomObjectList (FUN_005593c0), CRoomObject
#include "Network/ServerConnect.h"
#include "Common/Audio/SoundConfig.h" // SetClientAudioMode (FUN_00428030)
#include "Space/Letterbox.h" // UpdateRoomLetterbox (FUN_0041a140)
#include "Interface/Controls/TextWin.h"
#include "TypeSelect.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Interface/Win3D.h"           // Win3DDrawAll (FUN_0059e300)
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h" // Win3DSetViewport / Win3DSetPipelineClearColor
#include "Interface/WinFactory.h"
#include "Interface/WinControl.h"

#include "GameFlow/GF.h"         // ResetGameflowRoomLetterbox (IntroFocus slot 11)
#include "GameFlow/NavBar.h"     // NavBarDestroy (FUN_00442130)

#include "Common/PlayerAccount.h" // CPlayerAccount (cases 2 and 4)
#include "Common/CmnMisc.h" // SinglePlayer, SetMultiPlayer, GetFullFilename
#include "Common/Universe.h" // Universe::GetBaseID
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

namespace
{
    // .rdata:005e2724 -- the source name of the driver's frame.
    char const g_IntroCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\Intro.cpp";

    // EnterState case 1 column: y = y0 - i * YStep.
    float const MAIN_COLUMN_POS_X = -0.330000013f; // 0xbea8f5c3
    float const MAIN_COLUMN_POS_Z = -1.0f;         // 0xbf800000
    float const MAIN_COLUMN_POS_Y0 = 0.155000001f; // DAT_005e3210
    float const MAIN_COLUMN_POS_Y_STEP = 0.081500001f; // DAT_005e3214
    float const MAIN_COLUMN_BOX_WIDTH = 0.25f;
    float const FONT_LINE_SCALE = 0.002f;         // DAT_005e2554

    // The "Version" TextControl position.
    float const VERSION_POS_X = 0.319999993f;  // 0x3ea3d70a
    float const VERSION_POS_Y = -0.349999994f; // 0xbeb33333
    float const VERSION_POS_Z = -1.0f;         // 0xbf800000

    char const g_FrontButtonMesh[] = "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";
    char const g_ShortOptionsBox[] = "Interface\\NeuroNet\\Inventory\\FRONT_shortoptions_box.cmp";
    char const g_InfoWindowMesh[] = "Interface\\LoadSave\\FRONT_infowindow.cmp";

    char const g_PageServerSelect[] = "Interface\\intro\\PAGE_ServerSelect.page";
    char const g_PageAccountSelect[] = "Interface\\intro\\PAGE_AccountSelect.page";
    char const g_PageCharacterSelect[] = "Interface\\intro\\PAGE_CharacterSelect.page";
    char const g_PageCharacterCreate[] = "Interface\\intro\\PAGE_CharacterCreate.page";
    char const g_PageCharSelectSingle[] = "Interface\\intro\\PAGE_CharSelectSingle.page";

    // The five TextMsgButtons: caption IDS and ProcessMessage command.
    struct MainColumnSlot
    {
        unsigned labelIDs;
        int command;
    };

    MainColumnSlot const g_MainColumnSlots[5] = {
        {0x4f4u, MENU_STATE_NEW_GAME},
        {0x4f5u, MENU_STATE_LOAD_GAME},
        {0x4f6u, MENU_STATE_MULTIPLAYER},
        {0x4f8u, MENU_STATE_OPTIONS},
        {0x4f9u, MENU_STATE_EXIT},
    };

    // DAT_0067c200 request / DAT_0067c1fc latch.
    int g_IntroModeRequest = 0; // DAT_0067c200
    int g_IntroModeLatch = 0;   // DAT_0067c1fc

    // DAT_0067c204 -- set by case 5, cleared when state 5 is left.
    unsigned char g_ServerSelectActive = 0;
    // DAT_0067c20c -- a Win3D the driver deletes when state 10 is left while it is inactive.
    // Nothing in retail writes a non-null value (its only references are two reads and a clear
    // in FUN_00573c00, and its address is never taken), so it stays null.
    CWin3D* g_OptionsChild_67c20c = nullptr;

    // The intro base teardown the driver inlines three times (Update's character-select polls
    // and EnterState case 12). The last store clears LocationController +0x5a (DAT_00668762),
    // which LoadLocationBase reads through `this`.
    void LeaveIntroBase()
    {
        LeaveClientLocationBase();
        g_GFScriptManager.Shutdown();
        SetPlayerBaseIDRetail(0);
        SetPlayerLocationIDRetail(0);
        SetFadeImmediate(1.0f);
        SetFadeTarget(0.0f, static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
        SetClientLocationNoServerNotify(false);
    }

    // Retail inlines this at each page change; `this` is never tested.
    void ReleaseActivePageInternal(MenuNavState* nav)
    {
        if (nav->m_ActivePage != nullptr)
        {
            nav->m_ActivePage->Destroy();
            nav->m_ActivePage = nullptr;
        }
    }

    // Case 18's five chrome statics are members of PageCharacterSelectSingle (DAT_0067ae10,
    // +0xf4..+0x104); case 18 stores them absolutely (DAT_0067af04..DAT_0067af14), the page's
    // methods read them through `this`.
    struct Case18Static
    {
        char const* nickname;
        char const* mesh;
        Vector offset;
    };

    Case18Static const g_Case18Statics[5] = {
        {"bImg", g_FrontButtonMesh, {-0.34799999f, 0.19499999f, -1.0f}},
        {"bImg", g_FrontButtonMesh, {-0.34900001f, 0.11050000f, -1.0f}},
        {"bImg", g_FrontButtonMesh, {-0.34900001f, 0.029999999f, -1.0f}},
        {"bigBox", g_ShortOptionsBox, {0.019999999f, -0.019999999f, -0.98000002f}},
        {"smallBox", g_InfoWindowMesh, {-0.34999999f, -0.19699999f, -1.0f}},
    };

    CWin3D*& Case18StaticSlot(CPageCharacterSelectSingle& page, int index)
    {
        if (index < 3)
            return page.m_ButtonImages[index];
        if (index == 3)
            return page.m_BigBox;
        return page.m_SmallBox;
    }

    // Built before the page is loaded. Init's flags: NoWireRender, NoColoring and NoClearRender
    // set, the rest clear. The three "bImg" skip the Init on a null create; "bigBox" and
    // "smallBox" have no null test, as retail. Every entry into case 18 builds them again (no
    // latch; the page's Destroy on the way out destroys the old ones as its children).
    void EnterCase18Chrome(CPageCharacterSelectSingle& page)
    {
        Vector const zero = {0.0f, 0.0f, 0.0f};
        for (int index = 0; index < 5; ++index)
        {
            Case18Static const& slot = g_Case18Statics[index];
            CWin3D* const created = WinFactoryCreate(slot.nickname, "StaticControl", &page, nullptr);
            Case18StaticSlot(page, index) = created;
            if (index < 3 && created == nullptr)
                continue;
            static_cast<CNNStaticControl*>(created)->Init(slot.mesh, &slot.offset, nullptr, &zero, 0, 0,
                                                         0, 1, 1, 0, 1, 0, 0, 0, &zero);
        }
    }
}

void MenuEnterStateReleaseActivePage(MenuNavState* nav)
{
    ReleaseActivePageInternal(nav);
}

bool MenuNavState::StartSinglePlayer()
{
    // FUN_005739c0 (thiscall on the IntroFocus).
    SetMultiPlayer(false);
    m_FromMultiplayer = 0;
    ChatDestroyMsgWin();
    g_LoginMgr.m_LoginName = L"SinglePlayer";
    g_LoginMgr.m_LoginPassword = L"";
    g_LoginMgr.m_ServerPassword = L"";
    if (!ConnectToServer(g_Display.m_INIPath.m_Text))
        return false;
    if (!LoginToServer())
        return false;
    g_LoginMgr.Reset();
    g_LoginMgr.ReloadFactions();
    return g_LoginMgr.RequestCharacterInfo() != 0;
}

namespace
{
    // EnterState case 1: the main menu.
    void EnterCase1(MenuNavState* nav)
    {
        g_LoginMgr.DestroyGun();

        if (nav->m_FromMultiplayer != 0)
        {
            // Back from multiplayer: restart the single-player session (retail inlines
            // MenuNavState::StartSinglePlayer here).
            ShutdownServerConnection();
            ResetMissionOfferAnswerRetail();
            g_LoginMgr.Reset();
            if (!nav->StartSinglePlayer())
                nav->m_CurrentState = MENU_STATE_QUIT;
        }

        SetClientMouseCursorDrawFlag(1);
        if (nav->m_ActivePage != nullptr)
        {
            nav->m_ActivePage->Destroy();
            nav->m_ActivePage = nullptr;
        }

        CTypeSelect& column = GetTypeSelect();
        column.m_NextState = 0;
        column.m_Animating = 0;
        column.m_PendingCommand = 0;
        column.Create(nullptr, nullptr);

        // The caption box height is the "Normal" font's line height (unsigned) times 0.002.
        IFont* const normalFont = FindMenuFontImp("Normal");
        float const boxHeight =
            (float)(unsigned)normalFont->GetLineHeight() *
            FONT_LINE_SCALE;

        for (int index = 0; index < 5; ++index)
        {
            CWin3D* const created = WinFactoryCreate("bImg", "StaticControl", &column, nullptr);
            column.m_Statics[index] = created;
            if (created == nullptr)
                continue;
            float const posY =
                MAIN_COLUMN_POS_Y0 - (float)index * MAIN_COLUMN_POS_Y_STEP;
            // The same Init flags as case 18's statics.
            Vector const offset = {MAIN_COLUMN_POS_X, posY, MAIN_COLUMN_POS_Z};
            Vector const zeroVector = {0.0f, 0.0f, 0.0f};
            static_cast<CNNStaticControl*>(created)->Init(g_FrontButtonMesh, &offset, nullptr,
                                                         &zeroVector, 0, 0, 0, 1, 1, 0, 1, 0, 0,
                                                         0, &zeroVector);
        }

        for (int index = 0; index < 5; ++index)
        {
            wchar_t caption[0x40];
            GetIDsStringWWithRawFallback(g_MainColumnSlots[index].labelIDs, caption, 0x40);
            column.m_Buttons[index].Init(&column, caption, MAIN_COLUMN_BOX_WIDTH, boxHeight,
                                       g_MainColumnSlots[index].command);
        }
        for (int index = 0; index < 5; ++index)
        {
            column.m_Buttons[index].m_HAlign = 1; // centred
            column.m_Buttons[index].SetFlagsE4E5(1, 1);
        }
        column.m_AnimTime = -2.0;

        CWin3D* const versionWin = WinFactoryCreate("Version", "TextControl", &column, nullptr);
        column.m_Version = versionWin;
        if (versionWin != nullptr)
        {
            // The text comes from property 0x1d below.
            CNNTextControl* const versionText = static_cast<CNNTextControl*>(versionWin);
            Vector const versionPos = {VERSION_POS_X, VERSION_POS_Y, VERSION_POS_Z};
            versionText->Init("Normal", &versionPos, nullptr, MAIN_COLUMN_BOX_WIDTH, boxHeight, 1.0f,
                              0, 1, 0, 0);

            wchar_t format[0x100];
            GetIDsStringWWithRawFallback(IDS_VERSION_FORMAT, format, 0x100);
            // The version word is the high half of g_Client.packedVersion (DAT_0067ecba).
            unsigned const versionWord =
                ((unsigned)g_Client.packedVersion >> 16) & 0xffff;
            wchar_t text[0x100];
            swprintf(text, 0x100, format, (versionWord >> 8) & 0xff, versionWord & 0xff);
            versionText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(text), 0);
        }

        column.RegisterEvent(USER_CANCEL); // USER_CANCEL
        nav->m_ActivePage = &column;
        GetPageCharacterSelect().m_CurrentCharacter = g_NoCharacterID;
    }
}

void MenuNavState::EnterState(int state)
{
    // FUN_005743a0 (thiscall, RET 4). No test of `this`. Retail also sprintf()s
    // "EnterState %d\n" into a local nobody reads; not ported.
    RefreshLoadingProgress();

    switch (state)
    {
    case MENU_STATE_MAIN_MENU:
        EnterCase1(this);
        break;

    case MENU_STATE_LOGIN:
        if (SinglePlayer())
        {
            m_CurrentState = MENU_STATE_SINGLE_CHARACTER_SELECT;
        }
        else
        {
            LoadingScreenStart();
            // LoadAccount's result is not tested; only VerifyAccount decides.
            CPlayerAccount account;
            account.LoadAccount();
            if (!account.VerifyAccount())
            {
                m_CurrentState = MENU_STATE_SERVER_SELECT;
                break;
            }
            // CLoginMgr +0x1a8 -- LoginToServer sends it.
            g_LoginMgr.m_CreateAccount = 1;
            // The login name is the account's signature of the current server's +0x64 string.
            g_LoginMgr.m_LoginName = std::wstring(
                account.GetServerSignature(g_LoginMgr.GetCurrentServer().serverSig.c_str())
                    .c_str());
            g_LoginMgr.m_LoginPassword = std::wstring(L"");
            if (LoginToServer())
            {
                g_LoginMgr.Reset();
                m_CurrentState = MENU_STATE_CHARACTER_SELECT;
            }
            else
            {
                m_CurrentState = MENU_STATE_MULTIPLAYER;
            }
        }
        break;

    case MENU_STATE_LOAD_GAME:
        m_CurrentState = MENU_STATE_LOGIN;
        break;

    case MENU_STATE_MULTIPLAYER:
        // Multiplayer.
        ShutdownServerConnection();
        ResetMissionOfferAnswerRetail();
        g_LoginMgr.Reset();
        SetMultiPlayer(true);
        m_FromMultiplayer = 1;
        ChatCreateMsgWin();
        m_CurrentState = MENU_STATE_SERVER_SELECT;
        {
            // No account or a failed check -> state 6, the account page.
            CPlayerAccount account;
            if (!account.LoadAccount() || !account.VerifyAccount())
                m_CurrentState = MENU_STATE_ACCOUNT_SELECT;
        }
        LoadingScreenStart();
        break;

    case MENU_STATE_SERVER_SELECT:
    {
        GetPageCharacterSelect().m_CurrentCharacter = g_NoCharacterID;
        LoadingScreenStart();
        ShutdownServerConnection();
        // The chat window is hidden in multiplayer.
        ReleaseActivePageInternal(this);
        SetClientMouseCursorDrawFlag(1);
        if (!SinglePlayer())
            ChatShowMsgWin(false);
        // Unless the server page is already active: lists reset, the Gun made, the page loaded.
        // A failed load goes back to state 1.
        CPageServerSelect& serverPage = GetPageServerSelect();
        if (m_ActivePage == &serverPage)
            break;
        g_LoginMgr.ResetServerLists();
        g_LoginMgr.CreateGun();
        ReleaseActivePageInternal(this);
        if (!serverPage.m_Desc.LoadFromFile(GetFullFilename(g_PageServerSelect)))
        {
            m_CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        serverPage.Create(nullptr, nullptr);
        m_ActivePage = &serverPage;
        g_ServerSelectActive = 1;
        break;
    }

    case MENU_STATE_ACCOUNT_SELECT:
    {
        // As case 5, for the account page.
        ReleaseActivePageInternal(this);
        SetClientMouseCursorDrawFlag(1);
        if (!SinglePlayer())
            ChatShowMsgWin(false);
        CPageAccountSelect& accountPage = GetPageAccountSelect();
        if (m_ActivePage == &accountPage)
            break;
        ReleaseActivePageInternal(this);
        if (!accountPage.m_Desc.LoadFromFile(GetFullFilename(g_PageAccountSelect)))
        {
            m_CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        accountPage.Create(nullptr, nullptr);
        m_ActivePage = &accountPage;
        break;
    }

    case 7:
    case MENU_STATE_EXIT:
    case MENU_STATE_QUIT:
        break;

    case 8:
    case 15:
        m_CurrentState = MENU_STATE_CHARACTER_SELECT;
        break;

    case MENU_STATE_CHARACTER_SELECT:
    {
        // A failed load goes back to state 1.
        PreConnectReset();
        ReleaseActivePageInternal(this);
        if (!SinglePlayer())
            ChatShowMsgWin(false);
        CPageCharacterSelect& characterPage = GetPageCharacterSelect();
        if (!characterPage.m_Desc.LoadFromFile(GetFullFilename(g_PageCharacterSelect)))
        {
            m_CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        characterPage.Create(nullptr, nullptr);
        m_ActivePage = &characterPage;
        break;
    }

    case MENU_STATE_OPTIONS:
        ReleaseActivePageInternal(this);
        GetPageOptions().Create(nullptr, nullptr);
        m_ActivePage = &GetPageOptions();
        break;

    case MENU_STATE_ENTER_GAME:
        // Load the chosen character into the game.
        {
            LoadingScreenSetClear(1);
            LoadingScreenStart();
            // With drawScripts (DAT_00614a9c) and latch != 4, the intro base IntroFocus::Init
            // entered is left.
            if (GetIntroConfigState()->drawScripts && g_IntroModeLatch != 4)
                LeaveIntroBase();
            bool selected = false;
            if (m_HasCharacterPick != 0)
            {
                selected = g_LoginMgr.SelectCharacterByID(m_CharacterID);
            }
            else
            {
                // The autosave, copied to a local first; none leaves the result false.
                CharacterSet::CharacterInfo const* const autoSave =
                    g_LoginMgr.FindAutoSaveCharacter();
                if (autoSave != nullptr)
                {
                    CharacterID const local = autoSave->id;
                    selected = g_LoginMgr.SelectCharacterByID(local);
                }
            }
            RefreshLoadingProgress();
            if (selected)
            {
                g_LoginMgr.DestroyGun();
                m_CurrentState = MENU_STATE_IN_GAME;
            }
            else
            {
                m_CurrentState = MENU_STATE_SERVER_SELECT;
            }
        }
        break;

    case MENU_STATE_CHARACTER_CREATE:
    {
        ReleaseActivePageInternal(this);
        CPageCharacterCreate& createPage = GetPageCharacterCreate();
        if (!createPage.Load(GetFullFilename(g_PageCharacterCreate)))
        {
            m_CurrentState = MENU_STATE_CHARACTER_SELECT;
            break;
        }
        m_ActivePage = &createPage;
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
                m_CurrentState = MENU_STATE_MAIN_MENU;
            }
            else
            {
                m_CharacterID = restart->id;
                m_HasCharacterPick = 1;
                m_CurrentState = MENU_STATE_ENTER_GAME;
            }
        }
        break;

    case MENU_STATE_FLASHER:
        // Minimise, run Flasher.exe and wait for it, maximise again.
        ShowWindow(g_Client.window, SW_MINIMIZE);
        _spawnl(_P_WAIT, "Flasher.exe", "Flasher.exe", nullptr);
        ShowWindow(g_Client.window, SW_MAXIMIZE);
        break;

    case MENU_STATE_SINGLE_CHARACTER_SELECT:
    {
        ReleaseActivePageInternal(this);
        // The path is computed before the statics are built.
        char const* const pagePath = GetFullFilename(g_PageCharSelectSingle);
        CPageCharacterSelectSingle& singlePage = GetPageCharacterSelectSingle();
        EnterCase18Chrome(singlePage);
        if (singlePage.m_Desc.LoadFromFile(pagePath))
        {
            singlePage.Create(nullptr, nullptr);
            m_ActivePage = &singlePage;
        }
        else
        {
            singlePage.m_SlideT = -2.0;
            m_CurrentState = MENU_STATE_MAIN_MENU;
        }
        break;
    }

    case MENU_STATE_RETURN_FROM_GAME:
        // Back from the game (latch 2 / 4). Latch 2 -> the character list (state 9); otherwise
        // the character by the name DAT_006732f0 kept, and on success straight back into the
        // game (0x14).
        if (g_LoginMgr.RequestCharacterInfo() == 0)
        {
            break;
        }
        if (g_IntroModeLatch == 2)
        {
            m_CurrentState = MENU_STATE_CHARACTER_SELECT;
            break;
        }
        {
            // Retail faults inside FindCharacterByName when the character is no longer in the
            // list; the port shows the character list then, as latch 2 does above.
            CharacterSet::CharacterInfo* const character =
                g_LoginMgr.FindCharacterByName(GetPlayerCharacterNameRetail());
            if (character == nullptr)
            {
                m_CurrentState = MENU_STATE_CHARACTER_SELECT;
                break;
            }
            if (g_LoginMgr.SelectCharacter(character))
            {
                m_CurrentState = MENU_STATE_IN_GAME;
            }
        }
        break;

    default:
        break;
    }
    RefreshLoadingProgress();
}

int MenuNavState::Update(float deltaSeconds)
{
    // FUN_00573eb0 (thiscall, RET 4).
    int transitionCode = 0;
    bool didEnter = false;

    // Leave the old state, enter the new one, until it settles.
    while (m_CurrentState != m_PrevState)
    {
        didEnter = true;
        RefreshLoadingProgress();
        int const leaving = m_PrevState;
        // Retail sprintf()s "ExitState %d\n" into a local nobody reads; not ported.

        if (leaving == MENU_STATE_SERVER_SELECT)
        {
            g_ServerSelectActive = 0;
        }
        else if (leaving == MENU_STATE_OPTIONS)
        {
            if (g_OptionsChild_67c20c == nullptr || !g_OptionsChild_67c20c->HasFlag(WIN3D_ACTIVE))
            {
                m_CurrentState = MENU_STATE_MAIN_MENU;
                if (g_OptionsChild_67c20c != nullptr)
                    delete g_OptionsChild_67c20c;
                g_OptionsChild_67c20c = nullptr;
            }
        }

        RefreshLoadingProgress();
        m_PrevState = m_CurrentState;
        EnterState(m_CurrentState);
        RefreshLoadingProgress();
    }

    // Per-state poll: retail's byte table 0x00574380 over m_CurrentState - 1; index 10 polls
    // nothing.
    static unsigned char const POLL_INDEX[20] = {0, 10, 10, 10, 1, 2, 10, 10, 3, 4,
                                                 10, 10, 5, 6, 10, 10, 7, 8, 10, 9};
    unsigned const pollSlot = (unsigned)(m_CurrentState - 1);
    unsigned char const poll = pollSlot < 20 ? POLL_INDEX[pollSlot] : 10;
    switch (poll)
    {
    case 0:
    {
        // State 1: not cleared here -- EnterState case 1 clears it.
        int const next = GetTypeSelect().m_NextState;
        if (next != 0)
        {
            m_CurrentState = next;
            if (next == MENU_STATE_ENTER_GAME)
                RefreshLoadingProgress();
        }
        break;
    }
    case 1:
    {
        // State 5: cleared once taken.
        CPageServerSelect& serverPage = GetPageServerSelect();
        if (serverPage.m_Result != 0)
        {
            m_CurrentState = serverPage.m_Result;
            serverPage.m_Result = 0;
        }
        break;
    }
    case 2:
    {
        // State 6: cleared once taken.
        CPageAccountSelect& accountPage = GetPageAccountSelect();
        if (accountPage.m_Result != 0)
        {
            m_CurrentState = accountPage.m_Result;
            accountPage.m_Result = 0;
        }
        break;
    }
    case 3:
    {
        // State 9. With the latch at 4, DAT_00668762 is cleared a second time.
        CPageCharacterSelect& characterPage = GetPageCharacterSelect();
        if (characterPage.m_LoadRequested != 0)
        {
            if (GetIntroConfigState()->drawScripts)
                LeaveIntroBase();
            if (g_IntroModeLatch == 4)
                SetClientLocationNoServerNotify(false);
            characterPage.m_IntroBaseLeft = 1;
        }
        // The Result field is not cleared.
        if (characterPage.m_Result != 0)
        {
            m_CurrentState = characterPage.m_Result;
            m_CharacterID = characterPage.m_SelectedCharacter;
            m_HasCharacterPick = 1;
        }
        break;
    }
    case 4:
    {
        // State 10.
        CPageOptions& options = GetPageOptions();
        CWinControl* const preferences = options.m_Preferences;
        if (preferences == nullptr)
        {
            m_CurrentState = MENU_STATE_MAIN_MENU;
            options.m_Result = 0;
            break;
        }
        // CNNPreferences::bClosed (+0x32c), set by its close paths and by a failed Create.
        bool const closed = static_cast<CNNPreferences*>(preferences)->m_Closed != 0;
        if (closed)
        {
            CWin3D::DeleteTree(preferences);
            options.m_Preferences = nullptr;
            m_CurrentState = MENU_STATE_MAIN_MENU;
            options.m_Result = 0;
            break;
        }
        if (options.m_Result != 0)
        {
            m_CurrentState = options.m_Result;
            options.m_Result = 0;
        }
        break;
    }
    case 5:
        // State 13: the single-player start failed -- client state 1 (quit).
        transitionCode = CLIENT_STATE_QUIT;
        break;
    case 6:
    {
        // State 14. The field is not cleared.
        CPageCharacterCreate& createPage = GetPageCharacterCreate();
        if (createPage.HasResult())
            m_CurrentState = createPage.GetResult();
        break;
    }
    case 7:
        // State 17: no poll.
        break;
    case 8:
    {
        // State 18. Unlike state 9 there is no latch-4 write.
        CPageCharacterSelectSingle& singlePage = GetPageCharacterSelectSingle();
        if (singlePage.m_LoadRequested != 0)
        {
            if (GetIntroConfigState()->drawScripts)
                LeaveIntroBase();
            singlePage.m_IntroBaseLeft = 1;
        }
        // The Result field is not cleared.
        if (singlePage.m_Result != 0)
        {
            m_CurrentState = singlePage.m_Result;
            m_CharacterID = singlePage.m_SelectedCharacter;
            m_HasCharacterPick = 1;
        }
        break;
    }
    case 9:
        // State 20: into the game -- 3 when the player has a base (DAT_00673358), else 2.
        transitionCode =
            (GetPlayerBaseIDRetail() & 0x3fffffff) != 0 ? CLIENT_STATE_BASE : CLIENT_STATE_SPACE;
        break;
    default:
        break;
    }

    // No camera (retail passes a register that is 0 on every path): the mixer keeps its
    // listener. dt is the uncapped argument.
    SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
    TickClientSoundMixer(nullptr, deltaSeconds);

    if (didEnter)
    {
        return transitionCode;
    }
    if (!GetIntroConfigState()->drawScripts)
        return transitionCode;

    // Capped at 0.2 (DAT_005cf100); unordered is kept.
    double dt = (double)deltaSeconds;
    if (dt > 0.2)
        dt = 0.2;
    // Whole milliseconds go to the script manager; the remainder is computed from the sum
    // rounded to float, while floor() takes the unrounded sum.
    double const sum = (double)m_ScriptTimeRemainder + dt;
    float const sumAsFloat = (float)sum;
    double const milliseconds = floor(sum * 1000.0);
    m_ScriptTimeRemainder =
        (float)((double)sumAsFloat - milliseconds * 0.001);
    g_GFScriptManager.Update((int)milliseconds);

    float const dtFloat = (float)dt;
    TickClientLocationController(dtFloat);

    // Room objects get the capped double.
    std::list<CRoomObject*>& objects = GetRoomObjectList();
    for (std::list<CRoomObject*>::iterator it = objects.begin(); it != objects.end(); ++it)
    {
        CRoomObject* const object = *it;
        if (object->m_NoUpdate == 0)
            object->Update(dt);
    }

    // The material animation tick takes the uncapped argument.
    UpdateRoomLetterbox(static_cast<CRoomCamera*>(GetClientRoomCamera()), dtFloat);
    UpdateFade(dtFloat);
    TickMaterialAnimationPlayback(deltaSeconds);

    if (BeginClientRenderFrame())
    {
        LoadingScreenReset();
        Win3DSetViewport(nullptr, g_IntroCpp, 0x1ac7);
        Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
        DrawClientLocation();
        // Port-only: the logo sits in the top left of its 4:3 picture and goes with the main
        // menu column to the left edge (WidescreenHUDShiftScope.cpp).
        ImageSetWidescreenAlign(-1);
        m_LogoImage.Draw();
        ImageSetWidescreenAlign(0);
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);
        Win3DDrawAll();
        if (!IsClientServerTickPaused())
            DrawFade(GetClientRoomCamera());
        Sleep(0);
        EndClientRenderScene();
        PresentClientRenderFrame();
    }

    // Once: the loading screen gets its progress bar, drops the startup Image and stops
    // clearing.
    if (m_LoadingScreenSettled != 0)
        return transitionCode;

    LoadingScreenCreateProgressBar();
    LoadingScreenReleaseImage();
    LoadingScreenSetClear(0);
    m_LoadingScreenSettled = 1;

    return transitionCode;
}

// Types and helpers local to this file.
namespace
{
    // Retail IntroFocus (DAT_0067a598), RTTI .?AUIntroFocus@@ (COL 0x005f04a0): the vftable
    // pointer, then MenuNavState (MenuNavState.h). Vftable 0x005e3034, fifteen slots:
    //   0 / 3 0x0043d8f0  1 / 2 / 4 0x004b50e0 (return false)  5 0x00401e90  6 0x0053e4a0
    //   7 LAB_00517320  8 / 9 / 10 0x00401e90  11 LAB_00437400
    //   12 FUN_00573860  13 LAB_00573c00  14 FUN_00573eb0
    // Static init LAB_00573790: ctor FUN_00573840 (the CHARACTER_ID ctor at +0x0c, the Image
    // ctor at +0x210, then the IntroFocus vptr), atexit LAB_005737b0 -> dtor FUN_005737c0 (the
    // Image dtor on +0x210 only). Both are the compiler-generated special members of this struct.
    struct CIntroFocus : public IEnvironment  // retail: IntroFocus
    {
        MenuNavState m_Nav;

        // Slots 0 and 3 (0x0043d8f0).
        bool OnKeyMessage(unsigned a, unsigned message, unsigned b, unsigned c) override
        {
            (void)a;
            (void)message;
            (void)b;
            (void)c;
            return false;
        }

        // Slots 1, 2 and 4 (0x004b50e0).
        bool Slot01(unsigned a, unsigned b, unsigned c) override
        {
            (void)a;
            (void)b;
            (void)c;
            return false;
        }

        bool OnMouseMove(unsigned a, unsigned b, unsigned long packed) override
        {
            (void)a;
            (void)b;
            (void)packed;
            return false;
        }

        bool OnMouseButton(unsigned a, unsigned message, unsigned b, unsigned long packed) override
        {
            (void)a;
            (void)message;
            (void)b;
            (void)packed;
            return false;
        }

        bool Slot04(unsigned a, unsigned b, unsigned c) override
        {
            (void)a;
            (void)b;
            (void)c;
            return false;
        }

        // Slot 5 (0x00401e90).
        void Slot05() override
        {
        }

        // Slot 6 (0x0053e4a0).
        void Slot06(unsigned a) override
        {
            (void)a;
        }

        // Slot 7 (LAB_00517320) -- the environment type FUN_005b0880 and FUN_005b2a30 case 3
        // test for.
        int GetEnvironmentType() override
        {
            return ENVIRONMENT_INTRO;
        }

        // Slot 8 (0x00401e90).
        void PreInit() override
        {
        }

        // Slot 9 (0x00401e90).
        void Shutdown() override
        {
        }

        // Slot 10 (0x00401e90).
        void Slot10() override
        {
        }

        // Slot 11 is LAB_00437400, the same body as the GF state's: FUN_00558d60(Width, Height),
        // which reads neither argument.
        void Resize(int width, int height) override
        {
            (void)width;
            (void)height;
            ResetGameflowRoomLetterbox();
        }

        bool Init(int param) override
        {
            // FUN_00573860 (RET 4). Param is not read.
            (void)param;
            ShutdownServerConnection();      // FUN_005a8260
            ResetMissionOfferAnswerRetail(); // FUN_004c55b0
            g_LoginMgr.Reset();              // FUN_005a9300
            m_Nav.m_HasCharacterPick = 0;
            m_Nav.m_PrevState = 0;

            // Latch DAT_0067c1fc = request DAT_0067c200, request = 0.
            MenuNavConsumeIntroModeRequest();
            int const latch = MenuNavGetIntroModeLatch();
            if (latch == 2 || latch == 4)
            {
                m_Nav.m_CurrentState = MENU_STATE_RETURN_FROM_GAME; // back from the game: EnterState case 19
            }
            else if (latch == 3)
            {
                m_Nav.m_CurrentState = MENU_STATE_SERVER_SELECT; // PageServerSelect
            }
            else
            {
                // 0 / 1 start at the column; any other latch keeps m_CurrentState. Both start
                // the single-player session (FUN_005739c0); failure -> state 13 (quit).
                if (latch == 0 || latch == 1)
                    m_Nav.m_CurrentState = MENU_STATE_MAIN_MENU;
                if (!m_Nav.StartSinglePlayer())
                    m_Nav.m_CurrentState = MENU_STATE_QUIT;
            }

            // Image slot 1 on DAT_0067bf4c; the result is not read.
            m_Nav.m_ActivePage = nullptr;
            m_Nav.m_LogoImage.Load(GetIntroConfigState()->logo.text);

            // With drawScripts (DAT_00614a9c) and latch != 4, the intro base is entered.
            // LocationController+0x5a is set before any base work, so LoadLocationBase returns
            // before server synchronization or looking up the player's as-yet-unset system id.
            if (!GetIntroConfigState()->drawScripts || latch == 4)
                return true;

            // DAT_0067bf40 is intro.ini's pick.
            int const pick = GetIntroConfigState()->introBasePick;
            SetClientLocationNoServerNotify(true); // DAT_00668762 = 1
            char const* baseNickname = "Intro1_Base";
            if (pick == 1)
                baseNickname = "Intro2_Base";
            else if (pick == 2)
                baseNickname = "Intro3_Base";
            unsigned const baseID = Universe::GetBaseID(baseNickname);

            MouseSetCursor("Arrow", true);   // FUN_0041dde0
            SetClientMouseCursorDrawFlag(1); // FUN_0041dda0
            m_Nav.m_LoadingScreenSettled = 0;
            m_Nav.m_ScriptTimeRemainder = 0.0f;
            SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);           // FUN_00428030
            SetFadeImmediate(1.0f);          // FUN_00412070
            // FUN_00412050(0, (float)(1.0 / DAT_0061650c)).
            SetFadeTarget(0.0f,
                          static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
            // FUN_004564d0 on DAT_0066d2d0 -- the Gf script manager takes id 0xf.
            g_GFScriptManager.RegisterEvents();
            m_Nav.m_ScriptTimeRemainder = 0.0f;
            ResetClientLocationController(); // FUN_00439200 on DAT_00668708
            EnterClientLocationBase(baseID); // FUN_0043b290
            NavBarDestroy();                 // FUN_00442130
            return true;
        }

        void Destroy() override
        {
            // FUN_00573c00.
            MenuEnterStateReleaseActivePage(&m_Nav); // +0x228 slot 10, +0x228 = 0
            // TypeSelect::Destroy (FUN_00566ab0) inlined.
            GetTypeSelect().Destroy();
            // PageCharacterSelect's slot 10 (FUN_00567290) inlined on DAT_0067b180.
            GetPageCharacterSelect().Destroy();
            // PageCharacterSelectSingle's slot 10 (LAB_0056b240) inlined on DAT_0067ae10 (its
            // child walk copies the class name with FUN_00575450, the constructor form of
            // LAB_0056b240's FUN_00420750).
            GetPageCharacterSelectSingle().Destroy();
            GetPageCharacterCreate().Destroy(); // FUN_005602f0 on DAT_0067a890
            GetPageServerSelect().Destroy();  // FUN_0056d8f0 on DAT_0067ab20
            GetPageAccountSelect().Destroy(); // FUN_005727b0 on DAT_0067aa10
            GetPageOptions().Destroy(); // FUN_00591de0 on DAT_0067a7d0
            // FUN_005650d0 inlined on the logo Image -- its BigImage (+0x224) released (slot 2)
            // and cleared.
            m_Nav.m_LogoImage.Release();
        }

        int Update(float deltaSeconds) override
        {
            // FUN_00573eb0 -- the whole IntroFocus frame, the scene step and the draw included.
            // The column's mouse input arrives through the Win3D manager (FUN_0059d140 /
            // FUN_0059e080), not through this slot.
            return m_Nav.Update(deltaSeconds);
        }
    };

    // DAT_0067a598. The retail IntroFocus offsets hold on the 32-bit build.
    CIntroFocus g_IntroFocus;
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_CurrentState) == 0x04,
                  "CIntroFocus +0x04 current state");
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_PrevState) == 0x08,
                  "CIntroFocus +0x08 previous state");
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_CharacterID) == 0x0c,
                  "CIntroFocus +0x0c CharacterID");
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_HasCharacterPick) == 0x20c,
                  "CIntroFocus +0x20c");
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_LogoImage) == 0x210,
                  "CIntroFocus +0x210 logo Image");
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_ActivePage) == 0x228,
                  "CIntroFocus +0x228 active page");
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_LoadingScreenSettled) == 0x22c,
                  "CIntroFocus +0x22c");
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_FromMultiplayer) == 0x22d,
                  "CIntroFocus +0x22d");
    static_assert(sizeof(void*) != 4 || offsetof(CIntroFocus, m_Nav.m_ScriptTimeRemainder) == 0x230,
                  "CIntroFocus +0x230");
}

IEnvironment* GetIntroFocusState()
{
    // FUN_00575430.
    return &g_IntroFocus;
}

int MenuNavGetIntroModeLatch()
{
    return g_IntroModeLatch;
}

void MenuNavSetIntroModeRequest(int mode)
{
    // Consumed into the latch at menu Init.
    g_IntroModeRequest = mode;
}

int MenuNavGetIntroModeRequest()
{
    return g_IntroModeRequest;
}

bool MenuNavIsServerSelectActive()
{
    // FUN_00564b20. Read by WaitForServerResponse.
    return g_ServerSelectActive != 0;
}

void MenuNavConsumeIntroModeRequest()
{
    g_IntroModeLatch = g_IntroModeRequest;
    g_IntroModeRequest = 0;
}

// The column's TextMsgButtons get the mouse the retail way: MouseDispatchEvents ->
// KeyMapRouteMouseEvent -> commands 4..13 -> CWin3DInputHandler::Handle -> Win3DPick ->
// MouseEvent; the hover from Win3DUpdateAll, the draw from Win3DDrawAll.
