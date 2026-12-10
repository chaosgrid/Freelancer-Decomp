// The chat core: ChatInit and ChatShutdown, the message store, channel table and name caches,
// the dispatch of incoming chat, group trade and the MOTD. The object map is in ChatInit.h; the
// MsgWin display window is in MsgWin.cpp.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#include "ChatInit.h"
#include "Interface/EventHandler.h"

#include "Core/Player.h"
#include "Common/EqObjArchetype.h"
#include "MsgWin.h"
#include "ChatTextInputDisplay.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "NeuroNet/NNGroupControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/WinFactory.h"
#include "Interface/Win3D.h"

#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <ctime>
#include <string>
#include <string.h>

const ChatID CHAT_ID_CHANNEL3(0x00010003);
const ChatID CHAT_ID_CHANNEL2(0x00010002);
const ChatID CHAT_ID_CHANNEL1(0x00010001);
const ChatID CHAT_ID_CHANNEL0(0x00010000);
const ChatID CHAT_ID_NONE(0x00000000);
const ChatID CHAT_ID_GROUP_INVITE(0x00010004);

ChatID g_ChatInputTarget;

// Helpers local to this file.
namespace
{
    // The compiled-in chat text styles ChatRegisterTextStyles registers. Packed holds the flags
    // byte in its low byte and the RGB colour above it (flags | RGB << 8);
    // StyleCollection::SetStyle copies Packed.
    TextRenderAttributes g_ChatStyleAttrs_d5ec = {0xffffff10};
    TextRenderAttributes g_ChatStyleAttrsConsole = {0x1dbf3b16u};
    TextRenderAttributes g_ChatStyleAttrsUniverse = {0xffffff00};
    TextRenderAttributes g_ChatStyleAttrsSystem = {0xe0c38700};
    TextRenderAttributes g_ChatStyleAttrsLocal = {0x1dbf3b00u};
    TextRenderAttributes g_ChatStyleAttrsPlayer = {0x1dbf3b02u};
    TextRenderAttributes g_ChatStyleAttrs_e784 = {0xffffff01};
    TextRenderAttributes g_ChatStyleAttrsNotice = {0x1d1dbf01u};
    TextRenderAttributes g_ChatStyleAttrsGroup = {0xfd7eff00};
    TextRenderAttributes g_ChatStyleAttrs_66b7 = {0x52eaf501u};
    TextRenderAttributes g_ChatStyleAttrs_2b34 = {0x52eaf506u};
    TextRenderAttributes g_ChatStyleAttrs_66ac = {0xffffff00};
    TextRenderAttributes g_ChatStyleAttrsButton = {0xe0c38708};
    TextRenderAttributes g_ChatStyleAttrsScreenTitle = {0xe0c38718};
    TextRenderAttributes g_ChatStyleAttrsScreenSubtitle = {0xe0c38718};
    TextRenderAttributes g_ChatStyleAttrsColumnHeader = {0xe0c38708};
    TextRenderAttributes g_ChatStyleAttrsColumnHeaderSorted = {0x52eaf508u};
    TextRenderAttributes g_ChatStyleAttrsRow = {0xe0c38700};
    TextRenderAttributes g_ChatStyleAttrsRowSelected = {0x52eaf500u};
    TextRenderAttributes g_ChatStyleAttrsDisabled = {0xb6b6b600};
    TextRenderAttributes g_ChatStyleAttrsRowDetail = {0xe0c38708};
    TextRenderAttributes g_ChatStyleAttrsRowDetailSelected = {0x52eaf508u};
    TextRenderAttributes g_ChatStyleAttrs_867f = {0xb6b6b608};
    TextRenderAttributes g_ChatStyleAttrsBody = {0xe0c38700};
    TextRenderAttributes g_ChatStyleAttrs_686c = {0xe0c38728};
    TextRenderAttributes g_ChatStyleAttrsCardTitle = {0xe0c38701};

    // ChatRegisterTextStyles' colour copy: bytes 0..2 of a palette colour into bytes 1..3 of the
    // attributes; the flags byte stays.
    void ChatStyleTakeColor(TextRenderAttributes& attrs, unsigned long rgba)
    {
        attrs.Packed = (attrs.Packed & 0xff) | ((rgba & 0x00ffffff) << 8);
    }
} // namespace

// Retail: 0x00468c20
void ChatRegisterTextStyles()
{
    StyleCollection::SetStyle(0xd5ec, g_ChatStyleAttrs_d5ec);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_CONSOLE, g_ChatStyleAttrsConsole);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_UNIVERSE, g_ChatStyleAttrsUniverse);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_SYSTEM, g_ChatStyleAttrsSystem);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_LOCAL, g_ChatStyleAttrsLocal);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_PLAYER, g_ChatStyleAttrsPlayer);
    StyleCollection::SetStyle(0xe784, g_ChatStyleAttrs_e784);
    StyleCollection::SetStyle(TEXT_STYLE_NOTICE, g_ChatStyleAttrsNotice);
    StyleCollection::SetStyle(TEXT_STYLE_CHAT_GROUP, g_ChatStyleAttrsGroup);
    StyleCollection::SetStyle(0x66b7, g_ChatStyleAttrs_66b7);
    StyleCollection::SetStyle(0x2b34, g_ChatStyleAttrs_2b34);
    StyleCollection::SetStyle(0x66ac, g_ChatStyleAttrs_66ac);
    StyleCollection::SetStyle(TEXT_STYLE_BUTTON, g_ChatStyleAttrsButton);
    StyleCollection::SetStyle(TEXT_STYLE_SCREEN_TITLE, g_ChatStyleAttrsScreenTitle);
    StyleCollection::SetStyle(TEXT_STYLE_SCREEN_SUBTITLE, g_ChatStyleAttrsScreenSubtitle);
    StyleCollection::SetStyle(TEXT_STYLE_COLUMN_HEADER, g_ChatStyleAttrsColumnHeader);
    StyleCollection::SetStyle(TEXT_STYLE_COLUMN_HEADER_SORTED, g_ChatStyleAttrsColumnHeaderSorted);
    StyleCollection::SetStyle(TEXT_STYLE_ROW, g_ChatStyleAttrsRow);
    StyleCollection::SetStyle(TEXT_STYLE_ROW_SELECTED, g_ChatStyleAttrsRowSelected);
    StyleCollection::SetStyle(TEXT_STYLE_DISABLED, g_ChatStyleAttrsDisabled);
    StyleCollection::SetStyle(TEXT_STYLE_ROW_DETAIL, g_ChatStyleAttrsRowDetail);
    StyleCollection::SetStyle(TEXT_STYLE_ROW_DETAIL_SELECTED, g_ChatStyleAttrsRowDetailSelected);
    StyleCollection::SetStyle(0x867f, g_ChatStyleAttrs_867f);

    // Four styles take the HUD chrome colour, and one more reuses the body record with the
    // pulse amber.
    unsigned long const chrome = (unsigned long)g_HUDChromeColorRGBA[0] |
                                 ((unsigned long)g_HUDChromeColorRGBA[1] << 8) |
                                 ((unsigned long)g_HUDChromeColorRGBA[2] << 16);
    ChatStyleTakeColor(g_ChatStyleAttrsBody, chrome);
    StyleCollection::SetStyle(TEXT_STYLE_BODY, g_ChatStyleAttrsBody);
    StyleCollection::SetStyle(TEXT_STYLE_PAGE_BODY, g_ChatStyleAttrsBody);
    ChatStyleTakeColor(g_ChatStyleAttrs_686c, chrome);
    StyleCollection::SetStyle(0x686c, g_ChatStyleAttrs_686c);
    ChatStyleTakeColor(g_ChatStyleAttrsCardTitle, chrome);
    StyleCollection::SetStyle(TEXT_STYLE_CARD_TITLE, g_ChatStyleAttrsCardTitle);
    ChatStyleTakeColor(g_ChatStyleAttrsBody, g_NNPaletteAmber);
    StyleCollection::SetStyle(TEXT_STYLE_BODY_HIGHLIGHT, g_ChatStyleAttrsBody);

    // TEXT_STYLE_LIST is a list; the original clones each node twice and deletes the first clone.
    RenderDisplayList style;
    {
        TextRenderAttributes attrs;
        attrs.Packed = 0xe0c38708;
        CTRANode tra(attrs, 0xffffffff, 0);
        RdlAppendClone(style, tra);
    }
    {
        CJustifyNode justify((TextJustify)1);
        RdlAppendClone(style, justify);
    }
    StyleCollection::SetStyle(TEXT_STYLE_LIST, style);
}

ChatMessageStore* g_ChatMessageStore = nullptr;
ChatDisplaySnapshot* g_ChatAllMessages = nullptr;
ChatDisplaySnapshot* g_ChatRecentMessages = nullptr;
std::map<unsigned, RenderDisplayList*>* g_ChatSystemNameCache = nullptr;
std::map<unsigned, RenderDisplayList*>* g_ChatShipArchNameCache = nullptr;
std::map<unsigned, RenderDisplayList*>* g_ChatBaseNameCache = nullptr;
ChatChannelTable* g_ChatChannelTable = nullptr;
CMsgWin* g_ChatMsgWin = nullptr;
CNNGroupControl* g_ChatGroupControl = nullptr;
bool g_ChatMsgWinWanted = false;

RenderDisplayList g_ChatPrefixNewPlayer;
RenderDisplayList g_ChatPrefixDepartingPlayer;
RenderDisplayList g_ChatPrefixNewAffiliation;
RenderDisplayList g_ChatPrefixLostAffiliation;

// CChatTextInputDisplay::Draw builds the "chat.txm" path under it.
std::string g_ChatImageRoot;

// Helpers local to this file.
namespace
{
    const char g_NNChatCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_Chat.cpp";

    RenderDisplayList g_ChatServerMotd;
    int g_ChatServerMotdVersion = 0;

    // The input line's X: half its width (0.46), negated.
    float const CHAT_INPUT_X = 0.46f * -0.5f;

    // The clock()/1000*1000 stamp every chat path computes (signed division by 1000).
    int ChatNowMsRounded()
    {
        int const ticks = (int)clock();
        return (ticks / 1000) * 1000;
    }

    void ChatNotice(int line, char const* message)
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_NNChatCpp, line, message);
    }

    // ChatInit's prefix idiom (four times): a CStyleNode of TEXT_STYLE_NOTICE, then the IDS text
    // with its trailing paragraph stripped, or CJustifyNode(1) and the debug text.
    void BuildPrefix(RenderDisplayList& prefix, unsigned ids, wchar_t const* debugText)
    {
        CStyleNode style(TEXT_STYLE_NOTICE);
        RdlAppendNode(prefix, style.Clone());
        LoadIDsTextIntoRdl(ids, prefix, debugText);
    }

    // Every cached name list deleted, then the map itself.
    // Retail: 0x00469d20
    void DestroyNameCache(std::map<unsigned, RenderDisplayList*>*& cache)
    {
        if (cache == nullptr)
            return;
        for (std::map<unsigned, RenderDisplayList*>::iterator it = cache->begin();
             it != cache->end(); ++it)
        {
            delete it->second;
            it->second = nullptr;
        }
        delete cache;
        cache = nullptr;
    }

    // The first step of the three name lookups: a hit returns the cached list, a miss null.
    RenderDisplayList* CacheFindName(std::map<unsigned, RenderDisplayList*>& cache, unsigned id)
    {
        std::map<unsigned, RenderDisplayList*>::iterator const found = cache.find(id);
        if (found != cache.end())
            return found->second;
        return nullptr;
    }

    // The miss path of the same three: name filled from ids (haveIDs false: no object) with
    // the "????" fallback, inserted under id. As in the original, the callers look the object up
    // after the find and the allocation.
    RenderDisplayList* CacheNewName(std::map<unsigned, RenderDisplayList*>& cache, unsigned id,
                                    RenderDisplayList* name, bool haveIDs, unsigned ids)
    {
        if (!haveIDs || !LoadIDsIntoRdl(ids, *name))
        {
            RdlClear(*name);
            CTextPtrNode unknown(L"????", -1);
            RdlAppendNode(*name, unknown.Clone());
        }
        // Insert under id, then set the value to the list.
        cache[id] = name;
        return name;
    }

    // The CRDLRefNode and CParagraphNode pair both rebuilds append per message.
    void AppendMessageLine(RenderDisplayList& display, RenderDisplayList& body)
    {
        CRDLRefNode ref(body);
        RdlAppendNode(display, ref.Clone());
        CParagraphNode para;
        RdlAppendNode(display, para.Clone());
    }

    // The body of ChatPostLostAffiliation / ChatPostNewAffiliation: a reference to the prefix
    // and a CTextNode of the name, then commit.
    void PostNotice(RenderDisplayList& prefix, wchar_t const* name)
    {
        ChatMessageEntry* const entry = ChatAcquireEntry();
        CRDLRefNode ref(prefix);
        RdlAppendNode(entry->Body, ref.Clone());
        CTextNode text(name, -1);
        RdlAppendNode(entry->Body, text.Clone());
        ChatCommitEntries();
    }
} // namespace

// ---------------------------------------------------------------------------------------------
// Shared idioms

ChatMessageEntry* ChatScratchEntry()
{
    static ChatMessageEntry scratch;
    return &scratch;
}

// Retail: 0x00468a80
ChatMessageEntry* ChatAcquireEntry()
{
    // The scratch entry is constructed whether or not it is returned.
    ChatMessageEntry* const scratch = ChatScratchEntry();
    if (g_ChatMessageStore != nullptr)
        return g_ChatMessageStore->Acquire();
    return scratch;
}

void ChatCommitEntries()
{
    if (g_ChatMessageStore == nullptr)
        return;
    g_ChatMessageStore->RebuildAll();
    g_ChatMessageStore->RebuildRecent();
}

// ---------------------------------------------------------------------------------------------
// ChatChannelTable

ChatChannelTable::ChatChannelTable()
    : Generation(0)
{
}

// Retail: 0x00469e60
ChatChannelTable::~ChatChannelTable()
{
    for (NameMap::iterator it = Names.begin(); it != Names.end(); ++it)
    {
        delete it->second;
    }
    Names.clear();
    PlayerInfo.clear();
    Generation = 0;
}

// Retail: 0x0045f860
void ChatChannelTable::AddChannel(ChatID id, RenderDisplayList const& name)
{
    NameMap::iterator it = Names.find(id.ID);
    if (it == Names.end())
    {
        RenderDisplayList* const copy = new RenderDisplayList();
        RdlAppendCopy(*copy, name);
        Names[id.ID] = copy;
        ChatPlayerInfo& info = PlayerInfo[id.ID];
        info.GroupID = 0;
        info.Rank = 0;
        info.SystemID = 0;
        ++Generation;
        ChatNotice(0x552, "Channel add successful.\n");
        return;
    }

    ChatNotice(0x558, "Channel add attempted on existing channel. Modifying instead.\n");
    RenderDisplayList* const existing = Names[id.ID];
    RdlClear(*existing);
    RdlAppendCopy(*existing, name);
    ChatPlayerInfo& info = PlayerInfo[id.ID];
    info.GroupID = 0;
    info.Rank = 0;
    info.SystemID = 0;
    ++Generation;
}

// Retail: 0x0045fb40
void ChatChannelTable::RemovePlayerChannels()
{
    NameMap::iterator it = Names.begin();
    while (it != Names.end())
    {
        unsigned const key = it->first;
        if (((key >> 16) & 0xff) != 0 || key == CHAT_ID_NONE.ID)
        {
            ++it;
            continue;
        }
        PlayerInfo.erase(key);
        delete it->second;
        it = Names.erase(it);
    }
    ++Generation;
}

RenderDisplayList* ChatChannelTable::FindName(ChatID id) const
{
    NameMap::const_iterator it = Names.find(id.ID);
    if (it == Names.end())
        return nullptr;
    return it->second;
}

ChatPlayerInfo* ChatChannelTable::FindPlayerInfo(ChatID id)
{
    std::map<unsigned, ChatPlayerInfo>::iterator it = PlayerInfo.find(id.ID);
    if (it == PlayerInfo.end())
        return nullptr;
    return &it->second;
}

// ---------------------------------------------------------------------------------------------
// ChatMessageStore

// Retail: 0x004699d0
ChatMessageStore::ChatMessageStore(int capacity, int inMaxCount, int inMaxAgeMs)
    : LastClockMs(0)
    , MaxAgeMs(inMaxAgeMs)
    , MaxCount(inMaxCount)
{
    for (int index = 0; index < capacity; ++index)
        Free.push_back(new ChatMessageEntry());
}

// Retail: 0x004688b0
ChatMessageStore::~ChatMessageStore()
{
    for (std::list<ChatMessageEntry*>::iterator it = Active.begin(); it != Active.end(); ++it)
    {
        ChatMessageEntry* const entry = *it;
        RdlClear(entry->Body);
        entry->TimestampMs = 0;
        Free.push_back(entry);
    }
    Active.clear();
    RebuildAll();
    RebuildRecent();
    for (std::list<ChatMessageEntry*>::iterator it = Free.begin(); it != Free.end(); ++it)
        delete *it;
    Free.clear();
}

// Retail: 0x0046a300
void ChatMessageStore::RecycleOldest()
{
    if (Active.empty())
        return;
    ChatMessageEntry* const oldest = Active.front();
    RdlClear(oldest->Body);
    oldest->TimestampMs = 0;
    Free.push_back(oldest);
    Active.pop_front();
    RebuildAll();
    RebuildRecent();
}

// Retail: 0x004683b0
ChatMessageEntry* ChatMessageStore::Acquire()
{
    // The pool is preloaded with capacity entries and an entry only ever moves between the two
    // lists, so the front always exists.
    if (Free.empty() && !Active.empty())
        RecycleOldest();
    ChatMessageEntry* const entry = Free.front();
    RdlClear(entry->Body);
    entry->TimestampMs = ChatNowMsRounded();
    Free.pop_front();
    Active.push_back(entry);
    return entry;
}

// Retail: 0x004684e0
void ChatMessageStore::RebuildRecent()
{
    // Walk newest -> oldest while the message is within MaxAgeMs and no more than
    // MaxCount have been kept; LastClockMs ends on the oldest kept stamp (or now).
    int const nowMs = ChatNowMsRounded();
    LastClockMs = nowMs;

    int kept = 0;
    std::list<ChatMessageEntry*>::reverse_iterator it = Active.rbegin();
    for (; it != Active.rend(); ++it)
    {
        ChatMessageEntry* const entry = *it;
        unsigned const age = (unsigned)(nowMs - entry->TimestampMs);
        if ((unsigned)MaxAgeMs < age || MaxCount < kept)
            break;
        LastClockMs = entry->TimestampMs;
        ++kept;
    }

    // Rebuilt only when something is kept or the snapshot was non-empty.
    if (kept < 1 && Recent.Display.GetCount() == 0)
        return;
    RdlClear(Recent.Display);
    ++Recent.Generation;
    for (std::list<ChatMessageEntry*>::iterator fwd = it.base(); fwd != Active.end(); ++fwd)
        AppendMessageLine(Recent.Display, (*fwd)->Body);
}

// Retail: 0x004686e0
void ChatMessageStore::RebuildAll()
{
    RdlClear(All.Display);
    for (std::list<ChatMessageEntry*>::iterator it = Active.begin(); it != Active.end(); ++it)
        AppendMessageLine(All.Display, (*it)->Body);
    ++All.Generation;
}

bool ChatMessageStore::Discard(ChatMessageEntry* entry)
{
    for (std::list<ChatMessageEntry*>::iterator it = Active.begin(); it != Active.end(); ++it)
    {
        if (*it != entry)
            continue;
        RdlClear(entry->Body);
        entry->TimestampMs = 0;
        Free.push_back(entry);
        Active.erase(it);
        return true;
    }
    return false;
}

void ChatMessageStore::DiscardAll()
{
    for (std::list<ChatMessageEntry*>::iterator it = Active.begin(); it != Active.end(); ++it)
    {
        ChatMessageEntry* const entry = *it;
        RdlClear(entry->Body);
        entry->TimestampMs = 0;
        Free.push_back(entry);
    }
    Active.clear();
    RebuildAll();
    RebuildRecent();
}

// ---------------------------------------------------------------------------------------------
// Init / shutdown

// Retail: 0x004690c0
void ChatInit()
{
    g_ChatImageRoot.assign("Interface\\NeuroNet\\Chat\\");

    // The three name caches.
    g_ChatSystemNameCache = new std::map<unsigned, RenderDisplayList*>();
    g_ChatShipArchNameCache = new std::map<unsigned, RenderDisplayList*>();
    g_ChatBaseNameCache = new std::map<unsigned, RenderDisplayList*>();

    g_ChatMessageStore = new ChatMessageStore(CHAT_MESSAGE_STORE_CAPACITY,
                                               CHAT_MESSAGE_STORE_MAX_COUNT,
                                               CHAT_MESSAGE_STORE_MAX_AGE_MS);
    g_ChatAllMessages = &g_ChatMessageStore->All;
    g_ChatRecentMessages = &g_ChatMessageStore->Recent;
    g_ChatInputTarget = CHAT_ID_CHANNEL1;

    BuildPrefix(g_ChatPrefixNewPlayer, IDS_MP_NEW_PLAYER_COLON, L"DEBUG - New player:");
    BuildPrefix(g_ChatPrefixDepartingPlayer, IDS_DEPARTING_PLAYER, L"DEBUG - Departing player:");
    BuildPrefix(g_ChatPrefixNewAffiliation, IDS_NEW_AFFILIATION, L"DEBUG - New affiliation:");
    BuildPrefix(g_ChatPrefixLostAffiliation, IDS_LOST_AFFILIATION, L"DEBUG - Lost affiliation:");

    g_ChatChannelTable = new ChatChannelTable();

    // Three channel names. The IDS text goes in as loaded (its trailing paragraph is not
    // stripped) and only when it loaded -- no debug fallback here.
    {
        RenderDisplayList label;
        if (LoadIDsIntoRdl(IDS_SYSTEM_CHANNEL, label))
            g_ChatChannelTable->AddChannel(CHAT_ID_CHANNEL1, label);
    }
    {
        RenderDisplayList label;
        if (LoadIDsIntoRdl(IDS_GROUP_CHANNEL, label))
            g_ChatChannelTable->AddChannel(CHAT_ID_CHANNEL3, label);
    }
    {
        RenderDisplayList label;
        if (LoadIDsIntoRdl(IDS_CONSOLE_CHANNEL, label))
            g_ChatChannelTable->AddChannel(CHAT_ID_NONE, label);
    }

    g_ChatGroupControl = static_cast<CNNGroupControl*>(
        WinFactoryCreate("NN_GroupControl", "NN_GroupControl", nullptr, nullptr));
    if (g_ChatGroupControl != nullptr)
    {
        Vector const position = {0.0f, 0.0f, -1.0f};
        g_ChatGroupControl->SetPosition(&position);
        g_ChatGroupControl->HideAndDeactivate();
    }
}

// Retail: 0x00469b30
void ChatShutdown()
{
    if (g_ChatGroupControl != nullptr)
    {
        CWin3D::DeleteTree(g_ChatGroupControl);
        g_ChatGroupControl = nullptr;
    }
    if (g_ChatMsgWin != nullptr)
    {
        CWin3D::DeleteTree(g_ChatMsgWin);
        g_ChatMsgWin = nullptr;
    }
    if (g_ChatChannelTable != nullptr)
    {
        delete g_ChatChannelTable;
        g_ChatChannelTable = nullptr;
    }
    if (g_ChatMessageStore != nullptr)
    {
        delete g_ChatMessageStore;
        g_ChatMessageStore = nullptr;
        g_ChatAllMessages = nullptr;
        g_ChatRecentMessages = nullptr;
    }
    DestroyNameCache(g_ChatSystemNameCache);
    DestroyNameCache(g_ChatShipArchNameCache);
    DestroyNameCache(g_ChatBaseNameCache);
}

// ---------------------------------------------------------------------------------------------
// Incoming chat

// Retail: 0x0046a150
void ChatDispatchIncoming(ChatID sender, void const* buffer, unsigned sizeBytes)
{
    if (sender.ID == CHAT_ID_GROUP_INVITE.ID)
    {
        if (g_ChatGroupControl != nullptr)
            g_ChatGroupControl->HandleInviteMessage(buffer, sizeBytes);
        return;
    }

    ChatMessageEntry* const entry = ChatAcquireEntry();

    CBinaryRDLReader reader;
    if (!reader.ReadBuffer(entry->Body, static_cast<char const*>(buffer), sizeBytes))
    {
        if (g_ChatMessageStore != nullptr)
            g_ChatMessageStore->Discard(entry);
        ChatNotice(0x1249, "Failed to decode a chat message!\n");
        return;
    }
    ChatCommitEntries();
}

// ---------------------------------------------------------------------------------------------
// Players

// Retail: 0x0046aa10
void ChatPlayerJoined(wchar_t const* name, unsigned playerID, bool notify)
{
    if (g_ChatChannelTable != nullptr)
    {
        RenderDisplayList label;
        CTextNode text(name, -1);
        RdlAppendNode(label, text.Clone());
        g_ChatChannelTable->AddChannel(ChatIDForPlayer(playerID), label);
    }
    if (!notify)
        return;

    ChatMessageEntry* const entry = ChatAcquireEntry();
    CRDLRefNode ref(g_ChatPrefixNewPlayer);
    RdlAppendNode(entry->Body, ref.Clone());
    CTextNode text(name, -1);
    RdlAppendNode(entry->Body, text.Clone());
    ChatCommitEntries();
}

// Retail: 0x0046aeb0
void ChatPlayerLeft(unsigned playerID, bool notify)
{
    ChatID const key = ChatIDForPlayer(playerID);
    ChatChannelTable* table = g_ChatChannelTable;
    if (table == nullptr)
        return;
    RenderDisplayList* const name = table->FindName(key);
    if (name == nullptr)
        return;

    if (notify)
    {
        ChatMessageEntry* const entry = ChatAcquireEntry();
        CRDLRefNode ref(g_ChatPrefixDepartingPlayer);
        RdlAppendNode(entry->Body, ref.Clone());
        RdlAppendCopy(entry->Body, *name);
        ChatCommitEntries();
    }

    // As in the original, g_ChatChannelTable is read again and the key looked up again.
    table = g_ChatChannelTable;
    ChatChannelTable::NameMap::iterator it = table->Names.find(key.ID);
    if (it == table->Names.end())
        return;
    table->PlayerInfo.erase(key.ID);
    delete it->second;
    table->Names.erase(it);
    ++table->Generation;
}

// Retail: 0x0046ad60
void ChatSetPlayerGroupID(unsigned playerID, unsigned value)
{
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->GroupID = value;
    ++g_ChatChannelTable->Generation;
}

// Retail: 0x0046add0
void ChatSetPlayerRank(unsigned playerID, unsigned rank)
{
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->Rank = rank;
    ++g_ChatChannelTable->Generation;
}

// Retail: 0x0046ae40
void ChatSetPlayerSystemID(unsigned playerID, unsigned value)
{
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->SystemID = value;
    ++g_ChatChannelTable->Generation;
}

// Retail: 0x0046b400
RenderDisplayList* ChatFindPlayerName(unsigned playerID)
{
    // The argument is the key as passed (no ChatIDForPlayer here).
    return g_ChatChannelTable->FindName(ChatID(playerID));
}

// Retail: 0x0046a4d0
void ChatPostLostAffiliation(wchar_t const* name)
{
    PostNotice(g_ChatPrefixLostAffiliation, name);
}

// Retail: 0x0046a770
void ChatPostNewAffiliation(wchar_t const* name)
{
    PostNotice(g_ChatPrefixNewAffiliation, name);
}

// ---------------------------------------------------------------------------------------------
// Windows

// Retail: 0x0046a480
bool ChatIsInputOpen()
{
    return Win3DFindByName("CTID") != nullptr;
}

// Retail: 0x0046a3c0
void ChatSetInputOpen(bool open)
{
    CWin3D* input = Win3DFindByName("CTID");
    if (open)
    {
        if (input == nullptr)
        {
            input = WinFactoryCreate("CTID", "ChatTextInputDisplay", nullptr, nullptr);
            if (input == nullptr)
                return;
            Vector const position = {CHAT_INPUT_X, -0.265f, -1.0f};
            input->SetPosition(&position);
        }
        CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(input);
        line->SetCloseAfterSend(1);
        line->SetTarget(g_ChatInputTarget);
        line->Activate();
        line->SetMaxLength(0x50);
        line->SetLayoutFlag(true);
        line->SetKeepScrolledToEnd(true);
        return;
    }
    if (input != nullptr)
    {
        CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(input);
        line->ClearText();
        line->Deactivate(true);
    }
}

// Types and helpers local to this file.
namespace
{
    // The chat key-command handler.
    unsigned const CHAT_OPEN_COMMAND = 0x5d; // the key command id the handler registers

    class CChatCommandHandler : public CEventHandler
    {
    public:
        CChatCommandHandler();
        ~CChatCommandHandler();

        bool OnEvent(unsigned msgID) override;

    };

    // Retail: 0x0046a0c0
    CChatCommandHandler::CChatCommandHandler()
    {
        RegisterEvent(CHAT_OPEN_COMMAND);
    }

    // Retail: 0x0046a140
    CChatCommandHandler::~CChatCommandHandler()
    {
    }

    // Retail: 0x0046a110
    bool CChatCommandHandler::OnEvent(unsigned msgID)
    {
        if (msgID != CHAT_OPEN_COMMAND)
            return false;
        if (SinglePlayer())
            return false;
        if (!g_ChatMsgWinWanted)
            return false;
        ChatSetInputOpen(true);
        return true;
    }

    CChatCommandHandler g_ChatCommandHandler;
} // namespace

// Helpers local to this file.
namespace
{
    // The body ChatResetForDisconnect and ChatResetForConnect share.
    void ChatResetMultiplayerState()
    {
        if (SinglePlayer())
            return;

        CNNGroupControl* const group = g_ChatGroupControl;
        if (group != nullptr)
        {
            group->ClearMembersAndRequests();
            group->RefreshRequestDisplay();
        }
        if (g_ChatChannelTable != nullptr)
            g_ChatChannelTable->RemovePlayerChannels();

        g_ChatMsgWinWanted = false;
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->HideAndDeactivate();

        ChatSetInputOpen(false);

        if (g_ChatMessageStore != nullptr)
            g_ChatMessageStore->DiscardAll();

        g_ChatInputTarget = CHAT_ID_CHANNEL1;
        CWin3D* const input = Win3DFindByName("CTID");
        if (input != nullptr)
        {
            CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(input);
            line->SetTarget(g_ChatInputTarget);
            line->RebuildDisplay();
        }
    }
} // namespace

// Retail: 0x0046b170
void ChatResetForDisconnect()
{
    ChatResetMultiplayerState();
}

// Retail: 0x0046b2b0
void ChatResetForConnect()
{
    ChatResetMultiplayerState();
}

// Retail: 0x0046b500
void ChatGroupTradeRequestReceived(unsigned shipID)
{
    if (g_ChatGroupControl != nullptr)
        g_ChatGroupControl->AddTradeRequest(shipID);
}

// Retail: 0x0046b520
void ChatGroupTradeRequestRemoved(unsigned shipID)
{
    // Nothing found: no refresh.
    CNNGroupControl* const group = g_ChatGroupControl;
    if (group == nullptr)
        return;
    group->RemoveTradeRequest(shipID);
}

// ---------------------------------------------------------------------------------------------
// MOTD

// Retail: 0x0046b0f0
void ChatSetServerMotd(const wchar_t* text)
{
    RdlClear(g_ChatServerMotd);
    AppendTextAsRdl(text, (unsigned int)wcslen(text), g_ChatServerMotd, false);
    ++g_ChatServerMotdVersion;
}

// ---------------------------------------------------------------------------------------------
// Name caches

// Retail: 0x0046b6a0
RenderDisplayList* ChatGetSystemName(unsigned systemID)
{
    RenderDisplayList* const cached = CacheFindName(*g_ChatSystemNameCache, systemID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Universe::ISystem const* const system = Universe::GetSystem(systemID);
    return CacheNewName(*g_ChatSystemNameCache, systemID, name, system != nullptr,
                        system != nullptr ? (unsigned)system->GetStridName() : 0);
}

// Retail: 0x0046b6c0
RenderDisplayList* ChatGetShipArchName(unsigned shipArchID)
{
    RenderDisplayList* const cached = CacheFindName(*g_ChatShipArchNameCache, shipArchID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Archetype::CShipArchetype* const ship = Archetype::GetShip(shipArchID);
    return CacheNewName(*g_ChatShipArchNameCache, shipArchID, name, ship != nullptr,
                        ship != nullptr ? (unsigned)ship->IDsName : 0);
}

// Retail: 0x0046b890
RenderDisplayList* ChatGetBaseName(unsigned baseID)
{
    RenderDisplayList* const cached = CacheFindName(*g_ChatBaseNameCache, baseID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Universe::IBase* const base = Universe::GetBase(baseID);
    return CacheNewName(*g_ChatBaseNameCache, baseID, name, base != nullptr,
                        base != nullptr ? (unsigned)base->StridName : 0);
}

// Retail: 0x0046b0d0
RenderDisplayList* ChatGetServerMotdRdl()
{
    return &g_ChatServerMotd;
}

// Retail: 0x0046b0e0
int ChatGetServerMotdVersion()
{
    return g_ChatServerMotdVersion;
}
