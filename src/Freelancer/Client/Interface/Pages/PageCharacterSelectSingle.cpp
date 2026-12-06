// PageCharacterSelectSingle: the single-player "Load Game" list. Declared in
// PageCharacterSelectSingle.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelectSingle.

#include "PageCharacterSelectSingle.h"
#include "Common/EqObjArchetype.h"

#include "Common/Fonts/FontString.h"       // HUDWideText, HUDWideText::Assign (FUN_00413df0)
#include "Core/FrameTimer.h"        // GetClientFrameTimeCapped (FUN_0042d680)
#include "Common/Fonts/IDsRdl.h"           // AppendTextAsRdl (FUN_0057db50), AppendTextMaybeXMLRdl (FUN_0057e2c0), LoadIDs
#include "Common/Fonts/IDsStrings.h"       // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Interface/Controls/UIPulse.h"      // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Interface/LoadingScreen.h"    // CLoadingScreen::SetClear / LoadingScreenStart (FUN_00579280 / 290)
#include "Network/LoginMgr.h"         // g_LoginMgr (DAT_0067e7b8)
#include "Interface/UISounds.h"      // PlayUISoundSlot (FUN_00564570), PlayOrRewindUISoundSlot (5645c0)
#include "NeuroNet/Dialogs/NNConfirm.h"        // NNConfirmOpenFormatted (FUN_00488a80)
#include "NeuroNet/Dialogs/NNError.h"          // NNErrorRunModal (FUN_00473cb0)
#include "NeuroNet/NNLoadSave.h"      // NNLoadSaveEntryText (FUN_00488b70)
#include "Interface/UIPage/UIListBox.h"
#include "Interface/UIPage/UIRichTextWin.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/UIPage/UITextMsgButton.h"
#include "MenuNavState.h"
#include "NeuroNet/Chat/ChatInit.h"        // EChatTextStyle

#include "Common/Archetype.h"  // Archetype::GetShip
#include "Common/CmnMisc.h"       // filetime_to_wstring
#include "Common/FixedString.h"    // TString<32> (FUN_00420750)
#include "Common/Universe.h"   // Universe::get_system
#include "Resources/StringIDs.h"

#include <stdint.h>            // intptr_t
#include <stdlib.h>            // free
#include <string.h>            // memcmp, memcpy
#include <wchar.h>             // swprintf, wcslen
#include <string>
#include <vector>

// Types and helpers local to this file.
namespace
{
    // DAT_0067ae10.
    CPageCharacterSelectSingle g_PageCharacterSelectSingle;

    // .rdata:005e2af4 -- L"-", the text of an empty value window.
    wchar_t const g_DashText[] = L"-";

    // The UIListBox rows carry the CharacterInfo* as their data word.
    int InfoToItemData(CharacterSet::CharacterInfo* info)
    {
        return (int)reinterpret_cast<intptr_t>(info);
    }

    CharacterSet::CharacterInfo* ItemDataToInfo(int data)
    {
        return reinterpret_cast<CharacterSet::CharacterInfo*>((intptr_t)data);
    }

    void AppendStyle(CUIRichTextWin* win, unsigned short style)
    {
        CStyleNode const node(style);
        win->AppendNode(node);
    }

    void AppendRef(CUIRichTextWin* win, RenderDisplayList& rdl)
    {
        CRDLRefNode const node(rdl);
        win->AppendNode(node);
    }

    // The {Text, Capacity} local of ShowDetails: free()d on the way out, also by the EH unwind.
    struct ScopedWideText : HUDWideText
    {
        ScopedWideText()
        {
            m_Text = nullptr;
            m_Capacity = 0;
        }
        ~ScopedWideText()
        {
            if (m_Text != nullptr)
                free(m_Text);
        }
        ScopedWideText(ScopedWideText const&) = delete;
        ScopedWideText& operator=(ScopedWideText const&) = delete;
    };

    // The row loop over the three "bImg" statics, inlined twice in Update: the row index runs
    // 2 down to 0, V = Row * 0.1 (DAT_005c7720) + SlideT; at or below 0.0 (or unordered) the
    // image goes to {V, 0, 0}, above to {0, 0, 0}.
    void PlaceButtonImages(CWin3D* const* images, double slideT)
    {
        int row = 2;
        for (int index = 0; index < 3; ++index, --row)
        {
            double const v = (double)row * 0.1 + slideT;
            Vector position;
            if (v > 0.0)
            {
                position = {0.0f, 0.0f, 0.0f};
            }
            else
            {
                position = {(float)v, 0.0f, 0.0f};
            }
            images[index]->SetPosition(&position);
        }
    }
} // namespace

// ---------------------------------------------------------------------------------------------

CPageCharacterSelectSingle::CPageCharacterSelectSingle()
    : UIPage::CMasterWin(m_Desc.GetPageData())
    , m_Result(0)
    , m_CharacterMoney(nullptr)
    , m_CharacterRank(nullptr)
    , m_CharacterLocation(nullptr)
    , m_CharacterShip(nullptr)
    , m_LoadCharacter(nullptr)
    , m_DeleteCharacter(nullptr)
    , m_MainMenu(nullptr)
    , m_CharScroll(nullptr)
    , m_CharSelDesc(nullptr)
    , m_CharSelTime(nullptr)
    , m_MoneyLabel(nullptr)
    , m_RankLabel(nullptr)
    , m_LocationLabel(nullptr)
    , m_ShipLabel(nullptr)
    , m_ScreenTitle(nullptr)
    , m_ButtonImages{nullptr, nullptr, nullptr}
    , m_BigBox(nullptr)
    , m_SmallBox(nullptr)
    , m_SlideT(1.0)
    , m_Leaving(0)
    , m_LeaveDirection(CHAR_SELECT_SINGLE_LEAVE_NONE)
    , m_DeletePending(0)
    , m_CharacterChosen(0)
    , m_LoadRequested(0)
    , m_IntroBaseLeft(0)
{
    // FUN_0056b050. Retail leaves the statics +0xf4..+0x104 and the bytes +0x318 / +0x319
    // unwritten; the static object starts zeroed, which is what the initialisers above reproduce.
}

CPageCharacterSelectSingle::~CPageCharacterSelectSingle()
{
    // FUN_0056d360.
}

void CPageCharacterSelectSingle::Destroy()
{
    // LAB_0056b240. Hidden first.
    HideAndDeactivate();

    // Every child is destroyed; the StaticControls IntroFocus built are also deleted. The class
    // name is copied before Destroy and compared afterwards (14 bytes, terminator included).
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        FixedString<32> classCopy;
        classCopy.length = 0;
        classCopy.data[0] = '\0';
        classCopy = child->GetWinClassName();
        child->Destroy();
        if (memcmp(classCopy.data, "StaticControl", sizeof("StaticControl")) == 0)
            delete child;
        child = next;
    }

    UIPage::CMasterWin::Destroy();
    UnregisterEvent(USER_CANCEL);

    m_CharacterShip = nullptr;
    m_LoadCharacter = nullptr;
    m_DeleteCharacter = nullptr;
    m_MainMenu = nullptr;
    m_CharacterMoney = nullptr;
    m_CharacterRank = nullptr;
    m_CharacterLocation = nullptr;
    m_CharScroll = nullptr;
    m_CharSelDesc = nullptr;
    m_CharSelTime = nullptr;
    m_MoneyLabel = nullptr;
    m_RankLabel = nullptr;
    m_LocationLabel = nullptr;
    m_ShipLabel = nullptr;
    m_ScreenTitle = nullptr;
}

bool CPageCharacterSelectSingle::Create(CWin3D* newParent, void* /*Payload*/)
{
    // LAB_0056b330. MasterWin::Create with no payload; its result is not tested.
    UIPage::CMasterWin::Create(newParent, nullptr);
    m_Result = MENU_STATE_NONE;

    // In retail's lookup order.
    m_CharacterShip = static_cast<CUIRichTextWin*>(FindWidget("CharacterShip"));
    m_LoadCharacter = static_cast<CUITextMsgButton*>(FindWidget("LoadCharacter"));
    m_DeleteCharacter = static_cast<CUITextMsgButton*>(FindWidget("DeleteCharacter"));
    m_MainMenu = static_cast<CUITextMsgButton*>(FindWidget("MainMenu"));
    m_CharacterMoney = static_cast<CUIRichTextWin*>(FindWidget("CharacterMoney"));
    m_CharacterRank = static_cast<CUIRichTextWin*>(FindWidget("CharacterRank"));
    m_CharacterLocation = static_cast<CUIRichTextWin*>(FindWidget("CharacterLocation"));
    m_CharScroll = static_cast<CUIScroll*>(FindWidget("CharScroll"));
    m_CharSelDesc = static_cast<CUIListBox*>(FindWidget("CharSelDesc"));
    m_CharSelTime = static_cast<CUIListBox*>(FindWidget("CharSelTime"));
    m_MoneyLabel = static_cast<CUIRichTextWin*>(FindWidget("MoneyLabel"));
    m_RankLabel = static_cast<CUIRichTextWin*>(FindWidget("RankLabel"));
    m_LocationLabel = static_cast<CUIRichTextWin*>(FindWidget("LocationLabel"));
    m_ShipLabel = static_cast<CUIRichTextWin*>(FindWidget("ShipLabel"));
    m_ScreenTitle = static_cast<CUIRichTextWin*>(FindWidget("ScreenTitle"));

    RegisterEvent(USER_CANCEL);

    unsigned long const* const chromeColor =
        reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA); // DAT_00679bb4
    m_CharScroll->SetArrowColors(chromeColor, chromeColor);
    m_CharScroll->SetBarColors(chromeColor, chromeColor);
    m_CharScroll->SetPage(20.0f);
    m_CharScroll->SetStep(1.0f);

    m_LoadCharacter->SetDrawFrame(false);
    m_DeleteCharacter->SetDrawFrame(false);
    m_MainMenu->SetDrawFrame(false);

    m_DeletePending = 0;
    m_CharacterChosen = 0;
    m_SlideT = -2.0;

    g_LoginMgr.ReloadFactions();

    // Only a 1 fills the lists.
    if (g_LoginMgr.RequestCharacterInfo() == SERVER_WAIT_ANSWERED)
    {
        m_CharSelDesc->SetItemCount(0);
        m_CharSelTime->SetItemCount(0);
        m_CharScroll->SetPage(20.0f);
        m_CharScroll->SetStep(1.0f);
        m_CharScroll->ShowAndActivate();

        // One row per record that is not the restart save.
        int added = 0;
        unsigned const count = g_LoginMgr.GetCharacters().Count();
        m_Entries.clear();
        m_Entries.reserve(count);
        for (unsigned index = 0; index < count; ++index)
        {
            CharacterSet::CharacterInfo* const info =
                g_LoginMgr.CharacterAt((int)index);
            if (info == nullptr || info->isRestart != 0)
                continue;
            CharSelectSingleEntry entry;
            entry.info = info;
            wchar_t const* const entryText = NNLoadSaveEntryText(info);
            entry.name.assign(entryText, wcslen(entryText));
            _FILETIME const stamp = {info->timestampLow, info->timestampHigh};
            wchar_t const* const timeText = FiletimeToWstring(stamp);
            entry.time.assign(timeText, wcslen(timeText));
            m_Entries.push_back(entry);
            CharSelectSingleEntry const& last = m_Entries.back();
            m_CharSelDesc->AddItem(last.name.c_str(), InfoToItemData(last.info));
            m_CharSelTime->AddItem(last.time.c_str(), InfoToItemData(last.info));
            ++added;
        }

        m_CharScroll->SetRange(0.0f, (float)added);
        m_CharScroll->SetPage(20.0f);
        m_CharScroll->SetStep(1.0f);
        m_CharScroll->SetValue(0.0f);
        UpdateScrollVisibility();

        m_CharSelDesc->SetFirstVisible((int)m_CharScroll->GetValue());
        m_CharSelTime->SetFirstVisible((int)m_CharScroll->GetValue());
    }

    m_CharacterShip->ClearContent();
    m_LoadCharacter->ShowAndActivate();
    m_DeleteCharacter->ShowAndActivate();
    m_MainMenu->ShowAndActivate();

    m_CharSelDesc->SetDrawFrame(0);
    m_CharSelDesc->SetDrawRowRules(1);
    m_CharSelTime->SetDrawFrame(0);
    m_CharSelTime->SetDrawRowRules(1);

    ShowDetails(nullptr);

    m_CharacterMoney->HideAndDeactivate();
    m_CharacterRank->HideAndDeactivate();
    m_CharacterLocation->HideAndDeactivate();
    m_CharacterShip->HideAndDeactivate();
    m_LoadCharacter->HideAndDeactivate();
    m_DeleteCharacter->HideAndDeactivate();
    m_MainMenu->HideAndDeactivate();
    m_CharScroll->HideAndDeactivate();
    m_CharSelDesc->HideAndDeactivate();
    m_CharSelTime->HideAndDeactivate();
    m_MoneyLabel->HideAndDeactivate();
    m_RankLabel->HideAndDeactivate();
    m_LocationLabel->HideAndDeactivate();
    m_ShipLabel->HideAndDeactivate();
    m_ScreenTitle->HideAndDeactivate();

    // No trailing-paragraph cut here.
    LoadIDs(m_MoneyLabelText, IDS_CREDITS_COLON);
    LoadIDs(m_RankLabelText, IDS_CHARACTER_LEVEL);
    LoadIDs(m_LocationLabelText, IDS_LOCATION);
    LoadIDs(m_ShipLabelText, IDS_SHIP_COLON);
    LoadIDs(m_TitleText, IDS_LOAD_GAME);

    m_MoneyLabel->ClearContent();
    AppendStyle(m_MoneyLabel, 0x5724);
    AppendRef(m_MoneyLabel, m_MoneyLabelText);
    m_RankLabel->ClearContent();
    AppendStyle(m_RankLabel, 0x5724);
    AppendRef(m_RankLabel, m_RankLabelText);
    m_LocationLabel->ClearContent();
    AppendStyle(m_LocationLabel, 0x5724);
    AppendRef(m_LocationLabel, m_LocationLabelText);
    m_ShipLabel->ClearContent();
    AppendStyle(m_ShipLabel, 0x5724);
    AppendRef(m_ShipLabel, m_ShipLabelText);
    m_ScreenTitle->ClearContent();
    AppendStyle(m_ScreenTitle, TEXT_STYLE_SCREEN_TITLE);
    AppendRef(m_ScreenTitle, m_TitleText);

    // Retail repeats ShowDetails(nullptr)'s dash fill here, without the button changes.
    {
        RenderDisplayList dash;
        AppendTextMaybeXMLRdl(g_DashText, (unsigned)wcslen(g_DashText), dash, false);
        m_CharacterShip->ClearContent();
        AppendStyle(m_CharacterShip, 0x5724);
        m_CharacterShip->AppendContent(dash);
        m_CharacterMoney->ClearContent();
        AppendStyle(m_CharacterMoney, 0x5724);
        m_CharacterMoney->AppendContent(dash);
        m_CharacterRank->ClearContent();
        AppendStyle(m_CharacterRank, 0x5724);
        m_CharacterRank->AppendContent(dash);
        m_CharacterLocation->ClearContent();
        AppendStyle(m_CharacterLocation, 0x5724);
        m_CharacterLocation->AppendContent(dash);

        m_CharSelDesc->SetVisibleRows(0x14);
        m_CharSelTime->SetVisibleRows(0x14);
    }
    return true;
}

void CPageCharacterSelectSingle::UpdateScrollVisibility()
{
    // FUN_0056bd10.
    if (m_CharSelDesc->GetItemCount() - 0x14 >= 1)
        m_CharScroll->ShowAndActivate();
    else
        m_CharScroll->HideAndDeactivate();
}

void CPageCharacterSelectSingle::ShowDetails(CharacterSet::CharacterInfo const* info)
{
    // FUN_0056bd40 (RET 4).
    if (info == nullptr)
    {
        RenderDisplayList dash;
        AppendTextMaybeXMLRdl(g_DashText, (unsigned)wcslen(g_DashText), dash, false);
        m_CharacterShip->ClearContent();
        AppendStyle(m_CharacterShip, 0x5724);
        m_CharacterShip->AppendContent(dash);
        m_CharacterMoney->ClearContent();
        AppendStyle(m_CharacterMoney, 0x5724);
        m_CharacterMoney->AppendContent(dash);
        m_CharacterRank->ClearContent();
        AppendStyle(m_CharacterRank, 0x5724);
        m_CharacterRank->AppendContent(dash);
        m_CharacterLocation->ClearContent();
        AppendStyle(m_CharacterLocation, 0x5724);
        m_CharacterLocation->AppendContent(dash);
        m_LoadCharacter->ClearFlags(WIN3D_ACTIVE);
        m_DeleteCharacter->ClearFlags(WIN3D_ACTIVE);
        m_LoadCharacter->m_Interactive = 0;
        m_DeleteCharacter->m_Interactive = 0;
        return;
    }

    wchar_t number[0x80];
    swprintf(number, 0x80, L"%d", info->money);
    m_CharacterMoney->ClearContent();
    AppendStyle(m_CharacterMoney, 0x5724);
    RenderDisplayList moneyText;
    AppendTextAsRdl(number, (unsigned)wcslen(number), moneyText, false);
    m_CharacterMoney->AppendContent(moneyText);

    swprintf(number, 0x80, L"%d", info->rank);
    m_CharacterRank->ClearContent();
    AppendStyle(m_CharacterRank, 0x5724);
    RenderDisplayList rankText;
    AppendTextAsRdl(number, (unsigned)wcslen(number), rankText, false);
    m_CharacterRank->AppendContent(rankText);

    // The ship's name only with a ship archetype that resolves; a missed lookup leaves the
    // window with just the style.
    m_CharacterShip->ClearContent();
    if (info->shipArchetype != 0)
    {
        Archetype::CShipArchetype const* const ship = Archetype::GetShip(info->shipArchetype);
        if (ship != nullptr)
        {
            wchar_t shipName[0x80];
            if (GetIDsStringWWithRawFallback((unsigned)ship->m_IDsName, shipName,
                                             0x80) == 0)
                shipName[0] = L'\0';
            AppendStyle(m_CharacterShip, 0x5724);
            RenderDisplayList shipText;
            AppendTextAsRdl(shipName, (unsigned)wcslen(shipName), shipText, false);
            m_CharacterShip->AppendContent(shipText);
        }
    }

    // The system's name, "IDS?" on a missed lookup.
    Universe::ISystem const* const system = Universe::GetSystem(info->systemID);
    m_CharacterLocation->ClearContent();
    if (system != nullptr)
    {
        ScopedWideText systemName;
        wchar_t buffer[0x1000];
        unsigned const length = GetIDsStringWWithRawFallback(
            (unsigned)system->GetStridName(), buffer, 0x1000);
        if (length == 0)
            systemName.Assign(L"IDS?", 0xffffffff);
        else
            systemName.Assign(buffer, length);
        AppendStyle(m_CharacterLocation, 0x5724);
        RenderDisplayList locationText;
        AppendTextAsRdl(systemName.m_Text, (unsigned)wcslen(systemName.m_Text),
                        locationText, false);
        m_CharacterLocation->AppendContent(locationText);
    }

    m_LoadCharacter->SetFlags(WIN3D_ACTIVE);
    m_DeleteCharacter->SetFlags(WIN3D_ACTIVE);
    m_LoadCharacter->m_Interactive = 1;
    m_DeleteCharacter->m_Interactive = 1;
}

void CPageCharacterSelectSingle::BeginLeave(CharacterSelectSingleLeave direction)
{
    m_CharacterMoney->HideAndDeactivate();
    m_CharacterRank->HideAndDeactivate();
    m_CharacterLocation->HideAndDeactivate();
    m_CharacterShip->HideAndDeactivate();
    m_LoadCharacter->HideAndDeactivate();
    m_DeleteCharacter->HideAndDeactivate();
    m_MainMenu->HideAndDeactivate();
    m_CharScroll->HideAndDeactivate();
    m_CharSelDesc->HideAndDeactivate();
    m_CharSelTime->HideAndDeactivate();
    m_MoneyLabel->HideAndDeactivate();
    m_RankLabel->HideAndDeactivate();
    m_LocationLabel->HideAndDeactivate();
    m_ShipLabel->HideAndDeactivate();
    m_ScreenTitle->HideAndDeactivate();
    m_ButtonImages[0]->ShowAndActivate();
    m_ButtonImages[1]->ShowAndActivate();
    m_ButtonImages[2]->ShowAndActivate();
    m_CharSelDesc->SetSelectable(0);
    m_CharSelTime->SetSelectable(0);
    m_LoadCharacter->m_Interactive = 0;
    m_DeleteCharacter->m_Interactive = 0;
    m_MainMenu->m_Interactive = 0;
    m_LeaveDirection = direction;
    m_Leaving = 1;
    m_SlideT = 0.0;
    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
}

bool CPageCharacterSelectSingle::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_0056c360.
    if (msg == WIN_MSG_COMMAND)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
        if (a == CHAR_SELECT_SINGLE_CMD_LOAD)
        {
            if (m_Leaving != 0)
                return true;
            BeginLeave(CHAR_SELECT_SINGLE_LEAVE_LOAD);
            return true;
        }
        if (a == CHAR_SELECT_SINGLE_CMD_MAIN_MENU)
        {
            if (m_Leaving != 0)
                return true;
            BeginLeave(CHAR_SELECT_SINGLE_LEAVE_MAIN_MENU);
            return true;
        }
        if (a == CHAR_SELECT_SINGLE_CMD_DELETE)
        {
            if (m_DeletePending != 0)
            {
                // The confirm box said yes: everything live again.
                m_DeletePending = 0;
                m_CharScroll->SetFlags(WIN3D_ACTIVE);
                m_CharSelDesc->SetFlags(WIN3D_ACTIVE);
                m_CharSelTime->SetFlags(WIN3D_ACTIVE);
                m_MainMenu->SetFlags(WIN3D_ACTIVE);
                m_LoadCharacter->SetFlags(WIN3D_ACTIVE);
                m_DeleteCharacter->SetFlags(WIN3D_ACTIVE);
                m_MainMenu->m_Interactive = 1;
                m_LoadCharacter->m_Interactive = 1;
                m_DeleteCharacter->m_Interactive = 1;
                if (m_CharSelDesc->GetSelectedIndex() == -1)
                    return true;

                // The id is copied raw before the rows that point into the roster are dropped.
                CharacterSet::CharacterInfo const* const victim =
                    ItemDataToInfo(m_CharSelDesc->GetItemData(m_CharSelDesc->GetSelectedIndex()));
                CharacterID victimID;
                memcpy(victimID.m_Buffer, victim->id.m_Buffer, sizeof(victimID.m_Buffer));
                m_Entries.clear();
                m_CharSelDesc->SetItemCount(0);
                m_CharSelTime->SetItemCount(0);
                m_CharScroll->SetRange(0.0f, 0.0f);

                int const destroyed = g_LoginMgr.DestroyCharacter(victimID);
                if (destroyed == SERVER_WAIT_ANSWERED)
                {
                    if (m_CharSelDesc->GetItemCount() > -1)
                        m_CharSelDesc->SetSelectedIndex(-1);
                    if (m_CharSelTime->GetItemCount() > -1)
                        m_CharSelTime->SetSelectedIndex(-1);
                    float minimum = 0.0f;
                    float maximum = 0.0f;
                    m_CharScroll->GetRange(&minimum, &maximum);
                    m_CharScroll->SetRange(minimum, (float)(maximum - 1.0f));
                    ShowDetails(nullptr);
                    RefillLists();
                    return true;
                }
                if (destroyed != SERVER_WAIT_CANCELLED)
                {
                    // The delete failed.
                    NNErrorRunModal(IDS_ERR_CHARACTER_NOT_DESTROYED, false, nullptr);
                    m_SlideT = -2.0;
                    g_LoginMgr.ReloadFactions();
                    int const relisted = g_LoginMgr.RequestCharacterInfo();
                    if (relisted == SERVER_WAIT_ANSWERED)
                    {
                        RefillLists();
                        return true;
                    }
                    if (relisted != SERVER_WAIT_CANCELLED)
                        NNErrorRunModal(IDS_ERR_CHARACTER_LIST_FAILED, false, nullptr);
                }
                m_Result = MENU_STATE_SERVER_SELECT;
                RefillLists();
                return true;
            }

            // First press: the confirm box over the page; everything inactive until it answers
            // (0x3006).
            m_DeletePending = 1;
            m_CharScroll->ClearFlags(WIN3D_ACTIVE);
            m_CharSelDesc->ClearFlags(WIN3D_ACTIVE);
            m_CharSelTime->ClearFlags(WIN3D_ACTIVE);
            m_MainMenu->ClearFlags(WIN3D_ACTIVE);
            m_LoadCharacter->ClearFlags(WIN3D_ACTIVE);
            m_DeleteCharacter->ClearFlags(WIN3D_ACTIVE);
            m_MainMenu->m_Interactive = 0;
            m_LoadCharacter->m_Interactive = 0;
            m_DeleteCharacter->m_Interactive = 0;
            if (m_CharSelDesc->GetSelectedIndex() == -1)
                return true;
            CharacterSet::CharacterInfo const* const selected =
                ItemDataToInfo(m_CharSelDesc->GetItemData(m_CharSelDesc->GetSelectedIndex()));
            NNConfirmOpenFormatted(this, NNLoadSaveEntryText(selected), nullptr);
            return true;
        }
        if (a != 0xf003)
            return false;

        // The confirm box said no: everything live again; false either way.
        if (m_DeletePending == 0)
            return false;

        m_DeletePending = 0;
        m_CharScroll->SetFlags(WIN3D_ACTIVE);
        m_CharSelDesc->SetFlags(WIN3D_ACTIVE);
        m_CharSelTime->SetFlags(WIN3D_ACTIVE);
        m_MainMenu->SetFlags(WIN3D_ACTIVE);
        m_LoadCharacter->SetFlags(WIN3D_ACTIVE);
        m_DeleteCharacter->SetFlags(WIN3D_ACTIVE);
        m_MainMenu->m_Interactive = 1;
        m_LoadCharacter->m_Interactive = 1;
        m_DeleteCharacter->m_Interactive = 1;
        return false;
    }

    if (msg == WIN_MSG_PRESS)
    {
        // A click on row B (from ListBox::MouseEvent) selects it in both lists when
        // -1 <= B < count; the details follow even for an out-of-range B.
        int const row = (int)b;
        if (row >= -1 && row < m_CharSelDesc->GetItemCount())
            m_CharSelDesc->SetSelectedIndex(row);
        if (row >= -1 && row < m_CharSelTime->GetItemCount())
            m_CharSelTime->SetSelectedIndex(row);
        ShowDetails(ItemDataToInfo(m_CharSelDesc->GetItemData(row)));
        return false;
    }

    if (msg == WIN_MSG_CONFIRM_ANSWER)
    {
        // The confirm box's answer, back through the virtual ProcessMessage.
        if (a == 0)
        {
            ProcessMessage(WIN_MSG_COMMAND, 0xf003, 0);
            return true;
        }
        if (a == 1)
        {
            ProcessMessage(WIN_MSG_COMMAND, CHAR_SELECT_SINGLE_CMD_DELETE, 0);
            return true;
        }
        return true;
    }

    if (msg == WIN_MSG_DOUBLE_CLICK)
    {
        // A double click loads the selection.
        if (m_CharSelDesc->GetSelectedIndex() == -1)
            return true;
        if (m_Leaving != 0)
            return true;
        BeginLeave(CHAR_SELECT_SINGLE_LEAVE_LOAD);
        return true;
    }

    if (msg == WIN_MSG_SCROLL)
    {
        // The bar moved.
        m_CharSelDesc->SetFirstVisible((int)m_CharScroll->GetValue());
        m_CharSelTime->SetFirstVisible((int)m_CharScroll->GetValue());
        return true;
    }
    return false;
}

void CPageCharacterSelectSingle::RefillLists()
{
    // FUN_0056cb40. The same fill as Create's.
    m_CharSelDesc->SetItemCount(0);
    m_CharSelTime->SetItemCount(0);
    m_CharScroll->SetPage(20.0f);
    m_CharScroll->SetStep(1.0f);
    m_CharScroll->ShowAndActivate();

    int added = 0;
    unsigned const count = g_LoginMgr.GetCharacters().Count();
    m_Entries.clear();
    if (m_Entries.capacity() < count)
        m_Entries.reserve(count);

    for (unsigned index = 0; index < count; ++index)
    {
        CharacterSet::CharacterInfo* const info = g_LoginMgr.CharacterAt((int)index);
        if (info == nullptr || info->isRestart != 0)
            continue;
        CharSelectSingleEntry entry;
        entry.info = info;
        wchar_t const* const entryText = NNLoadSaveEntryText(info);
        entry.name.assign(entryText, wcslen(entryText));
        _FILETIME const stamp = {info->timestampLow, info->timestampHigh};
        wchar_t const* const timeText = FiletimeToWstring(stamp);
        entry.time.assign(timeText, wcslen(timeText));
        m_Entries.push_back(entry);
        CharSelectSingleEntry const& last = m_Entries.back();
        m_CharSelDesc->AddItem(last.name.c_str(), InfoToItemData(last.info));
        m_CharSelTime->AddItem(last.time.c_str(), InfoToItemData(last.info));
        ++added;
    }

    m_CharScroll->SetRange(0.0f, (float)added);
    m_CharScroll->SetPage(20.0f);
    m_CharScroll->SetStep(1.0f);
    m_CharScroll->SetValue(0.0f);
    UpdateScrollVisibility(); // inlined in retail
    m_CharSelDesc->SetFirstVisible((int)m_CharScroll->GetValue());
    m_CharSelTime->SetFirstVisible((int)m_CharScroll->GetValue());
}

void CPageCharacterSelectSingle::Update()
{
    // FUN_0056ce30.
    CWin3D::Update();

    // The row under the cursor in either list (m_CharSelTime's wins) pulses in both.
    int hover = -1;
    if (m_CharSelDesc->GetHoverIndex() != -1)
        hover = m_CharSelDesc->GetHoverIndex();
    if (m_CharSelTime->GetHoverIndex() != -1)
        hover = m_CharSelTime->GetHoverIndex();
    if (hover >= -1 && hover < m_CharSelDesc->GetItemCount())
        m_CharSelDesc->SetHighlightIndex(hover);
    if (hover >= -1 && hover < m_CharSelTime->GetItemCount())
        m_CharSelTime->SetHighlightIndex(hover);

    // Not leaving and below 1.0 (DAT_005c89b8) slides in; leaving slides out at any value.
    bool const belowOne = m_SlideT < 1.0;
    if (m_Leaving == 0 && belowOne)
    {
        // Frame time capped at 0.5 (DAT_005c75e8), 1.3 per second (DAT_005e2a58).
        double dt = GetClientFrameTimeCapped();
        if (dt > 0.5)
            dt = 0.5;
        m_SlideT = dt * 1.3 + m_SlideT;

        PlaceButtonImages(m_ButtonImages, m_SlideT);

        // At or below 0.0, or unordered, the boxes follow SlideT; above, everything arrives.
        if (m_SlideT > 0.0)
        {
            // UpdateScrollVisibility's test is inlined here.
            Vector const home = {0.0f, 0.0f, 0.0f};
            m_BigBox->SetPosition(&home);
            m_SmallBox->SetPosition(&home);
            m_CharacterMoney->ShowAndActivate();
            m_CharacterRank->ShowAndActivate();
            m_CharacterLocation->ShowAndActivate();
            m_CharacterShip->ShowAndActivate();
            m_LoadCharacter->ShowAndActivate();
            m_DeleteCharacter->ShowAndActivate();
            m_MainMenu->ShowAndActivate();
            if (m_CharSelDesc->GetItemCount() - 0x14 >= 1)
                m_CharScroll->ShowAndActivate();
            else
                m_CharScroll->HideAndDeactivate();
            m_CharSelDesc->ShowAndActivate();
            m_CharSelTime->ShowAndActivate();
            m_MoneyLabel->ShowAndActivate();
            m_RankLabel->ShowAndActivate();
            m_LocationLabel->ShowAndActivate();
            m_ShipLabel->ShowAndActivate();
            m_ScreenTitle->ShowAndActivate();
            m_ButtonImages[0]->HideAndDeactivate();
            m_ButtonImages[1]->HideAndDeactivate();
            m_ButtonImages[2]->HideAndDeactivate();
            m_SlideT = 2.0;
        }
        else
        {
            // -1.5 is DAT_005e2bb0.
            Vector const bigPosition = {(float)(m_SlideT * -1.5), 0.0f, 0.0f};
            m_BigBox->SetPosition(&bigPosition);
            Vector const smallPosition = {0.0f, (float)m_SlideT, 0.0f};
            m_SmallBox->SetPosition(&smallPosition);
        }

        // -0.5 is DAT_005e2a50, -0.1 DAT_005d5070.
        if (m_SlideT > -0.5 && m_SlideT < -0.1)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    }
    else if (m_Leaving != 0)
    {
        // 1.5 per second (DAT_005d3c48), no frame-time cap.
        m_SlideT = m_SlideT - GetClientFrameTimeCapped() * 1.5;

        PlaceButtonImages(m_ButtonImages, m_SlideT);

        // Not below -0.5, or unordered, the boxes follow; below, the leave ends. Direction 1 asks
        // IntroFocus to leave the intro base, anything else is state 1.
        if (m_SlideT < -0.5)
        {
            m_ButtonImages[0]->HideAndDeactivate();
            m_ButtonImages[1]->HideAndDeactivate();
            m_ButtonImages[2]->HideAndDeactivate();
            m_Leaving = 0;
            if (m_LeaveDirection == CHAR_SELECT_SINGLE_LEAVE_LOAD)
                m_LoadRequested = 1;
            else
                m_Result = MENU_STATE_MAIN_MENU;
            m_SlideT = -2.0;
        }
        else
        {
            Vector const bigPosition = {(float)(m_SlideT * -1.5), 0.0f, 0.0f};
            m_BigBox->SetPosition(&bigPosition);
            Vector const smallPosition = {0.0f, (float)m_SlideT, 0.0f};
            m_SmallBox->SetPosition(&smallPosition);
        }
    }

    // Once IntroFocus has left the intro base, the selected row's record becomes the chosen
    // character (loading screen first), state 0xc.
    if (m_IntroBaseLeft == 0)
        return;
    m_IntroBaseLeft = 0;
    m_LoadRequested = 0;
    if (m_CharacterChosen != 0)
        return;
    CLoadingScreen::SetClear(1);
    LoadingScreenStart();
    CharacterSet::CharacterInfo const* const chosen =
        ItemDataToInfo(m_CharSelDesc->GetItemData(m_CharSelDesc->GetSelectedIndex()));
    if (chosen == nullptr)
        return;
    m_CharacterChosen = 1;
    CharacterID local; // raw copy, then CHARACTER_ID::operator=, as retail
    memcpy(local.m_Buffer, chosen->id.m_Buffer, sizeof(local.m_Buffer));
    m_SelectedCharacter = local;
    m_Result = MENU_STATE_ENTER_GAME;
}

bool CPageCharacterSelectSingle::OnEvent(unsigned msgID)
{
    // LAB_0056d310 (this = the +0x80 face).
    if (msgID == USER_CANCEL && m_Leaving == 0)
    {
        m_Result = MENU_STATE_MAIN_MENU;
        return true;
    }
    return UIPage::CMasterWin::OnEvent(msgID);
}

CPageCharacterSelectSingle& GetPageCharacterSelectSingle()
{
    return g_PageCharacterSelectSingle;
}
