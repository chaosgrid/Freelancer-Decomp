// The chat panel of the NeuroNet bar: the history display, the Broadcast and Private lists with
// their titles and sort headers, and the close button.
//
// NN_MainButton opens it by class name for panel 0x68.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatControl.

#pragma once

#include "ChatInit.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/WinControl.h"

class CMsgWin;
class CRichTextWin;

// One entry of the lists FillBroadcast and FillPrivate build.
struct ChatControlEntry
{
    unsigned Key;               // ChatID::ID
    RenderDisplayList* Name;    // the name-map value
    ChatPlayerInfo* Info;      // the player-info value, or the shared zero record
};

class CChatControl : public CWinControl  // retail: ChatControl
{
public:
    // The payload of a list row: the chat target the row selects.
    class CRowData : public CUIFastTableRefCounter  // retail: RowData
    {
    public:
        CRowData()
            : ChatChannel(CHAT_ID_CHANNEL1)
        {
        }

        ChatID ChatChannel;     // the row's chat target
    };

    CChatControl();
    ~CChatControl() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // Handles WIN_NOTIFY_CLICK from m_BtnCCClose.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The two lists' item counts from the name table.
    void RefreshCounts();
    // The broadcast channel rows from firstItem.
    void FillBroadcast(int firstItem, unsigned visibleRows);
    // The private list: header row, then two rows per player.
    void FillPrivate(int firstItem, unsigned visibleRows);
    // One player's two rows of the private list.
    void RenderPrivateRow(unsigned row, ChatControlEntry const* entry, bool enabled);

private:
    // The original has an int here that the constructor zeroes; nothing reads it.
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
    unsigned char m_SortAscending[4];         // non-zero: the ascending comparators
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
