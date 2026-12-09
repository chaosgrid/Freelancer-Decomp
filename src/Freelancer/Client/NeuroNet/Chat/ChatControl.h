// The chat panel of the NeuroNet bar: the history display, the Broadcast and Private lists with
// their titles and sort headers, and the close button.
//
// NN_MainButton opens it by class name for panel 0x68. RTTI ChatControl : WinControl. Member
// layout and retail addresses follow below.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatControl.

#pragma once

// Retail addresses:
//   WINFACTORY<ChatControl> DAT_0066d450, static init LAB_00464d90; create FUN_0046c550:
//   operator_new(0x3d0).
//   vftable 0x005cfac4; scalar deleting dtor FUN_00464f20; slot 12 UpdateInactive is Win3D's
//   shared LAB_004682f0. The IDataViewOwner face at +0x7c keeps WinControl's entries.
//
// Layout past WinControl (0x32c):
//   +0x32c dword, ctor 0, no other access      +0x330 table generation last shown
//   +0x334 / +0x340 / +0x34c / +0x358 RenderDisplayLists: the History / Broadcast / Private
//          titles and the "None" text (IDS 0x60032 / 0x6002c / 0x60033 / 0x60054)
//   +0x364 RenderDisplayList[4] -- the private list's column headers
//   +0x394 GroupColor, +0x398 SystemColor, +0x39c InactiveColor, +0x3a0 uppip, +0x3a4 DownPip
//          (TextRenderContext::Image*, created and destroyed through the private list's TRC)
//   +0x3a8 sort column (ctor 1), +0x3ac 4 direction bytes (ctor 0)
//   +0x3b0 ChatChannelTable*, +0x3b4 MsgWin "m_HistoryDisplay", +0x3b8 "m_HistoryTitle",
//   +0x3bc "m_BroadcastTitle", +0x3c0 "m_PrivateTitle", +0x3c4 UIScrollTable "m_BroadcastList",
//   +0x3c8 UIScrollTable "m_PrivateList", +0x3cc "m_BtnCCClose". Size 0x3d0.

#include "ChatInit.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/WinControl.h"

class CMsgWin;
class CRichTextWin;

// One list entry FUN_00465110 / FUN_004669c0 build on the stack (alloca(Names.size() * 12)).
struct ChatControlEntry
{
    unsigned Key;               // +0x0 CHAT_ID::Id
    RenderDisplayList* Name;    // +0x4 the name-map value
    ChatPlayerInfo* Info;      // +0x8 the player-info value, or the shared zero record
};

class CChatControl : public CWinControl  // retail: ChatControl
{
public:
    // Retail ChatControl::RowData (RTTI .?AVRowData@ChatControl@@ : UIFastTable::RefCounter),
    // vftable 0x005cfc98 = {FUN_0056ae70} (scalar deleting around the RefCounter dtor
    // FUN_00467ee0). Construction is inlined in Create. 0xc bytes.
    class CRowData : public CUIFastTableRefCounter  // retail: RowData
    {
    public:
        CRowData()
            : ChatChannel(CHAT_ID_CHANNEL1)
        {
        }

        ChatID ChatChannel;     // +0x08 -- the row's chat target
    };

    // FUN_00464dc0
    CChatControl();
    ~CChatControl() override;

    // slot 9 LAB_004670c0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // 0x26 on m_BtnCCClose
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The two lists' item counts from the name table.
    void RefreshCounts();
    // The broadcast channel rows from FirstItem.
    void FillBroadcast(int firstItem, unsigned visibleRows);
    // The private list: header row, then two rows per player.
    void FillPrivate(int firstItem, unsigned visibleRows);
    // One player's two rows of the private list.
    void RenderPrivateRow(unsigned row, ChatControlEntry const* entry, bool enabled);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    // The original has an int here (+0x32c) that the constructor zeroes; nothing reads it.
    int m_TableGeneration;
    RenderDisplayList m_HistoryTitleText;
    RenderDisplayList m_BroadcastTitleText;
    RenderDisplayList m_PrivateTitleText;
    RenderDisplayList m_NoneText;
    RenderDisplayList m_Headers[4];
    CTextRenderContext::CTextImage* m_GroupColorImage;
    CTextRenderContext::CTextImage* m_SystemColorImage;
    CTextRenderContext::CTextImage* m_InactiveColorImage;
    CTextRenderContext::CTextImage* m_UpPipImage;
    CTextRenderContext::CTextImage* m_DownPipImage;
    unsigned m_SortColumn;
    unsigned char m_SortAscending[4];         // +0x3ac -- non-zero: the ascending comparators
    ChatChannelTable* m_Table;
    CMsgWin* m_HistoryDisplay;
    CRichTextWin* m_HistoryTitle;
    CRichTextWin* m_BroadcastTitle;
    CRichTextWin* m_PrivateTitle;
    CUIScrollTable* m_BroadcastList;
    CUIScrollTable* m_PrivateList;
    CWinControl* m_BtnCCClose;

private:
    // RefreshCounts, then both lists filled from their first item over their row count.
    void RefreshAll();

    CChatControl(CChatControl const&) = delete;
    CChatControl& operator=(CChatControl const&) = delete;
};
