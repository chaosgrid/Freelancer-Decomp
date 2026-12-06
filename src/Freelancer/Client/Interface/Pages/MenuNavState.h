// IntroFocus (MenuNavState): the main-menu client state, with its single static instance and
// the state machine that moves between the menu pages.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class IntroFocus.

#pragma once

#include "Server/IServerTypes.h" // CHARACTER_ID
#include "Image.h"

#include <windows.h>

// Retail Intro.cpp IntroFocus (RTTI .?AUIntroFocus@@, vftable 0x005e3034) -- the main-menu
// client state. One static instance, DAT_0067a598 (static init LAB_00573790 -> ctor
// FUN_00573840, atexit LAB_005737b0 -> dtor FUN_005737c0). Methods:
//   slot 7  FUN_00517320 -- returns 2 (the environment type FUN_005b0880 tests)
//   slot 12 FUN_00573860 -- Init (RET 4), MenuNavState.cpp
//   slot 13 FUN_00573c00 -- Exit, MenuNavState.cpp
//   slot 14 FUN_00573eb0 -- Update (RET 4): MenuNavState::Update
//   FUN_005743a0 -- EnterState (19-entry jump table over state - 1): MenuNavState::EnterState
//   FUN_005739c0 -- start the single-player session (Init and EnterState case 1, EnterMainMenu)
//
// MenuNavState is the object after its vftable pointer; each comment gives the retail offset
// from the object start.

class CWinControl;
struct CWin3D;
struct IEnvironment;

// The IntroFocus states (MenuNavState::m_CurrentState, MenuNavState::EnterState's cases). The pages'
// Result fields and the main-menu column's button commands are values of the same set.
enum MenuState : int
{
    MENU_STATE_NONE = 0,                  // a page's Result: no next state yet
    MENU_STATE_MAIN_MENU = 1,              // the TypeSelect column
    MENU_STATE_LOGIN = 2,                 // SP -> 18; MP: account check and LoginToServer
    MENU_STATE_LOAD_GAME = 3,              // the column's "Load Game": -> 2
    MENU_STATE_MULTIPLAYER = 4,           // MP session set up -> 5 (or 6 without an account)
    MENU_STATE_SERVER_SELECT = 5,          // PageServerSelect
    MENU_STATE_ACCOUNT_SELECT = 6,         // PageAccountSelect
    MENU_STATE_UNKNOWN_7 = 7,             // EnterState does nothing
    MENU_STATE_BACK_TO_CHARACTER_SELECT = 8, // CPageCharacterCreate's way out -> 9
    MENU_STATE_CHARACTER_SELECT = 9,       // PageCharacterSelect
    MENU_STATE_OPTIONS = 10,              // PageOptions
    MENU_STATE_EXIT = 11,                 // the column's Exit command (TypeSelect opens NN_Exit)
    MENU_STATE_ENTER_GAME = 12,            // select the picked character -> 20
    MENU_STATE_QUIT = 13,                 // the single-player start failed: client state 1
    MENU_STATE_CHARACTER_CREATE = 14,      // CPageCharacterCreate
    MENU_STATE_UNKNOWN_15 = 15,           // -> 9, as 8
    MENU_STATE_NEW_GAME = 16,              // the Restart.fl character -> 12
    MENU_STATE_FLASHER = 17,              // runs Flasher.exe
    MENU_STATE_SINGLE_CHARACTER_SELECT = 18, // PageCharacterSelectSingle
    MENU_STATE_RETURN_FROM_GAME = 19,       // back from the game (intro latch 2 / 4)
    MENU_STATE_IN_GAME = 20,               // the driver returns client state 3 (base) or 2
};

// How the next IntroFocus Init starts the menu: the request the game sets on its way out,
// copied into the latch by Init (MenuNavConsumeIntroModeRequest).
enum IntroMode : int
{
    INTRO_MODE_NONE = 0,                  // the main menu, with the intro base
    INTRO_MODE_UNKNOWN_1 = 1,             // started as 0; no writer
    INTRO_MODE_CHARACTER_SELECT = 2,      // back from the game to the character list
    INTRO_MODE_SERVER_SELECT = 3,         // the server link is gone: PageServerSelect
    INTRO_MODE_RELOAD_CHARACTER = 4,      // the same character back into the game, no intro base
};

struct MenuNavState
{
private:
    int m_CurrentState;           // +0x004
    int m_PrevState;              // +0x008
    // +0x00c -- the character the next state works on: case 16 copies the new-game record's
    // id here, poll indices 3 / 8 copy the page's pick; case 12 selects it when
    // m_HasCharacterPick is set.
    CharacterID m_CharacterID;
    unsigned char m_HasCharacterPick; // +0x20c -- m_CharacterID holds a pick (Init clears it)
    // +0x210 -- the menu logo Image (vftable 0x005e2718, 0x18 bytes): Init loads DAT_0067bf4c
    // into it, Exit releases it, the Update frame tail draws it.
    CUIImage m_LogoImage;
    CWin3D* m_ActivePage;          // +0x228 -- Destroy on it before every page change
    unsigned char m_LoadingScreenSettled; // +0x22c -- the first settled frame hid the loading screen
    unsigned char m_FromMultiplayer; // +0x22d -- case 4 (multiplayer) set it: case 1 restarts SP
    // +0x230 -- the sub-millisecond rest of the script clock: Init zeroes it, the frame tail
    // hands the whole milliseconds to the script manager and keeps the remainder here.
    float m_ScriptTimeRemainder;

public:
    // FUN_005739c0 -- the single-player session start: SetMultiPlayer(0), +0x22d = 0, the
    // "SinglePlayer" login, then ConnectToServer && LoginToServer && Reset / list copy /
    // RequestCharacterInfo. False when any step fails.
    bool StartSinglePlayer();

    // FUN_005743a0 -- EnterState(State) on the IntroFocus.
    void EnterState(int state);

    // FUN_00573eb0 -- IntroFocus::Update(DeltaSeconds). Returns the client-state code (0 = stay).
    int Update(float deltaSeconds);

    // The active page destroyed and dropped (Destroy on it when there is one).
    void ReleaseActivePage();

    void SetCurrentState(int currentState) { m_CurrentState = currentState; }
    void SetPrevState(int prevState) { m_PrevState = prevState; }
    void SetHasCharacterPick(unsigned char hasCharacterPick) { m_HasCharacterPick = hasCharacterPick; }
    void SetActivePage(CWin3D* activePage) { m_ActivePage = activePage; }
    void SetLoadingScreenSettled(unsigned char loadingScreenSettled) { m_LoadingScreenSettled = loadingScreenSettled; }
    void SetScriptTimeRemainder(float scriptTimeRemainder) { m_ScriptTimeRemainder = scriptTimeRemainder; }
    // The menu logo loaded from Path into the logo Image.
    bool LoadLogoImage(char const* path) { return m_LogoImage.Load(path); }
    // The logo Image's picture released.
    void ReleaseLogoImage() { m_LogoImage.Release(); }

private:
    // EnterState's long cases (FUN_005743a0 runs them inline).
    void EnterMainMenu();              // case 1
    void EnterLogin();                 // case 2
    void EnterGame();                  // case 12
    void EnterSingleCharacterSelect(); // case 18
    void ReturnFromGame();             // case 19
};

// The Update poll reads the next-state fields of the ported intro pages directly:
// PageServerSelect / PageAccountSelect +0xb4, PageCharacterSelect +0x2b4 (DAT_0067b434),
// PageCharacterSelectSingle +0xb4 (DAT_0067aec4).
IntroMode MenuNavGetIntroModeLatch(); // DAT_0067c1fc
void MenuNavSetIntroModeRequest(IntroMode mode); // DAT_0067c200
IntroMode MenuNavGetIntroModeRequest();          // DAT_0067c200 (FUN_00564b00 tests it for != 0)
bool MenuNavIsServerSelectActive();        // FUN_00564b20 -- DAT_0067c204
void MenuNavConsumeIntroModeRequest(); // latch = request; request = 0

// The TypeSelect column (EnterState case 1) gets its input from the Win3D manager as in retail.

// FUN_00575430 -- the IntroFocus singleton DAT_0067a598.
IEnvironment* GetIntroFocusState();
