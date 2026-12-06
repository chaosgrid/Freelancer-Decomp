// PageOptions: the main-menu Options page. RTTI .?AUPageOptions@@ : UIPage::MasterWin. One
// static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageOptions.

#pragma once

// One static instance, DAT_0067a7d0 (static init LAB_005735b0 -> ctor FUN_005735d0, atexit
// LAB_00573780 -> dtor FUN_00573710). vftables: main 0x005e2fbc, IUIPage face (+0x7c)
// 0x005e2fa4, Event::Handler face (+0x80) 0x005e2f9c (slot 0 FUN_0053f330, false).
//
// TypeSelect command 0xa -> IntroFocus state 10. EnterState case 10 releases the active page,
// calls Create(0, 0) and makes this the active page (+0x228). Create builds the NN_Preferences
// WinControl; IntroFocus::Update watches +0xb8 / +0xb4 to leave the state.
//
// Retail layout: MasterWin (+0x00..+0x8b, no page data), the UIPageDesc at +0x8c (never
// loaded), +0xb4 Result, +0xb8 Preferences. The port's MasterWin does not reproduce retail's
// byte layout, so the members of this and the other intro pages keep only retail's order.

#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

class CWinControl;

// The button command PageOptions::ProcessMessage answers with WIN_MSG_COMMAND: back to the main
// menu state.
enum OptionsCommand
{
    OPTIONS_CMD_MAIN_MENU = 0x300c
};

class CPageOptions : public UIPage::CMasterWin  // retail: PageOptions
{
public:
    // FUN_005735d0.
    CPageOptions();
    // FUN_00573710.
    ~CPageOptions() override;

    // slot 9 FUN_00573650 (RET 8).
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 10 is LAB_00573640, a jump to MasterWin::Destroy: not overridden.

    // slot 23 FUN_005736a0 (RET 0xc).
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    CWinControl* GetPreferences() const { return m_Preferences; }
    void SetPreferences(CWinControl* value) { m_Preferences = value; }
    int GetResult() const { return m_Result; }
    void SetResult(int value) { m_Result = value; }

private:
    UIPageDesc m_Desc;        // retail +0x8c
    int m_Result;              // retail +0xb4 -- DAT_0067a884
    CWinControl* m_Preferences; // retail +0xb8 -- DAT_0067a888
};

// DAT_0067a7d0.
CPageOptions& GetPageOptions();
