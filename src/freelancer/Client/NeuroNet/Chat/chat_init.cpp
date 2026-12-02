// The chat core: ChatInit and ChatShutdown, the message store, channel table and name caches,
// the dispatch of incoming chat and the MsgWin display window. The object map is in chat_init.h.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#include "NeuroNet/Chat/chat_init.h"
#include "Interface/event_handler.h"

#include "Core/player_state.h"   // GetPlayerRepVibeRetail (FUN_004c4670)
#include "NeuroNet/Chat/chat_msg_win.h"
#include "NeuroNet/Chat/chat_text_input.h"          // ChatTextInputDisplay ("CTID")
#include "Interface/event_handler.h"     // CEventHandler::RegisterEvent / ~CEventHandler
#include "Common/Fonts/ids_rdl.h"
#include "Common/Fonts/ids_strings.h"              // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "NeuroNet/nn_group_control.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"              // g_HUDChromeColorRGBA (DAT_00679bb4), g_NNPaletteAmber
#include "Space/player_spawn.h"             // GetPlayerConnectionID (DAT_00673344)
#include "Interface/rich_text_win.h"
#include "Interface/win_factory.h"
#include "Interface/win3d.h"

#include "common_archetype.h"          // Archetype::Ship (Root +0x14 ids_name)
#include "common_reputation.h"
#include "common_misc.h"              // SinglePlayer
#include "common_universe.h"           // Universe::get_system / get_base, Archetype::GetShip
#include "dacom.h"
#include "string_ids.h"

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

namespace
{
    // The compiled-in chat text styles FUN_00468c20 registers. Each is a TextRenderAttributes
    // seeded by its own CRT initializer (LAB_0045df30 .. LAB_0045e250, XC table 0x0060f43c..
    // 0x0060f4a0): byte +0 = the flags byte, the dword at +1 = (old & 0xff000000) | RGB over
    // zeroed .data -- so Packed = flags | RGB << 8. Retail spaces them 8 bytes apart; only the
    // first dword is ever read (StyleCollection::set_style copies Packed).
    TextRenderAttributes g_ChatStyleAttrs_d5ec = {0xffffff10}; // DAT_0066da14, LAB_0045df30
    TextRenderAttributes g_ChatStyleAttrsConsole = {0x1dbf3b16u}; // DAT_0066da0c, LAB_0045df50
    TextRenderAttributes g_ChatStyleAttrsUniverse = {0xffffff00}; // DAT_0066da04, LAB_0045df70
    TextRenderAttributes g_ChatStyleAttrsSystem = {0xe0c38700}; // DAT_0066d9fc, LAB_0045df90
    TextRenderAttributes g_ChatStyleAttrsLocal = {0x1dbf3b00u}; // DAT_0066d9f4, LAB_0045dfb0
    TextRenderAttributes g_ChatStyleAttrsPlayer = {0x1dbf3b02u}; // DAT_0066d9ec, LAB_0045dfd0
    TextRenderAttributes g_ChatStyleAttrs_e784 = {0xffffff01}; // DAT_0066d9e4, LAB_0045dff0
    TextRenderAttributes g_ChatStyleAttrsNotice = {0x1d1dbf01u}; // DAT_0066d9dc, LAB_0045e010
    TextRenderAttributes g_ChatStyleAttrsGroup = {0xfd7eff00}; // DAT_0066d9d4, LAB_0045e030
    TextRenderAttributes g_ChatStyleAttrs_66b7 = {0x52eaf501u}; // DAT_0066d9cc, LAB_0045e050
    TextRenderAttributes g_ChatStyleAttrs_2b34 = {0x52eaf506u}; // DAT_0066d9c4, LAB_0045e070
    TextRenderAttributes g_ChatStyleAttrs_66ac = {0xffffff00}; // DAT_0066d9bc, LAB_0045e090
    TextRenderAttributes g_ChatStyleAttrsButton = {0xe0c38708}; // DAT_0066d9b4, LAB_0045e0b0
    TextRenderAttributes g_ChatStyleAttrsScreenTitle = {0xe0c38718}; // DAT_0066d9ac, LAB_0045e0d0
    TextRenderAttributes g_ChatStyleAttrsScreenSubtitle = {0xe0c38718}; // DAT_0066d9a4, LAB_0045e0f0
    TextRenderAttributes g_ChatStyleAttrsColumnHeader = {0xe0c38708}; // DAT_0066d99c, LAB_0045e110
    TextRenderAttributes g_ChatStyleAttrsColumnHeaderSorted = {0x52eaf508u}; // DAT_0066d994, LAB_0045e130
    TextRenderAttributes g_ChatStyleAttrsRow = {0xe0c38700}; // DAT_0066d98c, LAB_0045e150
    TextRenderAttributes g_ChatStyleAttrsRowSelected = {0x52eaf500u}; // DAT_0066d984, LAB_0045e170
    TextRenderAttributes g_ChatStyleAttrsDisabled = {0xb6b6b600}; // DAT_0066d97c, LAB_0045e190
    TextRenderAttributes g_ChatStyleAttrsRowDetail = {0xe0c38708}; // DAT_0066d974, LAB_0045e1b0
    TextRenderAttributes g_ChatStyleAttrsRowDetailSelected = {0x52eaf508u}; // DAT_0066d96c, LAB_0045e1d0
    TextRenderAttributes g_ChatStyleAttrs_867f = {0xb6b6b608}; // DAT_0066d964, LAB_0045e1f0
    TextRenderAttributes g_ChatStyleAttrsBody = {0xe0c38700}; // DAT_0066d95c, LAB_0045e210
    TextRenderAttributes g_ChatStyleAttrs_686c = {0xe0c38728}; // DAT_0066d954, LAB_0045e230
    TextRenderAttributes g_ChatStyleAttrsCardTitle = {0xe0c38701}; // DAT_0066d94c, LAB_0045e250

    // FUN_00468c20's colour copy: bytes 0..2 of a palette colour into bytes 1..3 of the
    // attributes; the flags byte stays.
    void ChatStyleTakeColor(TextRenderAttributes& attrs, unsigned long rgba)
    {
        attrs.packed = (attrs.packed & 0xff) | ((rgba & 0x00ffffff) << 8);
    }
}

void ChatRegisterTextStyles()
{
    // FUN_00468c20.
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

    // Four styles take the HUD chrome colour (DAT_00679bb4), and one more reuses the body
    // record (DAT_0066d95c) with the pulse amber (DAT_00679ba4).
    unsigned long const chrome = (unsigned long)g_HUDChromeColorRGBA[0] |
                                 ((unsigned long)g_HUDChromeColorRGBA[1] << 8) |
                                 ((unsigned long)g_HUDChromeColorRGBA[2] << 16);
    ChatStyleTakeColor(g_ChatStyleAttrsBody, chrome);
    StyleCollection::SetStyle(TEXT_STYLE_BODY, g_ChatStyleAttrsBody);
    StyleCollection::SetStyle(0x76ec, g_ChatStyleAttrsBody);
    ChatStyleTakeColor(g_ChatStyleAttrs_686c, chrome);
    StyleCollection::SetStyle(0x686c, g_ChatStyleAttrs_686c);
    ChatStyleTakeColor(g_ChatStyleAttrsCardTitle, chrome);
    StyleCollection::SetStyle(TEXT_STYLE_CARD_TITLE, g_ChatStyleAttrsCardTitle);
    ChatStyleTakeColor(g_ChatStyleAttrsBody, g_NNPaletteAmber);
    StyleCollection::SetStyle(TEXT_STYLE_BODY_HIGHLIGHT, g_ChatStyleAttrsBody);

    // Style 0x4433 is a list; retail clones each node twice and deletes the first clone.
    RenderDisplayList style;
    {
        TextRenderAttributes attrs;
        attrs.packed = 0xe0c38708;
        CTRANode tra(attrs, 0xffffffff, 0);
        CRDLNode* const traClone = tra.Clone();
        RdlAppendNode(style, traClone->Clone());
        delete traClone;
    }
    {
        CJustifyNode justify((TextJustify)1);
        CRDLNode* const justifyClone = justify.Clone();
        RdlAppendNode(style, justifyClone->Clone());
        delete justifyClone;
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

// DAT_0066d8e4 -- ChatTextInputDisplay's Draw builds "chat.txm" under it.
std::string g_ChatImageRoot;

namespace
{
    const char g_NNChatCpp[] = "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_Chat.cpp";

    // DAT_0066d430 / DAT_0066d43c
    RenderDisplayList g_ChatServerMotd;
    int g_ChatServerMotdVersion = 0;

    // DAT_0066da30 -- static initializer LAB_0045ded0: DAT_005ceedc (0.46) * DAT_005cef60 (-0.5),
    // the input line's X. (LAB_0045def0 copies it into DAT_0066da2c, which nothing reads.)
    float const CHAT_INPUT_X = 0.46f * -0.5f;

    // The clock()/1000*1000 stamp every chat path computes (0x10624dd3 multiply = signed /1000).
    int ChatNowMsRounded()
    {
        int const ticks = (int)clock();
        return (ticks / 1000) * 1000;
    }

    void ChatNotice(int line, char const* message)
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_NNChatCpp, line, message);
    }

    // FUN_004690c0's prefix idiom (four times): StyleNode 0x3ea8, then the IDS text with its
    // trailing paragraph stripped, or JustifyNode(1) + the debug text.
    void BuildPrefix(RenderDisplayList& prefix, unsigned ids, wchar_t const* debugText)
    {
        CStyleNode style(TEXT_STYLE_NOTICE);
        RdlAppendNode(prefix, style.Clone());
        LoadIDsTextIntoRdl(ids, prefix, debugText);
    }

    // FUN_00469d20 -- every cached name list deleted, then the map itself.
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

    // The first step of FUN_00466770 / FUN_0046b6e0 / FUN_0046b8b0: FUN_00432240 find; a hit
    // returns the node's list.
    RenderDisplayList* CacheFindName(std::map<unsigned, RenderDisplayList*>& cache, unsigned id)
    {
        std::map<unsigned, RenderDisplayList*>::iterator const found = cache.find(id);
        if (found != cache.end())
            return found->second;
        return nullptr;
    }

    // The miss path of the same three: a new list filled from Ids (bHaveIds false = no object)
    // with the "????" fallback, inserted under Id. The object lookup happens after the find and
    // the allocation in retail, and the callers keep that order.
    RenderDisplayList* CacheNewName(std::map<unsigned, RenderDisplayList*>& cache, unsigned id,
                                    RenderDisplayList* name, bool haveIDs, unsigned ids)
    {
        if (!haveIDs || !LoadIDsIntoRdl(ids, *name))
        {
            RdlClear(*name);
            CTextPtrNode unknown(L"????", -1);
            RdlAppendNode(*name, unknown.Clone());
        }
        // FUN_0046d6d0 insert {Id, 0}, then the node's value = the list.
        cache[id] = name;
        return name;
    }

    // The RDLRef + ParagraphNode pair both rebuilds append per message.
    void AppendMessageLine(RenderDisplayList& display, RenderDisplayList& body)
    {
        CRDLRefNode ref(body);
        RdlAppendNode(display, ref.Clone());
        CParagraphNode para;
        RdlAppendNode(display, para.Clone());
    }

    // FUN_0046a4d0 / FUN_0046a770 body: prefix ref + TextNode(Name), then commit.
    void PostNotice(RenderDisplayList& prefix, wchar_t const* name)
    {
        ChatMessageEntry* const entry = ChatAcquireEntry();
        CRDLRefNode ref(prefix);
        RdlAppendNode(entry->body, ref.Clone());
        CTextNode text(name, -1);
        RdlAppendNode(entry->body, text.Clone());
        ChatCommitEntries();
    }
}

// ---------------------------------------------------------------------------------------------
// Shared idioms

ChatMessageEntry* ChatScratchEntry()
{
    // DAT_0066d440 under the DAT_0066d44c bit-0 guard; atexit LAB_00468bf0 destroys it.
    static ChatMessageEntry scratch;
    return &scratch;
}

ChatMessageEntry* ChatAcquireEntry()
{
    // FUN_00468a80, also inlined at every site: the scratch entry is constructed whether or not
    // it is returned.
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

void ChatAppendRdlCopy(RenderDisplayList& dst, RenderDisplayList const& source)
{
    // The FUN_0046c800 loop.
    if (source.m_Count == 0)
        return;
    RdlListNode* const sentinel = source.m_NodeList;
    for (RdlListNode* cell = sentinel->next; cell != sentinel; cell = cell->next)
    {
        RdlAppendNode(dst, cell->node->Clone());
    }
}

void ChatAppendNodeClone(RenderDisplayList& list, CRDLNode const& node)
{
    CRDLNode* const temp = node.Clone();
    RdlAppendNode(list, temp->Clone());
    delete temp;
}

// ---------------------------------------------------------------------------------------------
// ChatChannelTable

ChatChannelTable::ChatChannelTable()
    : m_Generation(0)
{
}

ChatChannelTable::~ChatChannelTable()
{
    // FUN_00469e60.
    for (NameMap::iterator it = m_Names.begin(); it != m_Names.end(); ++it)
    {
        delete it->second;
    }
    m_Names.clear();
    m_PlayerInfo.clear();
    m_Generation = 0;
}

void ChatChannelTable::AddChannel(ChatID id, RenderDisplayList const& name)
{
    NameMap::iterator it = m_Names.find(id.m_ID);
    if (it == m_Names.end())
    {
        RenderDisplayList* const copy = new RenderDisplayList();
        ChatAppendRdlCopy(*copy, name);
        m_Names[id.m_ID] = copy;
        ChatPlayerInfo& info = m_PlayerInfo[id.m_ID];
        info.groupID = 0;
        info.rank = 0;
        info.systemID = 0;
        ++m_Generation;
        ChatNotice(0x552, "Channel add successful.\n");
        return;
    }

    ChatNotice(0x558, "Channel add attempted on existing channel. Modifying instead.\n");
    RenderDisplayList* const existing = m_Names[id.m_ID];
    RdlClear(*existing);
    ChatAppendRdlCopy(*existing, name);
    ChatPlayerInfo& info = m_PlayerInfo[id.m_ID];
    info.groupID = 0;
    info.rank = 0;
    info.systemID = 0;
    ++m_Generation;
}

void ChatChannelTable::RemovePlayerChannels()
{
    // FUN_0045fb40.
    NameMap::iterator it = m_Names.begin();
    while (it != m_Names.end())
    {
        unsigned const key = it->first;
        if (((key >> 16) & 0xff) != 0 || key == CHAT_ID_NONE.m_ID)
        {
            ++it;
            continue;
        }
        m_PlayerInfo.erase(key);
        delete it->second;
        it = m_Names.erase(it);
    }
    ++m_Generation;
}

RenderDisplayList* ChatChannelTable::FindName(ChatID id) const
{
    NameMap::const_iterator it = m_Names.find(id.m_ID);
    if (it == m_Names.end())
        return nullptr;
    return it->second;
}

ChatPlayerInfo* ChatChannelTable::FindPlayerInfo(ChatID id)
{
    std::map<unsigned, ChatPlayerInfo>::iterator it = m_PlayerInfo.find(id.m_ID);
    if (it == m_PlayerInfo.end())
        return nullptr;
    return &it->second;
}

// ---------------------------------------------------------------------------------------------
// ChatMessageStore

ChatMessageStore::ChatMessageStore(int capacity, int inMaxCount, int inMaxAgeMs)
    : m_LastClockMs(0)
    , m_MaxAgeMs(inMaxAgeMs)
    , m_MaxCount(inMaxCount)
{
    // FUN_004699d0.
    for (int index = 0; index < capacity; ++index)
        m_Free.push_back(new ChatMessageEntry());
}

ChatMessageStore::~ChatMessageStore()
{
    // FUN_004688b0.
    for (std::list<ChatMessageEntry*>::iterator it = m_Active.begin(); it != m_Active.end(); ++it)
    {
        ChatMessageEntry* const entry = *it;
        RdlClear(entry->body);
        entry->timestampMs = 0;
        m_Free.push_back(entry);
    }
    m_Active.clear();
    RebuildAll();
    RebuildRecent();
    for (std::list<ChatMessageEntry*>::iterator it = m_Free.begin(); it != m_Free.end(); ++it)
        delete *it;
    m_Free.clear();
}

void ChatMessageStore::RecycleOldest()
{
    // FUN_0046a300.
    if (m_Active.empty())
        return;
    ChatMessageEntry* const oldest = m_Active.front();
    RdlClear(oldest->body);
    oldest->timestampMs = 0;
    m_Free.push_back(oldest);
    m_Active.pop_front();
    RebuildAll();
    RebuildRecent();
}

ChatMessageEntry* ChatMessageStore::Acquire()
{
    // FUN_004683b0 (FUN_0046a300 inlined). The pool is preloaded with Capacity entries and an
    // entry only ever moves between the two lists, so the front always exists.
    if (m_Free.empty() && !m_Active.empty())
        RecycleOldest();
    ChatMessageEntry* const entry = m_Free.front();
    RdlClear(entry->body);
    entry->timestampMs = ChatNowMsRounded();
    m_Free.pop_front();
    m_Active.push_back(entry);
    return entry;
}

void ChatMessageStore::RebuildRecent()
{
    // FUN_004684e0: walk newest -> oldest while the message is within m_MaxAgeMs and no more than
    // MaxCount have been kept; m_LastClockMs ends on the oldest kept stamp (or now).
    int const nowMs = ChatNowMsRounded();
    m_LastClockMs = nowMs;

    int kept = 0;
    std::list<ChatMessageEntry*>::reverse_iterator it = m_Active.rbegin();
    for (; it != m_Active.rend(); ++it)
    {
        ChatMessageEntry* const entry = *it;
        unsigned const age = (unsigned)(nowMs - entry->timestampMs);
        if ((unsigned)m_MaxAgeMs < age || m_MaxCount < kept)
            break;
        m_LastClockMs = entry->timestampMs;
        ++kept;
    }

    // Rebuilt only when something is kept or the snapshot was non-empty.
    if (kept < 1 && m_Recent.display.m_Count == 0)
        return;
    RdlClear(m_Recent.display);
    ++m_Recent.generation;
    for (std::list<ChatMessageEntry*>::iterator fwd = it.base(); fwd != m_Active.end(); ++fwd)
        AppendMessageLine(m_Recent.display, (*fwd)->body);
}

void ChatMessageStore::RebuildAll()
{
    // FUN_004686e0.
    RdlClear(m_All.display);
    for (std::list<ChatMessageEntry*>::iterator it = m_Active.begin(); it != m_Active.end(); ++it)
        AppendMessageLine(m_All.display, (*it)->body);
    ++m_All.generation;
}

bool ChatMessageStore::Discard(ChatMessageEntry* entry)
{
    for (std::list<ChatMessageEntry*>::iterator it = m_Active.begin(); it != m_Active.end(); ++it)
    {
        if (*it != entry)
            continue;
        RdlClear(entry->body);
        entry->timestampMs = 0;
        m_Free.push_back(entry);
        m_Active.erase(it);
        return true;
    }
    return false;
}

void ChatMessageStore::DiscardAll()
{
    for (std::list<ChatMessageEntry*>::iterator it = m_Active.begin(); it != m_Active.end(); ++it)
    {
        ChatMessageEntry* const entry = *it;
        RdlClear(entry->body);
        entry->timestampMs = 0;
        m_Free.push_back(entry);
    }
    m_Active.clear();
    RebuildAll();
    RebuildRecent();
}

// ---------------------------------------------------------------------------------------------
// Init / shutdown

void ChatInit()
{
    g_ChatImageRoot.assign("Interface\\NeuroNet\\Chat\\");

    // The three name caches (FUN_004c5a10).
    g_ChatSystemNameCache = new std::map<unsigned, RenderDisplayList*>();
    g_ChatShipArchNameCache = new std::map<unsigned, RenderDisplayList*>();
    g_ChatBaseNameCache = new std::map<unsigned, RenderDisplayList*>();

    g_ChatMessageStore = new ChatMessageStore(CHAT_MESSAGE_STORE_CAPACITY,
                                               CHAT_MESSAGE_STORE_MAX_COUNT,
                                               CHAT_MESSAGE_STORE_MAX_AGE_MS);
    g_ChatAllMessages = &g_ChatMessageStore->m_All;
    g_ChatRecentMessages = &g_ChatMessageStore->m_Recent;
    g_ChatInputTarget = CHAT_ID_CHANNEL1;

    BuildPrefix(g_ChatPrefixNewPlayer, IDS_MP_NEW_PLAYER_COLON, L"DEBUG - New player:");
    BuildPrefix(g_ChatPrefixDepartingPlayer, IDS_DEPARTING_PLAYER, L"DEBUG - Departing player:");
    BuildPrefix(g_ChatPrefixNewAffiliation, IDS_NEW_AFFILIATION, L"DEBUG - New affiliation:");
    BuildPrefix(g_ChatPrefixLostAffiliation, IDS_LOST_AFFILIATION, L"DEBUG - Lost affiliation:");

    g_ChatChannelTable = new ChatChannelTable();

    // Three channel names. The IDS text goes in as loaded (no FUN_0057eb40) and only when it
    // loaded -- no debug fallback here.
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
        g_ChatGroupControl->m_Flags = (unsigned char)(g_ChatGroupControl->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }
}

void ChatShutdown()
{
    // FUN_00469b30
    if (g_ChatGroupControl != nullptr)
    {
        // FUN_0043d2a0 inlined.
        Win3DDeleteTree(g_ChatGroupControl);
        g_ChatGroupControl = nullptr;
    }
    if (g_ChatMsgWin != nullptr)
    {
        Win3DDeleteTree(g_ChatMsgWin);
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

void ChatDispatchIncoming(ChatID sender, void const* buffer, unsigned sizeBytes)
{
    // FUN_0046a150
    if (sender.m_ID == CHAT_ID_GROUP_INVITE.m_ID)
    {
        if (g_ChatGroupControl != nullptr)
            g_ChatGroupControl->HandleInviteMessage(buffer, sizeBytes);
        return;
    }

    ChatMessageEntry* const entry = ChatAcquireEntry();

    CBinaryRDLReader reader;
    if (!reader.ReadBuffer(entry->body, static_cast<char const*>(buffer), sizeBytes))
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

void ChatPlayerJoined(wchar_t const* name, unsigned playerID, bool notify)
{
    // FUN_0046aa10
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
    RdlAppendNode(entry->body, ref.Clone());
    CTextNode text(name, -1);
    RdlAppendNode(entry->body, text.Clone());
    ChatCommitEntries();
}

void ChatPlayerLeft(unsigned playerID, bool notify)
{
    // FUN_0046aeb0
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
        RdlAppendNode(entry->body, ref.Clone());
        ChatAppendRdlCopy(entry->body, *name);
        ChatCommitEntries();
    }

    // Retail reloads DAT_0066da7c and looks the key up again.
    table = g_ChatChannelTable;
    ChatChannelTable::NameMap::iterator it = table->m_Names.find(key.m_ID);
    if (it == table->m_Names.end())
        return;
    table->m_PlayerInfo.erase(key.m_ID);
    delete it->second;
    table->m_Names.erase(it);
    ++table->m_Generation;
}

void ChatSetPlayerGroupID(unsigned playerID, unsigned value)
{
    // FUN_0046ad60
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->groupID = value;
    ++g_ChatChannelTable->m_Generation;
}

void ChatSetPlayerRank(unsigned playerID, unsigned rank)
{
    // FUN_0046add0
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->rank = rank;
    ++g_ChatChannelTable->m_Generation;
}

void ChatSetPlayerSystemID(unsigned playerID, unsigned value)
{
    // FUN_0046ae40
    if (g_ChatChannelTable == nullptr)
        return;
    ChatPlayerInfo* const info = g_ChatChannelTable->FindPlayerInfo(ChatIDForPlayer(playerID));
    if (info == nullptr)
        return;
    info->systemID = value;
    ++g_ChatChannelTable->m_Generation;
}

RenderDisplayList* ChatFindPlayerName(unsigned playerID)
{
    // FUN_0046b400: the argument dword is the key as passed (no FUN_0046ad40 here).
    return g_ChatChannelTable->FindName(ChatID(playerID));
}

void ChatPostLostAffiliation(wchar_t const* name)
{
    // FUN_0046a4d0 -- prefix DAT_0066d400.
    PostNotice(g_ChatPrefixLostAffiliation, name);
}

void ChatPostNewAffiliation(wchar_t const* name)
{
    // FUN_0046a770 -- prefix DAT_0066d40c.
    PostNotice(g_ChatPrefixNewAffiliation, name);
}

// ---------------------------------------------------------------------------------------------
// Windows

bool ChatIsInputOpen()
{
    // FUN_0046a480. The name is the string at 0x005cf04c; Ghidra shows only its first byte as
    // "C".
    return Win3DFindByName("CTID") != nullptr;
}

void ChatSetInputOpen(bool open)
{
    // FUN_0046a3c0
    CWin3D* input = Win3DFindByName("CTID");   // FUN_0059da10, name at 0x005cf04c
    if (open)
    {
        if (input == nullptr)
        {
            input = WinFactoryCreate("CTID", "ChatTextInputDisplay", nullptr, nullptr);
            if (input == nullptr)
                return;
            Vector const position = {CHAT_INPUT_X, -0.265f, -1.0f};   // DAT_005ceee4
            input->SetPosition(&position);
        }
        CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(input);
        line->m_CloseAfterSend = 1;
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

namespace
{
    // DAT_0066d3f8: the chat key-command handler (vftable 005cfe7c, static initializer
    // LAB_0046a0a0).
    unsigned const CHAT_OPEN_COMMAND = 0x5d; // the key command id FUN_0046a0c0 registers

    class CChatCommandHandler : public CEventHandler
    {
    public:
        CChatCommandHandler();
        ~CChatCommandHandler();

        // LAB_0046a110 (thiscall, RET 4).
        bool OnEvent(unsigned msgID) override;

    };

    CChatCommandHandler::CChatCommandHandler()
    {
        // FUN_0046a0c0.
        RegisterEvent(CHAT_OPEN_COMMAND);
    }

    CChatCommandHandler::~CChatCommandHandler()
    {
        // LAB_0046a140.
    }

    bool CChatCommandHandler::OnEvent(unsigned msgID)
    {
        // LAB_0046a110.
        if (msgID != CHAT_OPEN_COMMAND)
            return false;
        if (SinglePlayer())
            return false;
        if (!g_ChatMsgWinWanted)
            return false;
        ChatSetInputOpen(true);
        return true;
    }

    CChatCommandHandler g_ChatCommandHandler; // DAT_0066d3f8
}

namespace
{
    // The body FUN_0046b170 and FUN_0046b2b0 share.
    void ChatResetMultiplayerState()
    {
        if (SinglePlayer())
            return;

        CNNGroupControl* const group = g_ChatGroupControl;
        if (group != nullptr)
        {
            group->m_GroupMembers.clear();
            group->m_Requests.clear();
            group->RefreshRequestDisplay();
        }
        if (g_ChatChannelTable != nullptr)
            g_ChatChannelTable->RemovePlayerChannels();   // FUN_0045fb40

        g_ChatMsgWinWanted = false;
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->m_Flags = (unsigned char)(g_ChatMsgWin->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

        ChatSetInputOpen(false);   // FUN_0046a3c0(0)

        if (g_ChatMessageStore != nullptr)
            g_ChatMessageStore->DiscardAll();

        g_ChatInputTarget = CHAT_ID_CHANNEL1;   // DAT_0066d3fc = DAT_0066da40
        CWin3D* const input = Win3DFindByName("CTID");   // FUN_0059da10
        if (input != nullptr)
        {
            CChatTextInputDisplay* const line = static_cast<CChatTextInputDisplay*>(input);
            line->SetTarget(g_ChatInputTarget);
            line->RebuildDisplay();
        }
    }
}

void ChatResetForDisconnect()
{
    // FUN_0046b170
    ChatResetMultiplayerState();
}

void ChatResetForConnect()
{
    // FUN_0046b2b0
    ChatResetMultiplayerState();
}

void ChatShowMsgWin(bool show)
{
    // FUN_0046a4a0
    g_ChatMsgWinWanted = show;
    if (show)
    {
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->m_Flags = (unsigned char)(g_ChatMsgWin->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    }
    else
    {
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->m_Flags = (unsigned char)(g_ChatMsgWin->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }
}

void ChatDestroyMsgWin()
{
    // FUN_0046b650: FUN_0043d2a0 inlined on DAT_0066da80.
    if (g_ChatMsgWin == nullptr)
        return;
    Win3DDeleteTree(g_ChatMsgWin);
    g_ChatMsgWin = nullptr;
}

void ChatPlaceMsgWinForTrade(int mode)
{
    // FUN_0046b450
    if (g_ChatMsgWin == nullptr)
        return;
    if (mode == 0)
    {
        // The default place.
        Vector const position = {-0.51f, 0.25f, -1.0f};
        g_ChatMsgWin->SetPosition(&position);
        g_ChatMsgWin->SetNormSize(1.0f, 0.39f);
    }
    else if (mode == 1)
    {
        // Beside the trade window.
        Vector const position = {-0.275f, 0.045f, -1.0f};
        g_ChatMsgWin->SetPosition(&position);
        g_ChatMsgWin->SetNormSize(0.56f, 0.39f);
    }
}

// ---------------------------------------------------------------------------------------------
// MsgWin

// DAT_0066d47c -- static initializer LAB_00464d60.
CWinfactory<CMsgWin> g_MsgWinFactory("MsgWin");

CMsgWin::CMsgWin()
    : m_Snapshot(nullptr)
    , m_SnapshotGeneration(0)
{
    // Inlined in FUN_0046c110.
}

CMsgWin::~CMsgWin()
{
    // FUN_0046c4c0.
    m_SnapshotGeneration = 0;
    m_Snapshot = nullptr;
}

bool CMsgWin::HitTest(Vector const* /*Ray*/)
{
    // Slot 4 of vftable 0x005cffc4 is FUN_0053f330 (returns false), not BaseRichTextWin's
    // LAB_0057aa80: the chat message window is never picked, so the mouse goes through it to
    // space.
    return false;
}

void CMsgWin::Update()
{
    // LAB_0046c1d0.
    std::map<unsigned int, unsigned int>* const changed =
        Reputation::GetChangedAffiliationClientMap();
    if (changed != nullptr)
    {
        for (std::map<unsigned int, unsigned int>::iterator it = changed->begin();
             it != changed->end(); ++it)
        {
            if (it->first != GetPlayerConnectionID())
                continue;
            // The map holds the affiliation the client had; Vibe::GetAffiliation the one it has.
            unsigned const lost = it->second;
            unsigned current = 0xffffffff;
            int const playerVibe = GetPlayerRepVibeRetail();   // FUN_004c4670
            Reputation::Vibe::GetAffiliation(playerVibe, current, false);
            if (lost != 0xffffffff)
            {
                wchar_t name[0x80];
                if (GetIDsStringWWithRawFallback(Reputation::GetName(lost), name, 0x80) == 0)
                    name[0] = 0;
                ChatPostLostAffiliation(name);   // FUN_0046a4d0
            }
            if (current == 0xffffffff)
                continue;

            wchar_t name[0x80];
            if (GetIDsStringWWithRawFallback(Reputation::GetName(current), name, 0x80) == 0)
                name[0] = 0;
            ChatPostNewAffiliation(name);    // FUN_0046a770
        }
        // Common never clears this map.
        changed->clear();
    }

    if (m_Snapshot != nullptr)
    {
        ChatMessageStore* const store = g_ChatMessageStore;
        if (store != nullptr)
        {
            int const ticks = (int)clock();
            int const nowMs = (ticks / 1000) * 1000;
            if ((unsigned)(nowMs - store->m_LastClockMs) >
                (unsigned)store->m_MaxAgeMs)
                store->RebuildRecent();
        }
        if (m_SnapshotGeneration != m_Snapshot->generation)
            RefreshFromSnapshot();
    }
    CRichTextWin::Update();   // FUN_0057b530
}

void CMsgWin::RefreshFromSnapshot()
{
    // FUN_0046c410
    if (m_Snapshot == nullptr)
        return;
    ClearContent();
    CRDLRefNode ref(m_Snapshot->display);
    AppendNode(ref);
    m_SnapshotGeneration = m_Snapshot->generation;
}

void ChatCreateMsgWin()
{
    // FUN_0046b580
    if (g_ChatMsgWin != nullptr || g_ChatRecentMessages == nullptr)
        return;
    g_ChatMsgWin = static_cast<CMsgWin*>(WinFactoryCreate("MsgWin", "MsgWin", nullptr, nullptr));
    if (g_ChatMsgWin != nullptr)
    {
        // DAT_005ceec4 / DAT_005ceec8, then DAT_005ceebc / DAT_005ceec0.
        Vector const position = {-0.51f, 0.25f, -1.0f};
        g_ChatMsgWin->SetPosition(&position);
        g_ChatMsgWin->SetNormSize(1.0f, 0.39f);
    }
    // Retail does not test the window again here.
    g_ChatMsgWin->m_Snapshot = g_ChatRecentMessages;
    g_ChatMsgWin->m_SnapshotGeneration = 0;
    g_ChatMsgWin->m_Flags = (unsigned char)(g_ChatMsgWin->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    g_ChatMsgWin->SetDrawFrame(false);
    g_ChatMsgWin->SetAlignMode(RICH_ALIGN_BOTTOM);
    g_ChatMsgWin->SetAutoScrollbar(false);
}

void ChatGroupTradeRequestReceived(unsigned shipID)
{
    // FUN_0046b500
    if (g_ChatGroupControl != nullptr)
        g_ChatGroupControl->AddTradeRequest(shipID);
}

void ChatGroupTradeRequestRemoved(unsigned shipID)
{
    // FUN_0046b520. Nothing found: no refresh.
    CNNGroupControl* const group = g_ChatGroupControl;
    if (group == nullptr)
        return;
    for (std::list<NNGroupRequest>::iterator it = group->m_Requests.begin();
         it != group->m_Requests.end(); ++it)
    {
        if (it->shipID != 0 && it->shipID == shipID)
        {
            group->m_Requests.erase(it);
            group->RefreshRequestDisplay();
            return;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// MOTD

void ChatSetServerMotd(const wchar_t* text)
{
    // FUN_0046b0f0
    RdlClear(g_ChatServerMotd);
    AppendTextAsRdl(text, (unsigned int)wcslen(text), g_ChatServerMotd, false);
    ++g_ChatServerMotdVersion;
}

// ---------------------------------------------------------------------------------------------
// Name caches

RenderDisplayList* ChatGetSystemName(unsigned systemID)
{
    // FUN_0046b6a0 -> FUN_00466770 on DAT_0066da70.
    RenderDisplayList* const cached = CacheFindName(*g_ChatSystemNameCache, systemID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Universe::ISystem const* const system = Universe::GetSystem(systemID);
    return CacheNewName(*g_ChatSystemNameCache, systemID, name, system != nullptr,
                        system != nullptr ? (unsigned)system->GetStridName() : 0);
}

RenderDisplayList* ChatGetShipArchName(unsigned shipArchID)
{
    // FUN_0046b6c0 -> FUN_0046b6e0 on DAT_0066da74.
    RenderDisplayList* const cached = CacheFindName(*g_ChatShipArchNameCache, shipArchID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Archetype::CShipArchetype* const ship = Archetype::GetShip(shipArchID);
    return CacheNewName(*g_ChatShipArchNameCache, shipArchID, name, ship != nullptr,
                        ship != nullptr ? (unsigned)ship->m_IDsName : 0);
}

RenderDisplayList* ChatGetBaseName(unsigned baseID)
{
    // FUN_0046b890 -> FUN_0046b8b0 on DAT_0066da78.
    RenderDisplayList* const cached = CacheFindName(*g_ChatBaseNameCache, baseID);
    if (cached != nullptr)
        return cached;
    RenderDisplayList* const name = new RenderDisplayList();
    Universe::IBase* const base = Universe::GetBase(baseID);
    return CacheNewName(*g_ChatBaseNameCache, baseID, name, base != nullptr,
                        base != nullptr ? (unsigned)base->m_StridName : 0);
}

RenderDisplayList* ChatGetServerMotdRdl()
{
    return &g_ChatServerMotd;
}

int ChatGetServerMotdVersion()
{
    return g_ChatServerMotdVersion;
}
