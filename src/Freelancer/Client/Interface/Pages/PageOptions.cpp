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
    // DAT_0067a7d0.
    CPageOptions g_PageOptions;
} // namespace

CPageOptions::CPageOptions()
    : UIPage::CMasterWin(nullptr)
    , m_Result(0)
    , m_Preferences(nullptr)
{
    // FUN_005735d0. Retail leaves +0xb8 unwritten; the static object starts zeroed, which is
    // what the initialiser above reproduces.
}

CPageOptions::~CPageOptions()
{
    // FUN_00573710.
}

bool CPageOptions::Create(CWin3D* newParent, void* /*Payload*/)
{
    // FUN_00573650. With no page data MasterWin::Create only reparents, registers and sets the
    // flags; its result is not tested.
    UIPage::CMasterWin::Create(newParent, nullptr);
    m_Result = MENU_STATE_NONE;
    // No null test on the factory result, as retail.
    CWin3D* const created =
        WinFactoryCreate("NN_Preferences", "NN_Preferences", nullptr, reinterpret_cast<void*>(1));
    m_Preferences = created->AsWinControl();
    return true;
}

bool CPageOptions::ProcessMessage(unsigned msg, unsigned a, unsigned /*B*/)
{
    // FUN_005736a0.
    if (msg != WIN_MSG_COMMAND)
        return msg == WIN_MSG_DOUBLE_CLICK;

    PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
    if (a != OPTIONS_CMD_MAIN_MENU)
        return false;
    m_Result = MENU_STATE_MAIN_MENU;
    return true;
}

CPageOptions& GetPageOptions()
{
    return g_PageOptions;
}
