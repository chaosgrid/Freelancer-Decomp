// PageCharacterSelectSingle: the single-player "Load Game" list. Declared in
// page_character_select_single.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelectSingle.

#include "Interface/Pages/page_character_select_single.h"

#include "Common/Fonts/font_string.h"       // HUDWideText, HUDWideText::Assign (FUN_00413df0)
#include "Core/globals.h"           // GetClientFrameTimeCapped (FUN_0042d680)
#include "Common/Fonts/ids_rdl.h"           // AppendTextAsRdl (FUN_0057db50), AppendTextMaybeXMLRdl (FUN_0057e2c0)
#include "Common/Fonts/ids_strings.h"       // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Interface/Pages/intro_page_util.h"
#include "Interface/loading_screen.h"    // LoadingScreenSetClear / LoadingScreenStart (FUN_00579280 / 290)
#include "Network/login_mgr.h"         // g_LoginMgr (DAT_0067e7b8)
#include "Interface/ui_sounds.h"      // PlayUISoundSlot (FUN_00564570), PlayOrRewindUISoundSlot (5645c0)
#include "NeuroNet/Dialogs/nn_confirm.h"        // NNConfirmOpenFormatted (FUN_00488a80)
#include "NeuroNet/Dialogs/nn_error.h"          // NNErrorRunModal (FUN_00473cb0)
#include "NeuroNet/nn_load_save.h"      // NNLoadSaveEntryText (FUN_00488b70)
#include "Interface/UIPage/ui_list_box.h"
#include "Interface/UIPage/ui_rich_text_win.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/UIPage/ui_text_msg_button.h"
#include "Interface/Pages/intro_focus.h"
#include "NeuroNet/Chat/chat_init.h"        // EChatTextStyle

#include "common_archetype.h"  // Archetype::GetShip
#include "common_misc.h"       // filetime_to_wstring
#include "common_text.h"
#include "common_tstring.h"    // TString<32> (FUN_00420750)
#include "common_universe.h"   // Universe::get_system
#include "string_ids.h"

#include <stdint.h>            // intptr_t
#include <stdlib.h>            // free
#include <string.h>            // memcmp, memcpy
#include <wchar.h>             // swprintf, wcslen
#include <string>
#include <vector>

using namespace IntroPageUtil;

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
}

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
    , m_LeaveDirection(-1)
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
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

    // Every child is destroyed; the StaticControls IntroFocus built are also deleted. The class
    // name is copied before Destroy and compared afterwards (14 bytes, terminator included).
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        FixedString<32> classCopy;
        classCopy.length = 0;
        classCopy.data[0] = '\0';
        classCopy = child->m_ClassName;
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
    m_Result = 0;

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

    m_CharScroll->SetArrowColors(ChromeColor(), ChromeColor());
    m_CharScroll->SetBarColors(ChromeColor(), ChromeColor());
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
    if (g_LoginMgr.RequestCharacterInfo() == 1)
    {
        m_CharSelDesc->m_ItemCount = 0;
        m_CharSelTime->m_ItemCount = 0;
        m_CharScroll->SetPage(20.0f);
        m_CharScroll->SetStep(1.0f);
        ShowWin3D(m_CharScroll);

        // One row per record that is not the restart save.
        int added = 0;
        unsigned const count = g_LoginMgr.m_Characters.Count();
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
            wchar_t const* const timeText =
                FiletimeToWstring(*reinterpret_cast<_FILETIME const*>(&info->timestampLow));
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

        m_CharSelDesc->m_FirstVisible = (int)m_CharScroll->GetValue();
        m_CharSelTime->m_FirstVisible = (int)m_CharScroll->GetValue();
    }

    m_CharacterShip->ClearContent();
    m_LoadCharacter->m_Flags =
        (unsigned char)(m_LoadCharacter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_DeleteCharacter->m_Flags =
        (unsigned char)(m_DeleteCharacter->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_MainMenu->m_Flags = (unsigned char)(m_MainMenu->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);

    m_CharSelDesc->m_DrawFrame = 0;
    m_CharSelDesc->m_DrawRowRules = 1;
    m_CharSelTime->m_DrawFrame = 0;
    m_CharSelTime->m_DrawRowRules = 1;

    ShowDetails(nullptr);

    HideWin3D(m_CharacterMoney);
    HideWin3D(m_CharacterRank);
    HideWin3D(m_CharacterLocation);
    HideWin3D(m_CharacterShip);
    HideWin3D(m_LoadCharacter);
    HideWin3D(m_DeleteCharacter);
    HideWin3D(m_MainMenu);
    HideWin3D(m_CharScroll);
    HideWin3D(m_CharSelDesc);
    HideWin3D(m_CharSelTime);
    HideWin3D(m_MoneyLabel);
    HideWin3D(m_RankLabel);
    HideWin3D(m_LocationLabel);
    HideWin3D(m_ShipLabel);
    HideWin3D(m_ScreenTitle);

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

        m_CharSelDesc->m_VisibleRows = 0x14;
        m_CharSelTime->m_VisibleRows = 0x14;
    }
    return true;
}

void CPageCharacterSelectSingle::UpdateScrollVisibility()
{
    // FUN_0056bd10.
    if (m_CharSelDesc->m_ItemCount - 0x14 >= 1)
        m_CharScroll->m_Flags =
            (unsigned char)(m_CharScroll->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    else
        m_CharScroll->m_Flags =
            (unsigned char)(m_CharScroll->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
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
        m_LoadCharacter->m_Flags = (unsigned char)(m_LoadCharacter->m_Flags & ~WIN3D_ACTIVE);
        m_DeleteCharacter->m_Flags = (unsigned char)(m_DeleteCharacter->m_Flags & ~WIN3D_ACTIVE);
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

    m_LoadCharacter->m_Flags = (unsigned char)(m_LoadCharacter->m_Flags | WIN3D_ACTIVE);
    m_DeleteCharacter->m_Flags = (unsigned char)(m_DeleteCharacter->m_Flags | WIN3D_ACTIVE);
    m_LoadCharacter->m_Interactive = 1;
    m_DeleteCharacter->m_Interactive = 1;
}

void CPageCharacterSelectSingle::BeginLeave(int direction)
{
    HideWin3D(m_CharacterMoney);
    HideWin3D(m_CharacterRank);
    HideWin3D(m_CharacterLocation);
    HideWin3D(m_CharacterShip);
    HideWin3D(m_LoadCharacter);
    HideWin3D(m_DeleteCharacter);
    HideWin3D(m_MainMenu);
    HideWin3D(m_CharScroll);
    HideWin3D(m_CharSelDesc);
    HideWin3D(m_CharSelTime);
    HideWin3D(m_MoneyLabel);
    HideWin3D(m_RankLabel);
    HideWin3D(m_LocationLabel);
    HideWin3D(m_ShipLabel);
    HideWin3D(m_ScreenTitle);
    ShowWin3D(m_ButtonImages[0]);
    ShowWin3D(m_ButtonImages[1]);
    ShowWin3D(m_ButtonImages[2]);
    m_CharSelDesc->m_Selectable = 0;
    m_CharSelTime->m_Selectable = 0;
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
            BeginLeave(1);
            return true;
        }
        if (a == CHAR_SELECT_SINGLE_CMD_MAIN_MENU)
        {
            if (m_Leaving != 0)
                return true;
            BeginLeave(0);
            return true;
        }
        if (a == CHAR_SELECT_SINGLE_CMD_DELETE)
        {
            if (m_DeletePending != 0)
            {
                // The confirm box said yes: everything live again.
                m_DeletePending = 0;
                m_CharScroll->m_Flags = (unsigned char)(m_CharScroll->m_Flags | WIN3D_ACTIVE);
                m_CharSelDesc->m_Flags = (unsigned char)(m_CharSelDesc->m_Flags | WIN3D_ACTIVE);
                m_CharSelTime->m_Flags = (unsigned char)(m_CharSelTime->m_Flags | WIN3D_ACTIVE);
                m_MainMenu->m_Flags = (unsigned char)(m_MainMenu->m_Flags | WIN3D_ACTIVE);
                m_LoadCharacter->m_Flags = (unsigned char)(m_LoadCharacter->m_Flags | WIN3D_ACTIVE);
                m_DeleteCharacter->m_Flags = (unsigned char)(m_DeleteCharacter->m_Flags | WIN3D_ACTIVE);
                m_MainMenu->m_Interactive = 1;
                m_LoadCharacter->m_Interactive = 1;
                m_DeleteCharacter->m_Interactive = 1;
                if (m_CharSelDesc->m_SelectedIndex == -1)
                    return true;

                // The id is copied raw before the rows that point into the roster are dropped.
                CharacterSet::CharacterInfo const* const victim =
                    ItemDataToInfo(m_CharSelDesc->GetItemData(m_CharSelDesc->m_SelectedIndex));
                CharacterID victimID;
                memcpy(victimID.m_Buffer, victim->id.m_Buffer, sizeof(victimID.m_Buffer));
                m_Entries.clear();
                m_CharSelDesc->m_ItemCount = 0;
                m_CharSelTime->m_ItemCount = 0;
                m_CharScroll->SetRange(0.0f, 0.0f);

                int const destroyed = g_LoginMgr.DestroyCharacter(victimID);
                if (destroyed == 1)
                {
                    if (m_CharSelDesc->m_ItemCount > -1)
                        m_CharSelDesc->m_SelectedIndex = -1;
                    if (m_CharSelTime->m_ItemCount > -1)
                        m_CharSelTime->m_SelectedIndex = -1;
                    float minimum = 0.0f;
                    float maximum = 0.0f;
                    m_CharScroll->GetRange(&minimum, &maximum);
                    m_CharScroll->SetRange(minimum, (float)(maximum - 1.0f));
                    ShowDetails(nullptr);
                    RefillLists();
                    return true;
                }
                if (destroyed != 2)
                {
                    // The delete failed.
                    NNErrorRunModal(IDS_ERR_CHARACTER_NOT_DESTROYED, false, nullptr);
                    m_SlideT = -2.0;
                    g_LoginMgr.ReloadFactions();
                    int const relisted = g_LoginMgr.RequestCharacterInfo();
                    if (relisted == 1)
                    {
                        RefillLists();
                        return true;
                    }
                    if (relisted != 2)
                        NNErrorRunModal(IDS_ERR_CHARACTER_LIST_FAILED, false, nullptr);
                }
                m_Result = MENU_STATE_SERVER_SELECT;
                RefillLists();
                return true;
            }

            // First press: the confirm box over the page; everything inactive until it answers
            // (0x3006).
            m_DeletePending = 1;
            m_CharScroll->m_Flags = (unsigned char)(m_CharScroll->m_Flags & ~WIN3D_ACTIVE);
            m_CharSelDesc->m_Flags = (unsigned char)(m_CharSelDesc->m_Flags & ~WIN3D_ACTIVE);
            m_CharSelTime->m_Flags = (unsigned char)(m_CharSelTime->m_Flags & ~WIN3D_ACTIVE);
            m_MainMenu->m_Flags = (unsigned char)(m_MainMenu->m_Flags & ~WIN3D_ACTIVE);
            m_LoadCharacter->m_Flags = (unsigned char)(m_LoadCharacter->m_Flags & ~WIN3D_ACTIVE);
            m_DeleteCharacter->m_Flags = (unsigned char)(m_DeleteCharacter->m_Flags & ~WIN3D_ACTIVE);
            m_MainMenu->m_Interactive = 0;
            m_LoadCharacter->m_Interactive = 0;
            m_DeleteCharacter->m_Interactive = 0;
            if (m_CharSelDesc->m_SelectedIndex == -1)
                return true;
            CharacterSet::CharacterInfo const* const selected =
                ItemDataToInfo(m_CharSelDesc->GetItemData(m_CharSelDesc->m_SelectedIndex));
            NNConfirmOpenFormatted(this, NNLoadSaveEntryText(selected), nullptr);
            return true;
        }
        if (a != 0xf003)
            return false;

        // The confirm box said no: everything live again; false either way.
        if (m_DeletePending == 0)
            return false;

        m_DeletePending = 0;
        m_CharScroll->m_Flags = (unsigned char)(m_CharScroll->m_Flags | WIN3D_ACTIVE);
        m_CharSelDesc->m_Flags = (unsigned char)(m_CharSelDesc->m_Flags | WIN3D_ACTIVE);
        m_CharSelTime->m_Flags = (unsigned char)(m_CharSelTime->m_Flags | WIN3D_ACTIVE);
        m_MainMenu->m_Flags = (unsigned char)(m_MainMenu->m_Flags | WIN3D_ACTIVE);
        m_LoadCharacter->m_Flags = (unsigned char)(m_LoadCharacter->m_Flags | WIN3D_ACTIVE);
        m_DeleteCharacter->m_Flags = (unsigned char)(m_DeleteCharacter->m_Flags | WIN3D_ACTIVE);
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
        if (row >= -1 && row < m_CharSelDesc->m_ItemCount)
            m_CharSelDesc->m_SelectedIndex = row;
        if (row >= -1 && row < m_CharSelTime->m_ItemCount)
            m_CharSelTime->m_SelectedIndex = row;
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
        if (m_CharSelDesc->m_SelectedIndex == -1)
            return true;
        if (m_Leaving != 0)
            return true;
        BeginLeave(1);
        return true;
    }

    if (msg == WIN_MSG_SCROLL)
    {
        // The bar moved.
        m_CharSelDesc->m_FirstVisible = (int)m_CharScroll->GetValue();
        m_CharSelTime->m_FirstVisible = (int)m_CharScroll->GetValue();
        return true;
    }
    return false;
}

void CPageCharacterSelectSingle::RefillLists()
{
    // FUN_0056cb40. The same fill as Create's.
    m_CharSelDesc->m_ItemCount = 0;
    m_CharSelTime->m_ItemCount = 0;
    m_CharScroll->SetPage(20.0f);
    m_CharScroll->SetStep(1.0f);
    ShowWin3D(m_CharScroll);

    int added = 0;
    unsigned const count = g_LoginMgr.m_Characters.Count();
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
        wchar_t const* const timeText =
            FiletimeToWstring(*reinterpret_cast<_FILETIME const*>(&info->timestampLow));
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
    m_CharSelDesc->m_FirstVisible = (int)m_CharScroll->GetValue();
    m_CharSelTime->m_FirstVisible = (int)m_CharScroll->GetValue();
}

void CPageCharacterSelectSingle::Update()
{
    // FUN_0056ce30.
    CWin3D::Update();

    // The row under the cursor in either list (m_CharSelTime's wins) pulses in both.
    int hover = -1;
    if (m_CharSelDesc->m_HoverIndex != -1)
        hover = m_CharSelDesc->m_HoverIndex;
    if (m_CharSelTime->m_HoverIndex != -1)
        hover = m_CharSelTime->m_HoverIndex;
    if (hover >= -1 && hover < m_CharSelDesc->m_ItemCount)
        m_CharSelDesc->m_HighlightIndex = hover;
    if (hover >= -1 && hover < m_CharSelTime->m_ItemCount)
        m_CharSelTime->m_HighlightIndex = hover;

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
            ShowWin3D(m_CharacterMoney);
            ShowWin3D(m_CharacterRank);
            ShowWin3D(m_CharacterLocation);
            ShowWin3D(m_CharacterShip);
            ShowWin3D(m_LoadCharacter);
            ShowWin3D(m_DeleteCharacter);
            ShowWin3D(m_MainMenu);
            if (m_CharSelDesc->m_ItemCount - 0x14 >= 1)
                ShowWin3D(m_CharScroll);
            else
                HideWin3D(m_CharScroll);
            ShowWin3D(m_CharSelDesc);
            ShowWin3D(m_CharSelTime);
            ShowWin3D(m_MoneyLabel);
            ShowWin3D(m_RankLabel);
            ShowWin3D(m_LocationLabel);
            ShowWin3D(m_ShipLabel);
            ShowWin3D(m_ScreenTitle);
            HideWin3D(m_ButtonImages[0]);
            HideWin3D(m_ButtonImages[1]);
            HideWin3D(m_ButtonImages[2]);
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
            HideWin3D(m_ButtonImages[0]);
            HideWin3D(m_ButtonImages[1]);
            HideWin3D(m_ButtonImages[2]);
            m_Leaving = 0;
            if (m_LeaveDirection == 1)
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
    LoadingScreenSetClear(1);
    LoadingScreenStart();
    CharacterSet::CharacterInfo const* const chosen =
        ItemDataToInfo(m_CharSelDesc->GetItemData(m_CharSelDesc->m_SelectedIndex));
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
