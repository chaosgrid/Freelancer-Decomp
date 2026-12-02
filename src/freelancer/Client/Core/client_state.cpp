// The client state machine: entering a state (quit, space, base, menu, load game, mission
// briefing), the queued load-game request, and the IntroFocus state object, the main menu.
//
// The state ids and the entry points are declared in client_state.h.
//
// Retail: freelancer.exe, Client\main.cpp and the IntroFocus class.

#include "Core/client_state.h"

#include "Common/INIReader.h"
#include "Interface/loading_screen.h"
#include "Core/dataconfig_progress.h"
#include "Core/globals.h"
#include "Common/mouse.h"
#include "Network/login_mgr.h"
#include "Interface/Pages/intro_focus.h"
#include "Interface/Pages/page_account_select.h"
#include "Interface/Pages/page_character_create.h"        // PageCharacterCreate (DAT_0067a890)
#include "Interface/Pages/page_character_select.h"        // PageCharacterSelect (DAT_0067b180)
#include "Interface/Pages/page_character_select_single.h" // PageCharacterSelectSingle (DAT_0067ae10)
#include "Interface/Pages/page_server_select.h"
#include "Interface/Pages/page_options.h"
#include "Network/server_connect.h"
#include "Interface/Pages/type_select.h"
#include "Interface/mission_briefing.h"
#include "Network/connect_flow.h"
#include "GameFlow/gameflow.h"
#include "Space/space_app.h"
#include "Core/player_state.h" // GetPlayerBaseIDRetail (FUN_004c4810's DAT_00673358)
#include "Core/main_command_handler.h"   // SetClientQuitRequested (DAT_0067ecbd)
#include "NeuroNet/nn_modal.h"               // g_NNScreenUp (DAT_0067dcc8)
#include "Space/player_spawn.h"           // ResetMissionOfferAnswerRetail (FUN_004c55b0)
#include "Common/Graphics/fade_to_black.h"          // SetFadeImmediate / SetFadeTarget (FUN_00412070 / 00412050)
#include "GameFlow/Thorn/gf_script.h"       // g_GFScriptManager (DAT_0066d2d0)
#include "GameFlow/location_controller.h"     // ResetClientLocationController / EnterClientLocationBase
#include "GameFlow/nav_bar.h"                // NavBarDestroy (FUN_00442130)
#include "Common/Audio/sound_config.h"           // SetClientAudioMode (FUN_00428030)
#include "Interface/win3d.h"                  // Win3DFindByName (FUN_0059da10)

#include "Common/Universe.h"        // Universe::get_base_id

#include "Server/Pub.h"          // IServer (CharacterSkipAutosave)
#include "Server/IServerTypes.h"    // CHARACTER_ID
#include "DACOM/DACOM.h"                  // FDUMP

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace
{
    // Retail IntroFocus (DAT_0067a598), RTTI .?AUIntroFocus@@ (COL 0x005f04a0): the vftable
    // pointer, then MenuNavState (intro_focus.h). Vftable 0x005e3034, fifteen slots:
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

    // The previous state's slot 13 as every case of FUN_005b2a30 sends it.
    void DestroyPreviousState(IEnvironment* previousState)
    {
        if (previousState != nullptr)
            previousState->Destroy();
    }

    // LAB_005b2b43: the space state (FUN_0054bd30)->Init(0). Case 2 comes here after the
    // loading screen and the previous state's slot 13; case 7 jumps straight here -- no second
    // loading screen, the previous state already destroyed.
    IEnvironment* InitSpaceStateTail()
    {
        IEnvironment* const space = GetSpaceState();
        if (!space->Init(0))
            return nullptr;
        return space;
    }

    IEnvironment* EnterInGameState(IEnvironment* previousState)
    {
        // FUN_00579280(1), FUN_00579290 -- the loading screen.
        LoadingScreenSetClear(1);
        LoadingScreenStart();
        DestroyPreviousState(previousState);
        return InitSpaceStateTail();
    }

    IEnvironment* EnterMenuState(IEnvironment* previousState)
    {
        // FUN_005b2a30 case 6: IntroFocus's Init answer is not tested; IntroFocus is returned
        // either way.
        DestroyPreviousState(previousState);
        IEnvironment* const intro = GetIntroFocusState();
        intro->Init(0);
        return intro;
    }

    // FUN_005b2a30 case 3 -- into GF, the base (FUN_00437420 = DAT_006686a0, environment type
    // 1). Code 3 is what FUN_005b20a0 and the menu driver return when the player's base is set;
    // it is not a preferences screen.
    IEnvironment* EnterBaseState(IEnvironment* previousState)
    {
        // The loading screen (DAT_0067c3b8).
        LoadingScreenSetClear(1);
        LoadingScreenStart();

        // FUN_0059da10; DAT_0067dcc8.
        if (Win3DFindByName("NN_Preferences") == nullptr)
            g_NNScreenUp = false;

        // The flag drops to 0 unless the previous state is IntroFocus. Retail keeps the flag in
        // the low byte of its own PreviousState argument slot and pushes that whole dword; GF's
        // Init reads only the low byte, so the port passes 0 / 1.
        int fromIntro = 1;
        if (previousState != nullptr)
        {
            if (previousState->GetEnvironmentType() != ENVIRONMENT_INTRO)
                fromIntro = 0;
            previousState->Destroy();
        }
        // GF's Init (LAB_004372a0) always answers true.
        IEnvironment* const gameflow = GetGameflowState();
        if (!gameflow->Init(fromIntro))
            return nullptr;
        return gameflow;
    }

    // FUN_005b2a30 case 8 -- into MissionBriefing (FUN_0043d560 = DAT_00668774, COL 0x005e88d4).
    // Code 8 is what the GF base frame answers after FUN_00558a30 (RequestGameflowMissionBriefing).
    // The state is mission_briefing.cpp (vftable 0x005cb094).
    IEnvironment* EnterMissionBriefingState(IEnvironment* previousState)
    {
        LoadingScreenSetClear(1);
        LoadingScreenStart();
        DestroyPreviousState(previousState);
        // The briefing's update (LAB_0043d360) draws and presents its own frame, as GF's does.

        IEnvironment* const briefing = GetMissionBriefingState();
        if (!briefing->Init(0))
            return nullptr;
        return briefing;
    }

    // FUN_005b2a30 case 7 -- restart the single-player session on the character in
    // DAT_0067ea78. FUN_005b2c70 stores that character and queues state 7 from the load-game
    // paths.
    IEnvironment* EnterLoadGameState(IEnvironment* previousState)
    {
        LoadingScreenSetClear(1);
        LoadingScreenStart();
        // On the failure exits below retail returns this same, already destroyed, state --
        // reproduced.
        DestroyPreviousState(previousState);

        // FUN_005a8260, FUN_005a8960(&DAT_00679d04), FUN_005aa680.
        ShutdownServerConnection();
        if (!ConnectAndLogin(g_Display.m_INIPath.m_Text))
            return previousState;
        if (g_LoginMgr.RequestCharacterInfo() == 0)
            return previousState;

        // FUN_005ab1f0; DAT_0067ecbd is the quit flag.
        if (!g_LoginMgr.SelectCharacterByID(g_LoadGameCharacterID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Selection of character id %s failed\n",
                  "E:\\FL\\Scratch\\Source\\Client\\main.cpp", 0x6fd,
                  g_LoadGameCharacterID.m_Buffer);
            SetClientQuitRequested(true);
            return previousState;
        }

        // FUN_004c4810: the player's base is set.
        if ((GetPlayerBaseIDRetail() & 0x3fffffff) != 0)
        {
            IEnvironment* const gameflow = GetGameflowState();
            if (!gameflow->Init(1))
                return nullptr;
            return gameflow;
        }

        // In space: the tail case 2 shares. The previous state is already gone and the loading
        // screen already up.
        return InitSpaceStateTail();
    }
}

// DAT_0067ea78 -- the character state 7 selects. Static init LAB_005b0810 zeroes its first byte
// (the CHARACTER_ID ctor); FUN_005b2c70 (QueueLoadGameCharacter) copies a character in.
CharacterID g_LoadGameCharacterID;

// DAT_0067ecc4 -- written 7 by FUN_005b2c70 only; the frame takes it over the state's own
// answer and clears it.
int g_PendingClientStateID = 0;

void QueueLoadGameCharacter(CharacterID const* charID, bool skipAutosave)
{
    // FUN_005b2c70 (cdecl): an empty id does nothing; otherwise queue state 7, copy the id
    // (CHARACTER_ID::operator=, COMMON.DLL) and, for the autosave, IServer::CharacterSkipAutosave
    // (+0x60) -- no server test.
    if (charID->m_Buffer[0] == 0)
        return;
    g_PendingClientStateID = CLIENT_STATE_LOAD_GAME;
    g_LoadGameCharacterID = *charID;
    if (skipAutosave)
        g_Server->CharacterSkipAutosave(GetPlayerConnectionID());
}

int ConsumePendingClientState(int stateID)
{
    if (g_PendingClientStateID != 0)
    {
        stateID = g_PendingClientStateID;
        g_PendingClientStateID = 0;
    }
    return stateID;
}

IEnvironment* EnterClientState(int stateID, IEnvironment* previousState)
{
    // FUN_005b2a30 (cdecl). RefreshLoadingProgress on entry, and again on every way out.
    RefreshLoadingProgress();

    IEnvironment* result = previousState;
    switch (stateID)
    {
    case CLIENT_STATE_QUIT:
        DestroyPreviousState(previousState);
        PostQuitMessage(0);
        result = nullptr;
        break;
    case CLIENT_STATE_SPACE:
        result = EnterInGameState(previousState);
        break;
    case CLIENT_STATE_BASE:
        result = EnterBaseState(previousState);
        break;
    case 4:
        // The previous state is returned as is; GF's slot 10 is 0x00401e90, an empty body.
        GetGameflowState()->Slot10();
        break;
    case 5:
        // The previous state is returned as is; SpaceApp's slot 10 is 0x00401e90 too.
        GetSpaceState()->Slot10();
        break;
    case CLIENT_STATE_MENU:
        result = EnterMenuState(previousState);
        break;
    case CLIENT_STATE_LOAD_GAME:
        result = EnterLoadGameState(previousState);
        break;
    case CLIENT_STATE_MISSION_BRIEFING:
        result = EnterMissionBriefingState(previousState);
        break;
    default:
        // Any other id returns the previous state.
        break;
    }
    RefreshLoadingProgress();
    return result;
}

bool IsClientIntroEnvironment()
{
    // FUN_005b0880. Only IntroFocus answers 2.
    IEnvironment* const current = g_Client.currentState;
    if (current == nullptr)
        return false;
    return current->GetEnvironmentType() == ENVIRONMENT_INTRO;
}

IEnvironment* GetIntroFocusState()
{
    // FUN_00575430.
    return &g_IntroFocus;
}

void CallClientStateUpdateSlot(float deltaSeconds)
{
    IEnvironment* const current = g_Client.currentState;
    if (current != nullptr)
        current->Update(deltaSeconds);
}
