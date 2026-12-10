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

// One set of heap objects, built by ChatInit and torn down by ChatShutdown:
//
//   g_ChatMessageStore     -- the message store
//   g_ChatAllMessages      -- the store's All snapshot, every active message
//   g_ChatRecentMessages   -- the store's Recent snapshot, the age/count trimmed ones
//   g_ChatSystemNameCache / g_ChatShipArchNameCache / g_ChatBaseNameCache
//                          -- three id -> name RDL caches
//   g_ChatChannelTable     -- the channel / player-name table
//   g_ChatMsgWin           -- the chat display window (ChatCreateMsgWin builds it)
//   g_ChatGroupControl     -- NN_GroupControl (ChatInit builds it)
//   g_ChatMsgWinWanted     -- "chat window wanted" (ChatShowMsgWin)
//
// Chat addresses are ChatIDs (IServerTypes.h): a dword whose low word is a player id or
// channel number and whose byte 2 says "channel" (1) or "player" (0). Every comparison is
// on the full dword, ChatID::ID.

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
// The static chat ids, {low word, byte 2}; byte 3 is zero.
extern const ChatID CHAT_ID_CHANNEL3;      // {3, 1}
extern const ChatID CHAT_ID_CHANNEL2;      // {2, 1}
extern const ChatID CHAT_ID_CHANNEL1;      // {1, 1}
extern const ChatID CHAT_ID_CHANNEL0;      // {0, 1}
extern const ChatID CHAT_ID_NONE;          // {0, 0}
extern const ChatID CHAT_ID_GROUP_INVITE;   // {4, 1} -- the group wire channel

// Registers the compiled-in chat text styles with StyleCollection: the attribute styles from
// the static records (four of them recoloured with the HUD chrome / pulse amber palette first)
// and the list style TEXT_STYLE_LIST {CTRANode, CJustifyNode(1)}. Called once from
// InitializeEngine.
void ChatRegisterTextStyles();

// StyleCollection ids ChatRegisterTextStyles registers, named after the text that uses them.
// The ids without a name here (0xd5ec, 0xe784, 0x66b7, 0x2b34, 0x66ac, 0x867f, 0x686c) have no
// settled use. TEXT_STYLE_PAGE_LABEL and TEXT_STYLE_PAGE_PROMPT are not registered here.
enum ChatTextStyle : unsigned short
{
    // Front-end page body text: the server details and the message of the day. The
    // TEXT_STYLE_BODY attributes.
    TEXT_STYLE_PAGE_BODY = 0x76ec,
    // Front-end labels and short values: the single-player character details, the server
    // filter labels, the ESRB notice.
    TEXT_STYLE_PAGE_LABEL = 0x5724,
    // The server list's LAN / Internet subtitles and the multiplayer type prompts.
    TEXT_STYLE_PAGE_PROMPT = 0xc9b7,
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
    TEXT_STYLE_LIST = 0x4433,            // {CTRANode, CJustifyNode(1)}
};

// "Interface\NeuroNet\Chat\" (ChatInit assigns it).
extern std::string g_ChatImageRoot;

// The chat input's current target. ChatInit and the disconnect resets set it to
// CHAT_ID_CHANNEL1; CChatTextInputDisplay reads and writes it.
extern ChatID g_ChatInputTarget;

// The player's chat id: the low word of playerID, byte 2 clear.
inline ChatID ChatIDForPlayer(unsigned playerID)
{
    return ChatID(playerID & 0xffff);
}

// ---------------------------------------------------------------------------------------------
// The channel / player-name table: the name of every channel and player, a generation that
// every change bumps (the chat input and NN_GroupControl poll it), and per-player state.
struct ChatPlayerInfo
{
    // Set by ChatSetPlayerGroupID from MISCOBJUPDATE 0x0005; the private list shows it in its
    // group column, "None" when zero.
    unsigned GroupID;
    // Set by ChatSetPlayerRank from MISCOBJUPDATE 0x0044 -- the player's rank.
    unsigned Rank;
    // Set by ChatSetPlayerSystemID from MISCOBJUPDATE 0x0084; the private list shows the
    // system's name.
    unsigned SystemID;
};

class ChatChannelTable
{
public:
    // The name map is ordered by descending ChatID::ID. CChatTextInputDisplay's PrevTarget /
    // NextTarget walks depend on that order.
    typedef std::map<unsigned, RenderDisplayList*, std::greater<unsigned> > NameMap;

    ChatChannelTable();
    ~ChatChannelTable();

    // A copy of name under id. A new id also gets a zeroed
    // ChatPlayerInfo; an existing one gets its name replaced and its info zeroed. Either way
    // the generation goes up and an FDUMP notice says which case it was.
    void AddChannel(ChatID id, RenderDisplayList const& name);
    // Drop every player entry (byte 2 == 0 and not CHAT_ID_NONE) with its info
    // and name; generation + 1.
    void RemovePlayerChannels();
    // The name RDL for id, or null.
    RenderDisplayList* FindName(ChatID id) const;
    // The ChatPlayerInfo for id, or null.
    ChatPlayerInfo* FindPlayerInfo(ChatID id);

    NameMap Names;
    int Generation;
    std::map<unsigned, ChatPlayerInfo> PlayerInfo;

private:
    ChatChannelTable(ChatChannelTable const&) = delete;
    ChatChannelTable& operator=(ChatChannelTable const&) = delete;
};

// ---------------------------------------------------------------------------------------------
// The message store: the active and free entry lists (the free list preloaded with capacity
// entries), the snapshots of every active message and of the recent ones, the clock of the
// oldest message shown, the maximum age (ms) and the maximum message count. An entry is a
// RenderDisplayList and a second-rounded clock stamp.
struct ChatMessageEntry
{
    RenderDisplayList Body;
    int TimestampMs = 0;
};

// A generation followed by the RenderDisplayList it versions. g_ChatAllMessages,
// g_ChatRecentMessages and CMsgWin::m_Snapshot point at one.
struct ChatDisplaySnapshot
{
    int Generation = 0;
    RenderDisplayList Display;
};

enum
{
    CHAT_MESSAGE_STORE_CAPACITY = 0x20,   // entries preloaded into the pool
    CHAT_MESSAGE_STORE_MAX_COUNT = 0x20,   // MaxCount
    CHAT_MESSAGE_STORE_MAX_AGE_MS = 10000   // MaxAgeMs
};

struct ChatMessageStore
{
    ChatMessageStore(int capacity, int inMaxCount, int inMaxAgeMs);
    ~ChatMessageStore();

    // The entry to write the next message into (see ChatInit.cpp).
    ChatMessageEntry* Acquire();
    // Recycle the oldest active entry into the pool (no-op when none).
    void RecycleOldest();
    // Rebuild Recent from the newest messages within the age and count limits.
    void RebuildRecent();
    // Rebuild All from every active message.
    void RebuildAll();
    // Unlink entry from the active list and return it to the pool. False when entry is not on
    // the active list.
    bool Discard(ChatMessageEntry* entry);
    // Every active entry cleared and pooled, then both snapshots rebuilt.
    void DiscardAll();

    std::list<ChatMessageEntry*> Active;
    std::list<ChatMessageEntry*> Free;
    ChatDisplaySnapshot All;
    ChatDisplaySnapshot Recent;
    int LastClockMs;
    int MaxAgeMs;
    int MaxCount;

private:
    ChatMessageStore(ChatMessageStore const&) = delete;
    ChatMessageStore& operator=(ChatMessageStore const&) = delete;
};

// ---------------------------------------------------------------------------------------------
// Globals (see the table at the top).
extern ChatMessageStore* g_ChatMessageStore;
extern ChatDisplaySnapshot* g_ChatAllMessages;
extern ChatDisplaySnapshot* g_ChatRecentMessages;
extern std::map<unsigned, RenderDisplayList*>* g_ChatSystemNameCache;
extern std::map<unsigned, RenderDisplayList*>* g_ChatShipArchNameCache;
extern std::map<unsigned, RenderDisplayList*>* g_ChatBaseNameCache;
extern ChatChannelTable* g_ChatChannelTable;
extern CMsgWin* g_ChatMsgWin;
extern CNNGroupControl* g_ChatGroupControl;
extern bool g_ChatMsgWinWanted;

// The four "system notice" prefixes ChatInit builds (TEXT_STYLE_NOTICE and an IDS string, or
// the English debug text when the resource is missing).
extern RenderDisplayList g_ChatPrefixNewPlayer;        // IDS 0x60052
extern RenderDisplayList g_ChatPrefixDepartingPlayer;  // IDS 0x60053
extern RenderDisplayList g_ChatPrefixNewAffiliation;   // IDS 0x6004f
extern RenderDisplayList g_ChatPrefixLostAffiliation;  // IDS 0x60050

// The entry messages go to when there is no store (a function-local static). The store is
// created by ChatInit before anything can post, so this is the pre-init / post-shutdown sink.
ChatMessageEntry* ChatScratchEntry();

// The "acquire" idiom every poster uses: the store's Acquire() or the scratch entry.
ChatMessageEntry* ChatAcquireEntry();

// The "commit" idiom every poster uses after writing an entry: when there is a store,
// RebuildAll + RebuildRecent.
void ChatCommitEntries();

// ---------------------------------------------------------------------------------------------
// Build everything above (called once from the pre-init tail).
void ChatInit();
// Tear it all down (from the teardown at exit).
void ChatShutdown();

// A chat message from sender. The group channel goes to NN_GroupControl's wire handler;
// everything else is decoded into a new message entry.
void ChatDispatchIncoming(ChatID sender, void const* buffer, unsigned sizeBytes);

// A player joined. name becomes the player's channel name; with notify the "New player:"
// notice is posted.
void ChatPlayerJoined(wchar_t const* name, unsigned playerID, bool notify);
// A player left. With notify the "Departing player:" notice (with the player's name) is
// posted; the player's info and name are dropped.
void ChatPlayerLeft(unsigned playerID, bool notify);
// Set one ChatPlayerInfo field of an existing player; generation + 1. No-op for an unknown
// player.
void ChatSetPlayerGroupID(unsigned playerID, unsigned value);
void ChatSetPlayerRank(unsigned playerID, unsigned rank);
void ChatSetPlayerSystemID(unsigned playerID, unsigned value);
// The player's name RDL or null. No null test on the table (the one caller, in the HUD, only
// runs with the chat built).
RenderDisplayList* ChatFindPlayerName(unsigned playerID);

// Post "Lost affiliation:" / "New affiliation:" + name.
void ChatPostLostAffiliation(wchar_t const* name);
void ChatPostNewAffiliation(wchar_t const* name);

// True when the chat input window "CTID" exists.
bool ChatIsInputOpen();
// Remember show in g_ChatMsgWinWanted and show / hide the MsgWin.
void ChatShowMsgWin(bool show);
// Destroy the MsgWin tree.
void ChatDestroyMsgWin();
// NN_Trade moves the chat window: mode 0 to the normal place, 1 to the
// trade layout. No-op without a MsgWin or for any other mode.
void ChatPlaceMsgWinForTrade(int mode);

// The NN_GroupControl forwarders of the client's trade-request callbacks: a trade request from
// shipID arrived / was withdrawn.
void ChatGroupTradeRequestReceived(unsigned shipID);
void ChatGroupTradeRequestRemoved(unsigned shipID);

// ---------------------------------------------------------------------------------------------
// The server's message of the day: a static RenderDisplayList and its change counter.
// ChatSetServerMotd empties the list, fills it from text with AppendTextAsRdl and bumps the
// counter. No null test on text.
void ChatSetServerMotd(const wchar_t* text);
RenderDisplayList* ChatGetServerMotdRdl();
int ChatGetServerMotdVersion();

// ---------------------------------------------------------------------------------------------
// The three id -> name caches (g_ChatSystemNameCache / g_ChatShipArchNameCache /
// g_ChatBaseNameCache). Each lookup returns the cached list, or builds it: LoadIDsIntoRdl on
// the object's name IDS (no trailing-paragraph strip), and when there is no object or no
// resource the list is emptied and holds CTextPtrNode(u"????", -1). The map pointer is not
// tested (the original reads it straight after ChatInit).
// Universe::GetSystem(systemID), its strid name.
RenderDisplayList* ChatGetSystemName(unsigned systemID);
// Archetype::GetShip(shipArchID), its IDsName.
RenderDisplayList* ChatGetShipArchName(unsigned shipArchID);
// Universe::GetBase(baseID), its StridName.
RenderDisplayList* ChatGetBaseName(unsigned baseID);

// Open or close the chat input line "CTID" (CChatTextInputDisplay).
void ChatSetInputOpen(bool open);

// Multiplayer only: forget the group and its requests, drop every player name, hide the
// MsgWin, close the input line, discard every message and point the input line back at
// CHAT_ID_CHANNEL1.
void ChatResetForDisconnect();
void ChatResetForConnect();
