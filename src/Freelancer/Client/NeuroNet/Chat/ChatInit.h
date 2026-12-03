// The client chat core: the message store and its display snapshots, the channel and player-name
// table, the id-to-name caches and the dispatch of incoming chat, plus the lifetime of the chat
// display window.
//
// ChatInit builds the heap objects mapped below and ChatShutdown frees them. The code is in
// ChatInit.cpp; MsgWin and the functions that show, place, build and destroy it are in
// MsgWin.cpp.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#pragma once

// The FDUMP path of FUN_00463630 / FUN_0045f860 / FUN_0046a150 names NN_Chat.cpp. One set of
// heap objects, built by ChatInit (FUN_004690c0) and torn down by ChatShutdown (FUN_00469b30,
// from the atexit teardown 0x005b222d):
//
//   DAT_0066da60  ChatMessageStore*   -- the 0x44 message store (FUN_004699d0)
//   DAT_0066da64  ChatDisplaySnapshot* -- &store+0x18, every active message
//   DAT_0066da68  ChatDisplaySnapshot* -- &store+0x28, the recent (age/cap trimmed) ones
//   DAT_0066da70 / da74 / da78          -- three id -> name RDL caches (FUN_004c5a10)
//   DAT_0066da7c  ChatChannelTable*   -- the 0x2c channel / player-name table
//   DAT_0066da80  MsgWin*              -- the chat display window (FUN_0046b580 builds it)
//   DAT_0066da84  CNNGroupControl*      -- NN_GroupControl (ChatInit builds it)
//   DAT_0066da88  bool                 -- "chat window wanted" (FUN_0046a4a0)
//
// Chat addresses are CHAT_IDs (IServerTypes.h): a dword whose low word is a player id
// or channel number and whose byte 2 says "channel" (1) or "player" (0). Every comparison in
// the listing is a full dword CMP, so the port compares CHAT_ID::Id.

#include "Server/IServerTypes.h"
#include "Common/RenderDisplayList.h"

#include <functional>
#include <list>
#include <map>
#include <string>

class CMsgWin;
class CNNGroupControl;
class CRichTextWin;

// ---------------------------------------------------------------------------------------------
// The static chat ids (CRT initializers 0x0045de20 .. 0x0045deb0). Byte 3 is .bss zero.
extern const ChatID CHAT_ID_CHANNEL3;      // DAT_0066da38 {3, 1}
extern const ChatID CHAT_ID_CHANNEL2;      // DAT_0066da3c {2, 1}
extern const ChatID CHAT_ID_CHANNEL1;      // DAT_0066da40 {1, 1}
extern const ChatID CHAT_ID_CHANNEL0;      // DAT_0066da44 {0, 1}
extern const ChatID CHAT_ID_NONE;          // DAT_0066da48 {0, 0}
extern const ChatID CHAT_ID_GROUP_INVITE;   // DAT_0066da34 {4, 1} -- the group wire channel

// FUN_00468c20 -- registers the compiled-in chat text styles with StyleCollection: 27 attribute
// styles from the static records DAT_0066d94c..DAT_0066da14 (four of them recoloured with the
// HUD chrome / pulse amber palette first) and the list style 0x4433 {TRANode, JustifyNode(1)}.
// Called once from InitializeEngine (0x005b1ca0).
void ChatRegisterTextStyles();

// StyleCollection ids ChatRegisterTextStyles registers, named after the text that uses them.
// The ids without a name here (0xd5ec, 0xe784, 0x66b7, 0x2b34, 0x66ac, 0x867f, 0x686c, 0x76ec)
// have no settled use.
enum ChatTextStyle : unsigned short
{
    TEXT_STYLE_CHAT_SYSTEM = 0xd801,      // the system channel (also the group channel's list row)
    TEXT_STYLE_CHAT_LOCAL = 0x1d9d,       // the local channel
    TEXT_STYLE_CHAT_GROUP = 0xba28,       // the group channel (the input prefix)
    TEXT_STYLE_CHAT_UNIVERSE = 0xd681,    // the universe channel
    TEXT_STYLE_CHAT_CONSOLE = 0x73f7,     // the console target
    TEXT_STYLE_CHAT_PLAYER = 0x8283,      // a player target / name
    TEXT_STYLE_NOTICE = 0x3ea8,          // the system-notice prefix (group and chat notices)
    TEXT_STYLE_BODY = 0x9ca4,            // info-card / panel body text (HUD chrome colour)
    TEXT_STYLE_BODY_HIGHLIGHT = 0x3d0a,   // the body attributes in the pulse amber
    TEXT_STYLE_CARD_TITLE = 0xf64,        // an info card's title line (HUD chrome colour)
    TEXT_STYLE_SCREEN_TITLE = 0x1df5,     // a front-end page title
    TEXT_STYLE_SCREEN_SUBTITLE = 0x43e0,  // a front-end page subtitle
    TEXT_STYLE_BUTTON = 0x828b,          // a button caption
    TEXT_STYLE_COLUMN_HEADER = 0xd824,    // a table column header
    TEXT_STYLE_COLUMN_HEADER_SORTED = 0xd190, // the sorted column's header
    TEXT_STYLE_ROW = 0x69f5,             // a list row
    TEXT_STYLE_ROW_SELECTED = 0x3343,     // the selected list row
    TEXT_STYLE_ROW_DETAIL = 0x5203,       // a chat private-list detail row
    TEXT_STYLE_ROW_DETAIL_SELECTED = 0x3dbc, // the selected entry's detail row
    TEXT_STYLE_DISABLED = 0xbb80,        // a disabled row (grey)
    TEXT_STYLE_LIST = 0x4433,            // {TRANode, JustifyNode(1)}
};

// DAT_0066d8e4 -- "Interface\NeuroNet\Chat\" (ChatInit assigns it).
extern std::string g_ChatImageRoot;

// DAT_0066d3fc -- the chat input's current target. ChatInit and the disconnect resets set it to
// CHAT_ID_CHANNEL1; ChatTextInputDisplay reads and writes it.
extern ChatID g_ChatInputTarget;

// FUN_0046ad40 (thiscall on the id, RET 4) -- {PlayerId, 0, 0}.
inline ChatID ChatIDForPlayer(unsigned playerID)
{
    return ChatID(playerID & 0xffff);
}

// ---------------------------------------------------------------------------------------------
// The channel / player-name table, DAT_0066da7c (0x2c bytes, built at 0x00469760):
//   +0x00 map<CHAT_ID, RenderDisplayList*> -- the name of every channel and player (ctor
//         FUN_004b6800; node 0x18: key +0x0c, value +0x10)
//   +0x14 generation -- bumped by every change; the chat input and NN_GroupControl poll it
//   +0x18 map<CHAT_ID, ChatPlayerInfo> -- per-player state (ctor FUN_0046ce80; value +0x10)
// Lookups are std::map::find (FUN_0046cd50 / the inlined lower_bound + key test).
struct ChatPlayerInfo
{
    // Node +0x10: MISCOBJUPDATE 0x0005 (IClient slot 118 -> FUN_0046ad60). TODO: meaning.
    unsigned groupID;
    // Node +0x14: MISCOBJUPDATE 0x0044 (slot 117 -> FUN_0046add0) -- the player's rank.
    unsigned rank;
    // Node +0x18: MISCOBJUPDATE 0x0084 (slot 119 -> FUN_0046ae40). TODO: meaning.
    unsigned systemID;
};

class ChatChannelTable
{
public:
    // The name map's order: FUN_0046cd50 / FUN_0046d920 walk left while `node key > target`
    // (the VC6 lower_bound with a greater-than comparator), so the tree is ordered by DESCENDING
    // CHAT_ID::Id. ChatTextInputDisplay's Up / Down walks (FUN_0045e800 / FUN_0045e940) depend
    // on that order.
    typedef std::map<unsigned, RenderDisplayList*, std::greater<unsigned> > NameMap;

    // Inlined in ChatInit.
    ChatChannelTable();
    // FUN_00469e60
    ~ChatChannelTable();

    // FUN_0045f860 (thiscall, RET 8) -- a copy of Name under Id. A new id also gets a zeroed
    // ChatPlayerInfo; an existing one gets its name replaced and its info zeroed. Either way
    // the generation goes up and an FDUMP notice says which case it was.
    void AddChannel(ChatID id, RenderDisplayList const& name);
    // FUN_0045fb40 -- drop every player entry (byte 2 == 0 and not CHAT_ID_NONE) with its info
    // and name; generation + 1.
    void RemovePlayerChannels();
    // The inlined find at every caller: the name RDL for Id, or null.
    RenderDisplayList* FindName(ChatID id) const;
    // FUN_0046e610-based lookups of the +0x18 map.
    ChatPlayerInfo* FindPlayerInfo(ChatID id);

    NameMap m_Names;                                 // +0x00
    int m_Generation;                                 // +0x14
    std::map<unsigned, ChatPlayerInfo> m_PlayerInfo; // +0x18

private:
    ChatChannelTable(ChatChannelTable const&) = delete;
    ChatChannelTable& operator=(ChatChannelTable const&) = delete;
};

// ---------------------------------------------------------------------------------------------
// The message store, DAT_0066da60 (0x44 bytes, FUN_004699d0(0x20, 0x20, 10000)).
//   +0x00 list<entry*> active    +0x0c list<entry*> free (preloaded with Capacity entries)
//   +0x18 snapshot of every active message (DAT_0066da64)
//   +0x28 snapshot of the recent ones (DAT_0066da68)
//   +0x38 clock of the oldest message shown, +0x3c max age (ms), +0x40 max message count
// An entry is 0x10: RenderDisplayList + a second-rounded clock stamp at +0x0c.
struct ChatMessageEntry
{
    RenderDisplayList body;     // +0x00
    int timestampMs = 0;        // +0x0c
};

// +0x18 / +0x28: a generation followed by the RenderDisplayList it versions. The two DAT_
// pointers and MsgWin +0x498 point at the generation and reach the list at +4.
struct ChatDisplaySnapshot
{
    int generation = 0;
    RenderDisplayList display;
};

enum
{
    CHAT_MESSAGE_STORE_CAPACITY = 0x20,   // FUN_004699d0 arg 0: entries preloaded into the pool
    CHAT_MESSAGE_STORE_MAX_COUNT = 0x20,   // arg 1 -> +0x40
    CHAT_MESSAGE_STORE_MAX_AGE_MS = 10000   // arg 2 -> +0x3c
};

struct ChatMessageStore
{
    // FUN_004699d0 (thiscall, RET 0xc)
    ChatMessageStore(int capacity, int inMaxCount, int inMaxAgeMs);
    // FUN_004688b0
    ~ChatMessageStore();

    // FUN_004683b0 -- the entry to write the next message into (see ChatInit.cpp).
    ChatMessageEntry* Acquire();
    // FUN_0046a300 -- recycle the oldest active entry into the pool (no-op when none).
    void RecycleOldest();
    // FUN_004684e0 -- rebuild Recent from the newest messages within the age and count limits.
    void RebuildRecent();
    // FUN_004686e0 -- rebuild All from every active message.
    void RebuildAll();
    // The inlined "unlink this entry from the active list and return it to the pool" tail of
    // FUN_00463630 and FUN_0046a150. False when Entry is not on the active list.
    bool Discard(ChatMessageEntry* entry);
    // FUN_0046b170 / FUN_0046b2b0 (inlined): every active entry cleared and pooled, then both
    // snapshots rebuilt.
    void DiscardAll();

    std::list<ChatMessageEntry*> m_Active;   // +0x00
    std::list<ChatMessageEntry*> m_Free;     // +0x0c
    ChatDisplaySnapshot m_All;               // +0x18
    ChatDisplaySnapshot m_Recent;            // +0x28
    int m_LastClockMs;                        // +0x38
    int m_MaxAgeMs;                           // +0x3c
    int m_MaxCount;                           // +0x40

private:
    ChatMessageStore(ChatMessageStore const&) = delete;
    ChatMessageStore& operator=(ChatMessageStore const&) = delete;
};

// ---------------------------------------------------------------------------------------------
// Globals (see the table at the top).
extern ChatMessageStore* g_ChatMessageStore;                 // DAT_0066da60
extern ChatDisplaySnapshot* g_ChatAllMessages;               // DAT_0066da64
extern ChatDisplaySnapshot* g_ChatRecentMessages;            // DAT_0066da68
extern std::map<unsigned, RenderDisplayList*>* g_ChatSystemNameCache; // DAT_0066da70
extern std::map<unsigned, RenderDisplayList*>* g_ChatShipArchNameCache; // DAT_0066da74
extern std::map<unsigned, RenderDisplayList*>* g_ChatBaseNameCache; // DAT_0066da78
extern ChatChannelTable* g_ChatChannelTable;                 // DAT_0066da7c
extern CMsgWin* g_ChatMsgWin;                                  // DAT_0066da80 (MsgWin.h)
extern CNNGroupControl* g_ChatGroupControl;                    // DAT_0066da84
extern bool g_ChatMsgWinWanted;                              // DAT_0066da88

// The four "system notice" prefixes FUN_004690c0 builds (style 0x3ea8 + an IDS string, or the
// English debug text when the resource is missing).
extern RenderDisplayList g_ChatPrefixNewPlayer;        // DAT_0066d424, IDS 0x60052
extern RenderDisplayList g_ChatPrefixDepartingPlayer;  // DAT_0066d418, IDS 0x60053
extern RenderDisplayList g_ChatPrefixNewAffiliation;   // DAT_0066d40c, IDS 0x6004f
extern RenderDisplayList g_ChatPrefixLostAffiliation;  // DAT_0066d400, IDS 0x60050

// DAT_0066d440 -- the entry messages go to when there is no store (guarded static, dtor
// LAB_00468bf0). The store is created by ChatInit before anything can post, so this is the
// pre-init / post-shutdown sink.
ChatMessageEntry* ChatScratchEntry();

// The "acquire" idiom every poster inlines: the store's Acquire() or the scratch entry.
ChatMessageEntry* ChatAcquireEntry();

// The "commit" idiom every poster inlines after writing an entry: when there is a store,
// RebuildAll + RebuildRecent (FUN_004686e0 + FUN_004684e0).
void ChatCommitEntries();

// Appends a clone of every node of Source to Dst (the FUN_0046c800 copy loop the posters inline).
void ChatAppendRdlCopy(RenderDisplayList& dst, RenderDisplayList const& source);

// The clone-into-list idiom (FUN_0046c800 with a fresh clone, first clone deleted; the inline
// FUN_0042a7e0 + FUN_0046ea00 insertion is the same thing).
void ChatAppendNodeClone(RenderDisplayList& list, CRDLNode const& node);

// ---------------------------------------------------------------------------------------------
// FUN_004690c0 -- build everything above (called once from the pre-init tail).
void ChatInit();
// FUN_00469b30 -- tear it all down (atexit teardown 0x005b222d).
void ChatShutdown();

// FUN_0046a150 (cdecl) -- IChatClient slot 0: a chat message from Sender. The group channel goes
// to NN_GroupControl's wire handler; everything else is decoded into a new message entry.
void ChatDispatchIncoming(ChatID sender, void const* buffer, unsigned sizeBytes);

// FUN_0046aa10 (cdecl) -- IClient slot 110: a player joined. Name becomes the player's channel
// name; with bNotify the "New player:" notice is posted.
void ChatPlayerJoined(wchar_t const* name, unsigned playerID, bool notify);
// FUN_0046aeb0 (cdecl) -- IClient slot 111: a player left. With bNotify the "Departing player:"
// notice (with the player's name) is posted; the player's info and name are dropped.
void ChatPlayerLeft(unsigned playerID, bool notify);
// FUN_0046ad60 / FUN_0046add0 / FUN_0046ae40 (cdecl) -- set one ChatPlayerInfo field of an
// existing player; generation + 1. No-op for an unknown player.
void ChatSetPlayerGroupID(unsigned playerID, unsigned value);
void ChatSetPlayerRank(unsigned playerID, unsigned rank);
void ChatSetPlayerSystemID(unsigned playerID, unsigned value);
// FUN_0046b400 (cdecl) -- the player's name RDL or null. No null test on the table (retail's
// caller, HUD 0x004e2d53, only runs with the chat built).
RenderDisplayList* ChatFindPlayerName(unsigned playerID);

// FUN_0046a4d0 / FUN_0046a770 (cdecl) -- post "Lost affiliation:" / "New affiliation:" + Name.
void ChatPostLostAffiliation(wchar_t const* name);
void ChatPostNewAffiliation(wchar_t const* name);

// FUN_0046a480 -- true when the chat input window ("CTID", 0x005cf04c) exists.
bool ChatIsInputOpen();
// FUN_0046a4a0 (cdecl) -- remember bShow (DAT_0066da88) and show / hide the MsgWin.
void ChatShowMsgWin(bool show);
// FUN_0046b650 -- destroy the MsgWin tree (caller 0x005739ef).
void ChatDestroyMsgWin();
// FUN_0046b450 (cdecl) -- NN_Trade moves the chat window: Mode 0 to the normal place, 1 to the
// trade layout. No-op without a MsgWin or for any other Mode.
void ChatPlaceMsgWinForTrade(int mode);

// FUN_0046b500 / FUN_0046b520 (cdecl) -- the NN_GroupControl forwarders IClient slots 107,
// 108 and 101 use: a trade request from ShipId arrived / was withdrawn.
void ChatGroupTradeRequestReceived(unsigned shipID);
void ChatGroupTradeRequestRemoved(unsigned shipID);

// ---------------------------------------------------------------------------------------------
// The server's message of the day: RenderDisplayList static DAT_0066d430 (ctor 0x00468fb0, dtor
// 0x00468fd0 via atexit) and its change counter DAT_0066d43c.
// FUN_0046b0f0 (IClient slot 115): empty the list, FUN_0057db50(Text, wcslen(Text), &list, 0),
// ++counter. No null test on Text.
void ChatSetServerMotd(const wchar_t* text);
// FUN_0046b0d0
RenderDisplayList* ChatGetServerMotdRdl();
// FUN_0046b0e0
int ChatGetServerMotdVersion();

// ---------------------------------------------------------------------------------------------
// The three id -> name caches (DAT_0066da70 / 74 / 78). Each lookup returns the cached list, or
// builds it: FUN_0057da40 on the object's name IDS (no trailing-paragraph strip), and when there
// is no object or no resource the list is emptied and holds TextPtrNode(u"????", -1). The map
// pointer is not tested (retail reads it straight after ChatInit).
// FUN_0046b6a0 -> FUN_00466770: Universe::get_system(Id), ISystem slot 3 (+0xc, strid_name).
RenderDisplayList* ChatGetSystemName(unsigned systemID);
// FUN_0046b6c0 -> FUN_0046b6e0: Archetype::GetShip(Id), Root +0x14 (ids_name).
RenderDisplayList* ChatGetShipArchName(unsigned shipArchID);
// FUN_0046b890 -> FUN_0046b8b0: Universe::get_base(Id), IBase vt+8 (strid_name).
RenderDisplayList* ChatGetBaseName(unsigned baseID);

// FUN_0046a3c0 (cdecl) -- open (bOpen) or close the chat input line "CTID" (ChatTextInputDisplay).
void ChatSetInputOpen(bool open);

// FUN_0046b170 / FUN_0046b2b0 (cdecl) -- multiplayer only: forget the group and its requests,
// drop every player name, hide the MsgWin, close the input line, discard every message and
// point the input line back at channel {1, 1}. The two bodies are identical apart from how
// the set's begin is fetched.
void ChatResetForDisconnect();
void ChatResetForConnect();
