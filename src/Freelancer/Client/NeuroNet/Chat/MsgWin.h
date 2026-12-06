// MsgWin, the chat message window: a RichTextWin that shows the chat store's recent messages and
// the "lost / new affiliation" notices of the local client.
//
// ChatCreateMsgWin builds it. The members are defined in MsgWin.cpp.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class MsgWin.

#pragma once

// RTTI .?AVMsgWin@@ : RichTextWin; the instance is DAT_0066da80. FUN_0046b580
// (ChatCreateMsgWin) builds it through WINFACTORY<MsgWin> DAT_0066d47c (create
// FUN_0046c110, operator_new(0x4a0)).
//
// vftable 0x005cffc4 (48 slots); scalar deleting dtor FUN_0046c4a0. The IDataViewOwner face at
// +0x7c keeps WinControl's entries.
//
// Layout: +0x000 RichTextWin (0x498), +0x498 ChatDisplaySnapshot* (DAT_0066da68, the store's
// Recent), +0x49c the snapshot generation last shown. Size 0x4a0.

#include "ChatInit.h"
#include "Interface/Controls/RichDisplay.h"

class CMsgWin : public CRichTextWin  // retail: MsgWin
{
public:
    CMsgWin();
    // FUN_0046c4c0
    ~CMsgWin() override;

    // slot 4 FUN_0053f330 (RichTextWin has LAB_0057aa80) -- always false: never picked.
    bool HitTest(Vector const* ray) override;

    // slot 11 LAB_0046c1d0 -- post the "lost / new affiliation" notices for the local client
    // from Common's changed-affiliation map (then empty it), let the Recent snapshot age, and
    // re-show it when its generation moved on.
    void Update() override;

    // FUN_0046c410 -- ClearContent, one RDLRefNode on the snapshot's display list, remember the
    // generation.
    void RefreshFromSnapshot();

    void SetSnapshot(ChatDisplaySnapshot* value) { m_Snapshot = value; }
    void SetSnapshotGeneration(int value) { m_SnapshotGeneration = value; }

private:
    ChatDisplaySnapshot* m_Snapshot;     // +0x498
    int m_SnapshotGeneration;             // +0x49c

private:
    CMsgWin(CMsgWin const&) = delete;
    CMsgWin& operator=(CMsgWin const&) = delete;
};

// FUN_0046b580 (cdecl) -- with no MsgWin yet and a Recent snapshot: build, place and show the
// MsgWin. Caller: the multiplayer entry of the menu state machine.
void ChatCreateMsgWin();
