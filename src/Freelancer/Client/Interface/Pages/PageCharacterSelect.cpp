// PageCharacterSelect: the multiplayer character list (sortable table of the login manager's
// character roster). Declared in PageCharacterSelect.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelect.

#include "PageCharacterSelect.h"

#include "NeuroNet/Chat/ChatInit.h"         // ChatGetServerMotdRdl / Version, ChatGetShipArchName, ChatGetSystemName, ChatResetForConnect
#include "Network/ConnectFlow.h"      // ConnectToServer (FUN_005a8770)
#include "Common/ClientMath.h"                 // ScaleVec3 (FUN_00411d60)
#include "Core/Globals.h"           // g_Display (DAT_00679d04)
#include "Core/FrameTimer.h"        // GetClientFrameTimeCapped
#include "Common/Fonts/IDsRdl.h"           // AppendTextAsRdl, LoadIDs, LoadIDsCut, PackTextAttributes, ...
#include "Interface/Controls/UIPulse.h"      // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Interface/LoadingScreen.h"    // LoadingScreenSetClear / LoadingScreenStart (FUN_00579280 / 290)
#include "Network/LoginMgr.h"         // g_LoginMgr (DAT_0067e7b8)
#include "Interface/UISounds.h"      // PlayUISoundSlot (FUN_00564570), PlayOrRewindUISoundSlot (5645c0)
#include "NeuroNet/Dialogs/NNConfirm.h"        // NNConfirmOpenFormatted (FUN_00488a80)
#include "NeuroNet/Dialogs/NNError.h"          // NNErrorRunModal (FUN_00473cb0)
#include "Core/RegKeyStack.h"     // RegKeyStack
#include "Network/ServerConnect.h"    // ShutdownServerConnection (FUN_005a8260)
#include "Interface/Controls/ToolTipHoverInfo.h"     // ToolTipHoverInfo
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIRichTextWin.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/UIPage/UITextMsgButton.h"
#include "Common/Graphics/OpenGL.h"   // Win3DVec3Add (FUN_00423b30)
#include "MenuNavState.h"

#include "Resources/StringIDs.h"

#include <stdint.h>            // uintptr_t
#include <stdlib.h>            // qsort
#include <string.h>            // memset
#include <wchar.h>             // _wcsicoll
#include <sstream>
#include <string>
#include <vector>

// DAT_0067bd40.
CharacterID g_NoCharacterID;

// DAT_0067bcf8.
CharacterCreateSelection g_CharacterCreateSelection;
// Retail clears all 0x11 dwords, the faction index included.
static_assert(sizeof(CharacterCreateSelection) == 0x44, "DAT_0067bcf8 is 0x11 dwords");

namespace
{
    // DAT_0067b180.
    CPageCharacterSelect g_PageCharacterSelect;

    char const g_CharacterTableKey[] = "CharacterTable"; // s_ 0x005e29a4 (also the widget name)

    // .rdata:005e25c8 -- the column captions.
    unsigned const g_ColumnHeaderIDs[5] = {0xaf1, 0x6002f, 0xaf2, 0x6004a, 0x60049};
    // .rdata:005e25dc -- the header cells' tool tips.
    unsigned const g_ColumnHeaderTipIDs[5] = {0xad2, 0x1b64, 0xad3, 0x1b65, 0x1b66};
    // .rdata:005e25f0 -- the column edges Create writes when the registry has none.
    float const g_DefaultColumnEdges[5] = {0.0f, 0.228489995f, 0.316978991f, 0.413801998f,
                                          0.640625f};

    // -----------------------------------------------------------------------------------------
    // The ten qsort comparators (cdecl, on CharacterInfo* elements). Columns: 0 name, 1 rank
    // (+0x270), 2 money (+0x234), 3 ship (+0x230), 4 system (+0x260).

    CharacterSet::CharacterInfo const* ElementOf(void const* element)
    {
        return *static_cast<CharacterSet::CharacterInfo* const*>(element);
    }

    // FUN_00568f70.
    int __cdecl CompareNameUp(void const* a, void const* b)
    {
        return _wcsicoll(ElementOf(a)->name.c_str(), ElementOf(b)->name.c_str());
    }

    // FUN_00568fd0.
    int __cdecl CompareRankUp(void const* a, void const* b)
    {
        return (int)(ElementOf(a)->rank - ElementOf(b)->rank);
    }

    // FUN_00568fb0.
    int __cdecl CompareMoneyUp(void const* a, void const* b)
    {
        return ElementOf(a)->money - ElementOf(b)->money;
    }

    // FUN_00568ff0. Retail looks up B's name before A's.
    int __cdecl CompareShipUp(void const* a, void const* b)
    {
        RenderDisplayList const* const nameB = ChatGetShipArchName(ElementOf(b)->shipArchetype);
        RenderDisplayList const* const nameA = ChatGetShipArchName(ElementOf(a)->shipArchetype);
        return LexCompare(*nameA, *nameB, false);
    }

    // FUN_00569030.
    int __cdecl CompareSystemUp(void const* a, void const* b)
    {
        RenderDisplayList const* const nameB = ChatGetSystemName(ElementOf(b)->systemID);
        RenderDisplayList const* const nameA = ChatGetSystemName(ElementOf(a)->systemID);
        return LexCompare(*nameA, *nameB, false);
    }

    // FUN_00569070.
    int __cdecl CompareNameDown(void const* a, void const* b)
    {
        return -_wcsicoll(ElementOf(a)->name.c_str(), ElementOf(b)->name.c_str());
    }

    // FUN_005690b0.
    int __cdecl CompareRankDown(void const* a, void const* b)
    {
        return (int)(ElementOf(b)->rank - ElementOf(a)->rank);
    }

    // FUN_005690d0.
    int __cdecl CompareMoneyDown(void const* a, void const* b)
    {
        return ElementOf(b)->money - ElementOf(a)->money;
    }

    // FUN_005690f0.
    int __cdecl CompareShipDown(void const* a, void const* b)
    {
        RenderDisplayList const* const nameB = ChatGetShipArchName(ElementOf(b)->shipArchetype);
        RenderDisplayList const* const nameA = ChatGetShipArchName(ElementOf(a)->shipArchetype);
        return -LexCompare(*nameA, *nameB, false);
    }

    // FUN_00569130.
    int __cdecl CompareSystemDown(void const* a, void const* b)
    {
        RenderDisplayList const* const nameB = ChatGetSystemName(ElementOf(b)->systemID);
        RenderDisplayList const* const nameA = ChatGetSystemName(ElementOf(a)->systemID);
        return -LexCompare(*nameA, *nameB, false);
    }

    typedef int(__cdecl* CharacterCompareFn)(void const*, void const*);

    // .data:00614b98 -- used while m_Ascending[m_SortColumn] is set.
    CharacterCompareFn const g_AscendingCompare[5] = {CompareNameUp, CompareRankUp, CompareMoneyUp,
                                                    CompareShipUp, CompareSystemUp};
    // .data:00614b84 -- used while it is clear.
    CharacterCompareFn const g_DescendingCompare[5] = {CompareNameDown, CompareRankDown,
                                                     CompareMoneyDown, CompareShipDown,
                                                     CompareSystemDown};

    void AppendStyle(CUIRichTextWin* win, unsigned short style)
    {
        CStyleNode const node(style);
        win->AppendNode(node);
    }

    void AppendJustify(CUIRichTextWin* win, TextJustify justify)
    {
        CJustifyNode const node(justify);
        win->AppendNode(node);
    }

    void AppendRef(CUIRichTextWin* win, RenderDisplayList& rdl)
    {
        CRDLRefNode const node(rdl);
        win->AppendNode(node);
    }

    void AppendParagraph(CUIRichTextWin* win)
    {
        CParagraphNode const node;
        win->AppendNode(node);
    }

    void SetButtonActiveAndInteractive(CUITextMsgButton* button, bool live)
    {
        if (live)
        {
            button->SetFlags(WIN3D_ACTIVE);
            button->m_Interactive = 1;
        }
        else
        {
            button->ClearFlags(WIN3D_ACTIVE);
            button->m_Interactive = 0;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// CCharacterRowData

CPageCharacterSelect::CCharacterRowData::CCharacterRowData(CharacterID const& source)
{
    m_ID = source;
}

CPageCharacterSelect::CCharacterRowData::~CCharacterRowData()
{
    // FUN_0056ae70.
}

// ---------------------------------------------------------------------------------------------

CPageCharacterSelect::CPageCharacterSelect()
    : UIPage::CMasterWin(m_Desc.GetPageData())
    , m_Result(0)
    , m_CharacterTable(nullptr)
    , m_CharacterScroll(nullptr)
    , m_LoadCharacter(nullptr)
    , m_NewCharacter(nullptr)
    , m_DeleteCharacter(nullptr)
    , m_Back(nullptr)
    , m_MainMenu(nullptr)
    , m_CharacterBox(nullptr)
    , m_MotdBox(nullptr)
    , m_ServerDetailsBox(nullptr)
    , m_Title(nullptr)
    , m_ServerDetails(nullptr)
    , m_Motd(nullptr)
    , m_MotdVersion(0)
    , Field_0x380(PackTextAttributes(0, 0, 0, 0, 0x52eaf5))
    , m_UpPip(nullptr)
    , m_DownPip(nullptr)
    , m_SortColumn(0)
    , m_Ascending{0, 0, 0, 0, 0}
    , m_CharacterChosen(0)
    , m_FirstVisible(0)
    , m_CharacterBoxHome{0.0f, 0.0f, 0.0f}
    , m_MotdBoxHome{0.0f, 0.0f, 0.0f}
    , m_DetailsBoxHome{0.0f, 0.0f, 0.0f}
    , m_SlideT(0.0)
    , m_Leaving(0)
    , m_LeaveDirection(CHAR_SELECT_LEAVE_NONE)
    , m_LoadRequested(0)
    , m_IntroBaseLeft(0)
{
    // FUN_00567020. Retail leaves the images, the homes and +0x5e8..+0x5f4 unwritten; the static
    // object starts zeroed, which is what the initialisers above reproduce.
    m_CurrentCharacter = g_NoCharacterID;
}

CPageCharacterSelect::~CPageCharacterSelect()
{
    // FUN_0056aeb0.
}

bool CPageCharacterSelect::SaveEdges()
{
    // FUN_00567350: keys created with KEY_ALL_ACCESS (0x2001f); every key left on the stack is
    // closed at the end, HKCU included, as retail.
    bool saved = false;
    RegKeyStack keys;
    if (keys.Create(g_FreelancerRegKey, 0x2001f) == nullptr)
        return false;
    if (keys.Create(g_CharacterTableKey, 0x2001f) == nullptr)
        return false;
    if (m_Edges.SaveToRegistry(&keys))
        saved = true;
    keys.PopClose();
    return saved;
}

void CPageCharacterSelect::Destroy()
{
    // FUN_00567290.
    UnregisterEvent(USER_CANCEL);
    if (m_CharacterTable != nullptr)
    {
        m_CharacterTable->GetEdges(&m_Edges);
        SaveEdges();
        m_CharacterTable->GetDeviceTRC()->DestroyImage(m_UpPip);
        m_CharacterTable->GetDeviceTRC()->DestroyImage(m_DownPip);
    }
    UIPage::CMasterWin::Destroy();

    m_CharacterTable = nullptr;
    m_CharacterScroll = nullptr;
    m_LoadCharacter = nullptr;
    m_NewCharacter = nullptr;
    m_DeleteCharacter = nullptr;
    m_Back = nullptr;
    m_MainMenu = nullptr;
    m_CharacterBox = nullptr;
    m_MotdBox = nullptr;
    m_ServerDetailsBox = nullptr;
    m_Title = nullptr;
    m_ServerDetails = nullptr;
    m_Motd = nullptr;
}

bool CPageCharacterSelect::Create(CWin3D* newParent, void* /*Payload*/)
{
    // LAB_005674a0. MasterWin::Create with no payload; its result is not tested.
    UIPage::CMasterWin::Create(newParent, nullptr);
    m_Result = 0;

    m_CharacterTable = static_cast<CUIFastTable*>(FindWidget(g_CharacterTableKey));
    m_CharacterScroll = static_cast<CUIScroll*>(FindWidget("CharacterScroll"));
    m_LoadCharacter = static_cast<CUITextMsgButton*>(FindWidget("LoadCharacter"));
    m_NewCharacter = static_cast<CUITextMsgButton*>(FindWidget("NewCharacter"));
    m_DeleteCharacter = static_cast<CUITextMsgButton*>(FindWidget("DeleteCharacter"));
    m_Back = static_cast<CUITextMsgButton*>(FindWidget("Back"));
    m_MainMenu = static_cast<CUITextMsgButton*>(FindWidget("MainMenu"));
    m_CharacterBox = FindWidget("CharacterBox");
    m_MotdBox = FindWidget("MOTDBox");
    m_ServerDetailsBox = FindWidget("ServerDetailsBox");
    m_Title = static_cast<CUIRichTextWin*>(FindWidget("Title"));
    m_ServerDetails = static_cast<CUIRichTextWin*>(FindWidget("ServerDetails"));
    m_Motd = static_cast<CUIRichTextWin*>(FindWidget("MOTD"));
    m_CharacterChosen = 0;

    RegisterEvent(USER_CANCEL);

    // Tip mode 3: one tip per cell.
    m_CharacterTable->SetTipMode(TABLE_TIP_CELL);
    m_CharacterTable->SetToolTipEnabled(true);
    m_UpPip = m_CharacterTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\uppip.bmp");
    m_DownPip =
        m_CharacterTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\DownPip.bmp");

    // The trailing paragraph is cut without testing the load.
    for (unsigned column = 0; column < 5; ++column)
    {
        RdlClear(m_ColumnHeaders[column]);
        LoadIDsIntoRdl(g_ColumnHeaderIDs[column], m_ColumnHeaders[column]);
        RdlRemoveLastParagraph(m_ColumnHeaders[column]);
        m_Ascending[column] = 1;
        ToolTipHoverInfo* const tip = m_CharacterTable->GetCellTip(0, column);
        if (tip != nullptr)
            tip->m_IDsAlt = g_ColumnHeaderTipIDs[column];
    }

    // In retail's order.
    LoadIDs(m_ServerNameText, IDS_SERVER_NAME);
    LoadIDs(m_DetailsHeader, IDS_SERVER_DESCRIPTION);
    LoadIDs(m_DetailsPassword, IDS_SERVER_REQUIRES_PASSWORD_CONNECT);
    LoadIDs(m_DetailsNoNewPlayers, IDS_ACCOUNT_CREATION_DISABLED_SERVER);
    LoadIDsCut(m_TitleText, IDS_SELECT_A_CHARACTER);
    LoadIDsCut(m_MotdHeader, IDS_SERVER_NEWS);
    LoadIDsCut(m_DetailsRestricted, IDS_OTHER_INFORMATION);

    unsigned long const* const chromeColor =
        reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA); // DAT_00679bb4
    m_CharacterTable->SetFrameColor(chromeColor);
    m_CharacterTable->SetGrabDistance(0.00400000019f);
    m_CharacterTable->SetResizable(false, true);
    m_CharacterTable->SetLayoutFlag(true);
    m_CharacterTable->SetHeaderRows(1);
    m_CharacterTable->SetBorders(false, false, false, true);
    m_CharacterTable->SetRowHighlights(false);

    // Range and page convert the row count as an unsigned dword.
    m_CharacterScroll->SetArrowColors(chromeColor, chromeColor);
    m_CharacterScroll->SetBarColors(chromeColor, chromeColor);
    m_CharacterScroll->SetRange(
        0.0f,
        (float)(unsigned)(m_CharacterTable->m_RowEdges.size() - 1));
    m_CharacterScroll->SetPage(
        (float)(unsigned)(m_CharacterTable->m_RowEdges.size() - 1));
    m_CharacterScroll->SetStep(1.0f);
    m_CharacterScroll->SetValue(0.0f);
    m_ServerDetails->SetAutoScrollbar(true);
    m_Motd->SetAutoScrollbar(true);

    // Retail inlines RefreshMotd's body here.
    m_MotdVersion = 0;
    RefreshMotd();

    // The saved edges from HKCU\...\m_CharacterTable (KEY_READ).
    bool loaded = false;
    {
        RegKeyStack keys;
        if (keys.Open(g_FreelancerRegKey, 0x20019) != nullptr &&
            keys.Open(g_CharacterTableKey, 0x20019) != nullptr)
        {
            if (m_Edges.LoadFromRegistry(&keys))
                loaded = true;
            keys.PopClose();
        }
        keys.PopClose();
    }
    // Nothing saved: the table's own edges with the default column edges written over the first
    // five (no size check, as retail).
    if (!loaded)
    {
        m_CharacterTable->GetEdges(&m_Edges);
        float* const cols = m_Edges.m_Cols.data();
        for (int index = 0; index < 5; ++index)
            cols[index] = g_DefaultColumnEdges[index];
    }
    m_CharacterTable->SetEdges(&m_Edges);

    m_Title->ClearContent();
    AppendStyle(m_Title, TEXT_STYLE_SCREEN_TITLE);
    AppendRef(m_Title, m_TitleText);

    m_SelectedCharacter = g_NoCharacterID;

    // With five column edges the header row gets its captions and stops hovering.
    if (m_CharacterTable->m_ColEdges.size() == 5)
    {
        for (unsigned column = 0; column < 5; ++column)
            SetCell(0, column, &m_ColumnHeaders[column], false, false);
        m_CharacterTable->GetRow(0)->hoverable = 0;
    }

    // The server's details, from a copy of the current server (FUN_005684a0) that lives to the
    // end of the block.
    {
        ServerInfo const server = g_LoginMgr.GetCurrentServer();
        m_ServerDetails->ClearContent();
        AppendJustify(m_ServerDetails, TEXT_JUSTIFY_CENTER);
        AppendStyle(m_ServerDetails, TEXT_STYLE_LIST);
        AppendRef(m_ServerDetails, m_ServerNameText);
        AppendParagraph(m_ServerDetails);
        AppendJustify(m_ServerDetails, TEXT_JUSTIFY_LEFT);
        AppendStyle(m_ServerDetails, 0x76ec);
        {
            CTextNode const name(server.name.c_str(), -1);
            m_ServerDetails->AppendNode(name);
        }
        AppendParagraph(m_ServerDetails);
        AppendJustify(m_ServerDetails, TEXT_JUSTIFY_CENTER);
        AppendStyle(m_ServerDetails, TEXT_STYLE_LIST);
        AppendRef(m_ServerDetails, m_DetailsHeader);
        AppendParagraph(m_ServerDetails);
        AppendJustify(m_ServerDetails, TEXT_JUSTIFY_LEFT);
        AppendStyle(m_ServerDetails, 0x76ec);
        RenderDisplayList description;
        AppendTextAsRdl(server.description.c_str(), (unsigned)server.description.size(),
                        description, false);
        m_ServerDetails->AppendContent(description);
        AppendParagraph(m_ServerDetails);

        // The restrictions. Here the style comes before the left justification, as retail.
        if (server.allowNewPlayers == 0 || server.password != 0)
        {
            AppendJustify(m_ServerDetails, TEXT_JUSTIFY_CENTER);
            AppendStyle(m_ServerDetails, TEXT_STYLE_LIST);
            AppendRef(m_ServerDetails, m_DetailsRestricted);
            AppendParagraph(m_ServerDetails);
            AppendStyle(m_ServerDetails, 0x76ec);
            AppendJustify(m_ServerDetails, TEXT_JUSTIFY_LEFT);
            if (server.allowNewPlayers == 0)
            {
                AppendRef(m_ServerDetails, m_DetailsNoNewPlayers);
                AppendParagraph(m_ServerDetails);
            }
            if (server.password != 0)
            {
                AppendRef(m_ServerDetails, m_DetailsPassword);
                AppendParagraph(m_ServerDetails);
            }
        }
    }

    g_LoginMgr.ReloadFactions();
    if (g_LoginMgr.RequestCharacterInfo() == 1)
        RebuildTable();

    // Retail inlines UpdateButtons' body here.
    m_NewCharacter->ShowAndActivate();
    m_LoadCharacter->ShowAndActivate();
    m_DeleteCharacter->ShowAndActivate();
    UpdateButtons();

    m_SlideT = -1.0;
    m_Leaving = 0;
    m_LeaveDirection = CHAR_SELECT_LEAVE_MAIN_MENU;

    m_LoadCharacter->SetSkipUpload(true);
    m_NewCharacter->SetSkipUpload(true);
    m_DeleteCharacter->SetSkipUpload(true);
    m_Back->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_ServerDetails->HideAndDeactivate();
    m_Motd->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_CharacterTable->HideAndDeactivate();
    m_CharacterScroll->HideAndDeactivate();

    for (int axis = 0; axis < 3; ++axis)
    {
        (&m_CharacterBoxHome.x)[axis] = (&m_CharacterBox->GetPosition().x)[axis];
        (&m_MotdBoxHome.x)[axis] = (&m_MotdBox->GetPosition().x)[axis];
        (&m_DetailsBoxHome.x)[axis] = (&m_ServerDetailsBox->GetPosition().x)[axis];
    }
    return true;
}

void CPageCharacterSelect::SetCell(unsigned row, unsigned column, RenderDisplayList const* content,
                                  bool enabled, bool selected)
{
    // FUN_00568880.
    UIFastTableCell* cell = nullptr;
    if (!m_CharacterTable->GetCell(row, column, &cell))
        return;
    RdlClear(cell->source);

    bool sortArrow = false;
    if (row == 0)
    {
        if (column == m_SortColumn)
        {
            CStyleNode const style(TEXT_STYLE_COLUMN_HEADER_SORTED);
            RdlAppendClone(cell->source, style);
            sortArrow = true;
        }
        else
        {
            CStyleNode const style(TEXT_STYLE_COLUMN_HEADER);
            RdlAppendClone(cell->source, style);
        }
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        RdlAppendClone(cell->source, justify);
    }
    else
    {
        unsigned short const styleID =
            !enabled ? TEXT_STYLE_DISABLED
                      : (selected ? TEXT_STYLE_ROW_SELECTED
                                   : TEXT_STYLE_ROW);
        {
            CStyleNode const style(styleID);
            RdlAppendClone(cell->source, style);
        }
        CJustifyNode const justify(column == 0 ? TEXT_JUSTIFY_LEFT : TEXT_JUSTIFY_CENTER);
        RdlAppendClone(cell->source, justify);
    }

    RdlAppendCopy(cell->source, *content);

    // m_DownPip while ascending, m_UpPip while descending.
    if (sortArrow)
    {
        CImageNode const arrow(m_Ascending[column] != 0 ? m_DownPip : m_UpPip);
        RdlAppendClone(cell->source, arrow);
    }
    m_CharacterTable->InvalidateCell(row, column);
}

void CPageCharacterSelect::RebuildTable()
{
    // FUN_00568d10.
    m_CharacterTable->ClearSelection();

    // The scroll bar is shown only when the roster does not fit.
    int const characterCount = (int)g_LoginMgr.m_Characters.Count();
    unsigned const rowCount = (unsigned)m_CharacterTable->m_RowEdges.size();
    m_CharacterScroll->SetRange(0.0f, (float)characterCount);
    int const visibleRows = (int)rowCount - 1;
    m_CharacterScroll->SetPage((float)visibleRows);
    m_CharacterScroll->SetStep(1.0f);
    m_FirstVisible = (int)m_CharacterScroll->GetValue();
    if (characterCount > visibleRows)
        m_CharacterScroll->ShowAndActivate();
    else
        m_CharacterScroll->HideAndDeactivate();

    // Retail uses an _alloca'd array; its operator== against +0x399 after each fetch has no
    // effect and is not ported.
    std::vector<CharacterSet::CharacterInfo*> characters((size_t)characterCount);
    for (int index = 0; index < characterCount; ++index)
        characters[(size_t)index] = g_LoginMgr.CharacterAt(index);

    if (characterCount != 0)
    {
        CharacterCompareFn const compare = m_Ascending[m_SortColumn] != 0
                                              ? g_AscendingCompare[m_SortColumn]
                                              : g_DescendingCompare[m_SortColumn];
        qsort(characters.data(), (size_t)characterCount,
              sizeof(CharacterSet::CharacterInfo*), compare);
    }
    else
    {
        m_SelectedCharacter = g_NoCharacterID;
    }

    unsigned row = 1;
    for (int index = m_FirstVisible; index < characterCount; ++index, ++row)
    {
        if (row >= rowCount)
            return;
        CharacterSet::CharacterInfo* const character = characters[(size_t)index];
        if (character != nullptr)
        {
            FillRow(row, character);
            if (character->id == m_SelectedCharacter)
                m_CharacterTable->SelectRow(row);
        }
    }

    // The rows left over are emptied (retail inlines ClearRow).
    for (; row < rowCount; ++row)
    {
        for (unsigned column = 0; column < m_CharacterTable->m_ColEdges.size(); ++column)
            m_CharacterTable->ClearCell(row, column);
        UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(row);
        if (rowRecord != nullptr && rowRecord->payload.m_Object != nullptr)
            rowRecord->payload.Reset();
        m_CharacterTable->GetRow(row)->selectable = 0;
        m_CharacterTable->GetRow(row)->hoverable = 0;
    }
}

void CPageCharacterSelect::FillRow(unsigned row, CharacterSet::CharacterInfo const* character)
{
    // FUN_00569170. Every cell enabled. Retail fills the columns in the order 0, 2, 1, 3, 4.
    bool const selected = character->id == m_SelectedCharacter;

    {
        RenderDisplayList text;
        CTextNode const node(character->name.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, 0, &text, true, selected);
    }

    {
        std::wstringstream stream;
        stream << character->money << std::ends;
        std::wstring const digits = stream.str();
        RenderDisplayList text;
        CTextNode const node(digits.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, 2, &text, true, selected);
    }

    {
        std::wstringstream stream;
        stream << character->rank << std::ends;
        std::wstring const digits = stream.str();
        RenderDisplayList text;
        CTextNode const node(digits.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, 1, &text, true, selected);
    }

    SetCell(row, 3, ChatGetShipArchName(character->shipArchetype), true, selected);
    SetCell(row, 4, ChatGetSystemName(character->systemID), true, selected);

    // Assign takes a reference; the construction reference is dropped.
    UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(row);
    rowRecord->selectable = 1;
    rowRecord->hoverable = 1;
    CCharacterRowData* const data = new CCharacterRowData(character->id);
    rowRecord->payload.Assign(data);
    data->Release();
}

bool CPageCharacterSelect::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // FUN_00569670.
    if (msg == WIN_MSG_COMMAND)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
        int direction = CHAR_SELECT_LEAVE_NONE;
        switch (a)
        {
        case CHAR_SELECT_CMD_MAIN_MENU:
            direction = CHAR_SELECT_LEAVE_MAIN_MENU;
            break;
        case CHAR_SELECT_CMD_BACK:
            direction = CHAR_SELECT_LEAVE_BACK;
            break;
        case CHAR_SELECT_CMD_NEW:
            direction = CHAR_SELECT_LEAVE_NEW;
            break;
        case CHAR_SELECT_CMD_LOAD:
            direction = CHAR_SELECT_LEAVE_LOAD;
            break;
        case CHAR_SELECT_CMD_DELETE:
        {
            // Delete: the confirm box with the selected character's name.
            unsigned selectedRow = a;
            if (!m_CharacterTable->GetSelectedRow(&selectedRow))
                return true;

            UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(selectedRow);
            if (rowRecord->payload.m_Object == nullptr)
                return true;

            CCharacterRowData const* const data =
                static_cast<CCharacterRowData const*>(rowRecord->payload.m_Object);
            CharacterSet::CharacterInfo const* const character =
                g_LoginMgr.FindCharacterByID(data->m_ID);
            NNConfirmOpenFormatted(this, character->name.c_str(), nullptr);
            return true;
        }
        default:
            return false;
        }

        // The leave sequence retail inlines in each of the four cases: BeginLeave's body with
        // DisableToolTips for the tips, then the direction.
        m_Leaving = 1;
        m_SlideT = 0.0;
        m_LoadCharacter->m_Interactive = 0;
        m_NewCharacter->m_Interactive = 0;
        m_DeleteCharacter->m_Interactive = 0;
        m_Back->m_Interactive = 0;
        m_MainMenu->m_Interactive = 0;
        m_LoadCharacter->SetSkipUpload(true);
        m_NewCharacter->SetSkipUpload(true);
        m_DeleteCharacter->SetSkipUpload(true);
        m_Back->SetSkipUpload(true);
        m_MainMenu->SetSkipUpload(true);
        m_ServerDetails->HideAndDeactivate();
        m_Motd->HideAndDeactivate();
        m_Title->HideAndDeactivate();
        m_CharacterTable->HideAndDeactivate();
        m_CharacterScroll->HideAndDeactivate();
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        DisableToolTips();
        m_LeaveDirection = direction;
        return true;
    }

    if (msg == WIN_MSG_SELECTION_CHANGED)
    {
        // A click on the table: the selection moves to the clicked row's character; the new and
        // the old row are redrawn.
        if ((uintptr_t)a != reinterpret_cast<uintptr_t>(m_CharacterTable))
            return false;
        CharacterID const oldSelection = m_SelectedCharacter;
        m_SelectedCharacter = g_NoCharacterID;
        unsigned clickedRow = 0;
        if (m_CharacterTable->GetSelectedRow(&clickedRow))
        {
            UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(clickedRow);
            if (rowRecord->payload.m_Object != nullptr)
            {
                m_SelectedCharacter =
                    static_cast<CCharacterRowData const*>(rowRecord->payload.m_Object)->m_ID;

                CharacterSet::CharacterInfo* newOne = nullptr;
                CharacterSet::CharacterInfo* oldOne = nullptr;
                int const count = (int)g_LoginMgr.m_Characters.Count();
                for (int index = 0; index < count; ++index)
                {
                    if (newOne != nullptr && oldOne != nullptr)
                        break;
                    CharacterSet::CharacterInfo* const character = g_LoginMgr.CharacterAt(index);
                    if (character->id == m_SelectedCharacter)
                        newOne = character;
                    if (character->id == oldSelection)
                        oldOne = character;
                }
                if (newOne != nullptr)
                    FillRow(clickedRow, newOne);
                // The old one's row: the first row from 1 whose payload carries its id.
                if (oldOne != nullptr)
                {
                    for (unsigned row = 1; row < m_CharacterTable->m_RowEdges.size(); ++row)
                    {
                        UIFastTableRow* const other = m_CharacterTable->GetRow(row);
                        if (other->payload.m_Object != nullptr &&
                            static_cast<CCharacterRowData const*>(other->payload.m_Object)->m_ID ==
                                oldSelection)
                        {
                            FillRow(row, oldOne);
                            break;
                        }
                    }
                }
            }
        }
        UpdateButtons(); // inlined in retail
        return true;
    }

    if (msg == WIN_MSG_CONFIRM_ANSWER)
    {
        // The delete confirm's answer.
        if (a == 0)
        {
            ProcessMessage(WIN_MSG_COMMAND, 0xf003, 0); // virtual, on itself
            return true;
        }
        if (a != 1)
            return true;
        unsigned selectedRow = a;
        m_CharacterTable->GetSelectedRow(&selectedRow); // result not tested
        CharacterID const victim =
            static_cast<CCharacterRowData const*>(m_CharacterTable->GetRow(selectedRow)->payload.m_Object)
                ->m_ID;
        int const destroyed = g_LoginMgr.DestroyCharacter(victim);
        if (destroyed == 1)
        {
            m_CharacterTable->ClearSelection();
            m_SelectedCharacter = g_NoCharacterID;
        }
        else if (destroyed == 2)
        {
            m_Result = MENU_STATE_SERVER_SELECT;
        }
        else
        {
            NNErrorRunModal(IDS_ERR_CHARACTER_NOT_DESTROYED, false, nullptr);
            g_LoginMgr.ReloadFactions();
            int const relisted = g_LoginMgr.RequestCharacterInfo();
            if (relisted != 1)
            {
                if (relisted != 2)
                    NNErrorRunModal(IDS_ERR_CHARACTER_LIST_FAILED, false, nullptr);
                m_Result = MENU_STATE_SERVER_SELECT;
            }
        }
        RebuildTable();
        UpdateButtons();
        return true;
    }

    if (msg == WIN_MSG_PRESS)
    {
        // A header click: the sort column or its direction, the headers redrawn, the table
        // rebuilt (RebuildTable's body inline, the leftover rows through ClearRow).
        if ((uintptr_t)a != reinterpret_cast<uintptr_t>(m_CharacterTable))
            return false;
        unsigned const column = b & 0xffff;
        if ((b & 0xffff0000) != 0 || column >= 5)
            return false;
        if (column == m_SortColumn)
            m_Ascending[column] = (unsigned char)(m_Ascending[column] == 0);
        else
            m_SortColumn = column;
        for (unsigned header = 0; header < 5; ++header)
            SetCell(0, header, &m_ColumnHeaders[header], false, false);
        m_CharacterTable->GetRow(0)->hoverable = 0;
        m_CharacterTable->ClearSelection();

        int const characterCount = (int)g_LoginMgr.m_Characters.Count();
        unsigned const rowCount = (unsigned)m_CharacterTable->m_RowEdges.size();
        m_CharacterScroll->SetRange(0.0f, (float)characterCount);
        int const visibleRows = (int)rowCount - 1;
        m_CharacterScroll->SetPage((float)visibleRows);
        m_CharacterScroll->SetStep(1.0f);
        m_FirstVisible = (int)m_CharacterScroll->GetValue();
        if (characterCount > visibleRows)
            m_CharacterScroll->ShowAndActivate();
        else
            m_CharacterScroll->HideAndDeactivate();

        std::vector<CharacterSet::CharacterInfo*> characters((size_t)characterCount);
        for (int index = 0; index < characterCount; ++index)
            characters[(size_t)index] = g_LoginMgr.CharacterAt(index);
        if (characterCount != 0)
        {
            CharacterCompareFn const compare = m_Ascending[m_SortColumn] != 0
                                                  ? g_AscendingCompare[m_SortColumn]
                                                  : g_DescendingCompare[m_SortColumn];
            qsort(characters.data(), (size_t)characterCount,
                  sizeof(CharacterSet::CharacterInfo*), compare);
        }
        else
        {
            m_SelectedCharacter = g_NoCharacterID;
        }

        unsigned row = 1;
        for (int index = m_FirstVisible; index < characterCount; ++index, ++row)
        {
            if (row >= rowCount)
                return true;
            CharacterSet::CharacterInfo* const character = characters[(size_t)index];
            if (character != nullptr)
            {
                FillRow(row, character);
                if (character->id == m_SelectedCharacter)
                    m_CharacterTable->SelectRow(row);
            }
        }
        for (; row < rowCount; ++row)
        {
            ClearRow(row);
            m_CharacterTable->GetRow(row)->selectable = 0;
            m_CharacterTable->GetRow(row)->hoverable = 0;
        }
        return true;
    }

    if (msg == WIN_MSG_DOUBLE_CLICK)
    {
        // A double click on the table loads.
        if ((uintptr_t)a != reinterpret_cast<uintptr_t>(m_CharacterTable))
            return false;
        BeginLeave();
        m_LeaveDirection = CHAR_SELECT_LEAVE_LOAD;
        return true;
    }

    if (msg == WIN_MSG_SCROLL)
    {
        RebuildTable();
        return true;
    }
    return false;
}

void CPageCharacterSelect::DisableToolTips()
{
    // FUN_0056a150.
    m_LoadCharacter->SetToolTipEnabled(false);
    m_NewCharacter->SetToolTipEnabled(false);
    m_DeleteCharacter->SetToolTipEnabled(false);
    m_Back->SetToolTipEnabled(false);
    m_MainMenu->SetToolTipEnabled(false);
    m_ServerDetails->SetToolTipEnabled(false);
    m_Motd->SetToolTipEnabled(false);
}

void CPageCharacterSelect::ClearRow(unsigned row)
{
    // FUN_0056a1b0. The column count is read again each pass.
    for (unsigned column = 0; column < m_CharacterTable->m_ColEdges.size(); ++column)
        m_CharacterTable->ClearCell(row, column);
    UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(row);
    if (rowRecord != nullptr && rowRecord->payload.m_Object != nullptr)
        rowRecord->payload.Reset();
}

void CPageCharacterSelect::UpdateButtons()
{
    // FUN_0056a230.
    bool const none = m_SelectedCharacter == g_NoCharacterID;
    SetButtonActiveAndInteractive(m_LoadCharacter, !none);
    SetButtonActiveAndInteractive(m_DeleteCharacter, !none);
    SetButtonActiveAndInteractive(m_NewCharacter, g_LoginMgr.m_Characters.Count() < 5);
}

bool CPageCharacterSelect::OnEvent(unsigned msgID)
{
    // LAB_0056a300 (this = the +0x80 face): event 0xf reconnects unless a leave runs.
    if (msgID != USER_CANCEL)
        return UIPage::CMasterWin::OnEvent(msgID);
    if (m_Leaving != 0)
        return true;

    ShutdownServerConnection();
    if (!ConnectToServer(g_Display.m_INIPath.m_Text))
    {
        g_LoginMgr.Reset();
        m_Result = MENU_STATE_MULTIPLAYER; // dead store, overwritten below as retail
    }
    m_Result = MENU_STATE_SERVER_SELECT;
    return true;
}

void CPageCharacterSelect::Update()
{
    // LAB_0056a360.
    RefreshMotd();
    CWin3D::Update();

    // Below 1.0 and not leaving slides in; leaving (at any value) slides out.
    bool const belowOne = m_SlideT < 1.0;
    if (belowOne && m_Leaving == 0)
    {
        // Frame time capped at 0.5, 1.3 per second.
        double dt = GetClientFrameTimeCapped();
        if (dt > 0.5)
            dt = 0.5;
        m_SlideT = dt * 1.3 + m_SlideT;

        if (m_SlideT < 0.0)
        {
            Vector const along = {(float)m_SlideT, 0.0f, 0.0f};
            float const against[3] = {(float)(-m_SlideT), 0.0f, 0.0f};
            Vector const up = {0.0f, (float)m_SlideT, 0.0f};
            m_LoadCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            m_NewCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            m_DeleteCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            Vector scaled;
            Vector position;
            ScaleVec3(&scaled.x, against, 1.20000005f);
            Win3DVec3Add(&position, &m_CharacterBoxHome, &scaled);
            m_CharacterBox->SetPosition(&position);
            Win3DVec3Add(&position, &m_MotdBoxHome, &up);
            m_MotdBox->SetPosition(&position);
            ScaleVec3(&scaled.x, &along.x, 1.20000005f);
            Win3DVec3Add(&position, &m_DetailsBoxHome, &scaled);
            m_ServerDetailsBox->SetPosition(&position);
        }
        else if (m_SlideT > 0.0)
        {
            // Arrived (strictly past 0): everything in place, shown and live; m_SlideT parked at 2.0.
            Vector const zeroOffset = {0.0f, 0.0f, 0.0f};
            m_LoadCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_NewCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_DeleteCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&zeroOffset), 0);
            m_CharacterBox->SetPosition(&m_CharacterBoxHome);
            m_MotdBox->SetPosition(&m_MotdBoxHome);
            m_ServerDetailsBox->SetPosition(&m_DetailsBoxHome);
            m_LoadCharacter->SetSkipUpload(false);
            m_NewCharacter->SetSkipUpload(false);
            m_DeleteCharacter->SetSkipUpload(false);
            m_Back->SetSkipUpload(false);
            m_MainMenu->SetSkipUpload(false);
            m_ServerDetails->ShowAndActivate();
            m_Motd->ShowAndActivate();
            m_Title->ShowAndActivate();
            m_CharacterTable->ShowAndActivate();
            int const count = (int)g_LoginMgr.m_Characters.Count();
            if (count > (int)m_CharacterTable->m_RowEdges.size() - 1)
                m_CharacterScroll->ShowAndActivate();
            else
                m_CharacterScroll->HideAndDeactivate();
            m_LoadCharacter->SetToolTipEnabled(true);
            m_LoadCharacter->GetToolTipHoverInfo()->m_IDsAlt = 0xad5;
            m_NewCharacter->SetToolTipEnabled(true);
            m_NewCharacter->GetToolTipHoverInfo()->m_IDsAlt = 0xad6;
            m_DeleteCharacter->SetToolTipEnabled(true);
            m_DeleteCharacter->GetToolTipHoverInfo()->m_IDsAlt = 0xad7;
            m_Back->SetToolTipEnabled(true);
            m_Back->GetToolTipHoverInfo()->m_IDsAlt = 0xad4;
            m_MainMenu->SetToolTipEnabled(true);
            m_MainMenu->GetToolTipHoverInfo()->m_IDsAlt = 0xac6;
            m_ServerDetails->SetToolTipEnabled(true);
            m_ServerDetails->GetToolTipHoverInfo()->m_IDsAlt = 0xac8;
            m_Motd->SetToolTipEnabled(true);
            m_Motd->GetToolTipHoverInfo()->m_IDsAlt = 0xae4;
            m_SlideT = 2.0;
        }

        if (m_SlideT > -0.5 && m_SlideT < -0.1)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    }
    else if (m_Leaving != 0)
    {
        // 1.5 per second, no frame-time cap.
        m_SlideT = m_SlideT - GetClientFrameTimeCapped() * 1.5;
        // At or below -0.9, or unordered, the leave ends.
        if (m_SlideT > -0.9)
        {
            Vector const along = {(float)m_SlideT, 0.0f, 0.0f};
            float const negated = (float)(-m_SlideT);
            m_LoadCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            m_NewCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            m_DeleteCharacter->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            m_Back->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            m_MainMenu->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&along), 0);
            // The same three positions as the slide-in, but built with FUN_00422b80's float sums.
            float const out[3] = {negated * 1.20000005f, 0.0f, 0.0f};
            Vector position = {out[0] + m_CharacterBoxHome.x, out[1] + m_CharacterBoxHome.y,
                               out[2] + m_CharacterBoxHome.z};
            m_CharacterBox->SetPosition(&position);
            position.x = m_MotdBoxHome.x;
            position.y = along.x + m_MotdBoxHome.y;
            position.z = m_MotdBoxHome.z;
            m_MotdBox->SetPosition(&position);
            float const right[3] = {along.x * 1.20000005f, along.y * 1.20000005f,
                                    along.z * 1.20000005f};
            position.x = right[0] + m_DetailsBoxHome.x;
            position.y = right[1] + m_DetailsBoxHome.y;
            position.z = right[2] + m_DetailsBoxHome.z;
            m_ServerDetailsBox->SetPosition(&position);
        }
        else
        {
            m_LoadCharacter->HideAndDeactivate();
            m_NewCharacter->HideAndDeactivate();
            m_DeleteCharacter->HideAndDeactivate();
            m_Back->HideAndDeactivate();
            m_MainMenu->HideAndDeactivate();
            m_ServerDetails->HideAndDeactivate();
            m_Motd->HideAndDeactivate();
            m_Title->HideAndDeactivate();
            m_CharacterBox->HideAndDeactivate();
            m_MotdBox->HideAndDeactivate();
            m_ServerDetailsBox->HideAndDeactivate();
            m_Leaving = 0;
            if (m_LeaveDirection == CHAR_SELECT_LEAVE_LOAD)
            {
                m_LoadRequested = 1;
            }
            else if (m_LeaveDirection == CHAR_SELECT_LEAVE_NEW)
            {
                // The character-create pick: faction record 0, its id and the first key of each
                // set, with no empty test (as retail).
                memset(&g_CharacterCreateSelection, 0, sizeof(g_CharacterCreateSelection));
                g_CharacterCreateSelection.factionIndex = 0;
                NewCharFaction const& faction =
                    g_LoginMgr.GetFactions()[(size_t)(
                        g_CharacterCreateSelection.factionIndex)];
                g_CharacterCreateSelection.info.factionID = faction.nicknameID;
                g_CharacterCreateSelection.info.baseID = *faction.bases.begin();
                g_CharacterCreateSelection.info.packageID = *faction.packages.begin();
                g_CharacterCreateSelection.info.pilotID = *faction.pilots.begin();
                m_Result = MENU_STATE_CHARACTER_CREATE;
            }
            else if (m_LeaveDirection == CHAR_SELECT_LEAVE_BACK)
            {
                ShutdownServerConnection();
                m_Result = MENU_STATE_MAIN_MENU;
            }
            else
            {
                ShutdownServerConnection();
                m_Result = MENU_STATE_MULTIPLAYER;
            }
        }
    }

    // Once IntroFocus has left the intro base, the selected row's character becomes the chosen
    // one (loading screen first), state 0xc.
    if (m_IntroBaseLeft == 0)
        return;
    m_IntroBaseLeft = 0;
    m_LoadRequested = 0;
    if (m_CharacterChosen != 0)
        return;
    LoadingScreenSetClear(1);
    LoadingScreenStart();
    unsigned selectedRow = 0;
    if (!m_CharacterTable->GetSelectedRow(&selectedRow))
        return;
    UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(selectedRow);
    if (rowRecord->payload.m_Object == nullptr)
        return;
    m_CharacterChosen = 1;
    m_SelectedCharacter = static_cast<CCharacterRowData const*>(rowRecord->payload.m_Object)->m_ID;
    m_Result = MENU_STATE_ENTER_GAME;
    if (m_SelectedCharacter != m_CurrentCharacter)
        ChatResetForConnect();
    m_CurrentCharacter = m_SelectedCharacter;
}

void CPageCharacterSelect::RefreshMotd()
{
    // FUN_0056abb0.
    int const version = ChatGetServerMotdVersion();
    if (version == m_MotdVersion)
        return;
    m_MotdVersion = version;
    m_Motd->ClearContent();
    AppendJustify(m_Motd, TEXT_JUSTIFY_CENTER);
    AppendStyle(m_Motd, TEXT_STYLE_LIST);
    AppendRef(m_Motd, m_MotdHeader);
    AppendParagraph(m_Motd);
    AppendJustify(m_Motd, TEXT_JUSTIFY_LEFT);
    AppendStyle(m_Motd, 0x76ec);
    m_Motd->AppendContent(*ChatGetServerMotdRdl());
}

void CPageCharacterSelect::BeginLeave()
{
    // FUN_0056ad40. The caller sets the direction.
    m_Leaving = 1;
    m_SlideT = 0.0;
    m_LoadCharacter->m_Interactive = 0;
    m_NewCharacter->m_Interactive = 0;
    m_DeleteCharacter->m_Interactive = 0;
    m_Back->m_Interactive = 0;
    m_MainMenu->m_Interactive = 0;
    m_LoadCharacter->SetSkipUpload(true);
    m_NewCharacter->SetSkipUpload(true);
    m_DeleteCharacter->SetSkipUpload(true);
    m_Back->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_ServerDetails->HideAndDeactivate();
    m_Motd->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_CharacterTable->HideAndDeactivate();
    m_CharacterScroll->HideAndDeactivate();
    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    DisableToolTips(); // inlined in retail
}

CPageCharacterSelect& GetPageCharacterSelect()
{
    return g_PageCharacterSelect;
}
