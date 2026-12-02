// TypeSelect: the main-menu column of five buttons (New Game, Load Game, Multiplayer, Options,
// Exit), and TextMsgButton, its caption button. IntroFocus builds the column in state 1.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, classes TypeSelect and TextMsgButton.

#pragma once

// TypeSelect (RTTI .?AUTypeSelect@@ : Win3D, Event::Handler at +0x7c) is the five-button
// column IntroFocus::EnterState state 1 builds: New Game / Load Game / Multiplayer / Options /
// Exit. One static instance, DAT_0067b780 (static init LAB_00566180 -> ctor FUN_005662a0, atexit
// LAB_005661a0 -> dtor FUN_005661b0).
//
// TextMsgButton (RTTI .?AUTextMsgButton@@ : TextWin, vftable 0x005e2844) is its caption
// button: a TextWin whose click sends the parent ProcessMessage(0x3004, command, 0).
//
// IntroFocus::Update polls TypeSelect+0x80 (DAT_0067b800) in state 1; ProcessMessage starts the
// slide-out for commands 3 / 0xa / 0x10, and Update copies the command into +0x80 once the
// buttons are gone.

#include "Interface/event_handler.h"
#include "Interface/text_win.h"
#include "Interface/win3d.h"

#include <stddef.h>
#include <windows.h>

class CTextMsgButton : public CTextWin  // retail: TextMsgButton
{
public:
    // FUN_00566380.
    CTextMsgButton();
    // slot 0 FUN_0059cda0 -- the TextWin dtor, nothing more.
    ~CTextMsgButton() override;

    // slot 15 FUN_005664e0 (RET 4) -- the rollover sound while enabled (+0xe6).
    void MouseEnter(Vector const* ray) override;
    // slot 19 FUN_005664a0 (RET 4).
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // FUN_005753d0 (thiscall, RET 0x14).
    void Init(CWin3D* parent, wchar_t const* caption, float boxWidth, float boxHeight,
              int command);
    // FUN_005753b0 (thiscall, RET 8) -- +0xe3 = 1, +0xe4 = A, +0xe5 = B.
    void SetFlagsE4E5(unsigned char a, unsigned char b);

    int m_Command; // +0xec -- the ProcessMessage argument sent on a click
};

static_assert(sizeof(CTextMsgButton) == 0xf0, "retail CTextMsgButton is 0xf0 bytes");
static_assert(offsetof(CTextMsgButton, m_Command) == 0xec, "CTextMsgButton +0xec command");

class CTypeSelect : public CWin3D, public CEventHandler  // retail: TypeSelect
{
public:
    // FUN_005662a0
    CTypeSelect();
    // FUN_005661b0
    ~CTypeSelect() override;

    // slot 9 FUN_005668f0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 10 FUN_00566ab0
    void Destroy() override;
    // slot 11 FUN_00566510
    void Update() override;
    // slot 13 FUN_00566500 -- Win3D's sorted child draw
    void Draw() override;
    // slot 23 FUN_00566bd0 (RET 0xc)
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    // Event::Handler slot 0 at +0x7c, FUN_00566fc0 (RET 4).
    bool OnEvent(unsigned msgID) override;

    typedef BOOL(WINAPI* IsNetworkAliveFn)(LPDWORD flags);

    int m_NextState;                    // +0x080 -- DAT_0067b800, polled by IntroFocus state 1
    CTextMsgButton m_Buttons[5];         // +0x084 -- DAT_0067b804 + i * 0xf0
    CWin3D* m_Statics[5];                // +0x534 -- DAT_0067bcb4: the "bImg" StaticControls
    CWin3D* m_Version;                   // +0x548 -- DAT_0067bcc8: the "Version" TextControl
    HMODULE m_SensApi;                  // +0x54c -- sensapi.dll
    IsNetworkAliveFn m_IsNetworkAlive; // +0x550
    unsigned m_PollIntervalMs;          // +0x554 -- 1000 (Create)
    unsigned m_LastPollMs;              // +0x558 -- timeGetTime of the last probe
    unsigned Pad55c;                  // +0x55c -- never written
    double m_AnimTime;                  // +0x560 -- DAT_0067bce0
    int m_PendingCommand;               // +0x568 -- DAT_0067bce8
    unsigned char m_Animating;         // +0x56c -- DAT_0067bcec
    unsigned char Pad56d[3];
    int m_Phase;                        // +0x570 -- frames spent hidden after the slide-out

private:
    // The "is the network there" probe retail inlines in Create and Update.
    unsigned char ProbeMultiplayerAvailable();
};

static_assert(offsetof(CTypeSelect, m_NextState) == 0x80, "CTypeSelect +0x80 next state");
static_assert(offsetof(CTypeSelect, m_Buttons) == 0x84, "CTypeSelect +0x84 buttons");
static_assert(offsetof(CTypeSelect, m_Statics) == 0x534, "CTypeSelect +0x534 statics");
static_assert(offsetof(CTypeSelect, m_Version) == 0x548, "CTypeSelect +0x548 version");
static_assert(offsetof(CTypeSelect, m_SensApi) == 0x54c, "CTypeSelect +0x54c sensapi");
static_assert(offsetof(CTypeSelect, m_AnimTime) == 0x560, "CTypeSelect +0x560 anim time");
static_assert(offsetof(CTypeSelect, m_PendingCommand) == 0x568, "CTypeSelect +0x568 command");
static_assert(offsetof(CTypeSelect, m_Animating) == 0x56c, "CTypeSelect +0x56c animating");
static_assert(offsetof(CTypeSelect, m_Phase) == 0x570, "CTypeSelect +0x570 phase");
static_assert(sizeof(CTypeSelect) == 0x578, "retail CTypeSelect is 0x578 bytes");

// DAT_0067b780.
CTypeSelect& GetTypeSelect();
