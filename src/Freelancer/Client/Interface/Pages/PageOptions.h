// CPageOptions: the main-menu Options page, a UIPage::CMasterWin. One static instance.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageOptions.

#pragma once

// The CTypeSelect command MENU_STATE_OPTIONS enters that state. EnterState releases the active
// page, calls Create(0, 0) and makes this the active page. Create builds the NN_Preferences
// CWinControl; MenuNavState::Update watches Preferences and Result to leave the state.

#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

class CWinControl;

// The button command CPageOptions::ProcessMessage answers with WIN_MSG_COMMAND: back to the
// main menu state.
enum OptionsCommand
{
    OPTIONS_CMD_MAIN_MENU = 0x300c
};

// The Options page: hosts the NN_Preferences control and names the state to leave to.
class CPageOptions : public UIPage::CMasterWin  // retail: PageOptions
{
public:
    CPageOptions();
    ~CPageOptions() override;

    bool Create(CWin3D* newParent, void* payload) override;
    // Destroy is CMasterWin's: not overridden.

    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;


private:
    UIPageDesc m_Desc;
public:
    int Result;
    CWinControl* Preferences;
};

CPageOptions& GetPageOptions();
