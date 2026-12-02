// Member functions of the chat panel: building it, filling the Broadcast and Private lists,
// refreshing the counts, and handling messages and properties. Declared in chat_control.h.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatControl.

#include "NeuroNet/Chat/chat_control.h"

#include "NeuroNet/Chat/chat_msg_win.h"          // MsgWin (m_HistoryDisplay, DAT_0066da80)
#include "NeuroNet/Chat/chat_text_input.h"       // ChatTextInputDisplay ("CTID")
#include "NeuroNet/Controls/nn_button_control.h"
#include "Common/Fonts/ids_rdl.h"               // LoadIDsTextIntoRdl, LoadIDsIntoRdl, RdlRemoveLastParagraph, RdlAppendNode, RdlClear
#include "NeuroNet/nn_group_control.h"      // CNNGroupControl::m_GroupMembers (DAT_0066da84 +0x340)
#include "NeuroNet/nn_modal.h"              // NNMainButtonOnModalOpen (FUN_0045a460)
#include "NeuroNet/Controls/nn_ui_pulse.h"           // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Space/player_spawn.h"          // GetPlayerConnectionID (DAT_00673344)
#include "Interface/rich_text_win.h"
#include "Interface/tooltip_hover.h"         // ToolTipHoverInfo
#include "Interface/UIPage/ui_page_desc.h"          // UIPayloadTable
#include "Interface/win3d.h"                 // Win3DReparent (FUN_0059dd00), Win3DFindByName (FUN_0059da10)
#include "Interface/win_factory.h"
#include "string_ids.h"

#include <stdlib.h>
#include <wchar.h>

#include <vector>

// Retail DAT_0066d450 -- WINFACTORY<ChatControl> (initializer LAB_00464d90).
CWinfactory<CChatControl> g_ChatControlFactory("ChatControl");

namespace
{
    // The CRT initializers LAB_0045fc50..LAB_0045fd50, in table order. Only DAT_0066d4d8 and
    // DAT_0066d4a8..DAT_0066d4b8 are read (by Create); the rest are read only by the next
    // initializer.
    float g_ChatHistoryWidth = 0.46f;                                   // DAT_0066d4d8
    float g_ChatUnused4d4 = 0.8f * -0.5f;                               // DAT_0066d4d4
    float g_ChatUnused4d0 = g_ChatUnused4d4;                            // DAT_0066d4d0
    float g_ChatUnused4cc = (float)((double)0.6f * 0.7);   // DAT_0066d4cc
    float g_ChatUnused4c8 = -0.45f;                                     // DAT_0066d4c8
    float g_ChatUnused4c4 = (float)((double)0.46f +
                                               (double)(-0.05f) -
                                               (double)0.35f);        // DAT_0066d4c4
    float g_ChatUnused4c0 = g_ChatUnused4c4;                            // DAT_0066d4c0
    float g_ChatUnused4bc = (float)(0.2 - (double)(g_ChatUnused4cc * 0.5f)); // DAT_0066d4bc
    float g_ChatBroadcastWidth = 0.35f;                                 // DAT_0066d4b8
    float g_ChatBroadcastX = -0.45f;                                    // DAT_0066d4b4
    float g_ChatPrivateWidth = 0.35f;                                   // DAT_0066d4b0
    float g_ChatPrivateX = -0.45f;                                      // DAT_0066d4ac
    float g_ChatPrivateY = (float)((double)0.215f - 0.075 -
                                              (double)0.03f);         // DAT_0066d4a8

    // DAT_005cef38 -- the column header IDS, in column order.
    unsigned const g_ChatHeaderIDs[4] = {0x6002eu, 0x6002du, 0x6002fu, 0x60030u};
    // DAT_005cef48 -- the private list's first four column edges.
    float const g_ChatPrivateColumnEdges[4] = {0.0f, 0.086143f, 0.163329f, 0.234f};
    // DAT_005cfb78 -- u"  "
    wchar_t const g_ChatGap[] = L"  ";

    // DAT_0067ed80 (guard DAT_0067ed78 bit 0, atexit IDPMsgHandler::OnDisconnect -- an empty
    // body): the zero record both lists fall back to when a name has no player info.
    ChatPlayerInfo* ChatZeroPlayerInfo()
    {
        static ChatPlayerInfo zero = {0u, 0u, 0u};
        return &zero;
    }

    // The inlined FUN_0046cd50 on the table's +0x18 map: the value, or the zero record.
    ChatPlayerInfo* ChatControlInfoFor(ChatChannelTable* table, unsigned key)
    {
        ChatPlayerInfo* const found = table->FindPlayerInfo(ChatID(key));
        return found != nullptr ? found : ChatZeroPlayerInfo();
    }

    bool ChatKeyIsChannel(unsigned key)
    {
        return ((key >> 16) & 0xff) != 0;
    }

    // The qsort comparators. Entries are ChatControlEntry.
    int __cdecl ChatCompareNameAsc(void const* a, void const* b)
    {
        // LAB_004666d0
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return LexCompare(*ea->name, *eb->name, false);
    }

    int __cdecl ChatCompareGroupAsc(void const* a, void const* b)
    {
        // LAB_004666f0
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return (int)(ea->info->groupID - eb->info->groupID);
    }

    int __cdecl ChatCompareRankAsc(void const* a, void const* b)
    {
        // LAB_00466710
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return (int)(ea->info->rank - eb->info->rank);
    }

    int __cdecl ChatCompareSystemAsc(void const* a, void const* b)
    {
        // LAB_00466730 -- FUN_00466770 on DAT_0066da70 for B first, then A.
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        RenderDisplayList* const nameB = ChatGetSystemName(eb->info->systemID);
        RenderDisplayList* const nameA = ChatGetSystemName(ea->info->systemID);
        return LexCompare(*nameA, *nameB, false);
    }

    int __cdecl ChatCompareNameDesc(void const* a, void const* b)
    {
        // LAB_00466920
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return -LexCompare(*ea->name, *eb->name, false);
    }

    int __cdecl ChatCompareGroupDesc(void const* a, void const* b)
    {
        // LAB_00466940
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return (int)(eb->info->groupID - ea->info->groupID);
    }

    int __cdecl ChatCompareRankDesc(void const* a, void const* b)
    {
        // LAB_00466960
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        return (int)(eb->info->rank - ea->info->rank);
    }

    int __cdecl ChatCompareSystemDesc(void const* a, void const* b)
    {
        // LAB_00466980
        ChatControlEntry const* const ea = static_cast<ChatControlEntry const*>(a);
        ChatControlEntry const* const eb = static_cast<ChatControlEntry const*>(b);
        RenderDisplayList* const nameB = ChatGetSystemName(eb->info->systemID);
        RenderDisplayList* const nameA = ChatGetSystemName(ea->info->systemID);
        return -LexCompare(*nameA, *nameB, false);
    }

    typedef int(__cdecl* ChatCompareFn)(void const*, void const*);

    // PTR_LAB_006115a8 (direction byte non-zero) / PTR_LAB_006115b8 (zero), by sort column.
    ChatCompareFn const g_ChatCompareAsc[4] = {ChatCompareNameAsc, ChatCompareGroupAsc,
                                               ChatCompareRankAsc, ChatCompareSystemAsc};
    ChatCompareFn const g_ChatCompareDesc[4] = {ChatCompareNameDesc, ChatCompareGroupDesc,
                                                ChatCompareRankDesc, ChatCompareSystemDesc};

    // LAB_004650f0 (cdecl)
    void ChatControlBroadcastCallback(void* context, int firstItem, unsigned visibleRows)
    {
        if (context != nullptr)
            static_cast<CChatControl*>(context)->FillBroadcast(firstItem, visibleRows);
    }

    // LAB_00465a90 (cdecl)
    void ChatControlPrivateCallback(void* context, int firstItem, unsigned visibleRows)
    {
        if (context != nullptr)
            static_cast<CChatControl*>(context)->FillPrivate(firstItem, visibleRows);
    }

    // The sequence every refresh site spells out inline.
    void ChatControlRefreshAll(CChatControl* control)
    {
        control->RefreshCounts();
        control->FillPrivate(control->m_PrivateList->GetFirstItem(),
                             (unsigned)control->m_PrivateList->m_RowEdges.size());
        control->FillBroadcast(control->m_BroadcastList->GetFirstItem(),
                               (unsigned)control->m_BroadcastList->m_RowEdges.size());
    }

    // Create's row payload loop, inlined twice there.
    void ChatControlSeedRowPayloads(CUIScrollTable* list, unsigned rowCount)
    {
        for (unsigned row = 0; row < rowCount; ++row)
        {
            UIFastTableRow* const tableRow = list->GetRow(row);
            if (tableRow == nullptr)
                continue;
            UIFastTableRefPtr local;
            local.m_Object = new CChatControl::CRowData();
            tableRow->payload = local;
        }
    }
}

// ---------------------------------------------------------------------------------------------

CChatControl::CChatControl()
    : Field_0x32c(0)
    , m_TableGeneration(0)
    , m_GroupColorImage(nullptr)
    , m_SystemColorImage(nullptr)
    , m_InactiveColorImage(nullptr)
    , m_UpPipImage(nullptr)
    , m_DownPipImage(nullptr)
    , m_SortColumn(1)
    , m_Table(nullptr)
    , m_HistoryDisplay(nullptr)
    , m_HistoryTitle(nullptr)
    , m_BroadcastTitle(nullptr)
    , m_PrivateTitle(nullptr)
    , m_BroadcastList(nullptr)
    , m_PrivateList(nullptr)
    , m_BtnCCClose(nullptr)
{
    // FUN_00464dc0. The five image pointers (+0x394..+0x3a4) are not written by retail; the
    // port starts them null.
    m_SortAscending[0] = 0;
    m_SortAscending[1] = 0;
    m_SortAscending[2] = 0;
    m_SortAscending[3] = 0;
}

CChatControl::~CChatControl()
{
    // FUN_00464f40.
}

bool CChatControl::Create(CWin3D* newParent, void* data)
{
    // LAB_004670c0 -- FUN_004b5060(NewParent, 0); Data is not passed on.
    (void)data;
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    m_Offset.x = 0.0f;
    m_Offset.y = 0.056f;     // 0x3d656042
    m_Offset.z = 0.0f;
    SetMesh("Interface\\NeuroNet\\Chat\\CHAT_background.cmp", 0);
    m_Field2d2 = 1;

    {
        CStyleNode style(0xfaa9);
        ChatAppendNodeClone(m_BroadcastTitleText, style);
    }
    LoadIDsTextIntoRdl(IDS_BROADCAST_CHANNELS, m_BroadcastTitleText, L"DEBUG - Broadcast Channels");
    {
        CStyleNode style(0xfaa9);
        ChatAppendNodeClone(m_HistoryTitleText, style);
    }
    LoadIDsTextIntoRdl(IDS_CHAT_HISTORY, m_HistoryTitleText, L"DEBUG - Chat History");
    {
        CStyleNode style(0xfaa9);
        ChatAppendNodeClone(m_PrivateTitleText, style);
    }
    LoadIDsTextIntoRdl(IDS_PRIVATE_CHANNELS, m_PrivateTitleText, L"DEBUG - Private Channels");
    LoadIDsTextIntoRdl(IDS_MP_NONE, m_NoneText, L"DEBUG - None");

    // The headers have no debug fallback.
    for (unsigned column = 0; column < 4; ++column)
    {
        if (LoadIDsIntoRdl(g_ChatHeaderIDs[column], m_Headers[column]))
            RdlRemoveLastParagraph(m_Headers[column]);
    }

    m_HistoryDisplay = static_cast<CMsgWin*>(WinFactoryCreate("HistoryDisplay", "MsgWin", this, nullptr));
    if (m_HistoryDisplay != nullptr)
    {
        Vector const attachOffset = {-0.05f, 0.215f, 0.0f};  // DAT_005cef00 / DAT_005cef04
        m_HistoryDisplay->SetAttachOffset(&attachOffset);
        m_HistoryDisplay->SetNormSize(g_ChatHistoryWidth, 0.335f);  // DAT_0066d4d8 / DAT_005cef08
        m_HistoryDisplay->SetAutoScrollbar(true);
        m_HistoryDisplay->m_SnapshotGeneration = 0;
        m_HistoryDisplay->m_Snapshot = g_ChatAllMessages;           // DAT_0066da64
        m_HistoryDisplay->SetFrameColor(reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA));
        m_HistoryDisplay->SetDrawFrame(false);
        m_HistoryDisplay->SetKeepScrolledToEnd(true);
        m_HistoryDisplay->GetToolTipHoverInfo()->m_IDsAlt = 0x1b7c;
        m_HistoryDisplay->SetToolTipEnabled(true);
    }

    {
        Vector const position = {0.44f, 0.23f, 0.0f};     // 0x3ee147ae / 0x3e6b851f
        Vector const half = {0.02f, 0.02f, 0.0f};         // 0x3ca3d70a
        m_BtnCCClose = CreateButtonControl("BtnCCClose", "Interface\\NeuroNet\\Inventory\\X.3db",
                                         nullptr, "ui_select_item", nullptr, &position, nullptr,
                                         &half, 0, 0, 0, 0, IDS_TIP_CLOSE, 0, 0);
    }

    {
        UIPayloadTable payload;
        payload.right = g_ChatBroadcastWidth;   // DAT_0066d4b8
        payload.bottom = 0.05f;                 // DAT_005cef1c
        payload.int5 = 2;
        payload.int6 = 1;
        m_BroadcastList = static_cast<CUIScrollTable*>(
            WinFactoryCreate("BroadcastList", "UIScrollTable", this, &payload));
    }
    if (m_BroadcastList != nullptr)
    {
        Vector const attachOffset = {g_ChatBroadcastX, 0.215f, 0.0f};   // DAT_0066d4b4 / DAT_005cef20
        m_BroadcastList->SetAttachOffset(&attachOffset);
        m_BroadcastList->SetFrameColor(reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA));
        m_BroadcastList->SetResizable(false, false);
        m_BroadcastList->SetLayoutFlag(true);
        m_BroadcastList->SetBorders(false, false, false, true);
        m_BroadcastList->SetRowHighlights(false);
        m_BroadcastList->SetTipMode(TABLE_TIP_ROW);
        m_BroadcastList->SetToolTipEnabled(true);
        m_BroadcastList->SetScrollBarGap(m_BroadcastList->GetScrollBarGap() * 4.0f);   // DAT_005cfc9c
        m_BroadcastList->SetCallback(ChatControlBroadcastCallback, this);
        ChatControlSeedRowPayloads(m_BroadcastList, 2);
    }

    {
        UIPayloadTable payload;
        payload.right = g_ChatPrivateWidth;     // DAT_0066d4b0
        payload.bottom = 0.235f;                // DAT_005cef24
        payload.int5 = 0xb;
        payload.int6 = 4;
        m_PrivateList = static_cast<CUIScrollTable*>(
            WinFactoryCreate("PrivateList", "UIScrollTable", this, &payload));
    }
    if (m_PrivateList != nullptr)
    {
        Vector const attachOffset = {g_ChatPrivateX, g_ChatPrivateY, 0.0f};   // DAT_0066d4ac / DAT_0066d4a8
        m_PrivateList->SetAttachOffset(&attachOffset);
        m_PrivateList->SetFrameColor(reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA));
        m_PrivateList->SetResizable(false, false);
        m_PrivateList->SetLayoutFlag(true);
        m_PrivateList->SetDrawColumnLines(false);
        m_PrivateList->SetBorders(false, false, false, true);
        m_PrivateList->SetRowHighlights(false);
        m_PrivateList->SetCellMargins(2, 0);
        m_PrivateList->SetTipMode(TABLE_TIP_SINGLE);
        m_PrivateList->GetToolTipHoverInfo()->m_IDsAlt = 0x1b74;
        m_PrivateList->SetToolTipEnabled(true);
        m_PrivateList->SetScrollBarGap(m_PrivateList->GetScrollBarGap() * 4.0f);
        m_PrivateList->SetCallback(ChatControlPrivateCallback, this);
        ChatControlSeedRowPayloads(m_PrivateList, 0xb);

        // Retail writes the four floats without a size test.
        UIFastTableEdges edges;
        m_PrivateList->GetEdges(&edges);
        for (unsigned column = 0; column < 4; ++column)
            edges.m_Cols[column] = g_ChatPrivateColumnEdges[column];
        m_PrivateList->SetEdges(&edges);
    }

    // Through the private list's TRC; retail does not test m_PrivateList for null.
    m_UpPipImage = m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\uppip.bmp");
    m_DownPipImage = m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\DownPip.bmp");
    m_GroupColorImage =
        m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\GroupColor.bmp");
    m_SystemColorImage =
        m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\SystemColor.bmp");
    m_InactiveColorImage =
        m_PrivateList->GetDeviceTRC()->CreateImage("interface\\intro\\images\\InactiveColor.bmp");

    // The three titles sit 0.03 above their panels.
    {
        Vector const attachOffset = {g_ChatBroadcastX, 0.03f + 0.215f, 0.0f};
        m_BroadcastTitle = CreateRichTextWin("BroadcastTitle", 0.35f, 0.03f, &attachOffset, false);
        CRDLRefNode ref(m_BroadcastTitleText);
        m_BroadcastTitle->AppendNode(ref);
    }
    {
        Vector const attachOffset = {-0.05f, 0.03f + 0.215f, 0.0f};
        m_HistoryTitle = CreateRichTextWin("HistoryTitle", 0.35f, 0.03f, &attachOffset, false);
        CRDLRefNode ref(m_HistoryTitleText);
        m_HistoryTitle->AppendNode(ref);
    }
    {
        Vector const attachOffset = {g_ChatPrivateX, 0.03f + g_ChatPrivateY, 0.0f};
        m_PrivateTitle = CreateRichTextWin("PrivateTitle", 0.35f, 0.03f, &attachOffset, false);
        CRDLRefNode ref(m_PrivateTitleText);
        m_PrivateTitle->AppendNode(ref);
    }

    if (g_ChatChannelTable != nullptr)
    {
        m_Table = g_ChatChannelTable;
        ChatControlRefreshAll(this);
    }
    // Retail refreshes once more unconditionally.
    ChatControlRefreshAll(this);

    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder);
    return true;
}

void CChatControl::Destroy()
{
    // FUN_00467030 -- DeviceTRC slot 11 (+0x2c) destroy_image, the TRC fetched each time.
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_UpPipImage);
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_DownPipImage);
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_GroupColorImage);
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_SystemColorImage);
    m_PrivateList->GetDeviceTRC()->DestroyImage(m_InactiveColorImage);
    CWinControl::Destroy();  // tail jump FUN_0059fb60
}

void CChatControl::Update()
{
    // FUN_00468260
    if (m_Table != nullptr && m_TableGeneration != m_Table->m_Generation)
    {
        ChatControlRefreshAll(this);
        m_TableGeneration = m_Table->m_Generation;
    }
    CWin3D::Update();    // tail jump FUN_005a17b0
}

void CChatControl::RefreshCounts()
{
    // FUN_00468310 -- None is skipped; byte 2 set counts a channel, clear a player.
    unsigned players = 0;
    unsigned channels = 0;
    if (m_Table != nullptr)
    {
        for (ChatChannelTable::NameMap::const_iterator it = m_Table->m_Names.begin();
             it != m_Table->m_Names.end(); ++it)
        {
            unsigned const key = it->first;
            if (key == CHAT_ID_NONE.m_ID)
                continue;
            if (ChatKeyIsChannel(key))
                ++channels;
            else
                ++players;
        }
    }
    m_PrivateList->SetItemCount(players * 2, 1);
    m_BroadcastList->SetItemCount(channels, 0);
}

void CChatControl::FillBroadcast(int firstItem, unsigned visibleRows)
{
    // FUN_00465110
    if (m_Table == nullptr)
        return;

    ChatID const current = g_ChatInputTarget;     // DAT_0066d3fc, read once

    // The channel entries, alloca'd in retail.
    std::vector<ChatControlEntry> entries(m_Table->m_Names.size());
    int count = 0;
    for (ChatChannelTable::NameMap::const_iterator it = m_Table->m_Names.begin();
         it != m_Table->m_Names.end(); ++it)
    {
        unsigned const key = it->first;
        if (!ChatKeyIsChannel(key) || key == CHAT_ID_NONE.m_ID)
            continue;
        ChatControlEntry& entry = entries[(size_t)count];
        entry.key = key;
        entry.name = it->second;
        entry.info = ChatControlInfoFor(m_Table, key);
        ++count;
    }

    m_BroadcastList->ClearSelection();

    unsigned row = 0;
    if (firstItem < count)
    {
        do
        {
            // Out of visible rows ends the whole function.
            if (row >= visibleRows)
                return;

            ChatControlEntry const& entry =
                entries[(size_t)firstItem + (size_t)row];
            UIFastTableCell* cell = nullptr;
            if (m_BroadcastList->GetCell(row, 0, &cell))
            {
                unsigned char enabled = 1;
                RenderDisplayList& text = cell->source;
                RdlClear(text);
                {
                    CJustifyNode justify(TEXT_JUSTIFY_LEFT);
                    ChatAppendNodeClone(text, justify);
                }

                unsigned tipIDs = 0;
                if (entry.key == current.m_ID)
                {
                    CStyleNode style(TEXT_STYLE_ROW_SELECTED);
                    ChatAppendNodeClone(text, style);
                }
                else
                {
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_PLAYER);
                        ChatAppendNodeClone(text, style);
                    }
                    if (entry.key == CHAT_ID_CHANNEL1.m_ID)
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_SYSTEM);
                        ChatAppendNodeClone(text, style);
                    }
                    else if (entry.key == CHAT_ID_CHANNEL2.m_ID)
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_LOCAL);
                        ChatAppendNodeClone(text, style);
                    }
                    else if (entry.key == CHAT_ID_CHANNEL3.m_ID)
                    {
                        {
                            CStyleNode style(TEXT_STYLE_CHAT_SYSTEM);
                            ChatAppendNodeClone(text, style);
                        }
                        // The group channel is live only with group members.
                        if (g_ChatGroupControl != nullptr)
                            enabled = g_ChatGroupControl->m_GroupMembers.empty() ? 0 : 1;
                    }
                    else if (entry.key == CHAT_ID_NONE.m_ID)
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_CONSOLE);
                        ChatAppendNodeClone(text, style);
                    }
                    else if (entry.key == CHAT_ID_CHANNEL0.m_ID)
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_UNIVERSE);
                        ChatAppendNodeClone(text, style);
                    }
                    else
                    {
                        CStyleNode style(TEXT_STYLE_CHAT_PLAYER);
                        ChatAppendNodeClone(text, style);
                    }
                }

                if (entry.key == CHAT_ID_CHANNEL1.m_ID)
                    tipIDs = 0x1b76;
                else if (entry.key == CHAT_ID_CHANNEL2.m_ID)
                    tipIDs = 0x1b77;
                else if (entry.key == CHAT_ID_CHANNEL3.m_ID)
                    tipIDs = 0x1b78;
                else if (entry.key == CHAT_ID_NONE.m_ID)
                    tipIDs = 0x1b8c;
                ToolTipHoverInfo* const tip = m_BroadcastList->GetRowTip(row);
                if (tip != nullptr)
                    tip->m_IDsAlt = (int)tipIDs;

                if (!enabled)
                {
                    CStyleNode style(TEXT_STYLE_DISABLED);
                    ChatAppendNodeClone(text, style);
                }
                {
                    CTextNode gap(g_ChatGap, -1);
                    ChatAppendNodeClone(text, gap);
                }
                if (enabled)
                {
                    if (entry.key == CHAT_ID_CHANNEL1.m_ID)
                    {
                        CImageNode image(m_SystemColorImage);
                        ChatAppendNodeClone(text, image);
                    }
                    else if (entry.key == CHAT_ID_CHANNEL3.m_ID)
                    {
                        CImageNode image(m_GroupColorImage);
                        ChatAppendNodeClone(text, image);
                    }
                }
                else
                {
                    CImageNode image(m_InactiveColorImage);
                    ChatAppendNodeClone(text, image);
                }
                {
                    CTextNode gap(g_ChatGap, -1);
                    ChatAppendNodeClone(text, gap);
                }
                ChatAppendRdlCopy(text, *entry.name);

                UIFastTableRow* const tableRow = m_BroadcastList->GetRow(row);
                tableRow->hoverable = enabled;
                tableRow->selectable = enabled;
                tableRow->rowLine = 1;
                static_cast<CRowData*>(tableRow->payload.m_Object)->m_ChatID = ChatID(entry.key);
                if (entry.key == current.m_ID)
                    m_BroadcastList->SelectRow(row);
                m_BroadcastList->InvalidateCell(row, 0);
            }
            ++row;
        } while (firstItem + (int)row < count);
    }

    // The rows past the last channel.
    for (; row < visibleRows; ++row)
    {
        m_BroadcastList->ClearCell(row, 0);
        UIFastTableRow* const tableRow = m_BroadcastList->GetRow(row);
        tableRow->hoverable = 0;
        tableRow->selectable = 0;
        tableRow->rowLine = 0;
    }
}

void CChatControl::RenderPrivateRow(unsigned row, ChatControlEntry const* entry, bool enabled)
{
    // FUN_00465ab0
    ChatID const current = g_ChatInputTarget;     // DAT_0066d3fc, read once
    unsigned char const enabledByte = enabled ? 1 : 0;
    UIFastTableCell* cell = nullptr;

    // The name cell, spanning the row.
    if (m_PrivateList->GetCell(row, 0, &cell))
    {
        RenderDisplayList& text = cell->source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_LEFT);
            ChatAppendNodeClone(text, justify);
        }
        {
            CStyleNode style((unsigned short)(entry->key == current.m_ID ? TEXT_STYLE_ROW_SELECTED : TEXT_STYLE_ROW));
            ChatAppendNodeClone(text, style);
        }
        if (!enabled)
        {
            CStyleNode style(TEXT_STYLE_DISABLED);
            ChatAppendNodeClone(text, style);
        }
        ChatAppendRdlCopy(text, *entry->name);
        m_PrivateList->SetCellSpanToEnd(row, 0, true);
        m_PrivateList->InvalidateCell(row, 0);
    }
    for (unsigned column = 1; column < 4; ++column)
    {
        if (m_PrivateList->GetCell(row, column, &cell))
            RdlClear(cell->source);
    }

    {
        UIFastTableRow* const tableRow = m_PrivateList->GetRow(row);
        tableRow->hoverable = enabledByte;
        tableRow->selectable = enabledByte;
        tableRow->rowLine = 1;
        tableRow->groupID = row;
        static_cast<CRowData*>(tableRow->payload.m_Object)->m_ChatID = ChatID(entry->key);
        if (entry->key == current.m_ID)
            m_PrivateList->SelectRow(row);
    }

    // The detail row below.
    unsigned const detail = row + 1;
    UIFastTableRow* const detailRow = m_PrivateList->GetRow(detail);
    if (detailRow == nullptr)
        return;

    unsigned short const detailStyle =
        (unsigned short)(entry->key == current.m_ID ? TEXT_STYLE_ROW_DETAIL_SELECTED
                                                             : TEXT_STYLE_ROW_DETAIL);
    wchar_t buffer[64];

    // Column 1 -- GroupId, or the "None" text when zero.
    if (m_PrivateList->GetCell(detail, 1, &cell))
    {
        RenderDisplayList& text = cell->source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            ChatAppendNodeClone(text, justify);
        }
        {
            CStyleNode style(detailStyle);
            ChatAppendNodeClone(text, style);
        }
        if (entry->info->groupID != 0)
        {
            swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%u", entry->info->groupID);   // DAT_005cfb80
            CTextNode value(buffer, -1);
            ChatAppendNodeClone(text, value);
        }
        else
        {
            CRDLRefNode none(m_NoneText);
            ChatAppendNodeClone(text, none);
        }
        m_PrivateList->SetCellSpanToEnd(detail, 1, false);
        m_PrivateList->InvalidateCell(detail, 1);
    }
    // Column 2 -- the rank.
    if (m_PrivateList->GetCell(detail, 2, &cell))
    {
        RenderDisplayList& text = cell->source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            ChatAppendNodeClone(text, justify);
        }
        {
            CStyleNode style(detailStyle);
            ChatAppendNodeClone(text, style);
        }
        swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%u", entry->info->rank);
        {
            CTextNode value(buffer, -1);
            ChatAppendNodeClone(text, value);
        }
        m_PrivateList->SetCellSpanToEnd(detail, 2, false);
        m_PrivateList->InvalidateCell(detail, 2);
    }
    // Column 3 -- the system name (FUN_00466770 inlined), only while the DAT_0066da70 cache
    // exists.
    if (m_PrivateList->GetCell(detail, 3, &cell))
    {
        RenderDisplayList& text = cell->source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            ChatAppendNodeClone(text, justify);
        }
        {
            CStyleNode style(detailStyle);
            ChatAppendNodeClone(text, style);
        }
        if (g_ChatSystemNameCache != nullptr)
        {
            CRDLRefNode system(*ChatGetSystemName(entry->info->systemID));
            ChatAppendNodeClone(text, system);
        }
        m_PrivateList->SetCellSpanToEnd(detail, 3, false);
        m_PrivateList->InvalidateCell(detail, 3);
    }

    detailRow->hoverable = enabledByte;
    detailRow->selectable = enabledByte;
    detailRow->rowLine = 0;
    detailRow->groupID = row;
    static_cast<CRowData*>(detailRow->payload.m_Object)->m_ChatID = ChatID(entry->key);
}

void CChatControl::FillPrivate(int firstItem, unsigned visibleRows)
{
    // FUN_004669c0
    if (m_Table == nullptr)
        return;

    // Retail reads the group size from DAT_0066da84 without a null test.
    unsigned const ownKey = GetPlayerConnectionID() & 0xffff;
    unsigned const groupSize = (unsigned)g_ChatGroupControl->m_GroupMembers.size();

    // Retail alloca(Names.size() * 12) and places the others from index GroupSize + 1, which can
    // run past that block when the group set holds ids the name map lacks; the port sizes the
    // buffer for the worst case and zero-fills it.
    std::vector<ChatControlEntry> entries(m_Table->m_Names.size() + groupSize + 1);
    for (size_t index = 0; index < entries.size(); ++index)
    {
        entries[index].key = 0;
        entries[index].name = nullptr;
        entries[index].info = nullptr;
    }

    // Own entry at [0], group members from [1], the rest after the group block.
    int ownCount = 0;
    int groupCount = 0;
    int otherCount = 0;
    for (ChatChannelTable::NameMap::const_iterator it = m_Table->m_Names.begin();
         it != m_Table->m_Names.end(); ++it)
    {
        unsigned const key = it->first;
        if (ChatKeyIsChannel(key) || key == CHAT_ID_NONE.m_ID)
            continue;
        ChatControlEntry* entry = nullptr;
        if (key == ownKey)
        {
            entry = &entries[0];
            ++ownCount;
        }
        else if (g_ChatGroupControl->m_GroupMembers.find(key) != g_ChatGroupControl->m_GroupMembers.end())
        {
            entry = &entries[1 + (size_t)groupCount];
            ++groupCount;
        }
        else
        {
            entry = &entries[(size_t)groupSize + (size_t)otherCount + 1];
            ++otherCount;
        }
        entry->key = key;
        entry->name = it->second;
        entry->info = ChatControlInfoFor(m_Table, key);
    }
    int const total = ownCount + groupCount + otherCount;

    // Sort the group block and the rest separately.
    ChatCompareFn const compare =
        m_SortAscending[m_SortColumn] != 0 ? g_ChatCompareAsc[m_SortColumn] : g_ChatCompareDesc[m_SortColumn];
    if (groupCount != 0)
        qsort(&entries[1], (size_t)groupCount, sizeof(ChatControlEntry), compare);
    if (otherCount != 0)
        qsort(&entries[(size_t)groupCount + 1], (size_t)otherCount,
              sizeof(ChatControlEntry), compare);

    // The header row (no InvalidateCell in retail).
    for (unsigned column = 0; column < 4; ++column)
    {
        UIFastTableCell* cell = nullptr;
        if (!m_PrivateList->GetCell(0, column, &cell))
            continue;
        RenderDisplayList& text = cell->source;
        RdlClear(text);
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            ChatAppendNodeClone(text, justify);
        }
        bool const sorted = column == m_SortColumn;
        {
            CStyleNode style((unsigned short)(sorted ? 0xda80 : 0x3df7));
            ChatAppendNodeClone(text, style);
        }
        {
            CRDLRefNode header(m_Headers[column]);
            ChatAppendNodeClone(text, header);
        }
        if (sorted)
        {
            CImageNode pip(m_SortAscending[column] != 0 ? m_DownPipImage : m_UpPipImage);
            ChatAppendNodeClone(text, pip);
        }
    }

    {
        UIFastTableRow* const headerRow = m_PrivateList->GetRow(0);
        headerRow->hoverable = 0;
        headerRow->selectable = 0;
    }
    m_PrivateList->ClearSelection();

    // Two table rows per entry from FirstItem / 2.
    unsigned index = (unsigned)firstItem >> 1;
    unsigned row = 1;
    if ((int)index < total)
    {
        do
        {
            if (m_PrivateList->m_RowEdges.empty() || row >= m_PrivateList->m_RowEdges.size())
                break;
            ChatControlEntry const* const entry = &entries[index];
            RenderPrivateRow(row, entry, entry->key != ownKey);
            ++index;
            row += 2;
        } while ((int)index < total);
    }

    // The rows left, the first of them keeping its row line.
    unsigned char first = 1;
    for (; row < visibleRows; ++row)
    {
        for (unsigned column = 0; column < 4; ++column)
            m_PrivateList->ClearCell(row, column);
        UIFastTableRow* const tableRow = m_PrivateList->GetRow(row);
        tableRow->hoverable = 0;
        tableRow->selectable = 0;
        tableRow->rowLine = first;
        first = 0;
    }

    // "Private Channels (N)".
    m_PrivateTitle->ClearContent();
    {
        CRDLRefNode ref(m_PrivateTitleText);
        m_PrivateTitle->AppendNode(ref);
    }
    wchar_t buffer[64];
    swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L" (%d)", total);   // u" (%d)" 0x005cfb88
    {
        CTextNode count(buffer, -1);
        m_PrivateTitle->AppendNode(count);
    }
}

bool CChatControl::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_00467f10
    if (msg == WIN_MSG_SHOW)
    {
        if (parent != nullptr)
            SetPosition(&parent->m_Position);
        ChatControlRefreshAll(this);
        m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        // Retail does not test m_HistoryDisplay for null.
        m_HistoryDisplay->Update();
        m_HistoryDisplay->RebuildLayoutIfDirty();
        m_HistoryDisplay->ScrollToEnd();
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->m_Flags = (unsigned char)(g_ChatMsgWin->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        return true;
    }
    if (msg == WIN_MSG_HIDE)
    {
        if (parent != nullptr)
            Win3DReparent(this, nullptr);
        m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        if (g_ChatMsgWinWanted)
        {
            if (g_ChatMsgWin != nullptr)
                g_ChatMsgWin->m_Flags = (unsigned char)(g_ChatMsgWin->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        }
        else if (g_ChatMsgWin != nullptr)
        {
            g_ChatMsgWin->m_Flags = (unsigned char)(g_ChatMsgWin->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        }
        return true;
    }

    CUIScrollTable* const list = reinterpret_cast<CUIScrollTable*>((uintptr_t)a);
    bool const ownList = list == m_BroadcastList || list == m_PrivateList;

    if (msg == WIN_MSG_SELECTION_CHANGED && ownList)
    {
        // The selected row's target, or the system channel.
        ChatID target = CHAT_ID_CHANNEL1;
        unsigned selected = 0;
        if (list->GetSelectedRow(&selected))
        {
            CUIFastTableRefCounter* const payload = list->GetRow(selected)->payload.m_Object;
            if (payload != nullptr)
                target = static_cast<CRowData*>(payload)->m_ChatID;
        }
        if (target.m_ID == g_ChatInputTarget.m_ID)
            return true;

        g_ChatInputTarget = target;
        CWin3D* const found = Win3DFindByName("CTID");   // FUN_0059da10, name 0x005cf04c
        if (found != nullptr)
        {
            // FUN_0045eaf0(&target) + FUN_0057d330 on the input line.
            CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(found);
            line->SetTarget(target);
            line->RebuildDisplay();
        }
        ChatControlRefreshAll(this);
        return true;
    }
    if (msg == WIN_MSG_PRESS && ownList)
    {
        // A header click on the private list -- same column flips the direction, another
        // column becomes the sort column.
        if (list != m_PrivateList)
            return true;
        unsigned const column = b & 0xffff;
        if ((b & 0xffff0000) != 0 || column >= 4)
            return true;
        if (column == m_SortColumn)
            m_SortAscending[column] = m_SortAscending[column] == 0 ? 1 : 0;
        else
            m_SortColumn = column;
        ChatControlRefreshAll(this);
        return true;
    }
    if (msg == WIN_MSG_DOUBLE_CLICK && ownList)
        return true;

    return CWinControl::ProcessMessage(msg, a, b);
}

intptr_t CChatControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00468220
    if (msg == WIN_NOTIFY_CLICK && reinterpret_cast<CWinControl*>(a) == m_BtnCCClose)
    {
        NNMainButtonOnModalOpen();  // FUN_0045a460
        return 1;
    }
    return CWinControl::SetProperty(msg, a, b);
}
