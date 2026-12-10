// PageOptions: the main-menu Options page, which hosts the NN_Preferences control. Declared in
// PageOptions.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageOptions.

#include "PageOptions.h"

#include "Interface/UISounds.h"
#include "Interface/WinFactory.h"
#include "Interface/WinControl.h"
#include "MenuNavState.h"

// Variables local to this file.
namespace
{
    CPageOptions g_PageOptions;
} // namespace

// Retail: 0x005735d0
CPageOptions::CPageOptions()
    : UIPage::CMasterWin(nullptr)
    , Result(0)
    , Preferences(nullptr)
{
    // The original leaves Preferences unwritten; the static object starts zeroed, which is
    // what the initialiser above reproduces.
}

// Retail: 0x00573710
CPageOptions::~CPageOptions()
{
}

// Retail: 0x00573650
bool CPageOptions::Create(CWin3D* newParent, void* /*Payload*/)
{
    // With no page data CMasterWin::Create only reparents, registers and sets the flags; its
    // result is not tested.
    UIPage::CMasterWin::Create(newParent, nullptr);
    Result = MENU_STATE_NONE;
    // No null test on the factory result, as in the original.
    CWin3D* const created =
        WinFactoryCreate("NN_Preferences", "NN_Preferences", nullptr, reinterpret_cast<void*>(1));
    Preferences = created->AsWinControl();
    return true;
}

// Retail: 0x005736a0
bool CPageOptions::ProcessMessage(unsigned msg, unsigned a, unsigned /*B*/)
{
    if (msg != WIN_MSG_COMMAND)
        return msg == WIN_MSG_DOUBLE_CLICK;

    PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
    if (a != OPTIONS_CMD_MAIN_MENU)
        return false;
    Result = MENU_STATE_MAIN_MENU;
    return true;
}

CPageOptions& GetPageOptions()
{
    return g_PageOptions;
}
