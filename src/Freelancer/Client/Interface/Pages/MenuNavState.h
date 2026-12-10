// CIntroFocus (MenuNavState): the main-menu client state, with its single static instance and
// the state machine that moves between the menu pages.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class IntroFocus.

#pragma once

#include "Server/IServerTypes.h"
#include "Image.h"

#include <windows.h>

class CWinControl;
struct CWin3D;
struct IEnvironment;

// The CIntroFocus states (MenuNavState::CurrentState, MenuNavState::EnterState's cases). The
// pages' Result fields and the main-menu column's button commands are values of the same set.
enum MenuState : int
{
    MENU_STATE_NONE = 0,                  // a page's Result: no next state yet
    MENU_STATE_MAIN_MENU = 1,              // the CTypeSelect column
    // Single player -> MENU_STATE_SINGLE_CHARACTER_SELECT; multiplayer: account check and
    // LoginToServer.
    MENU_STATE_LOGIN = 2,
    MENU_STATE_LOAD_GAME = 3,              // the column's "Load Game": -> MENU_STATE_LOGIN
    // Multiplayer session set up -> MENU_STATE_SERVER_SELECT (or MENU_STATE_ACCOUNT_SELECT
    // without an account).
    MENU_STATE_MULTIPLAYER = 4,
    MENU_STATE_SERVER_SELECT = 5,          // CPageServerSelect
    MENU_STATE_ACCOUNT_SELECT = 6,         // CPageAccountSelect
    MENU_STATE_UNKNOWN_7 = 7,             // EnterState does nothing
    // CPageCharacterCreate's way out -> MENU_STATE_CHARACTER_SELECT.
    MENU_STATE_BACK_TO_CHARACTER_SELECT = 8,
    MENU_STATE_CHARACTER_SELECT = 9,       // CPageCharacterSelect
    MENU_STATE_OPTIONS = 10,              // CPageOptions
    MENU_STATE_EXIT = 11,                 // the column's Exit command (CTypeSelect opens NN_Exit)
    MENU_STATE_ENTER_GAME = 12,            // select the picked character -> MENU_STATE_IN_GAME
    MENU_STATE_QUIT = 13,                 // the single-player start failed: CLIENT_STATE_QUIT
    MENU_STATE_CHARACTER_CREATE = 14,      // CPageCharacterCreate
    // -> MENU_STATE_CHARACTER_SELECT, as MENU_STATE_BACK_TO_CHARACTER_SELECT.
    MENU_STATE_UNKNOWN_15 = 15,
    MENU_STATE_NEW_GAME = 16,              // the Restart.fl character -> MENU_STATE_ENTER_GAME
    MENU_STATE_FLASHER = 17,              // runs Flasher.exe
    MENU_STATE_SINGLE_CHARACTER_SELECT = 18, // CPageCharacterSelectSingle
    // Back from the game (intro latch INTRO_MODE_CHARACTER_SELECT or
    // INTRO_MODE_RELOAD_CHARACTER).
    MENU_STATE_RETURN_FROM_GAME = 19,
    // The driver returns CLIENT_STATE_BASE or CLIENT_STATE_SPACE.
    MENU_STATE_IN_GAME = 20,
};

// How the next CIntroFocus Init starts the menu: the request the game sets on its way out,
// copied into the latch by Init (MenuNavConsumeIntroModeRequest).
enum IntroMode : int
{
    INTRO_MODE_NONE = 0,                  // the main menu, with the intro base
    INTRO_MODE_UNKNOWN_1 = 1,             // starts like INTRO_MODE_NONE; nothing sets it
    INTRO_MODE_CHARACTER_SELECT = 2,      // back from the game to the character list
    INTRO_MODE_SERVER_SELECT = 3,         // the server link is gone: CPageServerSelect
    INTRO_MODE_RELOAD_CHARACTER = 4,      // the same character back into the game, no intro base
};

// The menu state machine CIntroFocus runs: the current and previous state, the picked
// character, the logo and the active page.
struct MenuNavState
{
    int CurrentState;
    int PrevState;
    // The character the next state works on: MENU_STATE_NEW_GAME copies the new-game record's
    // id here, the character-select polls copy the page's pick; MENU_STATE_ENTER_GAME selects
    // it when PickedCharacterValid is set.
    CharacterID PickedCharacter;
    unsigned char PickedCharacterValid; // PickedCharacter holds a pick (Init clears it)
    // The menu logo: Init loads the intro config's Logo into it, Destroy releases it, the
    // Update frame tail draws it.
    CUIImage LogoImage;
    CWin3D* ActivePage;          // Destroy on it before every page change
    unsigned char LoadingScreenSettled; // the first settled frame hid the loading screen
    // MENU_STATE_MULTIPLAYER sets it; MENU_STATE_MAIN_MENU then restarts single player.
    unsigned char FromMultiplayer;
    // The sub-millisecond rest of the script clock: Init zeroes it, the frame tail hands the
    // whole milliseconds to the script manager and keeps the remainder here.
    float ScriptTimeRemainder;

    // The single-player session start: SetMultiPlayer(0), FromMultiplayer = 0, the
    // "SinglePlayer" login, then ConnectToServer && LoginToServer && Reset / list copy /
    // RequestCharacterInfo. False when any step fails.
    bool StartSinglePlayer();

    // Enters one MenuState: builds its page or runs its step.
    void EnterState(int state);

    // The CIntroFocus frame. Returns the client-state code (0 = stay).
    int Update(float deltaSeconds);

    // The active page destroyed and dropped (Destroy on it when there is one).
    void ReleaseActivePage();

private:
    // EnterState's long cases.
    void EnterMainMenu();              // MENU_STATE_MAIN_MENU
    void EnterLogin();                 // MENU_STATE_LOGIN
    void EnterGame();                  // MENU_STATE_ENTER_GAME
    void EnterSingleCharacterSelect(); // MENU_STATE_SINGLE_CHARACTER_SELECT
    void ReturnFromGame();             // MENU_STATE_RETURN_FROM_GAME
};

// The intro mode request and latch, and whether the server page is active.
IntroMode MenuNavGetIntroModeLatch();
void MenuNavSetIntroModeRequest(IntroMode mode);
IntroMode MenuNavGetIntroModeRequest();
bool MenuNavIsServerSelectActive();
void MenuNavConsumeIntroModeRequest(); // latch = request; request = 0

// The CTypeSelect column (MENU_STATE_MAIN_MENU) gets its input from the Win3D manager.

// The CIntroFocus singleton.
IEnvironment* GetIntroFocusState();
