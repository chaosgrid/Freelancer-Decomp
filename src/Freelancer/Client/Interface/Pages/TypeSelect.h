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

#include "Interface/EventHandler.h"
#include "Interface/Controls/TextWin.h"
#include "Interface/Win3D.h"

#include <stddef.h>
#include <windows.h>

class CTextMsgButton : public CTextWin  // retail: TextMsgButton
{
public:
    // FUN_00566380.
    CTextMsgButton();
    // The TextWin dtor, nothing more.
    ~CTextMsgButton() override;

    // The rollover sound while enabled (+0xe6).
    void MouseEnter(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

    void Init(CWin3D* parent, wchar_t const* caption, float boxWidth, float boxHeight,
              int command);

private:
    int m_Command; // +0xec -- the ProcessMessage argument sent on a click
};

class CTypeSelect : public CWin3D, public CEventHandler  // retail: TypeSelect
{
public:
    // FUN_005662a0
    CTypeSelect();
    ~CTypeSelect() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Destroy() override;
    void Update() override;
    // Win3D's sorted child draw
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    // Event::Handler slot 0 at +0x7c, FUN_00566fc0 (RET 4).
    bool OnEvent(unsigned msgID) override;

    typedef BOOL(WINAPI* IsNetworkAliveFn)(LPDWORD flags);

    CTextMsgButton const* GetButtons() const { return m_Buttons; }
    CTextMsgButton* GetButtons() { return m_Buttons; }
    void SetStatic(int index, CWin3D* value) { m_Statics[index] = value; }
    void SetVersion(CWin3D* value) { m_Version = value; }
    void SetAnimTime(double value) { m_AnimTime = value; }
    void SetPendingCommand(int value) { m_PendingCommand = value; }
    void SetAnimating(unsigned char value) { m_Animating = value; }

    int NextState;                    // +0x080 -- DAT_0067b800, polled by IntroFocus state 1
private:
    CTextMsgButton m_Buttons[5];
    CWin3D* m_Statics[5];                // +0x534 -- DAT_0067bcb4: the "bImg" StaticControls
    CWin3D* m_Version;                   // +0x548 -- DAT_0067bcc8: the "Version" TextControl
    HMODULE m_SensApi;                  // +0x54c -- sensapi.dll
    IsNetworkAliveFn m_IsNetworkAlive;
    unsigned m_PollIntervalMs;          // +0x554 -- 1000 (Create)
    unsigned m_LastPollMs;              // +0x558 -- timeGetTime of the last probe
    double m_AnimTime;
    int m_PendingCommand;
    unsigned char m_Animating;
    int m_Phase;                        // +0x570 -- frames spent hidden after the slide-out

    // The "is the network there" probe retail inlines in Create and Update.
    unsigned char ProbeMultiplayerAvailable();
    // Button Index and its mesh at their slide position for the current m_AnimTime.
    void PlaceColumnButton(unsigned index);
};

CTypeSelect& GetTypeSelect();
